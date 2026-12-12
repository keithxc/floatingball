#include "windowsnative.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vector>

namespace WindowsNative {
namespace {
bool externalForeground(HWND window)
{
    DWORD pid = 0;
    const bool valid = window && IsWindow(window) && GetWindowThreadProcessId(window, &pid);
    return externalWindow(reinterpret_cast<std::uintptr_t>(window), valid, pid, GetCurrentProcessId());
}
std::vector<INPUT> nativeEvents(const std::vector<KeyEvent> &events)
{
    std::vector<INPUT> result;
    for (const auto event : events) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = event.key;
        input.ki.dwFlags = (event.up ? KEYEVENTF_KEYUP : 0) |
                           (event.extended ? KEYEVENTF_EXTENDEDKEY : 0);
        result.push_back(input);
    }
    return result;
}
}
InputResult sendAction(Action action)
{
    const HWND target = GetForegroundWindow();
    if (!externalForeground(target)) return InputResult::InvalidTarget;
    const auto events = actionSequence(action, IsZoomed(target) != FALSE);
    if (events.empty()) return InputResult::Rejected;
    // Do not disturb physical modifier state (including the other side).
    for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
        if (GetAsyncKeyState(key) & 0x8000) return InputResult::KeysHeld;
    for (const auto event : events)
        if (!event.up && (GetAsyncKeyState(event.key) & 0x8000)) return InputResult::KeysHeld;
    auto inputs = nativeEvents(events);
    if (GetForegroundWindow() != target || !externalForeground(target)) return InputResult::InvalidTarget;
    const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    if (sent == inputs.size()) return InputResult::Sent;
    if (sent) {
        auto release = nativeEvents(releaseAfterPartial(events, sent));
        if (!release.empty()) SendInput(static_cast<UINT>(release.size()), release.data(), sizeof(INPUT));
        return InputResult::Partial;
    }
    // UIPI rejection does not reliably set GetLastError; don't report success.
    return InputResult::Rejected;
}
} // namespace WindowsNative
