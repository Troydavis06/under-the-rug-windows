#include "win/shell_item.hpp"

#include <shellapi.h>
#include <string_view>

namespace rug::win {

bool openShellItem(HWND owner, PCIDLIST_ABSOLUTE item, bool waitForHandler) {
    if (!item) return false;
    SHELLEXECUTEINFOW execution{};
    execution.cbSize = sizeof(execution);
    execution.fMask = SEE_MASK_IDLIST | (waitForHandler ? SEE_MASK_NOASYNC : 0);
    execution.hwnd = owner;
    execution.lpIDList = const_cast<PIDLIST_ABSOLUTE>(item);
    execution.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&execution) != FALSE;
}

HRESULT renameShellItem(IShellFolder& parent, HWND owner, PCUITEMID_CHILD item, LPCWSTR name,
    PITEMID_CHILD* result) {
    if (!item || !name || !*name) return E_INVALIDARG;
    SFGAOF attributes = SFGAO_FILESYSTEM;
    const HRESULT queried = parent.GetAttributesOf(1, &item, &attributes);
    if (FAILED(queried)) return queried;
    if (attributes & SFGAO_FILESYSTEM) {
        const std::wstring_view value(name);
        if (value.size() > 255 || value.back() == L'.' || value.back() == L' ' ||
            value.find_first_of(L"<>:\"/\\|?*") != std::wstring_view::npos) return E_INVALIDARG;
        for (wchar_t c : value) if (c < 32) return E_INVALIDARG;
    }
    return parent.SetNameOf(owner, item, name, SHGDN_INFOLDER, result);
}

} // namespace rug::win
