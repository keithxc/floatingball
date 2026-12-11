# FloatingBall Roadmap

Updated 2026-12-11. [Version history](CHANGELOG.md)

## Published v0.3.0 baseline

- [x] Published standalone macOS arm64 Developer ID signed and Apple notarized v0.3.0, with `.dmg`, `.zip` and checksums; added the Homebrew cask `keithxc/tap/floatingball` and CLI wrapper. Packaging entry points are `scripts/package-macos.sh` and `scripts/relocate-macos-bundle.py`.
- [x] Touch orb and radial hub: inward press-slide-release, hold-to-drag, four-edge docking/capsules, deterministic A–Z / Chinese Pinyin window clustering and independent per-screen placement.
- [x] Native macOS Mach / Linux `/proc` telemetry, automatic laptop/desktop gauge selection, customizable orb slots/themes/presets and live appearance preview with Cancel rollback.
- [x] Control Center with inline network/Bluetooth/proxy pages, volume/brightness controls, desktop alternatives, media, notifications and power actions; categorized app launcher, touch clipboard and Quick Deck.
- [x] Native floating-surface architecture: macOS accessory app/non-activating panels and Liquid Glass with older-system fallback; KDE Wayland layer-shell overlays, app-search discoverability and local re-launch handoff.
- [x] Lightweight capture-tool bridges without bundling Qt Multimedia, PipeWire, Tesseract or Apple Vision as capture/OCR engines.

## v0.4.0 candidate

- [x] Add per-action executable and literal argument settings for screenshots and recordings, including validation and native fallback. [Capture settings](README.md#screenshot--screen-recording-configuration)
- [x] Fix mixed-DPI drag handoff, docking and screen reconnection. Test synthetic 1×, 1.5× and 2× displays, gaps and independent per-screen replicas.
- [x] Adapt Qt controls to translated text and larger fonts. The macOS offscreen suite passed 1,083,843 checks across six app languages, three font scales, two widths and three device pixel ratios. [Adaptive layout guide](docs/ADAPTIVE_UI_FRAMEWORK.md)
- [x] Harden single-instance IPC, system helpers, clipboard reads, window actions and package staging. [Security and local IPC](README.md#security--local-ipc)
- [x] Implement Win32 non-activation, navigation and window shortcuts, and volume and mute on the default audio endpoint.
- [x] Run the macOS arm64 Release suite. All 21 CTest entries passed.
- [x] Cross-compile a clean Windows x86_64 Release bundle with LLVM-MinGW. Verify imports for all 35 AMD64 PE files.
- [ ] Run the candidate Release suite on Linux x86_64 (20 CTest entries) and check its staged install layout on pk4.
- [ ] Check non-activation, shortcut delivery, endpoint changes and custom recording commands on a physical Windows 11 system.
- [ ] Exercise mixed-DPI drag handoff, edge docking and unplug/reconnect with physical touchscreens on macOS, KDE Wayland and Windows.
- [ ] Sign, notarize and publish the macOS candidate for distribution.
