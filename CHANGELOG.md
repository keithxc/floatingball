# Changelog

## v0.4.0 candidate

- **Screenshot and recording commands.** Choose a different executable for each action and supply its arguments as a JSON array. Each string is passed literally. Reset either action to its native default. If a configured tool fails to start, FloatingBall tries that default. [Capture settings](README.md#screenshot--screen-recording-configuration)
- **Mixed-DPI dragging.** The orb keeps its position under the pointer as it crosses displays with different scaling. Dragging through a desktop gap, docking to any edge, and disconnecting a screen during a drag are covered by synthetic multi-monitor tests. Per-screen replicas keep their own placements.
- **Adaptive Qt 6 layouts.** Settings, Control Center, Clipboard, Quick Deck and Launcher now wrap labels, reflow controls and move lower-priority actions into overflow menus. The macOS offscreen suite passed 1,083,843 checks across six app languages, three font scales, two widths and three device pixel ratios. [Coverage and measurements](docs/ADAPTIVE_UI_FRAMEWORK.md#coverage-and-recorded-measurements)
- **Local IPC and system helpers.** Single-instance handoff restricts endpoint access, validates commands, bounds request size and requires an acknowledgement. Clipboard reads and notification parsing have size limits. Window actions recheck the target, and packaging validates staged paths and bundle links.
- **Input and layout fixes.** A malformed capture configuration now reports the native fallback and preserves the saved settings. Windows clipboard helpers preserve binary data containing line breaks. Extreme layout sizes use bounded arithmetic, and closing a scroll area releases it safely during gesture handling.
- **Windows x86_64 backend.** The foundation includes non-activating Win32 surfaces, navigation and window shortcuts via `SendInput`, volume and mute on the default Core Audio endpoint, and a screenshot bridge to `ms-screenclip:`. The LLVM-MinGW Release bundle passed import checks for all 35 AMD64 PE files. Physical Windows 11 and mixed-DPI touchscreen acceptance remain pending. [Roadmap](TODO.md)
- **Candidate builds.** The Linux x86_64 Release passed all 20 CTest entries on pk4. Its portable tarball includes the Qt platform plugins and requires host glibc 2.43 or newer. The manual workflow tests macOS, Linux and Windows packages and records their SHA-256 checksums and build provenance. [Release workflow](.github/workflows/release.yml)

## v0.3.0 · 2026-12-02

The standalone macOS arm64 release added Developer ID signed and Apple notarized DMG and ZIP downloads, checksums and the `keithxc/tap/floatingball` Homebrew cask. [Release and downloads](https://github.com/keithxc/floatingball/releases/tag/v0.3.0)
