#include "win/icon_layer.hpp"
#include "win/configuration.hpp"

#include "win/icon_guard.hpp"
#include "win/shell_item.hpp"

#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace rug::win {
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Pidl = std::unique_ptr<void, decltype(&CoTaskMemFree)>;
constexpr int renameDialog = 201, renameField = 1101;
constexpr UINT renameCommand = 0x7ff0;

bool samePoint(POINT a, POINT b) { return a.x == b.x && a.y == b.y; }

struct BusyScope {
    bool& busy;
    bool previous;
    explicit BusyScope(bool& value) : busy(value), previous(value) { busy = true; }
    ~BusyScope() { busy = previous; }
};

std::wstring itemName(PCIDLIST_ABSOLUTE pidl, SIGDN kind) {
    PWSTR name{};
    if (FAILED(SHGetNameFromIDList(pidl, kind, &name))) return {};
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(name, CoTaskMemFree);
    return name ? name : L"";
}

struct Dib {
    HDC dc{CreateCompatibleDC(nullptr)};
    HBITMAP bitmap{};
    HGDIOBJ old{};
    std::span<std::uint32_t> pixels;
    Dib(int w, int h) {
        if (!dc) return;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pointer{};
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pointer, nullptr, 0);
        if (bitmap) {
            old = SelectObject(dc, bitmap);
            if (old && old != HGDI_ERROR) {
                pixels = {static_cast<std::uint32_t*>(pointer), static_cast<std::size_t>(w) * h};
            }
        }
    }
    ~Dib() {
        if (old && old != HGDI_ERROR) SelectObject(dc, old);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
};

std::uint32_t blended(std::uint32_t under, std::uint32_t over) {
    const auto a = over >> 24;
    if (a == 0) return under;
    if (a == 255) return over;
    std::uint32_t result{};
    for (unsigned shift : {0u, 8u, 16u, 24u}) {
        const auto channel = ((over >> shift) & 255u) + (((under >> shift) & 255u) * (255u - a) + 127) / 255;
        result |= std::min(channel, 255u) << shift;
    }
    return result;
}

struct Sprite {
    int width{}, height{}, centerX{}, centerY{}, glyph{};
    std::vector<std::uint32_t> pixels;
};

