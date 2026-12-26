# FloatingBall Multi-Platform Architecture

Updated 2026-12-26.

FloatingBall shares one coherent interaction grammar, visual palette, and motion feel across **Linux (KDE Plasma Wayland / X11)**, **macOS**, **Windows 11 (Desktop + Surface Touchscreen)**, and **Android (`android/`)** without forcing all four platforms into one heavy runtime.

---

## 1. Single Source of Truth (`spec/`)

All cross-platform interaction constants, `Spring1D` physics presets, Liquid Obsidian theme tokens, canonical action IDs, and golden conformance vectors live in [`spec/`](../spec):

| File | Role |
| --- | --- |
| [`spec/interaction.json`](../spec/interaction.json) | Gesture thresholds (`holdToDragMs = 380`, `flickSlopDp = 11`, edge-tuck deltas), 6 `Spring1D` presets, `InputFormFactor` ergonomics (`DesktopPointer`, `TabletTouch`, `PhoneThumb`), and Control Center Bento ratios/radii. |
| [`spec/theme.json`](../spec/theme.json) | Unified Liquid Obsidian ARGB color tokens (shell, bento cards, typography, cyan/teal/amber/rose accents, brightness/volume fills, battery thresholds). |
| [`spec/actions.json`](../spec/actions.json) | Canonical action registry and per-platform capability matrix across Linux, macOS, Windows, and Android. |
| [`spec/codegen.py`](../spec/codegen.py) | Deterministic generator (`--check` enforced in both desktop CTest `spec-codegen-check` and Android `test-jvm.sh`) emitting: <br>• [`src/core/generated/fb_spec_gen.h`](../src/core/generated/fb_spec_gen.h) (C++20 `FbSpec` constexpr header)<br>• [`android/app/src/main/java/com/keithxc/floatingball/core/FbSpecGen.java`](../android/app/src/main/java/com/keithxc/floatingball/core/FbSpecGen.java) (Java 11 constants) |
| [`spec/conformance/`](../spec/conformance) | Language-agnostic golden JSON vectors (`spring1d_vectors.json`, `radial_fan_vectors.json`) executed by both [`tests/spec-conformance-test.cpp`](../tests/spec-conformance-test.cpp) and [`SpecConformanceTest.java`](../android/app/src/test/java/com/keithxc/floatingball/core/SpecConformanceTest.java). |

### Input Form-Factor Ergonomics (`InputFormFactor`)

Instead of hard-coding OS names inside layout math, gesture & geometry surfaces consume form-factor tokens generated from `spec/interaction.json`:

- **`DesktopPointer`** (macOS / Linux / Windows mouse): `46dp` orb, `22×64dp` edge capsule, `46dp` fan slot, `66dp` inner radius, `156°` sweep, `1.15×` hit halo.
- **`TabletTouch`** (Windows Surface slate / touch / pen posture): `48dp` orb, `24×68dp` edge capsule, `48dp` fan slot, `72dp` inner radius, `160°` sweep, `1.26×` hit halo.
- **`PhoneThumb`** (Android): `38dp` orb, `18×48dp` edge capsule, 3 concentric fan rings (`60 / 96 / 131dp`), `164°` inner sweep, `1.18×` hit halo.

---

## 2. Desktop 3-Layer Source Layout (`src/`)

Desktop Qt6/C++20 sources are organized into strict responsibility layers under `src/`:

```text
src/
├── app/                   # Entry point & single-instance IPC (main.cpp, singleinstance.*)
├── core/                  # Pure platform-independent domain logic, telemetry parsers, profiles, i18n
│   └── generated/         # Auto-generated fb_spec_gen.h (checked by spec-codegen-check)
├── ui/
│   ├── common/            # Adaptive UI layouts, liquid glass renderer, touch scroll, vector icons
│   ├── orb/               # FloatingBall orb, docking, screen handoff, RadialFan multi-ring & drill-down
│   ├── control_center/    # SystemPopover Bento UI (Home, Wi-Fi, Bluetooth, Hotspot, Mihomo, Tailscale, Media)
│   ├── launcher/          # AppLauncherPopover grid, search, A-Z wave rail
│   ├── deck/              # QuickDeck window-rescue actions & macros
│   ├── clipboard/         # Touch ClipboardBubble
│   └── settings/          # Single-page Orb Face Studio, profile backup, update UI
└── platform/
    ├── interfaces/        # Cross-platform facades (appdock, systemstatus, desktopactions, panelbackdrop, display_brightness)
    ├── macos/             # Cocoa/AppKit/CoreWLAN/IOBluetooth/CoreAudio/DisplayServices/NSGlassEffectView (.mm)
    ├── linux/             # KWin/Wayland/LayerShellQt/XCB/DBus/NetworkManager/BlueZ/UPower/MPRIS (.cpp)
    └── windows/           # Native Win32 Surface touch, EnumWindows, AppsFolder, WlanAPI, CoreAudio, WMI/DDC (.cpp)
```

