#include "windowsnative.h"
#include "fb_spec_gen.h"
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace WindowsNative;

namespace {
int checks = 0;
void check(bool value, const char *message)
{
    ++checks;
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
FullscreenSample fullscreen()
{
    FullscreenSample s;
    s.target.window = s.target.foreground = 0x1234;
    s.target.process = 20;
    s.target.ownProcess = 10;
    s.target.valid = s.target.visible = s.target.cloakKnown = true;
    s.target.desktop = DesktopMembership::Current;
    s.frame = s.monitor = {-3840, -2160, 0, 0};
    s.effectiveDpi = 192;
    s.geometryKnown = true;
    s.style = 0x80000000u; // WS_POPUP: borderless fullscreen fixture.
    s.styleKnown = true;
    return s;
}
void geometryCases()
{
    check(foregroundFullscreen(fullscreen()), "negative-coordinate secondary monitor fullscreen");
    for (const auto dpi : {96u, 120u, 144u, 168u, 192u, 216u, 240u, 288u, 384u}) {
        std::int32_t tolerance = -1;
        check(nativeTolerance(2, dpi, &tolerance), "effective DPI tolerance available");
        check(tolerance == static_cast<std::int32_t>((2 * dpi + 95) / 96), "DPI rounded up");
        for (const auto monitor : {NativeRect{-3840, -2160, 0, 0},
                                   NativeRect{0, 0, 1920, 1080},
                                   NativeRect{1920, -500, 4480, 940}}) {
            auto s = fullscreen();
            s.monitor = s.frame = monitor;
            s.effectiveDpi = dpi;
            check(foregroundFullscreen(s), "monitor-local DPI with unchanged native coordinates");
            // Every individual edge, both inside and outside; no containment
            // shortcut and no unsigned wrap when the monitor has negative X/Y.
            for (int edge = 0; edge < 4; ++edge) {
                for (const int sign : {-1, 1}) {
                    auto changed = s;
                    std::int32_t *edges[] = {&changed.frame.left, &changed.frame.top,
                                            &changed.frame.right, &changed.frame.bottom};
                    *edges[edge] += sign * tolerance;
                    check(foregroundFullscreen(changed), "inclusive scaled edge tolerance");
                    *edges[edge] += sign;
                    check(!foregroundFullscreen(changed), "edge beyond tolerance rejected");
                }
            }
        }
    }
    auto s = fullscreen();
    s.frame.left += 3;
    s.effectiveDpi = 96;
    check(!foregroundFullscreen(s), "3 native pixels exceed 100 percent tolerance");
    s.effectiveDpi = 144;
    check(foregroundFullscreen(s), "same native gap accepted at 150 percent");
    s.effectiveDpi = 192;
    s.frame.left += 1;
    check(foregroundFullscreen(s), "4 pixels at secondary monitor 200 percent");
    s.effectiveDpi = 96;
    check(!foregroundFullscreen(s), "primary-screen DPI cannot substitute for secondary DPI");

    s = fullscreen();
    s.frame = {-3840, -2160, 3840, 0};
    check(!foregroundFullscreen(s), "spanning monitors rejected despite containment");
    s = fullscreen();
    s.frame.bottom -= 48;
    check(!foregroundFullscreen(s), "maximized work area with taskbar is not fullscreen");
    s = fullscreen();
    s.frame = {0, 0, 3840, 2160};
    check(!foregroundFullscreen(s), "equal dimensions on wrong monitor rejected");
    for (const auto invalid : {NativeRect{}, NativeRect{10, 0, 9, 100},
                                NativeRect{0, 100, 10, 99}, NativeRect{1, 1, 1, 10}}) {
        s = fullscreen();
        s.frame = invalid;
        check(!foregroundFullscreen(s), "empty or inverted window rejected");
        s = fullscreen();
        s.monitor = invalid;
        check(!foregroundFullscreen(s), "empty or inverted monitor rejected");
    }
    s = fullscreen();
    s.effectiveDpi = 0;
    check(!foregroundFullscreen(s), "DPI query failure cannot assume 96 DPI");
    s = fullscreen();
    s.geometryKnown = false;
    check(!foregroundFullscreen(s), "native query failure invalidates cached geometry");

    constexpr auto low = std::numeric_limits<std::int32_t>::min();
    constexpr auto high = std::numeric_limits<std::int32_t>::max();
    const NativeRect wide{low, low, high, high};
    check(sameNativeBounds(wide, wide, 96), "entire signed coordinate range without width overflow");
    check(!sameNativeBounds({low, 0, low + 100, 100}, {high - 100, 0, high, 100}, 96),
          "opposite signed extremes cannot wrap into a match");
    check(sameNativeBounds({low + 2, low + 2, high - 2, high - 2}, wide, 96),
          "safe subtraction close to both signed extremes");
    std::int32_t output = 42;
    constexpr auto maximum = std::numeric_limits<std::uint32_t>::max();
    check(!nativeTolerance(maximum, maximum, &output) && output == 42,
          "multiplication cannot overflow and failed output stays unchanged");
    check(!nativeTolerance(maximum, 96, &output) && output == 42, "signed native tolerance overflow");
    check(!nativeTolerance(2, 0, &output) && output == 42, "zero DPI output untouched");
    check(!nativeTolerance(2, 96, nullptr), "null tolerance output rejected");
    check(nativeTolerance(0, maximum, &output) && output == 0, "zero tolerance with very large DPI");
    check(nativeTolerance(1, 1, &output) && output == 1, "fractional native pixel rounds up");
    check(nativeTolerance(static_cast<std::uint32_t>(high), 96, &output) && output == high,
          "maximum representable native tolerance accepted");
}
void matchingCases()
{
    const auto sample = fullscreen();
    check(matchesForeground(sample.target), "external foreground accepted before desktop lookup");
    const auto rejects = [&](auto mutate, const char *message) {
        auto changed = sample;
        mutate(changed.target);
        check(!fullscreenCandidate(changed), message);
        check(!foregroundFullscreen(changed), "rejected window never becomes fullscreen");
    };
    rejects([](auto &w) { w.window = 0; }, "missing HWND");
    rejects([](auto &w) { w.foreground = 0; }, "missing foreground");
    rejects([](auto &w) { ++w.foreground; }, "foreground changed while querying");
    rejects([](auto &w) { w.process = 0; }, "PID lookup failed");
    rejects([](auto &w) { w.ownProcess = 0; }, "missing own PID");
    rejects([](auto &w) { w.process = w.ownProcess; }, "own surface must not trigger fullscreen");
    rejects([](auto &w) { w.valid = false; }, "destroyed or reused window");
    rejects([](auto &w) { w.visible = false; }, "hidden window");
    rejects([](auto &w) { w.minimized = true; }, "minimized window");
    rejects([](auto &w) { w.shell = true; }, "desktop or shell surface");
    rejects([](auto &w) { w.cloakKnown = false; }, "DWM failure");
    rejects([](auto &w) { w.cloaked = true; }, "cloaked window");
    for (const auto desktop : {DesktopMembership::Unknown, DesktopMembership::Other}) {
        auto changed = sample;
        changed.target.desktop = desktop;
        check(fullscreenCandidate(changed), "candidate gate does not require a prior COM lookup");
        check(!foregroundFullscreen(changed), "unknown or other desktop cannot confirm fullscreen");
    }
    // The input adapter shares external identity validation but deliberately
    // retains existing shortcut behavior without COM/DWM/visibility gates.
    check(externalWindow(1, true, 2, 3), "shortcut target identity");
    check(!externalWindow(1, true, 2, 2) && !externalWindow(1, false, 2, 3),
          "shortcut identity rejects self and invalid window");
}
void fullscreenStyleCases()
{
    auto s = fullscreen();
    s.effectiveDpi = 96;
    // WS_OVERLAPPEDWINDOW | WS_MAXIMIZE. Include the 0-2 px work-area gap
    // left by an autohiding taskbar, which geometry tolerance alone accepts.
    s.style = 0x00cf0000u | 0x01000000u;
    for (const int taskbarGap : {0, 1, 2, 48}) {
        s.frame = s.monitor;
        s.frame.bottom -= taskbarGap;
        check(!fullscreenCandidate(s) && !foregroundFullscreen(s),
              "normal captioned maximized window is not fullscreen, including auto-hide");
    }
    for (const auto style : {0x80000000u, 0x81000000u, 0x01000000u}) {
        s.style = style; // WS_POPUP, WS_POPUP|WS_MAXIMIZE, WS_MAXIMIZE alone.
        s.frame = s.monitor;
        check(fullscreenCandidate(s) && foregroundFullscreen(s),
              "borderless fullscreen remains eligible even when maximized");
    }
    s.styleKnown = false;
    check(!fullscreenCandidate(s) && !foregroundFullscreen(s), "failed style query fails closed");
}
void focusCases()
{
    for (const auto message : {0x0021u, 0x024bu}) {
        check(nonActivatingReply(message, true) == 3, "mouse and touch deny activation without eating input");
        check(nonActivatingReply(message, false) == 0, "activating dialog delegates normally");
    }
    for (const auto message : {0u, 0x0006u, 0x0007u, 0x000fu, 0x0082u, 0x0100u, 0x0201u}) {
        check(nonActivatingReply(message, true) == 0, "unrelated lifecycle/paint/key/click forwarded");
    }
    check(canConfigureSurface(2, 2, 7, 7), "owning thread may configure guard");
    check(!canConfigureSurface(3, 2, 7, 7), "cannot modify foreign process style");
    check(!canConfigureSurface(2, 2, 8, 7), "cannot subclass another thread");
    check(!canConfigureSurface(0, 0, 7, 7) && !canConfigureSurface(2, 2, 0, 0),
          "lookup failure cannot authorize surface modification");
}
void endpointCases()
{
    for (int value = 0; value <= 100; ++value) {
        const auto level = endpointLevel(value);
        for (const bool muted : {false, true}) {
            const auto state = endpointState(true, level.scalar, true, muted);
            check(state.available && state.percent == value && state.muted == muted,
                  "endpoint scalar and mute mapped independently without rounding drift");
        }
        check(level.muted == (value == 0), "slider mapping mutes only at zero");
    }
    for (const int value : {std::numeric_limits<int>::min(), -1, 0}) {
        const auto level = endpointLevel(value);
        check(level.scalar == 0 && level.muted, "nonpositive slider clamps to muted zero");
    }
    for (const int value : {100, 101, std::numeric_limits<int>::max()}) {
        const auto level = endpointLevel(value);
        check(level.scalar == 1 && !level.muted, "high slider clamps without overflow");
    }
    for (const auto scalar : {-0.1f, 1.1f, std::numeric_limits<float>::infinity(),
                               -std::numeric_limits<float>::infinity(),
                               std::numeric_limits<float>::quiet_NaN()}) {
        const auto state = endpointState(true, scalar, true, true);
        check(!state.available && state.percent == 50 && !state.muted,
              "invalid endpoint scalar cannot leak partially mapped mute/level");
    }
    for (const bool scalarRead : {false, true}) {
        for (const bool muteRead : {false, true}) {
            if (scalarRead && muteRead) continue;
            const auto state = endpointState(scalarRead, 0.8f, muteRead, true);
            check(!state.available && state.percent == 50 && !state.muted,
                  "any failed endpoint read yields complete unavailable state");
        }
    }
    const auto quiet = endpointState(true, 0.0f, true, false);
    check(quiet.available && quiet.percent == 0 && !quiet.muted, "zero volume does not fabricate mute");
    const auto muted = endpointState(true, 0.75f, true, true);
    check(muted.available && muted.percent == 75 && muted.muted, "mute retains saved endpoint level");
}
void surfacePostureSpecCases()
{
    check(FbSpec::kHoldToDragMs == 380, "hold-to-drag threshold synchronized across platforms");
    check(FbSpec::TabletTouch::kOrbDiameterDp > FbSpec::DesktopPointer::kOrbDiameterDp,
          "Surface tablet orb diameter exceeds pointer desktop default");
    check(FbSpec::TabletTouch::kFanSlotDiameterDp > FbSpec::DesktopPointer::kFanSlotDiameterDp,
          "Surface tablet fan slot diameter provides wider touch targets");
    check(FbSpec::TabletTouch::kFanInnerRadiusDp > FbSpec::DesktopPointer::kFanInnerRadiusDp,
          "Surface tablet fan inner radius avoids finger crowding");
    check(FbSpec::TabletTouch::kHitHaloMultiplier > FbSpec::DesktopPointer::kHitHaloMultiplier,
          "Surface tablet hit halo accommodates finger touch slop");
    check(FbSpec::TabletTouch::kCapsuleWidthDp >= FbSpec::DesktopPointer::kCapsuleWidthDp,
          "Surface tablet edge capsule remains easy to grab from screen bezel");
    const TabletPosture def{};
    check(!def.slateMode && !def.autoRotateEnabled && def.lastPointer == PointerKind::Mouse,
          "default TabletPosture starts in safe desktop pointer mode");
}
}
int main()
{
    geometryCases();
    matchingCases();
    fullscreenStyleCases();
    focusCases();
    endpointCases();
    surfacePostureSpecCases();
    std::cout << "Windows platform policy: " << checks << " checks passed\n";
}
