#include "win/instance.hpp"
#include "win/handles.hpp"

#include <array>
#include <cstring>
#include <string_view>

namespace rug::win {
namespace {
bool equal(std::wstring_view a, std::wstring_view b) {
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
        static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

std::wstring processPath(HANDLE process) {
    std::wstring result(32768, L'\0');
    DWORD size = static_cast<DWORD>(result.size());
    if (!QueryFullProcessImageNameW(process, 0, result.data(), &size)) return {};
    result.resize(size);
    return result;
}

struct UserSid {
    alignas(TOKEN_USER) std::array<std::byte, sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE> bytes{};
    PSID read(HANDLE process) {
        HANDLE raw{};
        if (!OpenProcessToken(process, TOKEN_QUERY, &raw)) return nullptr;
        const KernelHandle token(raw);
        DWORD used{};
        if (!GetTokenInformation(token.get(), TokenUser, bytes.data(), static_cast<DWORD>(bytes.size()), &used)) {
            return nullptr;
        }
        return reinterpret_cast<const TOKEN_USER*>(bytes.data())->User.Sid;
    }
};

KernelHandle peer(HWND window, bool samePath) {
    DWORD pid{}, session{}, mine{};
    if (!GetWindowThreadProcessId(window, &pid) || !ProcessIdToSessionId(pid, &session) ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &mine) || session != mine) return {};
    auto process = kernelHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    if (!process || WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT) return {};
    UserSid currentSid, peerSid;
    const PSID from = peerSid.read(process.get()), local = currentSid.read(GetCurrentProcess());
    if (!from || !local || !EqualSid(from, local)) return {};
    const auto path = processPath(process.get());
    const auto filename = std::wstring_view(path).substr(path.find_last_of(L"\\/") + 1);
    if (!equal(filename, L"UnderTheRug.exe") || (samePath && !equal(path, executablePath()))) return {};
    DWORD current{};
    if (!GetWindowThreadProcessId(window, &current) || current != pid) return {};
    return process;
}
}

std::wstring executablePath() { return processPath(GetCurrentProcess()); }
bool isProductPeer(HWND window) { return peer(window, false) != nullptr; }

std::optional<InstanceAction> decodeInstanceAction(ULONG_PTR tag, std::span<const std::byte> bytes) {
    if (tag != protocolId || bytes.size() != sizeof(DWORD)) return {};
    DWORD operation{};
    std::memcpy(&operation, bytes.data(), sizeof(operation));
    if (operation < static_cast<DWORD>(InstanceAction::show) || operation > static_cast<DWORD>(InstanceAction::settings)) return {};
    return static_cast<InstanceAction>(operation);
}

InstanceResult requestExisting(InstanceAction action, bool waitForExit, bool samePath) {
    const HWND target = FindWindowW(controllerClass, nullptr);
    if (!target) return InstanceResult::missing;
    const auto process = peer(target, samePath);
    if (!process) return samePath ? InstanceResult::missing : InstanceResult::rejected;
    bool delivered{};
    if (GetPropW(target, protocolProperty)) {
        const HWND sender = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0,
            HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!sender) return InstanceResult::rejected;
        DWORD value = static_cast<DWORD>(action);
        COPYDATASTRUCT packet{protocolId, sizeof(value), &value};
        DWORD_PTR result{};
        delivered = SendMessageTimeoutW(target, WM_COPYDATA, reinterpret_cast<WPARAM>(sender),
            reinterpret_cast<LPARAM>(&packet), SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT,
            1500, &result) != 0 && result == 1;
        DestroyWindow(sender);
    } else {
        // Previous versions supported only show and close.
        delivered = PostMessageW(target, action == InstanceAction::quit ? WM_CLOSE : WM_APP + 4, 0, 0) != 0;
    }
    if (!delivered || (waitForExit && WaitForSingleObject(process.get(), 5000) != WAIT_OBJECT_0)) return InstanceResult::rejected;
    return InstanceResult::accepted;
}
}
