# FloatingBall Roadmap

Updated: 2026-11-28. Reason: added desktop CPU/Memory/Disk telemetry with automatic laptop/desktop face adaptation, single-page Orb Face Customizer & 3-view live preview (`OrbFaceStudio`), Control Center direct settings entry, zero tray/Dock footprint (App Search preserved) with single-instance IPC, deterministic A → Z / Chinese Pinyin open-window app ordering across macOS and Linux, and full `nix-darwin` (`mm4`) + NixOS (`pk4`) flake packaging.

## Phase 1: Touch-PC Core on macOS & Linux KDE Wayland

- [x] **Duo Status Orb + 2-Ring Branching Hub (`RadialFanOverlay`)**: single-canvas zero-jitter radial fan, deterministic A → Z / Chinese Pinyin open-window app clustering (preserving intra-app window creation order), continuous-drag drill-down into `Windows ›`, `Tray ›`, and `Tools ›` rings with `←` backtrack breadcrumb, plus 4-edge docking and per-screen multi-monitor replicas.
- [x] **Desktop Telemetry & Customizable Orb Face (`SystemTelemetry`, `StatusOrbRenderer`, `OrbFaceStudio`)**: native macOS Mach & Linux `/proc` CPU/Memory/Disk telemetry, automatic Battery/Brightness → Memory/CPU fallback on desktops, single-page Settings merging 3-view live preview (2× hero, 1:1 actual size, edge capsule), 4 presets, 4 themes, slot pickers, and core size/opacity/behavior toggles with live desktop preview and Cancel rollback.
- [x] **2026 Liquid Glass Control Center (`SystemPopover`)**: Bento home layout with Battery/Power-Profile or compact desktop `C XX% · M XX%` header pill, direct **FloatingBall Settings** orb header button, left-orb instant toggles, inline Wi-Fi / Hotspot / Bluetooth / Mihomo subpages, vertical Volume & Brightness touch sliders (with desktop quick-tile fallback when display brightness is unavailable), DND, Lock / Power controls, and auto-hiding media bar.
- [x] **7-Column Categorized App Launcher (`AppLauncherPopover`)**: inertial touch/trackpad scrolling, live search, `.desktop` and `LSApplicationCategoryType` categorization.
- [x] **Non-Activating Native Surfaces & Clean OS Footprint**: `LSUIElement = true` + `NSApplicationActivationPolicyAccessory` + `NSWindowStyleMaskNonactivatingPanel` + macOS 26/27 `NSGlassEffectView` on macOS; `LayerShellQt` `LayerOverlay` + `KeyboardInteractivityNone` on KDE Plasma Wayland; removed tray icon and Dock presence while keeping OS App Search discoverability and cross-platform single-instance IPC.
- [x] **Touch Clipboard (`ClipboardBubble`) & Quick Deck (`QuickDeck`)**: 1-tap Paste to Active Window, pinned snippets, scratchpad, and `58pt` touch window-rescue tiles.
- [x] **Lightweight Native Screenshot & Recording Bridges**: dropped `Qt6::Multimedia`, PipeWire, Tesseract, and Apple Vision dependencies; Linux bridges cleanly to KDE Spectacle (`spectacle`, matching native `PrtSc` for both screenshots and full-screen/region recording); macOS bridges to `macshot://capture` / `macshot://record` with graceful `Screenshot.app` fallback.
- [x] Automated `touch-ux-workflow`, `telemetry-orb-workflow`, and `macos-parity-workflow` verification on macOS arm64 (`mm4`) and NixOS Linux x86_64 (`pk4`).

## Phase 2: Windows Touch Parity & Extended Polish

- [ ] Native Windows `WS_EX_NOACTIVATE` touch surface integration, `SendInput` navigation/window chords, and CoreAudio endpoint volume slider.
- [ ] Live multi-monitor mixed-DPI touchscreen drag acceptance across macOS, KDE Wayland, and Windows 11.
- [ ] Optional user-configurable external command overrides for screenshot/recording actions in Settings.