---

## 3. Windows 11 & Surface Touchscreen Backend (`src/platform/windows/`)

Designed to match Linux KDE (`pk4`) and macOS feature parity while feeling native on 2-in-1 touch devices (Surface Pro / Go / Laptop Studio):

- **Surface Touch & Pen Surface Pipeline (`windowssurface.cpp`, `windowssurface_qt.cpp`)**:
  - Pure `user32.dll` `GWLP_WNDPROC` chaining (zero `comctl32.dll` v6 manifest dependency) applying `WS_EX_NOACTIVATE` + `WM_MOUSEACTIVATE` / `WM_POINTERACTIVATE` -> `MA_NOACTIVATE` so touching or clicking the orb/fan never steals focus from the foreground app.
  - Disables Windows Tablet PC press-and-hold right-click square and system flicks on every FloatingBall HWND via `MicrosoftTabletPenServiceProperty` (`0x10019`), eliminating OS interference with FloatingBall's `380ms` hold-to-drag and immediate pull-to-fan gestures.
  - Live `TabletPosture` detection via `SM_CONVERTIBLESLATEMODE`, `GetAutoRotationState`, and `WM_POINTERDOWN` (`PT_TOUCH` / `PT_PEN` / `PT_MOUSE`), automatically switching the Radial Fan to `FbSpec::TabletTouch` ergonomics when detached or operated by touch/pen.
  - Native Windows Touch Keyboard toggle via COM `ITipInvocation` (`TabTip.exe` fallback) and shared non-consuming `WH_MOUSE_LL` outside-click dismissal with physical-to-Qt-logical DPI coordinate mapping.
  - Per-pixel translucent layered cards (`WA_TranslucentBackground`) bypass rectangular `DWMWA_SYSTEMBACKDROP_TYPE` so rounded Liquid Obsidian glass floats cleanly with soft drop-shadow; framed dialogs (Settings) receive Windows 11 dark titlebar + rounded corners.
- **Live Open Windows & App Catalog (`appdock_win.cpp`)**:
  - `EnumWindows` filtered by `IsWindowVisible`, `DWMWA_CLOAKED`, `IVirtualDesktopManager::IsWindowOnCurrentVirtualDesktop`, and UWP `ApplicationFrameHost` child PID resolution; extracts crisp native icons via `WM_GETICON` / `SHGetFileInfoW` + `GetDIBits`; supports activate, minimize-toggle, close, and minimize-all.
  - Combines `FOLDERID_AppsFolder` (UWP/MSIX via `PKEY_AppUserModel_ID` + `IShellItemImageFactory`) with Start Menu `.lnk` scanning, Taskbar pinned import, and live `QFileSystemWatcher` updates.
- **System Status, Telemetry & Controls (`systemstatus_win.cpp`, `systemtelemetry.cpp`, `windowsinput.cpp`)**:
  - Real-time CPU (`GetSystemTimes`), Memory (`GlobalMemoryStatusEx`), Disk, Battery (`GetSystemPowerStatus`), Power Plans (`powrprof.dll` Saver/Balanced/High-Perf), foreground IME layout (`GetKeyboardLayout`), Wi-Fi (`wlanapi.dll` dynamically loaded scan/toggle/connect), Ethernet & live byte-rate (`iphlpapi.dll` `GetIfTable2`), Bluetooth (`bthprops.cpl` paired/connected devices), media keys (`VK_MEDIA_*`), Lock (`LockWorkStation`), `taskmgr.exe`, `wt.exe` terminal, Snipping Tool Screenshot (`ms-screenclip:`) and Screen Record (`Win+Shift+R`), and `ms-settings:*` deep links.
