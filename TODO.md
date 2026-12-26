# FloatingBall Roadmap

Updated 2026-12-26. [Version history](CHANGELOG.md)

## Published v0.3.0 baseline

- [x] Published standalone macOS arm64 Developer ID signed and Apple notarized v0.3.0, with `.dmg`, `.zip` and checksums; added the Homebrew cask `keithxc/tap/floatingball` and CLI wrapper. Packaging entry points are `scripts/package-macos.sh` and `scripts/relocate-macos-bundle.py`.
- [x] Touch orb and radial hub: inward press-slide-release, hold-to-drag, four-edge docking/capsules, deterministic A–Z / Chinese Pinyin window clustering and independent per-screen placement.
- [x] Native macOS Mach / Linux `/proc` telemetry, automatic laptop/desktop gauge selection, customizable orb slots/themes/presets and live appearance preview with Cancel rollback.
- [x] Control Center with inline network/Bluetooth/proxy pages, volume/brightness controls, desktop alternatives, media, notifications and power actions; categorized app launcher, touch clipboard and Quick Deck.
- [x] Native floating-surface architecture: macOS accessory app/non-activating panels and Liquid Glass with older-system fallback; KDE Wayland layer-shell overlays, app-search discoverability and local re-launch handoff.
- [x] Lightweight capture-tool bridges without bundling Qt Multimedia, PipeWire, Tesseract or Apple Vision as capture/OCR engines.

## v0.4.0 candidate

- [x] Add schema-v1 profile export, validated import, live preview and Cancel rollback, including capture argv, Quick Deck macros and per-screen settings.
- [x] Support system and user motion preferences, keyboard operation and accessibility metadata across the five panel surfaces.
- [x] Exercise Win32 geometry, DPI, desktop and foreground matching, non-activation and endpoint volume policy in native cross-host tests.

- [x] Add per-action executable and literal argument settings for screenshots and recordings, including validation and native fallback. [Capture settings](README.md#screenshot--screen-recording-configuration)
- [x] Fix mixed-DPI drag handoff, docking and screen reconnection. Test synthetic 1×, 1.5× and 2× displays, gaps and independent per-screen replicas.
- [x] Adapt Qt controls to translated text and larger fonts. The offscreen suite covers six app languages, three font scales, two widths and three device pixel ratios. [Adaptive layout guide](docs/ADAPTIVE_UI_FRAMEWORK.md)
- [x] Harden single-instance IPC, system helpers, clipboard reads, window actions and package staging. [Security and local IPC](README.md#security--local-ipc)
- [x] Implement Win32 non-activation, navigation and window shortcuts, and volume and mute on the default audio endpoint.
- [x] Run the macOS arm64 Release suite on mm4 for `8372344`. All 29 CTests passed, including profile, motion, keyboard and Win32 policy checks. The layout matrix passed 1,353,678 checks.
- [x] Cross-compile Windows x86_64 Release on wmn with LLVM-MinGW. All 204 build steps passed. The import audit resolved every DLL across the 35 bundled AMD64 PE files and 23 test executables. CTest registered 26 Windows tests for native execution.
- [x] Run Linux x86_64 Release on wmn. All 28 CTests passed. The offscreen matrix at 1×, 1.5× and 2× covered 108 configurations and 1,404 panel visits, with 1,353,755 checks and zero clipping failures.
- [x] Verify the staged Linux desktop entry, eight icons and GPLv3 license against the extracted tarball. All 117 ELF objects resolved their dependencies. The extracted app started and acknowledged a second instance on a filesystem with host glibc 2.44 and no Nix store. Its conventional Linux entry point requires glibc 2.43 or newer.
- [x] Run the full Linux suite with ASan, UBSan and leak detection on wmn, including scroll-area teardown, malformed IPC frames, capture arguments and extreme layout sizes. All 153 C++ compilation entries were instrumented. All 28 CTests passed with zero sanitizer reports.
- [x] Add a manual candidate workflow that runs native CTest on each platform and records archive checksums and build provenance. [Release workflow](.github/workflows/release.yml)
- [x] Build standalone zero-ADB Android companion (`android/`, v0.2.0): `38dp` Obsidian Status Orb (`TYPE_ACCESSIBILITY_OVERLAY` + Edge Capsule), 3-ring fooView-dense radial app switcher (6 hubs + up to 20 recent apps + spotless native screenshot), PC-aligned Bento Control Center with vertical liquid-glass Brightness/Volume sliders and status-bar coverage, and high-density dual-rail OLED Launcher. Verified with 106/106 JVM unit tests, APK v3 manifest audit, and live S24 Ultra acceptance. [Android guide](android/README.md)
- [x] Add multi-platform `spec/` single source of truth + deterministic C++/Java codegen + shared golden conformance tests, and reorganize desktop sources into `src/{app,core,ui,platform}`. [Architecture guide](docs/ARCHITECTURE.md)
- [x] Achieve Windows 11 + Surface touchscreen parity with Linux KDE (`pk4`): live open windows (`EnumWindows` + virtual desktop + UWP), `FOLDERID_AppsFolder` + Start Menu app catalog, native CPU/RAM/Battery/Power/IME/Wi-Fi/Bluetooth/Media/`Win+Shift+R`, Surface `MicrosoftTabletPenServiceProperty` + `TabletPosture` + `ITipInvocation` Touch Keyboard, and clean rounded glass rendering. Verified in `mm4` ARM64 Windows 11 QEMU VM with **35/35 native CTests** and live Session-1 desktop capture.
- [ ] Check non-activation, shortcut delivery, endpoint changes, custom recording commands, and Surface touch/pen gestures on physical Windows 11 / Surface hardware.
- [ ] Exercise mixed-DPI drag handoff, edge docking and unplug/reconnect with physical touchscreens on macOS, KDE Wayland and Windows.
- [ ] Sign, notarize and publish the macOS candidate for distribution.
