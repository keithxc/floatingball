# FloatingBall

Touch-first desktop floating orb, **2026 Liquid Glass Control Center**, **7-column App Launcher**, **Touch Clipboard**, and **Window Rescue Deck** for **macOS (26/27+ Liquid Glass)**, **Linux KDE Plasma Wayland**, and **Windows**.

Combines **Xiaomi Mi 5 (MIUI Quick Ball)** single-stroke radial ergonomics with a **Duo Status Orb + 2-Ring Branching Hub**, native OS screenshot/screen-recording bridges (**KDE Spectacle** on Linux, **macshot** / **Screenshot.app** on macOS), and non-activating floating surfaces that never steal focus from your active application.

See [FOOVIEW_STUDY.md](FOOVIEW_STUDY.md) for the reference gesture study and [TODO.md](TODO.md) for platform milestones.

---

## Core Touch-PC Interaction Grammar

Designed so touching or mousing on a **Touchscreen Mac** or **Touchscreen Linux Desktop (KDE Plasma Wayland)** feels immediate, legible, and conflict-free:

1. **Primary Circular 24H Clock Ball, Telemetry Gauges & Supplement Edge Capsule Morph**
   - Always-visible circular status ball by default (built to replace bulky traditional desktop status bars/panels), docking cleanly to any of the four screen edges with per-screen independent placement.
   - Displays a crisp **2-line zero-padded 24H clock (`HH` / `mm`)** at the center (transiently flashing the active input method `双` / `EN` on keyboard IME activity), surrounded by live telemetry/status arcs, privacy micro-dots (mic/camera), and **directional message radar dots** pointing straight toward notifying outer-ring windows.
   - **Automatic Laptop / Desktop Telemetry Adaptation**: laptops display Battery (top) and Brightness (left); desktop hosts without a battery or hardware brightness sensor (e.g. Mac mini / external monitors) automatically display live **Memory** (top, Activity Monitor / `/proc/meminfo` accurate) and **CPU** (left, EMA-smoothed) gauges with warning/critical color thresholds, plus root/home **Disk** telemetry.
   - **Single-Page Orb Face Studio & Live Preview**: open **悬浮球设置** from the Control Center header orb button or orb right-click menu to customize all 4 outer slots, center dial mode, 4 themes, 4 one-click presets (`自动适配` / `主机遥测` / `极简表盘` / `纯净时钟`), and core size/opacity/behavior settings on one streamlined page — with a 3-view live preview (2× annotated hero, 1:1 actual size, edge capsule), high-load/alert simulator, and real-time desktop preview with Cancel rollback.
   - Automatically morphs into a low-interference **Vertical Edge Capsule** during fullscreen video/gaming (`KWin` / macOS `AXFullScreen` detection) or when manually pushed outward toward the screen bezel; clicking or pulling inward restores the circular ball.
2. **Short Tap (`Tap`) or Press-Pull — Fixed Inner Ring + Auto-Expanding All-Windows Outer Rings**
   - **Inner Ring (Ring 0)**: 5 fixed system hubs (`Launcher`, `Control Center`, `Tray ›` / `Overview`, `Clipboard`, `Tools ›`).
   - **Outer Rings (Ring 1..K)**: Automatically expands **all currently open windows** across concentric arcs (from 0 to 100+ windows), clustered by application in **deterministic A → Z / Chinese Pinyin order** (consistent across macOS and Linux, preserving intra-app window creation order) with micro-tags, hover/above-finger full captions, left-click activation, and PC middle-click instant window close.
3. **Press & Immediate Pull (`Press-Slide-Release`)**
   - Pull inward from the orb without waiting: radial slots appear immediately with magnetized angular highlight; lift your finger to execute in one continuous stroke, or return to the center `×` to cancel.
   - Pulling past the outer ring and releasing triggers the native OS screenshot bridge directly.
4. **Stationary Hold (`~0.38s`) & Drag**
   - Hold still to pick up the orb, drag freely across displays, and drop to snap cleanly to the nearest screen edge. Desktop mouse users can also `Alt/Cmd/Ctrl + Drag` or middle-drag immediately.

---

## Built-In Surfaces

| Surface | Highlights |
| --- | --- |
| **Control Center (`SystemPopover`)** | 2026 Liquid Glass Bento layout with a clickable header pill (Battery + Power Profile on laptops, or compact `C XX% · M XX%` telemetry opening Activity Monitor / System Monitor on desktops), a direct **FloatingBall Settings** orb button, left-orb instant toggles (Wi-Fi, Hotspot, Bluetooth, Proxy/Mihomo), inline drill-down subpages, vertical touch sliders (Volume + Brightness, or desktop quick-tiles when hardware brightness is unavailable), Do Not Disturb, Lock / Power controls, and an auto-hiding media playback bar (`MPRIS` / `MediaRemote`). |
| **App Launcher (`AppLauncherPopover`)** | Centered 7-column categorized grid with touch-flick inertial scrolling, live search, and native app metadata (`.desktop` categories on Linux, `LSApplicationCategoryType` on macOS). |
| **Touch Clipboard (`ClipboardBubble`)** | Non-activating clipboard history with **Paste to Target Window** on macOS and X11. On native Wayland, copy the selected item and paste it in the destination window. Includes pinned snippets (`★`), quick scratchpad notes, and bounded text/image memory history. |
| **Quick Deck (`QuickDeck`)** | Giant `58pt` touch tiles rescuing tiny window chrome: **Close Tab/Window**, **Minimize**, **Fullscreen**, **Next Tab**, **Back / Forward**, **Copy / Paste**, **Volume & Brightness Sliders**, **Input Method**, and native **Screenshot / Recording**. |

