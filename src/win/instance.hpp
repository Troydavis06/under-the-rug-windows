#pragma once

#include <windows.h>
#include <cstddef>
#include <optional>
#include <span>
#include <string>

namespace rug::win {
inline constexpr wchar_t controllerClass[] = L"UnderTheRug.Controller";
inline constexpr wchar_t instanceMutex[] = LR"(Local\UnderTheRug.Windows)";
inline constexpr wchar_t protocolProperty[] = L"UnderTheRug.Ipc.V1";
inline constexpr ULONG_PTR protocolId = 0x31524752;
enum class InstanceAction : DWORD { show = 1, quit, settings };
enum class InstanceResult { missing, accepted, rejected };
std::wstring executablePath();
bool isProductPeer(HWND window);
std::optional<InstanceAction> decodeInstanceAction(ULONG_PTR tag, std::span<const std::byte> bytes);
InstanceResult requestExisting(InstanceAction action, bool waitForExit = false, bool samePath = false);
}
