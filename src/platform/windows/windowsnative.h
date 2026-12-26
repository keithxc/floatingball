#pragma once
#include "windowsplatformpolicy.h"
#include <cstdint>

namespace WindowsNative {
enum class InputResult { Sent, InvalidTarget, KeysHeld, Rejected, Partial };
enum class PointerKind { Mouse, Touch, Pen };

struct TabletPosture {
    bool slateMode = false;      // true when Surface Type Cover is detached / convertible slate mode
    bool autoRotateEnabled = false;
    PointerKind lastPointer = PointerKind::Mouse;
};

// Requires an external foreground window and no held modifiers/chord keys.
InputResult sendAction(Action action);
bool sendMediaKey(std::uint16_t vkCode);
bool triggerScreenRecordChord();

VolumeState queryVolume();
bool setVolume(int percent); // A zero slider value also mutes the endpoint.
VolumeState toggleMute();

// Window handle is opaque here so callers and tests need no Windows SDK.
bool setNonActivating(std::uintptr_t window, bool enabled);
// Disables Windows Tablet PC press-and-hold square & system flicks on Surface touchscreens.
bool configureTouchSurface(std::uintptr_t window);
// Applies Windows 11 native Acrylic transient backdrop + rounded corners via DWM.
bool applyAcrylicBackdrop(std::uintptr_t window, bool enabled);

// Surface tablet / 2-in-1 posture & native Touch Keyboard (ITipInvocation / TabTip).
TabletPosture queryTabletPosture();
bool toggleTouchKeyboard();

// Blocking read-only native snapshot. Call from the existing scan worker, then
// deliver foregroundFullscreen(sample) to the GUI using its generation guard.
FullscreenSample queryForegroundFullscreen();
} // namespace WindowsNative
