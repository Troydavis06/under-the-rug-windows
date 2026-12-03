#include "win/preferences.hpp"
#include "win/local_files.hpp"

#include <shellapi.h>

namespace rug::win {
namespace {

enum Control {
    startup = 1301, quiet, startupText, restorePosition, restoreDimensions, handles, lockAspect, fabric,
    scale, preset, shadows, iconBumps, customIcons, persistIcons, allDisplays, resetPosition,
    resetDimensions, configFolder, openLog, exportReport, resetSettings, storageText, restoreExplorer
};

struct Check {
    Control id;
    bool Settings::*member;
};

constexpr Check checks[] = {{quiet, &Settings::launchQuiet}, {restorePosition, &Settings::restorePosition},
    {restoreDimensions, &Settings::restoreDimensions}, {handles, &Settings::resizeHandles},
    {lockAspect, &Settings::lockAspect}, {shadows, &Settings::shadows}, {iconBumps, &Settings::icons},
    {customIcons, &Settings::customIcons}, {persistIcons, &Settings::persistIcons}, {allDisplays, &Settings::allDisplays}};

bool checked(HWND dialog, int id) {
    return IsDlgButtonChecked(dialog, id) == BST_CHECKED;
}

void choices(HWND dialog, Control id, std::initializer_list<LPCWSTR> labels, int value) {
    for (const auto label : labels) SendDlgItemMessageW(dialog, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendDlgItemMessageW(dialog, id, CB_SETCURSEL, static_cast<WPARAM>(value), 0);
}

int choice(HWND dialog, Control id, int fallback) {
    const auto selected = SendDlgItemMessageW(dialog, id, CB_GETCURSEL, 0, 0);
    return selected < 0 || selected > 2 ? fallback : static_cast<int>(selected);
}

void maintenance(HWND dialog, Preferences& data, Control action) {
    const auto& folder = data.store.folder();
    const auto directory = openOrdinaryDirectory(folder);
    bool opened{};
    if (directory) {
        auto target = folder;
        if (action == openLog) target /= L"Road Rug.log";
        else if (action == exportReport) target /= L"Road Rug Diagnostics.txt";
        if (action != exportReport || data.store.exportDiagnostics()) {
            const auto file = target != folder ? kernelHandle(CreateFileW(target.c_str(), FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) : KernelHandle{};
            if (target == folder || ordinaryFile(file.get())) {
                opened = reinterpret_cast<INT_PTR>(ShellExecuteW(dialog, L"open", target.c_str(),
                    nullptr, nullptr, SW_SHOWNORMAL)) > 32;
            }
        }
    }
    if (!opened) MessageBoxW(dialog, L"Windows could not open the requested Road Rug file or folder.",
        L"Road Rug", MB_OK | MB_ICONWARNING);
}

INT_PTR CALLBACK procedure(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) try {
    auto* data = reinterpret_cast<Preferences*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        data = reinterpret_cast<Preferences*>(lparam);
        data->window = dialog;
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(data));
        CheckDlgButton(dialog, startup, data->startup == ShortcutStatus::enabled ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(dialog, startup),
            data->startup != ShortcutStatus::conflict && data->startup != ShortcutStatus::unavailable);
        SetDlgItemTextW(dialog, startupText, startupStatusText(data->startup));
        for (const auto [id, member] : checks) {
            CheckDlgButton(dialog, id, data->settings.*member ? BST_CHECKED : BST_UNCHECKED);
        }
        choices(dialog, fabric, {L"Garnet Kilim", L"Indigo Loom", L"Oat Herringbone"}, data->settings.texture);
        choices(dialog, scale, {L"Fine", L"Original", L"Broad"}, data->settings.textureScale);
        choices(dialog, preset, {L"Small", L"Medium", L"Large"}, data->settings.size);
        if (data->store.source() == ConfigSource::newer) {
            SetDlgItemTextW(dialog, storageText, L"A newer Road Rug version saved these settings. Saving is disabled.");
            EnableWindow(GetDlgItem(dialog, resetSettings), FALSE);
        } else if (data->store.source() == ConfigSource::unavailable) {
            SetDlgItemTextW(dialog, storageText, L"Windows could not read the configuration folder or file.");
        }
        return TRUE;
    }
    if (message == WM_NCDESTROY && data) data->window = nullptr;
    if (message == WM_CLOSE) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message != WM_COMMAND || !data) return FALSE;
    switch (LOWORD(wparam)) {
    case IDOK:
        data->registerStartup = checked(dialog, startup);
        for (const auto [id, member] : checks) data->settings.*member = checked(dialog, id);
        data->settings.texture = choice(dialog, fabric, data->settings.texture);
        data->settings.textureScale = choice(dialog, scale, data->settings.textureScale);
        data->settings.size = choice(dialog, preset, data->settings.size);
        EndDialog(dialog, IDOK);
        return TRUE;
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case resetPosition:
        data->resetPosition = true;
        EnableWindow(GetDlgItem(dialog, resetPosition), FALSE);
        return TRUE;
    case resetDimensions:
        data->resetDimensions = true;
        EnableWindow(GetDlgItem(dialog, resetDimensions), FALSE);
        return TRUE;
    case restoreExplorer:
        CheckDlgButton(dialog, customIcons, BST_UNCHECKED);
        return TRUE;
    case configFolder:
    case openLog:
    case exportReport:
        maintenance(dialog, *data, static_cast<Control>(LOWORD(wparam)));
        return TRUE;
    case resetSettings:
        if (MessageBoxW(dialog, L"Reset Road Rug preferences, rug placements, and saved icon layouts? "
            L"Windows startup registration is managed separately.", L"Reset Road Rug",
            MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
            data->resetAll = true;
            EndDialog(dialog, IDOK);
        }
        return TRUE;
    default:
        return FALSE;
    }
} catch (const std::exception&) {
    EndDialog(dialog, IDCANCEL);
    return TRUE;
}

} // namespace

bool editPreferences(HINSTANCE instance, HWND parent, Preferences& data) {
    return DialogBoxParamW(instance, MAKEINTRESOURCEW(203), parent, procedure,
        reinterpret_cast<LPARAM>(&data)) == IDOK;
}

} // namespace rug::win
