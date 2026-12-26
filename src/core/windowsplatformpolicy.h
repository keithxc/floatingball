#pragma once

// Production policies with no Qt or Windows SDK dependency. Rectangles use
// signed native pixels, exclusive right/bottom edges; never Qt logical pixels.
#include "windowslogic.h"
#include <limits>

namespace WindowsNative {
struct NativeRect {
    std::int32_t left = 0, top = 0, right = 0, bottom = 0;
};
inline bool validRect(NativeRect r) { return r.left < r.right && r.top < r.bottom; }

// Ceiling keeps fractional scaling from reducing the requested tolerance.
// Widen BEFORE multiplying/subtracting, and leave output untouched on failure.
inline bool nativeTolerance(std::uint32_t dips, std::uint32_t dpi, std::int32_t *out)
{
    if (!out || !dpi) return false;
    const auto product = std::uint64_t(dips) * dpi;
    const auto pixels = product / 96 + (product % 96 != 0);
    if (pixels > std::uint64_t(std::numeric_limits<std::int32_t>::max())) return false;
    *out = static_cast<std::int32_t>(pixels);
    return true;
}
inline bool sameNativeBounds(NativeRect window, NativeRect monitor, std::uint32_t dpi)
{
    std::int32_t tolerance = 0;
    if (!validRect(window) || !validRect(monitor) || !nativeTolerance(2, dpi, &tolerance))
        return false;
    const auto near = [tolerance](std::int32_t a, std::int32_t b) {
        const auto delta = std::int64_t(a) - b;
        return delta >= -std::int64_t(tolerance) && delta <= tolerance;
    };
    // Match all edges, rather than containment: spanning monitors or merely
    // covering a screen must not masquerade as fullscreen on that monitor.
    return near(window.left, monitor.left) && near(window.top, monitor.top) &&
           near(window.right, monitor.right) && near(window.bottom, monitor.bottom);
}

enum class DesktopMembership { Unknown, Current, Other };
struct WindowMatch {
    std::uintptr_t window = 0, foreground = 0;
    std::uint32_t process = 0, ownProcess = 0;
    bool valid = false, visible = false, minimized = false;
    bool shell = false, cloakKnown = false, cloaked = false;
    DesktopMembership desktop = DesktopMembership::Unknown;
};
inline bool externalWindow(std::uintptr_t window, bool valid,
                           std::uint32_t process, std::uint32_t ownProcess)
{
    return window && valid && process && ownProcess && process != ownProcess;
}
inline bool matchesForeground(const WindowMatch &w)
{
    return externalWindow(w.window, w.valid, w.process, w.ownProcess) &&
           w.window == w.foreground && w.visible && !w.minimized && !w.shell;
}
struct FullscreenSample {
    WindowMatch target;
    NativeRect frame, monitor;
    std::uint32_t effectiveDpi = 0, style = 0;
    bool geometryKnown = false, styleKnown = false;
};
// The native adapter uses this gate BEFORE the expensive desktop COM lookup.
inline bool fullscreenCandidate(const FullscreenSample &sample)
{
    // WS_CAPTION | WS_MAXIMIZE. Autohiding taskbars can leave a normal maximized
    // frame within the edge tolerance. Keep maximized borderless apps eligible.
    constexpr std::uint32_t captionedMaximized = 0x00c00000u | 0x01000000u;
    return matchesForeground(sample.target) && sample.target.cloakKnown &&
           !sample.target.cloaked && sample.styleKnown &&
           (sample.style & captionedMaximized) != captionedMaximized && sample.geometryKnown &&
           sameNativeBounds(sample.frame, sample.monitor, sample.effectiveDpi);
}
inline bool foregroundFullscreen(const FullscreenSample &sample)
{
    return fullscreenCandidate(sample) && sample.target.desktop == DesktopMembership::Current;
}

// Return zero to delegate to DefSubclassProc. 3 is MA_NOACTIVATE and
// PA_NOACTIVATE: neither drops the click/pointer input that opens a popover.
inline int nonActivatingReply(std::uint32_t message, bool enabled)
{
    return enabled && (message == 0x0021 || message == 0x024b) ? 3 : 0;
}
inline bool canConfigureSurface(std::uint32_t windowProcess, std::uint32_t ownProcess,
                                std::uint32_t windowThread, std::uint32_t ownThread)
{
    return ownProcess && ownThread && windowProcess == ownProcess && windowThread == ownThread;
}

struct VolumeState {
    int percent = 50;
    bool muted = false;
    bool available = false;
};
inline VolumeState endpointState(bool scalarRead, float scalar, bool muteRead, bool muted)
{
    VolumeState state;
    int percent = 0;
    if (!scalarRead || !muteRead || !volumePercent(scalar, &percent)) return state;
    state.percent = percent;
    state.muted = muted;
    state.available = true;
    return state;
}
struct EndpointLevel { float scalar; bool muted; };
inline EndpointLevel endpointLevel(int percent)
{
    const int clamped = clampPercent(percent);
    return {volumeScalar(clamped), clamped == 0};
}
} // namespace WindowsNative