---

## Native Screenshot & Screen Recording Bridges

FloatingBall intentionally delegates screenshot capture, annotation, OCR, and screen recording to best-in-class native tools instead of bundling a heavy multimedia/OCR stack:

- **Linux (KDE Plasma Wayland)**:
  - Unified **截屏 / 录屏** entry launches `spectacle` (matching KDE Plasma's native `PrtSc` overlay so you can take screenshots or pick region/full-screen recording directly inside Spectacle), with fallbacks to `flameshot gui`, `gnome-screenshot -a`, and `obs`.
- **macOS**:
  - **Screenshot** and **Screen Recording** bridge directly to open-source **[macshot](https://github.com/sw33tLie/macshot)** (`macshot://capture`, `macshot://record`, `macshot://scroll-capture`) when installed with `urlSchemeEnabled` enabled, and gracefully fall back to macOS native **Screenshot.app** with an on-screen hint.
  - To enable direct macshot linking on macOS, turn on URL Scheme in macshot Settings or run:
    ```sh
    defaults write com.sw33tlie.macshot.macshot urlSchemeEnabled -bool true
    ```

---

## Non-Activating Native Architecture

- **Zero Tray / Dock Footprint & Single-Instance IPC**: No system tray / menu-bar icon is created (all settings are reachable from the Control Center header or orb context menu). macOS enforces `LSUIElement = true` plus `NSApplicationActivationPolicyAccessory` so FloatingBall stays out of the Dock and Cmd+Tab while remaining discoverable in Spotlight / App Search (`/Applications/Nix Apps/FloatingBall.app`); Linux uses `LayerShellQt` overlays while keeping `floatingball.desktop` searchable in app launchers. Re-launching forwards to the running instance via local socket IPC (`--new-instance` overrides).
- **macOS**: Non-activating `NSPanel` (`NSWindowStyleMaskNonactivatingPanel`, `NSFloatingWindowLevel`, `CanJoinAllSpaces | FullScreenAuxiliary`), native **macOS 26/27 `NSGlassEffectView`** Liquid Glass backdrop (with `NSVisualEffectView` fallback on older macOS), Mach CPU/Memory telemetry, `CoreWLAN`, `IOBluetooth`, `CoreAudio`, `DisplayServices`, `MediaRemote`, `CGEvent` HID chords, and `TISSelectInputSource` IME switching.
- **Linux (NixOS / KDE Plasma Wayland)**: `LayerShellQt` (`LayerOverlay`, `KeyboardInteractivityNone` so FloatingBall stays visible above recording/modal UIs without stealing keyboard focus), `/proc` CPU/Memory telemetry, `org.kde.kglobalaccel` DBus shortcuts, KWin 6 virtual desktop & live open-window bridge, `StatusNotifierWatcher` integration, NetworkManager / BlueZ / UPower / MPRIS DBus controls, `wpctl` audio, and `wtype` key injection.
  For local KWin diagnostics, start FloatingBall with `FLOATINGBALL_KWIN_DIAGNOSTICS=1` to expose window titles through its session-bus `liveWindowSummary` method.
- **Windows (Phase 2 target)**: Preserves Win32 non-activating topmost window groundwork and `ms-screenclip:` bridge.

---

## Install & Build

### macOS (Apple Silicon, macOS 14+)

- **Homebrew Cask (Recommended)** — installs Developer ID signed & Apple notarized `FloatingBall.app` into `/Applications` plus the `floatingball` CLI command:
  ```sh
  brew install --cask keithxc/tap/floatingball
  ```
- **Direct Download**: Signed & notarized `.dmg` (`60 MB`) and `.zip` (`45 MB`) on **[GitHub Releases](https://github.com/keithxc/floatingball/releases/latest)**.
- **Build from Source** (keep build and test outputs outside the source checkout):
  ```sh
  cmake -S . -B /path/to/build/cmake.noindex \
    -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_OBJCXX_COMPILER=/usr/bin/clang++ \
    -DFLOATINGBALL_BUILD_TESTS=ON
  cmake --build /path/to/build/cmake.noindex -j
  ctest --test-dir /path/to/build/cmake.noindex --output-on-failure
  ```

### Linux / NixOS & macOS (Nix Flake)

```sh
nix build . --out-link /path/to/dist/floatingball
```

`checkPhase` runs the full headless verification suite (`touch-ux-workflow`, `telemetry-orb-workflow`, and `macos-parity-workflow` on Darwin).

### CLI Options

```sh
FloatingBall --show-deck
FloatingBall --show-clipboard
FloatingBall --capture
FloatingBall --record
FloatingBall --new-instance
```
