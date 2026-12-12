#pragma once
#include "windowsplatformpolicy.h"
#include <cstdint>

namespace WindowsNative {
enum class InputResult { Sent, InvalidTarget, KeysHeld, Rejected, Partial };
// Requires an external foreground window and no held modifiers/chord keys.
InputResult sendAction(Action action);
VolumeState queryVolume();
bool setVolume(int percent); // A zero slider value also mutes the endpoint.
VolumeState toggleMute();
// Window handle is opaque here so callers and tests need no Windows SDK.
bool setNonActivating(std::uintptr_t window, bool enabled);
// Blocking read-only native snapshot. Call from the existing scan worker, then
// deliver foregroundFullscreen(sample) to the GUI using its generation guard.
// Only fullscreen candidates query desktop COM (once); identity/focus is checked
// again afterwards. Unknown desktop/cloak/style/geometry/DPI fails closed.
FullscreenSample queryForegroundFullscreen();
} // namespace WindowsNative
