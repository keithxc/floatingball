#pragma once

// Qt- and Win32-free policy shared by the native adapters and portable tests.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace WindowsNative {
enum class Action {
    Back, Forward, Overview, Desktop, NextTab, Close, Minimize, Maximize,
    Restore, ToggleMaximize, Copy, Paste, SwitchInput, VirtualKeyboard
};
struct KeyEvent {
    std::uint16_t key;
    bool up;
    bool extended;
};
inline bool extendedKey(std::uint16_t key)
{
    return key == 0x25 || key == 0x27 || key == 0x26 || key == 0x28 || key == 0x5b;
}
inline std::vector<KeyEvent> chord(Action action)
{
    // Virtual-key constants, deliberately independent of windows.h.
    std::vector<std::uint16_t> keys;
    switch (action) {
    case Action::Back: keys = {0x12, 0x25}; break; // Alt+Left
    case Action::Forward: keys = {0x12, 0x27}; break;
    case Action::Overview: keys = {0x5b, 0x09}; break;
    case Action::Desktop: keys = {0x5b, 'D'}; break;
    case Action::NextTab: keys = {0x11, 0x09}; break;
    case Action::Close: keys = {0x12, 0x73}; break; // Alt+F4
    case Action::Minimize: case Action::Restore: keys = {0x5b, 0x28}; break;
    case Action::ToggleMaximize: return {}; // Requires foreground placement.
    case Action::Maximize: keys = {0x5b, 0x26}; break;
    case Action::Copy: keys = {0x11, 'C'}; break;
    case Action::Paste: keys = {0x11, 'V'}; break;
    case Action::SwitchInput: keys = {0x5b, 0x20}; break;
    case Action::VirtualKeyboard: keys = {0x5b, 0x11, 'O'}; break;
    }
    std::vector<KeyEvent> result;
    for (const auto key : keys) result.push_back({key, false, extendedKey(key)});
    for (auto it = keys.rbegin(); it != keys.rend(); ++it)
        result.push_back({*it, true, extendedKey(*it)});
    return result;
}
// Resolve window state from the same foreground HWND that is checked before
// SendInput. A maximized window needs restore then minimize (two Win+Downs).
inline std::vector<KeyEvent> actionSequence(Action action, bool maximized)
{
    if (action == Action::ToggleMaximize)
        return chord(maximized ? Action::Restore : Action::Maximize);
    auto events = chord(action);
    if (action == Action::Minimize && maximized) {
        const auto second = chord(Action::Minimize);
        events.insert(events.end(), second.begin(), second.end());
    }
    return events;
}
// SendInput may accept only a prefix. Release only keys still down in that
// prefix, in reverse order; never repeat a shortcut or release user-held keys.
inline std::vector<KeyEvent> releaseAfterPartial(const std::vector<KeyEvent> &events,
                                                std::size_t accepted)
{
    std::vector<KeyEvent> down;
    for (std::size_t i = 0; i < std::min(accepted, events.size()); ++i) {
        const auto event = events[i];
        if (!event.up) down.push_back(event);
        else down.erase(std::remove_if(down.begin(), down.end(), [event](KeyEvent e) {
            return e.key == event.key;
        }), down.end());
    }
    std::vector<KeyEvent> release;
    for (auto it = down.rbegin(); it != down.rend(); ++it)
        release.push_back({it->key, true, it->extended});
    return release;
}
inline int clampPercent(int percent) { return std::clamp(percent, 0, 100); }
inline float volumeScalar(int percent) { return clampPercent(percent) / 100.0f; }
inline bool volumePercent(float scalar, int *percent)
{
    if (!percent || !std::isfinite(scalar) || scalar < 0.0f || scalar > 1.0f) return false;
    *percent = clampPercent(static_cast<int>(std::lround(double(scalar) * 100.0)));
    return true;
}
} // namespace WindowsNative