Sprite drawSprite(std::wstring_view label, HICON icon, UINT dpi) {
    const auto dip = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    Sprite sprite{dip(112), dip(76), dip(56), dip(21), dip(38), {}};
    Dib dib(sprite.width, sprite.height);
    if (dib.pixels.empty()) return sprite;
    sprite.pixels.resize(dib.pixels.size());
    const int ix = sprite.centerX - sprite.glyph / 2, iy = sprite.centerY - sprite.glyph / 2;
    const auto draw = [&] {
        DrawIconEx(dib.dc, ix, iy, icon, sprite.glyph, sprite.glyph, 0, nullptr, DI_NORMAL);
        GdiFlush();
    };
    std::ranges::fill(dib.pixels, 0u);
    draw();
    std::ranges::copy(dib.pixels, sprite.pixels.begin());
    std::ranges::fill(dib.pixels, 0x00ffffffu);
    draw();
    // Recover opacity from the difference between white and black backdrops.
    // This handles both mask-based legacy Shell icons and alpha icons.
    for (std::size_t i = 0; i < sprite.pixels.size(); ++i) {
        const auto black = sprite.pixels[i];
        const auto white = dib.pixels[i];
        const auto alpha = static_cast<std::uint32_t>(255 - std::clamp(
            static_cast<int>(white & 255) - static_cast<int>(black & 255), 0, 255));
        sprite.pixels[i] = (black & 0xffffffu) | (alpha << 24);
    }

    std::ranges::fill(dib.pixels, 0u);
    const HFONT font = CreateFontW(-dip(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const HGDIOBJ previous = font ? SelectObject(dib.dc, font) : nullptr;
    SetTextColor(dib.dc, RGB(255, 255, 255));
    SetBkMode(dib.dc, TRANSPARENT);
    RECT text{dip(2), dip(44), sprite.width - dip(2), sprite.height};
    const std::wstring caption(label);
    DrawTextW(dib.dc, caption.c_str(), -1, &text,
        DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX | DT_EDITCONTROL);
    GdiFlush();
    for (int y = dip(44); y < sprite.height; ++y) {
        for (int x = 0; x < sprite.width; ++x) {
            const auto at = static_cast<std::size_t>(y) * sprite.width + x;
            const auto fill = dib.pixels[at] & 255;
            const auto shadow = dib.pixels[at - sprite.width] & 255;
            sprite.pixels[at] = blended(blended(sprite.pixels[at], (shadow * 3 / 4) << 24),
                fill * 0x01010101u);
        }
    }
    if (previous && previous != HGDI_ERROR) SelectObject(dib.dc, previous);
    if (font) DeleteObject(font);
    return sprite;
}

struct Entry {
    Pidl pidl{nullptr, CoTaskMemFree};
    std::wstring identity, label;
    std::map<UINT, Sprite> sprites;

    const Sprite& sprite(UINT dpi) {
        if (auto found = sprites.find(dpi); found != sprites.end()) return found->second;
        SHFILEINFOW info{};
        SHGetFileInfoW(reinterpret_cast<LPCWSTR>(pidl.get()), 0, &info, sizeof(info),
            SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON);
        const auto bitmap = info.hIcon ? info.hIcon : LoadIconW(nullptr, IDI_APPLICATION);
        auto drawn = drawSprite(label, bitmap, dpi);
        if (info.hIcon) DestroyIcon(info.hIcon);
        return sprites.emplace(dpi, std::move(drawn)).first->second;
    }
};

class ShellDragSource final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropSource> {
public:
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL cancel, DWORD keys) override {
        if (cancel) return DRAGDROP_S_CANCEL;
        return keys & MK_LBUTTON ? S_OK : DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

INT_PTR CALLBACK renameDialogProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* name = reinterpret_cast<std::wstring*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    if (message == WM_INITDIALOG) {
        name = reinterpret_cast<std::wstring*>(lparam);
        SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(name));
        SetDlgItemTextW(hwnd, renameField, name->c_str());
        SendDlgItemMessageW(hwnd, renameField, EM_SETLIMITTEXT, 255, 0);
        SendDlgItemMessageW(hwnd, renameField, EM_SETSEL, 0, -1);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wparam) == IDOK && name) {
        wchar_t result[256]{};
        if (!GetDlgItemTextW(hwnd, renameField, result, static_cast<int>(std::size(result)))) return TRUE;
        *name = result;
        EndDialog(hwnd, IDOK);
        return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        EndDialog(hwnd, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

} // namespace

class IconLayer::State final : public OverlayEvents {
public:
    State(HINSTANCE instance, HWND controller, ConfigurationStore* store)
        : instance_(instance), controller_(controller), store_(store),
          layout_(store && store->state().settings.persistIcons ? store->state().icons : IconLayout{}) {}

    bool refresh(HWND anchor, bool rescan) {
        const HWND native = nativeIconWindow(anchor);
        if (!native) {
            suspend();
            return false;
        }
        if (busy()) return guard_.view() == native;
        const bool attached = guard_.view() == native;
        if (!attached) {
            guard_.restore();
            rescan = true;
        }
        const auto displayList = monitors();
        if (displayList.empty()) return false;
        const bool changed = !std::ranges::equal(surfaces_, displayList, [](const auto& a, const auto& b) {
            return a->monitor.handle == b.handle && monitorKey(a->monitor) == monitorKey(b) &&
                a->monitor.primary == b.primary && a->monitor.dpi == b.dpi &&
                EqualRect(&a->monitor.work, &b.work);
        });
        if (changed) {
            std::vector<std::unique_ptr<Surface>> next;
            for (const auto& display : displayList) {
                auto surface = std::make_unique<Surface>();
                surface->monitor = display;
                if (!surface->window.create(instance_, false, this, true)) return false;
                surface->drop = Microsoft::WRL::Make<DropTarget>(*this, surface->window.handle());
                surface->registered = surface->drop &&
                    SUCCEEDED(RegisterDragDrop(surface->window.handle(), surface->drop.Get()));
                next.push_back(std::move(surface));
            }
            surfaces_ = std::move(next);
        }
        if (rescan) {
            const auto nativePositions = !attached && IsWindowVisible(native)
                ? scanDesktopIcons(anchor, nullptr, true) : std::nullopt;
            if (!scan(nativePositions ? std::span{nativePositions->icons} : std::span<const Icon>{})) return false;
        }
        if ((rescan || changed) && !paint()) return false;
        return guard_.cover(native);
    }

    void suspend() {
        finishDrag(false);
        for (auto& surface : surfaces_) surface->window.hide();
        guard_.restore();
    }

    bool busy() const { return menuOpen_ || !drag_.empty(); }

    std::vector<HWND> windows() const {
        std::vector<HWND> result;
        for (const auto& surface : surfaces_) {
            if (surface->ready) result.push_back(surface->window.handle());
        }
        return result;
    }

    std::vector<Icon> icons() const {
        std::vector<Icon> result;
        std::map<std::pair<LONG, LONG>, std::size_t> stacks;
        for (const auto& pose : layout_) {
            if (!entry(pose.identity)) continue;
            const auto& display = displayFor(pose.display);
            const auto center = iconPoint(pose);
            const auto [where, added] = stacks.try_emplace({center.x, center.y}, result.size());
            if (added) result.push_back({center, MulDiv(38, static_cast<int>(display.dpi), 96), {}});
            else ++result[where->second].stack;
        }
        return result;
    }

    bool exerciseOverlap() {
        if (layout_.size() < 2) return false;
        const auto underneath = layout_[layout_.size() - 2];
        const auto dragged = layout_.back();
        const auto point = iconPoint(underneath);
        const auto start = iconPoint(dragged);
        select(dragged.identity, 0);
        beginDrag(dragged.identity, start, nullptr);
        move(point);
        finishDrag(true);
        const auto& top = layout_.back();
        const auto actual = iconPoint(top);
        if (top.identity != dragged.identity || !samePoint(actual, point) || !paint()) return false;
        bool hitTop = false;
        for (LONG y = -9; y <= 9 && !hitTop; y += 3) {
            for (LONG x = -9; x <= 9 && !hitTop; x += 3) {
                hitTop = itemAt({point.x + x, point.y + y}) == dragged.identity;
            }
        }
        const auto saved = decodeIconLayout(encodeIconLayout(layout_));
        const auto menu = menuFor(surfaces_.front()->window.handle(), {dragged.identity});
        const HMENU test = CreatePopupMenu();
        const bool verbs = test && menu && SUCCEEDED(menu->QueryContextMenu(test, 0, 1, 256, CMF_NORMAL)) &&
            GetMenuItemCount(test) > 0;
        if (test) DestroyMenu(test);
        return hitTop && saved && *saved == layout_ && verbs;
    }

    LRESULT message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) override {
        try {
            return handleMessage(hwnd, id, wparam, lparam);
        } catch (const std::exception&) {
            OutputDebugStringW(L"Under the Rug: desktop icon operation failed.\n");
            return 0;
        }
    }

private:
    class DropTarget final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropTarget> {
    public:
        DropTarget(State& state, HWND window) : state_(&state), window_(window) {}
        void detach() {
            DragLeave();
            state_ = nullptr;
        }
        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override {
            if (!state_ || !data || !effect) return E_INVALIDARG;
            data_ = data;
            return update(keys, point, effect);
        }
        HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL point, DWORD* effect) override {
            if (!state_ || !effect) return E_INVALIDARG;
            return update(keys, point, effect);
        }
        HRESULT STDMETHODCALLTYPE DragLeave() override {
            if (target_) target_->DragLeave();
            target_.Reset();
            data_.Reset();
            initialized_ = false;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL point, DWORD* effect) override {
            if (!state_ || !data || !effect) return E_INVALIDARG;
            const BusyScope operation(state_->menuOpen_);
            const auto status = target_ ? target_->Drop(data, keys, point, effect) : S_OK;
            if (!target_) *effect = DROPEFFECT_NONE;
            target_.Reset();
            data_.Reset();
            initialized_ = false;
            return status;
        }

    private:
        HRESULT update(DWORD keys, POINTL point, DWORD* effect) {
            const BusyScope operation(state_->menuOpen_);
            try {
                const auto hit = state_->itemAt({point.x, point.y}).value_or(L"");
                if (!initialized_ || hit != item_) {
                    if (target_) target_->DragLeave();
                    target_ = state_->shellDropTarget(window_, hit);
                    item_ = hit;
                    initialized_ = true;
                    if (target_ && data_) return target_->DragEnter(data_.Get(), keys, point, effect);
                } else if (target_) {
                    return target_->DragOver(keys, point, effect);
                }
            } catch (const std::exception&) {
                DragLeave();
            }
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        State* state_;
        HWND window_;
        ComPtr<IDataObject> data_;
        ComPtr<IDropTarget> target_;
        std::wstring item_;
        bool initialized_{};
    };

    struct Surface {
        Monitor monitor;
        LayeredWindow window;
        std::vector<std::uint32_t> pixels;
        ComPtr<DropTarget> drop;
        bool ready{}, registered{};
        ~Surface() {
            if (drop) drop->detach();
            if (registered) RevokeDragDrop(window.handle());
        }
    };

    struct DragItem {
        std::wstring identity;
        POINT at;
    };

    Entry* entry(std::wstring_view name) const {
        const auto found = entries_.find(name);
        return found == entries_.end() ? nullptr : found->second.get();
    }

    const Monitor& displayFor(std::wstring_view name) const {
        const auto found = std::ranges::find_if(surfaces_, [&](const auto& s) { return matchesMonitor(s->monitor, name); });
        if (found != surfaces_.end()) return (*found)->monitor;
        const auto primary = std::ranges::find_if(surfaces_, [](const auto& s) { return s->monitor.primary; });
        return (primary == surfaces_.end() ? surfaces_.front() : *primary)->monitor;
    }

    POINT iconPoint(const IconPose& pose) const {
        const auto& display = displayFor(pose.display);
        return screenPoint(display, keepIconReachable(display, pose.center));
    }

    const Monitor& displayAt(POINT point) const {
        const auto nearest = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
        const auto found = std::ranges::find_if(surfaces_, [&](const auto& s) { return s->monitor.handle == nearest; });
        return found == surfaces_.end() ? displayFor({}) : (*found)->monitor;
    }

    bool scan(std::span<const Icon> native) {
        if (!desktop_ && FAILED(SHGetDesktopFolder(desktop_.GetAddressOf()))) return false;
        ComPtr<IEnumIDList> iterator;
        const HRESULT enumerated = desktop_->EnumObjects(nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS,
            iterator.GetAddressOf());
        if (FAILED(enumerated)) return false;
        std::vector<Pidl> snapshot;
        while (iterator && snapshot.size() < 4096) {
            PITEMID_CHILD child{};
            const HRESULT nextItem = iterator->Next(1, &child, nullptr);
            Pidl pidl(static_cast<void*>(child), CoTaskMemFree);
            if (nextItem == S_FALSE) break;
            if (FAILED(nextItem) || !pidl) return false;
            snapshot.push_back(std::move(pidl));
        }
        decltype(entries_) next;
        std::size_t placement{};
        for (auto& pidl : snapshot) {
            const auto absolute = reinterpret_cast<PCIDLIST_ABSOLUTE>(pidl.get());
            auto identity = itemName(absolute, SIGDN_DESKTOPABSOLUTEPARSING);
            if (identity.empty()) continue;
            if (auto retained = entries_.find(identity); retained != entries_.end()) {
                next.emplace(identity, std::move(retained->second));
                entries_.erase(retained);
            } else {
                auto created = std::make_unique<Entry>();
                created->identity = identity;
                created->label = itemName(absolute, SIGDN_NORMALDISPLAY);
                created->pidl = std::move(pidl);
                if (created->label.empty()) created->label = identity;
                next.emplace(identity, std::move(created));
            }
            if (std::ranges::find(layout_, identity, &IconPose::identity) != layout_.end()) continue;
            const auto original = std::ranges::find(native, identity, &Icon::identity);
            const auto& monitor = original != native.end() ? displayAt(original->center) : displayFor({});
            const auto area = displayPoint(monitor, {monitor.work.right, monitor.work.bottom});
            const auto rows = static_cast<std::size_t>(std::max(1.0f, area.y / 86));
            const auto cols = static_cast<std::size_t>(std::max(1.0f, area.x / 102));
            const auto slot = placement++;
            const Vec2 position = original != native.end() ? displayPoint(monitor, original->center) :
                Vec2{56 + static_cast<float>((slot / rows) % cols) * 102,
                    25 + static_cast<float>(slot % rows) * 86};
            layout_.push_back({std::move(identity), std::wstring(monitorKey(monitor)), position});
        }
        if (layout_.size() > 4096) {
            std::erase_if(layout_, [&](const IconPose& p) { return !next.contains(p.identity); });
        }
        std::erase_if(selected_, [&](const std::wstring& p) { return !next.contains(p); });
        if (!next.contains(focus_)) focus_.clear();
        entries_ = std::move(next);
        return true;
    }

    std::optional<std::wstring> itemAt(POINT screen) {
        const auto& display = displayAt(screen);
        for (auto it = layout_.rbegin(); it != layout_.rend(); ++it) {
            if (displayFor(it->display).handle != display.handle) continue;
            auto* item = entry(it->identity);
            if (!item) continue;
            const auto& sprite = item->sprite(display.dpi);
            const auto center = iconPoint(*it);
            const LONG x = screen.x - center.x + sprite.centerX;
            const LONG y = screen.y - center.y + sprite.centerY;
            if (x < 0 || y < 0 || x >= sprite.width || y >= sprite.height || sprite.pixels.empty()) continue;
            if (sprite.pixels[static_cast<std::size_t>(y) * sprite.width + x] >> 24 ||
                isSelected(it->identity)) return it->identity;
        }
        return std::nullopt;
    }

    bool paint() {
        for (auto& layer : surfaces_) {
            auto& surface = *layer;
            const auto& display = surface.monitor;
            struct Tile { const Sprite* sprite; RECT bounds; bool selected; };
            std::vector<Tile> tiles;
            RECT crop{};
            for (const auto& pose : layout_) {
                if (displayFor(pose.display).handle != display.handle) continue;
                auto* item = entry(pose.identity);
                if (!item) continue;
                const auto& sprite = item->sprite(display.dpi);
                if (sprite.pixels.empty()) return false;
                const auto center = iconPoint(pose);
                const LONG left = center.x - sprite.centerX, top = center.y - sprite.centerY;
                const RECT bounds{left, top, left + sprite.width, top + sprite.height};
                RECT visible{};
                if (!IntersectRect(&visible, &bounds, &display.work)) continue;
                UnionRect(&crop, &crop, &visible);
                tiles.push_back({&sprite, bounds, isSelected(pose.identity)});
            }
            if (tiles.empty()) {
                surface.window.hide();
                surface.ready = false;
                continue;
            }
            const LONG width = crop.right - crop.left, height = crop.bottom - crop.top;
            if (width <= 0 || height <= 0 || static_cast<std::size_t>(width) * height > maxLayerPixels) return false;
            surface.pixels.assign(static_cast<std::size_t>(width) * height, 0);
            for (const auto& tile : tiles) {
                RECT area{};
                IntersectRect(&area, &crop, &tile.bounds);
                const auto& tileSprite = *tile.sprite;
                for (LONG y = area.top; y < area.bottom; ++y) {
                    for (LONG x = area.left; x < area.right; ++x) {
                        const auto at = static_cast<std::size_t>(y - tile.bounds.top) * tileSprite.width +
                            x - tile.bounds.left;
                        auto& dest = surface.pixels[static_cast<std::size_t>(y - crop.top) * width + x - crop.left];
                        if (tile.selected) dest = blended(dest, 0x78243c55u);
                        dest = blended(dest, tileSprite.pixels[at]);
                    }
                }
            }
            surface.ready = surface.window.present(crop, surface.pixels);
            if (!surface.ready) return false;
        }
        return true;
    }

    bool isSelected(std::wstring_view name) const {
        return std::ranges::find(selected_, name) != selected_.end();
    }

    void changed(bool save) {
        if (!paint()) suspend();
        if (save && store_ && store_->state().settings.persistIcons) store_->setIcons(layout_);
        PostMessageW(controller_, iconLayoutChanged, 0, 0);
    }

    POINT point(HWND window, LPARAM lparam) const {
        POINT position{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ClientToScreen(window, &position);
        return position;
    }

    void select(std::wstring_view identity, WPARAM mods) {
        if (mods & MK_CONTROL) {
            if (isSelected(identity)) std::erase(selected_, identity);
            else selected_.emplace_back(identity);
        } else if (!(mods & MK_SHIFT) && !isSelected(identity)) {
            selected_ = {std::wstring(identity)};
        } else if (mods & MK_SHIFT) {
            if (!isSelected(identity)) selected_.emplace_back(identity);
        }
        focus_ = identity;
    }

    void beginDrag(std::wstring_view identity, POINT screen, HWND capture) {
        raised_ = !layout_.empty() && layout_.back().identity != identity;
        raiseIcons(layout_, selected_);
        dragStart_ = screen;
        moved_ = false;
        drag_.clear();
        for (const auto& pose : layout_) {
            if (isSelected(pose.identity)) {
                drag_.push_back({pose.identity, iconPoint(pose)});
            }
        }
        if (capture) SetCapture(capture);
    }

    void move(POINT position) {
        const LONG dx = position.x - dragStart_.x, dy = position.y - dragStart_.y;
        if (!moved_ && std::abs(dx) < GetSystemMetrics(SM_CXDRAG) &&
            std::abs(dy) < GetSystemMetrics(SM_CYDRAG)) return;
        moved_ = true;
        for (const auto& moved : drag_) {
            const auto pose = std::ranges::find(layout_, moved.identity, &IconPose::identity);
            if (pose == layout_.end()) continue;
            const POINT target{moved.at.x + dx, moved.at.y + dy};
            const auto& display = displayAt(target);
            pose->display = monitorKey(display);
            pose->center = keepIconReachable(display, displayPoint(display, target));
        }
        paint();
        PostMessageW(controller_, iconLayoutChanged, 0, 0);
    }

    void finishDrag(bool save) {
        if (drag_.empty()) return;
        const bool persist = save && (moved_ || raised_);
        drag_.clear();
        const HWND capture = GetCapture();
        if (capture && std::ranges::any_of(surfaces_, [&](const auto& s) { return s->window.handle() == capture; })) {
            ReleaseCapture();
        }
        if (persist) changed(true);
    }

    void open(HWND hwnd, std::wstring_view identity) {
        const auto* item = entry(identity);
        if (!item) return;
        const BusyScope operation(menuOpen_);
        openShellItem(hwnd, reinterpret_cast<PCIDLIST_ABSOLUTE>(item->pidl.get()));
    }

    template<class Interface>
    ComPtr<Interface> objectFor(HWND hwnd, const std::vector<std::wstring>& selection) {
        std::vector<PCUITEMID_CHILD> children;
        for (const auto& id : selection) {
            if (const auto* item = entry(id)) children.push_back(reinterpret_cast<PCUITEMID_CHILD>(item->pidl.get()));
        }
        ComPtr<Interface> result;
        if (!children.empty()) {
            desktop_->GetUIObjectOf(hwnd, static_cast<UINT>(children.size()), children.data(),
                __uuidof(Interface), nullptr, reinterpret_cast<void**>(result.GetAddressOf()));
        }
        return result;
    }

    ComPtr<IContextMenu> menuFor(HWND hwnd, const std::vector<std::wstring>& selection) {
        return objectFor<IContextMenu>(hwnd, selection);
    }

    ComPtr<IDropTarget> shellDropTarget(HWND hwnd, const std::wstring& identity) {
        if (!identity.empty()) {
            if (auto destination = objectFor<IDropTarget>(hwnd, {identity})) return destination;
        }
        ComPtr<IDropTarget> destination;
        desktop_->CreateViewObject(hwnd, IID_PPV_ARGS(destination.GetAddressOf()));
        return destination;
    }

    void dragToWindows(HWND hwnd) {
        const auto data = objectFor<IDataObject>(hwnd, selected_);
        const auto source = Microsoft::WRL::Make<ShellDragSource>();
        if (!data || !source) return;
        const BusyScope operation(menuOpen_);
        DWORD effect{};
        DoDragDrop(data.Get(), source.Get(), DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
    }

    void rename(HWND owner) {
        if (selected_.size() != 1) return;
        auto* item = entry(selected_.front());
        if (!item) return;
        auto name = item->label;
        if (DialogBoxParamW(instance_, MAKEINTRESOURCEW(renameDialog), owner, renameDialogProc,
            reinterpret_cast<LPARAM>(&name)) != IDOK || name == item->label) return;
        PITEMID_CHILD result{};
        const auto old = item->identity;
        const HRESULT renamed = renameShellItem(*desktop_.Get(), owner,
            reinterpret_cast<PCUITEMID_CHILD>(item->pidl.get()), name.c_str(), &result);
        const Pidl owned(static_cast<void*>(result), CoTaskMemFree);
        if (FAILED(renamed)) {
            MessageBoxW(owner, L"Windows could not rename this item.", L"Under the Rug", MB_OK | MB_ICONWARNING);
            return;
        }
        if (owned) {
            auto replacement = itemName(reinterpret_cast<PCIDLIST_ABSOLUTE>(owned.get()), SIGDN_DESKTOPABSOLUTEPARSING);
            if (!replacement.empty()) {
                if (auto pose = std::ranges::find(layout_, old, &IconPose::identity); pose != layout_.end()) {
                    pose->identity = replacement;
                }
                selected_.front() = std::move(replacement);
                focus_ = selected_.front();
            }
        }
        scan({});
        changed(true);
    }

    void invoke(HWND hwnd, IContextMenu& itemMenu, LPCSTR verb, POINT at) {
        CMINVOKECOMMANDINFOEX command{};
        command.cbSize = sizeof(command);
        command.fMask = CMIC_MASK_PTINVOKE;
        command.hwnd = hwnd;
        command.lpVerb = verb;
        command.nShow = SW_SHOWNORMAL;
        command.ptInvoke = at;
        itemMenu.InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&command));
    }

    void showMenu(HWND hwnd, POINT at) {
        if (at.x == -1 && at.y == -1) {
            const auto pose = std::ranges::find(layout_, focus_, &IconPose::identity);
            if (pose == layout_.end()) return;
            at = iconPoint(*pose);
        } else if (const auto target = itemAt(at)) {
            select(*target, 0);
            changed(false);
        } else {
            return;
        }
        const auto menu = menuFor(hwnd, selected_);
        const HMENU popup = CreatePopupMenu();
        if (!popup || !menu) {
            if (popup) DestroyMenu(popup);
            return;
        }
        if (FAILED(menu->QueryContextMenu(popup, 0, 1, renameCommand - 1, CMF_NORMAL))) {
            DestroyMenu(popup);
            return;
        }
        if (selected_.size() == 1) {
            AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(popup, MF_STRING, renameCommand, L"Re&name");
        }
        const BusyScope operation(menuOpen_);
        menu.As(&activeMenu_);
        SetForegroundWindow(hwnd);
        const auto picked = static_cast<UINT>(TrackPopupMenuEx(popup,
            TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, at.x, at.y, hwnd, nullptr));
        DestroyMenu(popup);
        activeMenu_.Reset();
        if (picked == renameCommand) rename(hwnd);
        else if (picked) invoke(hwnd, *menu.Get(), MAKEINTRESOURCEA(picked - 1), at);
        PostMessageW(controller_, iconLayoutChanged, 0, 0);
    }

    void keyboard(HWND hwnd, WPARAM key) {
        if (entries_.empty()) return;
        if (key == VK_RETURN) {
            if (!focus_.empty()) open(hwnd, focus_);
        } else if (key == VK_ESCAPE) {
            selected_.clear();
            changed(false);
        } else if (key == VK_F2 && !menuOpen_) {
            const BusyScope operation(menuOpen_);
            rename(hwnd);
        } else if (key == VK_DELETE) {
            const auto menu = menuFor(hwnd, selected_);
            if (menu) {
                const BusyScope operation(menuOpen_);
                invoke(hwnd, *menu.Get(), "delete", {});
            }
        } else if (key == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            selected_.clear();
            for (const auto& pose : layout_) if (entry(pose.identity)) selected_.push_back(pose.identity);
            changed(false);
        } else if (key == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            const auto data = objectFor<IDataObject>(hwnd, selected_);
            if (data) OleSetClipboard(data.Get());
        } else if (key == VK_TAB || (key >= VK_LEFT && key <= VK_DOWN)) {
            const auto current = std::ranges::find(layout_, focus_, &IconPose::identity);
            auto chosen = std::ranges::find_if(layout_, [&](const auto& pose) { return entry(pose.identity) != nullptr; });
            if (chosen == layout_.end()) return;
            if (current != layout_.end() && key == VK_TAB) {
                const bool left = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                chosen = current;
                do {
                    chosen = left ? (chosen == layout_.begin() ? layout_.end() - 1 : chosen - 1)
                        : (chosen + 1 == layout_.end() ? layout_.begin() : chosen + 1);
                } while (!entry(chosen->identity));
            } else if (current != layout_.end()) {
                chosen = current;
                const auto center = iconPoint(*current);
                float nearest = std::numeric_limits<float>::infinity();
                for (auto it = layout_.begin(); it != layout_.end(); ++it) {
                    if (!entry(it->identity)) continue;
                    const auto other = iconPoint(*it);
                    const float x = static_cast<float>(other.x - center.x), y = static_cast<float>(other.y - center.y);
                    const bool horizontal = key == VK_LEFT || key == VK_RIGHT;
                    const float ahead = (horizontal ? x : y) * (key == VK_LEFT || key == VK_UP ? -1 : 1);
                    const float side = horizontal ? y : x;
                    const float score = ahead + 2 * std::abs(side);
                    if (ahead > 0 && score < nearest) {
                        nearest = score;
                        chosen = it;
                    }
                }
            }
            const auto name = chosen->identity;
            selected_.clear();
            select(name, 0);
            changed(false);
        }
    }

    LRESULT handleMessage(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
        switch (id) {
        case WM_CLOSE:
            PostMessageW(controller_, restoreExplorerIcons, 0, 0);
            return 0;
        case WM_INITMENUPOPUP:
        case WM_DRAWITEM:
        case WM_MEASUREITEM:
        case WM_MENUCHAR:
            if (activeMenu_) {
                LRESULT result{};
                if (activeMenu_->HandleMenuMsg2(id, wparam, lparam, &result) == S_OK) return result;
            }
            break;
        case WM_ACTIVATE:
            PostMessageW(controller_, iconLayoutChanged, 0, 0);
            break;
        case WM_CONTEXTMENU:
            showMenu(hwnd, {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            const auto screen = point(hwnd, lparam);
            if (const auto hit = itemAt(screen)) {
                if (id == WM_LBUTTONDBLCLK) {
                    finishDrag(false);
                    open(hwnd, *hit);
                    return 0;
                }
                select(*hit, wparam);
                if ((GetKeyState(VK_MENU) & 0x8000) && isSelected(*hit)) {
                    dragToWindows(hwnd);
                    return 0;
                }
                if (isSelected(*hit)) {
                    beginDrag(*hit, screen, hwnd);
                }
                changed(false);
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!drag_.empty()) move(point(hwnd, lparam));
            return 0;
        case WM_LBUTTONUP:
            if (!drag_.empty() && !samePoint(point(hwnd, lparam), dragStart_)) move(point(hwnd, lparam));
            finishDrag(true);
            return 0;
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            finishDrag(true);
            return 0;
        case WM_KEYDOWN:
            keyboard(hwnd, wparam);
            return 0;
        }
        return DefWindowProcW(hwnd, id, wparam, lparam);
    }

    HINSTANCE instance_;
    HWND controller_;
    ConfigurationStore* store_;
    NativeIconGuard guard_;
    IconLayout layout_;
    ComPtr<IShellFolder> desktop_;
    ComPtr<IContextMenu3> activeMenu_;
    std::map<std::wstring, std::unique_ptr<Entry>, std::less<>> entries_;
    std::vector<std::unique_ptr<Surface>> surfaces_;
    std::vector<std::wstring> selected_;
    std::wstring focus_;
    std::vector<DragItem> drag_;
    POINT dragStart_{};
    bool moved_{}, raised_{}, menuOpen_{};
};

IconLayer::IconLayer(HINSTANCE instance, HWND controller, ConfigurationStore* store)
    : state_(std::make_unique<State>(instance, controller, store)) {}

IconLayer::~IconLayer() { state_->suspend(); }
bool IconLayer::refresh(HWND anchor, bool rescan) { return state_->refresh(anchor, rescan); }
void IconLayer::suspend() { state_->suspend(); }
bool IconLayer::busy() const { return state_->busy(); }
std::vector<HWND> IconLayer::windows() const { return state_->windows(); }
std::vector<Icon> IconLayer::icons() const { return state_->icons(); }
bool IconLayer::exerciseOverlap() { return state_->exerciseOverlap(); }

} // namespace rug::win
