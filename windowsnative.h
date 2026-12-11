#pragma once
#include "windowslogic.h"
#include <cstdint>

namespace WindowsNative {
enum class InputResult { Sent, InvalidTarget, KeysHeld, Rejected, Partial };
// Requires an external foreground window and no held modifiers/chord keys.
InputResult sendAction(Action action);
struct VolumeState {
    int percent = 50;
    bool muted = false;
    bool available = false;
};
VolumeState queryVolume();
bool setVolume(int percent); // A zero slider value also mutes the endpoint.
VolumeState toggleMute();
// Window handle is opaque here so callers and tests need no Windows SDK.
bool setNonActivating(std::uintptr_t window, bool enabled);
} // namespace WindowsNative
