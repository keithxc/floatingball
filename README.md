# FloatingBall

Touch-first desktop floating orb, **2026 Liquid Glass Control Center**, **adaptive App Launcher**, **Touch Clipboard**, and **Window Rescue Deck** for **macOS**, **Linux KDE Plasma Wayland**, **Windows 11 (Desktop + Surface Touchscreen)**, and a standalone **Android companion (`android/`)**.

Combines **Xiaomi Mi 5 (MIUI Quick Ball)** single-stroke radial ergonomics with a **Duo Status Orb + 2-Ring Branching Hub**, native OS screenshot/screen-recording bridges (**KDE Spectacle** on Linux, **macshot** / **Screenshot.app** on macOS, **Snipping Tool** `ms-screenclip:` / `Win+Shift+R` on Windows 11), and floating surfaces designed to leave your active application focused. Settings and other text-entry surfaces can request keyboard interaction.

This branch contains the **v0.4.0 candidate**. The published macOS release is [v0.3.0](https://github.com/keithxc/floatingball/releases/tag/v0.3.0).

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the multi-platform `spec/` sync architecture and `src/` layout, [CHANGELOG.md](CHANGELOG.md) for version scope, [TODO.md](TODO.md) for remaining acceptance work, [android/README.md](android/README.md) for the standalone Android orb & OLED launcher, [the adaptive layout guide](docs/ADAPTIVE_UI_FRAMEWORK.md) for audit details, and [FOOVIEW_STUDY.md](FOOVIEW_STUDY.md) for the reference gesture study.

---

## Core Touch-PC Interaction Grammar

Designed so touching or mousing on a **Touchscreen Mac** or **Touchscreen Linux Desktop (KDE Plasma Wayland)** feels immediate, legible, and conflict-free:

1. **Primary Circular 24H Clock Ball, Telemetry Gauges & Supplement Edge Capsule Morph**
   - Always-visible circular status ball by default (built to replace bulky traditional desktop status bars/panels), docking cleanly to any of the four screen edges with per-screen independent placement.
   - Displays a crisp **2-line zero-padded 24H clock (`HH` / `mm`)** at the center (transiently flashing the active input method `双` / `EN` on keyboard IME activity), surrounded by live telemetry/status arcs, privacy micro-dots (mic/camera), and **directional message radar dots** pointing straight toward notifying outer-ring windows.
   - **Automatic Laptop / Desktop Telemetry Adaptation**: laptops display Battery (top) and Brightness (left); desktop hosts without a battery or hardware brightness sensor (e.g. Mac mini / external monitors) automatically display live **Memory** (top, Activity Monitor / `/proc/meminfo` accurate) and **CPU** (left, EMA-smoothed) gauges with warning/critical color thresholds, plus root/home **Disk** telemetry.
   - **Single-Page Orb Face Studio & Live Preview**: open **FloatingBall Settings** from the Control Center header orb button or orb right-click menu to customize all 4 outer slots, center dial mode, 4 themes, 4 one-click presets (**Auto-fit** / **Host telemetry** / **Minimal dial** / **Clean clock**), and core size/opacity/behavior settings on one streamlined page — with a 3-view live preview (2× annotated hero, 1:1 actual size, edge capsule), high-load/alert simulator, and real-time desktop preview with Cancel rollback.
   - Automatically morphs into a low-interference **Edge Capsule** (vertical on the left/right, horizontal on the top/bottom) during fullscreen video/gaming (`KWin` / macOS `AXFullScreen` detection) or when manually pushed outward toward the screen bezel; clicking or pulling inward restores the circular ball.
2. **Short Tap (`Tap`) or Press-Pull — Fixed Inner Ring + Auto-Expanding All-Windows Outer Rings**
   - **Inner Ring (Ring 0)**: 5 fixed system hubs (`Launcher`, `Control Center`, `Tray ›` / `Overview`, `Clipboard`, `Tools ›`).
   - **Outer Rings (Ring 1..K)**: Automatically expands **all currently open windows** across concentric arcs (from 0 to 100+ windows), clustered by application in **deterministic A → Z / Chinese Pinyin order** (consistent across macOS and Linux, preserving intra-app window creation order) with micro-tags, hover/above-finger full captions, left-click activation, and PC middle-click instant window close.
3. **Press & Immediate Pull (`Press-Slide-Release`)**
   - Pull inward from the orb without waiting: radial slots appear immediately with magnetized angular highlight; lift your finger to execute in one continuous stroke, or return to the center `×` to cancel.
   - Pulling past the outer ring and releasing triggers the native OS screenshot bridge directly.
4. **Stationary Hold (`~0.38s`) & Drag**
   - Hold still to pick up the orb, drag freely across displays, and drop to snap to the nearest screen edge when edge snapping is enabled. With a ball on every display enabled, each ball stays on its assigned display; disable that option to move a single ball between displays. Desktop mouse users can also `Alt/Cmd/Ctrl + Drag` or middle-drag immediately.

---

## Built-In Surfaces

| Surface | Highlights |
| --- | --- |
| **Control Center (`SystemPopover`)** | 2026 Liquid Glass Bento layout with a clickable header pill (Battery + Power Profile on laptops, or compact `C XX% · M XX%` telemetry opening Activity Monitor / System Monitor on desktops), a direct **FloatingBall Settings** orb button, left-orb instant toggles (Wi-Fi, Hotspot, Bluetooth, Proxy/Mihomo), inline drill-down subpages, vertical touch sliders (Volume + Brightness, or desktop quick-tiles when hardware brightness is unavailable), Do Not Disturb, Lock / Power controls, and an auto-hiding media playback bar (`MPRIS` / `MediaRemote`). |
| **App Launcher (`AppLauncherPopover`)** | Centered categorized grid that reflows to the available width with touch-flick inertial scrolling, live search, and native app metadata (`.desktop` categories on Linux, `LSApplicationCategoryType` on macOS). |
| **Touch Clipboard (`ClipboardBubble`)** | Non-activating clipboard history with **Paste to Target Window** on macOS and X11. On native Wayland, copy the selected item and paste it in the destination window. Includes pinned snippets (`★`), quick scratchpad notes, and bounded text/image memory history. |
| **Quick Deck (`QuickDeck`)** | Large touch tiles with text-aware sizing rescuing tiny window chrome: **Close Tab/Window**, **Minimize**, **Fullscreen**, **Next Tab**, **Back / Forward**, **Copy / Paste**, **Volume & Brightness Sliders**, **Input Method**, and native **Screenshot / Recording**. |

---

## Profiles and Quick Deck macros

Open Settings to export a JSON backup of your orb slots, theme, display placements, motion preference, automatic update checks, Quick Deck macros and capture commands. Import a backup to preview it. **Save** applies the profile, and **Cancel** or **Esc** restores the appearance from before you opened Settings. Version 1 accepts complete profiles up to 256 KiB. A malformed file or a different schema version leaves the current draft intact.

Custom screenshot and recording commands refer to local executables. Review the executable and each argument when restoring a command on another machine. The profile contains command paths and arguments in plain text.

In Quick Deck, open the macro menu to create a named sequence of Back, Forward, Next Tab and Copy actions. You can save up to 16 macros with up to eight steps each. Select a macro in the deck to run it. A failed action stops the sequence.

Use `FloatingBall --keyboard-panel settings` to open Settings with keyboard focus. The same option accepts `control-center`, `deck`, `launcher` and `clipboard`. Tab and Shift+Tab move between controls, Enter or Space activates buttons, and Esc goes back or dismisses the panel. In the motion picker, choose the system preference, reduced motion or full motion. Long-press and dwell timing still work with reduced motion.

## Software updates

Open **Settings → About / Updates** to see the installed version, the latest stable release and its notice in your app language. **Check Now** refreshes the result immediately. Automatic checks query GitHub Releases shortly after launch and every 12 hours while the app is open. A recent check is reused for six hours. The request identifies the FloatingBall version and sends no telemetry. You can turn automatic checks off in Settings.

When a newer release is available, use the Control Center update badge to jump to its notice. Optional and recommended notices can be ignored for that tag and restored in Settings. A critical release keeps its alert visible in both Settings and Control Center. **Open Release Page** takes you to the project's GitHub release. Use your original installation method to update, such as the Homebrew cask, macOS disk image, Linux tarball or Windows ZIP.

Release authors can put an advisory in a hidden comment in the GitHub release body. Use `optional`, `recommended` or `critical` for the level. The unqualified notice is the fallback for missing translations. Locale keys are `zh-CN`, `zh-TW`, `ja`, `ko` and `de`. Ordinary release prose also supplies a summary.

```html
<!-- floatingball-update
level: recommended
notice: Improves keyboard navigation in Settings.
notice.zh-TW: 改善設定中的鍵盤導覽。
-->
```

## Screenshot & Screen Recording Configuration

FloatingBall opens an external capture tool for capture, annotation, OCR and recording; it does not bundle a multimedia or OCR engine. Open **FloatingBall Settings** from the Control Center header orb button or the orb's right-click menu, then scroll to **Screenshot & recording commands**.

1. Configure **Screenshot** and **Screen recording** independently. Use **Browse…** or enter the absolute path to an existing executable. On Windows, only `.exe` and `.com` files are accepted.
2. Enter arguments as a **JSON array of strings** without NUL characters, for example `["--region","file with spaces.png"]`; use `[]` for no arguments. Each string is passed as one literal argument. Shell quotes, `$HOME`, `~`, pipes and command substitutions are not expanded. Use absolute paths inside arguments when needed.
3. Choose **Save** to validate and store both actions. Invalid fields show an error and are brought into view; neither action is saved until both are valid. **Cancel** discards capture edits. **Use native default** clears just that action's override; save to apply it. The dialog's **Restore defaults** resets both capture entries along with appearance and behavior settings.

An empty executable path uses the native defaults below. If a stored override is invalid, missing or cannot start, FloatingBall tries the native tool and reports whether that fallback could be opened. A successful launch only confirms that a request was started; FloatingBall does not monitor an external tool's later exit or confirm that an image/video was saved. The separate scroll-capture action uses its native bridge rather than these two overrides.

| Platform | Default screenshot | Default recording |
| --- | --- | --- |
| Linux | `spectacle`, then `flameshot gui`, then `gnome-screenshot -a` | `spectacle`, then `obs` |
| macOS | `macshot://capture` when the identified macshot app is installed and URL Scheme is enabled; otherwise Screenshot.app | `macshot://record` under the same conditions; otherwise Screenshot.app |
| Windows 11 | `ms-screenclip:` | Native Snipping Tool recording shortcut (`Win+Shift+R`), or configure a custom recording executable |

Linux fallbacks proceed when a tool is absent or its launch fails. Spectacle opens its own capture UI, where you select screenshot or recording options. On macOS, requests are directed to the identified [macshot application](https://github.com/sw33tLie/macshot); an asynchronous macshot launch error also attempts Screenshot.app. Scroll capture uses `macshot://scroll-capture` when available and otherwise the native screenshot path.

To enable direct macshot linking, turn on **URL Scheme** in macshot Settings, or run:

```sh
defaults write com.sw33tlie.macshot.macshot urlSchemeEnabled -bool true
```

---

## Non-Activating Native Architecture

- **Zero Tray / Dock Footprint & Single-Instance IPC**: No system tray / menu-bar icon is created (all settings are reachable from the Control Center header or orb context menu). macOS enforces `LSUIElement = true` plus `NSApplicationActivationPolicyAccessory` so FloatingBall stays out of the Dock and Cmd+Tab while remaining discoverable in Spotlight / App Search (`/Applications/Nix Apps/FloatingBall.app`); Linux uses `LayerShellQt` overlays while keeping `floatingball.desktop` searchable in app launchers. Re-launching forwards to the running instance via local socket IPC (`--new-instance` overrides).
- **macOS**: Non-activating `NSPanel` (`NSWindowStyleMaskNonactivatingPanel`, `NSFloatingWindowLevel`, `CanJoinAllSpaces | FullScreenAuxiliary`), native **macOS 26+ `NSGlassEffectView`** Liquid Glass backdrop (with `NSVisualEffectView` fallback on older macOS), Mach CPU/Memory telemetry, `CoreWLAN`, `IOBluetooth`, `CoreAudio`, `DisplayServices`, `MediaRemote`, `CGEvent` HID chords, and `TISSelectInputSource` IME switching.
- **Linux (NixOS / KDE Plasma Wayland)**: `LayerShellQt` (`LayerOverlay`, `KeyboardInteractivityNone` so FloatingBall stays visible above recording/modal UIs without stealing keyboard focus), `/proc` CPU/Memory telemetry, `org.kde.kglobalaccel` DBus shortcuts, KWin 6 virtual desktop & live open-window bridge, `StatusNotifierWatcher` integration, NetworkManager / BlueZ / UPower / MPRIS DBus controls, `wpctl` audio, and `wtype` key injection.
  For local KWin diagnostics, start FloatingBall with `FLOATINGBALL_KWIN_DIAGNOSTICS=1` to expose window titles through its session-bus `liveWindowSummary` method.
- **Windows 11 + Surface Touchscreen (`src/platform/windows/`)**: pure `user32.dll` `GWLP_WNDPROC` non-activating surfaces (`WS_EX_NOACTIVATE`, `MA_NOACTIVATE`, zero `comctl32.dll` v6 manifest dependency) with `MicrosoftTabletPenServiceProperty` disabling Windows press-and-hold squares and system flicks; live `TabletPosture` detection (`SM_CONVERTIBLESLATEMODE` + `WM_POINTERDOWN` touch/pen) scaling radial fan ergonomics to `FbSpec::TabletTouch`; COM `ITipInvocation` Touch Keyboard toggle; full `EnumWindows` + `IVirtualDesktopManager` + UWP `ApplicationFrameHost` live open-window switcher; `FOLDERID_AppsFolder` (UWP/MSIX) + Start Menu + Taskbar pinned app catalog; `GetSystemTimes` / `GlobalMemoryStatusEx` CPU & RAM telemetry; Battery, Power Plans (`powrprof.dll`), IME, `wlanapi.dll` Wi-Fi, `iphlpapi.dll` net stats, `bthprops.cpl` Bluetooth, Core Audio, media keys, `ms-screenclip:` / `Win+Shift+R` capture, and `ms-settings:*` deep links. Verified with **35/35 native ARM64 CTests** and live **Session-1 Windows 11 ARM64 desktop verification** in the `mm4` QEMU HVF lab; physical Surface touchscreen hardware testing remains tracked in [TODO.md](TODO.md).
- **Multi-Platform Spec Sync (`spec/`)**: single source of truth (`spec/interaction.json`, `spec/theme.json`, `spec/actions.json`, `spec/codegen.py`) generating synchronized C++ (`src/core/generated/fb_spec_gen.h`) and Java (`FbSpecGen.java`) tokens plus shared golden conformance vectors verified by both desktop CTest and Android JUnit. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- **Android (`android/`, v0.2.0 standalone)**: pure-SDK Java 11 APK (`com.keithxc.floatingball`, `minSdk 31`, `targetSdk 35`, zero ADB daemon or Root). Ports the Obsidian 24H Status Orb (`38dp` + `18×48dp` Edge Capsule over `TYPE_ACCESSIBILITY_OVERLAY`), a 3-ring fooView-dense Radial Fan (6 core hubs + up to 20 live recent apps with orb-hidden native screenshots), the PC-aligned Liquid Glass Bento Control Center (vertical `CapsuleSliderView` Brightness/Volume bars, 5 jewel-orb hardware rows, media controls, full-screen edge-to-edge scrim over status/navigation bars), and a high-density OLED Launcher with dual-edge `Spring1D` A–Z wave rails, Pinyin/Xiaohe Shuangpin search, and real `UsageStats` frequency heatmap. See [android/README.md](android/README.md).

---

## Candidate Geometry & Adaptive UI Audit

Orb movement uses Qt's device-independent screen, window and event coordinates. Single-ball mode changes display only when the pointer enters a real screen; a virtual-desktop gap retains the last live display. The finger-relative offset scales with the diameter on handoff, while the full orb stays clamped to that display's available work area. Per-display replicas retain independent placements. Releasing applies four-edge snapping if enabled. Work-area changes, disconnect/reconnect recovery and manually tucked capsules share these geometry rules.

Synthetic displays at 1×, 1.5× and 2× exercise handoff in both directions, docking, fan hit testing, and removal and reconnection during a drag. The fixtures include negative screen origins, gaps between displays and reserved work areas. Physical mixed-DPI touchscreen testing remains pending on macOS, KDE Wayland and Windows. [Mixed-DPI audit](tests/multiscreen-test.cpp)

The **offscreen adaptive suite checks geometry and keyboard accessibility** across 108 combinations of six app languages, three font scales, two widths and three device pixel ratios. Each combination paints 21 panel states, including Control Center and Settings with current, recommended, critical and ignored releases. The suite checks text geometry, ancestor clipping, sibling overlap and access to scrollable content. [Matrix and audit method](docs/ADAPTIVE_UI_FRAMEWORK.md#coverage-and-recorded-measurements)

## Security & Local IPC

- **Bounded local commands:** re-launch IPC accepts only `show`, `show-deck`, `show-clipboard`, `capture` and `record`, with a 32-byte frame limit, 16-client limit, 2.5-second request deadline and exact `ok\n` acknowledgement. A lock elects the primary instance; failed delivery returns an error instead of silently starting another primary. `--new-instance` explicitly bypasses this behavior.
- **Per-user endpoints:** Unix sockets require a private directory, trusted ancestor ownership/permissions and an owned socket before stale cleanup; shared-temp fallback uses a private user-specific directory. Windows uses a named pipe derived from the per-user data path and Qt's user-access restriction. This IPC has no arbitrary command-execution verb.
- **Capture and helper boundaries:** custom capture commands use a validated executable plus literal argv without a shell. Bounded helper queries cap stdout at 64 KiB and normally time out after 2 seconds; mutation queues serialize changes and coalesce adjacent slider updates. An uncertain D-Bus timeout/disconnect does not authorize repeating a foreground action.
- **Clipboard privacy:** history, pins and scratch entries are in memory. Pausing collection cancels pending reads and clears history. Admission is limited to 50 entries, 1,048,576 UTF-16 units per text entry, 8 MiB per image and 32 MiB total image data. External clipboard materialization uses a cancellable, size-bounded helper; stale responses are discarded. Paste-to-target remains platform-dependent.
- **Other hardening:** window identifiers and desktop/tray inputs are validated; dynamic titles are escaped or shown as plain text. Menu/backdrop callbacks guard owner teardown and GUI-thread access. Packaging scripts include trusted-path, bundle-link and signature-identity guards.

Implementation and regression cases: [IPC](singleinstance.cpp), [capture commands](capturecommands.cpp), [helper policy](desktopactions_helpers.h), [clipboard reader](clipboardreader.cpp), [security tests](tests/ux-security-test.cpp), and [package guards](scripts/package_security.py).

---

## Install & Build

### Published v0.3.0 — macOS (Apple Silicon, macOS 14+)

- **Homebrew Cask** — installs the published, Developer ID signed and Apple notarized `FloatingBall.app` into `/Applications` plus the `floatingball` CLI command:

  ```sh
  brew install --cask keithxc/tap/floatingball
  ```

- Download the signed and notarized DMG or ZIP from the [v0.3.0 release](https://github.com/keithxc/floatingball/releases/tag/v0.3.0).

### Build the v0.4.0 candidate from source

Requires Qt 6.8+ with Widgets, LinguistTools and Network, a C++20 compiler, CMake and the platform dependencies in [CMakeLists.txt](CMakeLists.txt). Tests additionally require Qt GuiPrivate; Unix package-guard tests require Python 3. Keep all build and test outputs outside the checkout.

- **CMake** (macOS compiler paths shown):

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

`checkPhase` is configured to run CTest offscreen, including the adaptive, capture, security, IPC and mixed-DPI tests enabled for that platform, alongside the touch/telemetry workflows and Darwin parity checks.

### Android (Standalone APK, API 31–35)

Requires JDK 11+ and Android SDK `build-tools` / `platforms` (no Gradle). See [android/README.md](android/README.md) for full details and permission inventory.

```sh
cd android
./scripts/test-jvm.sh
./scripts/build-and-run.sh --deploy --set-home
```

### CLI Options

```sh
FloatingBall --show-deck
FloatingBall --show-clipboard
FloatingBall --capture
FloatingBall --record
FloatingBall --new-instance
```

## License

**GNU GPL-3.0 + No Claude (`LicenseRef-GPL-3.0-No-Claude`)**. See [LICENSE](LICENSE) for the full license terms and No Claude exclusion, and [COPYING](COPYING) for the unmodified verbatim GNU General Public License v3.0 text.
