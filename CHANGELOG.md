# Changelog

## v0.4.0 candidate

- **Screenshot and recording commands.** Choose a different executable for each action and supply its arguments as a JSON array. Each string is passed literally. Reset either action to its native default. If a configured tool fails to start, FloatingBall tries that default. [Capture settings](README.md#screenshot--screen-recording-configuration)
- **Mixed-DPI dragging.** The orb keeps its position under the pointer as it crosses displays with different scaling. Dragging through a desktop gap, docking to any edge, and disconnecting a screen during a drag are covered by synthetic multi-monitor tests. Per-screen replicas keep their own placements.
- **Adaptive Qt 6 layouts.** Settings, Control Center, Clipboard, Quick Deck and Launcher now wrap labels, reflow controls and move lower-priority actions into overflow menus. The macOS offscreen suite passed 1,083,843 checks across six app languages, three font scales, two widths and three device pixel ratios. [Coverage and measurements](docs/ADAPTIVE_UI_FRAMEWORK.md#coverage-and-recorded-measurements)
- **Local IPC and system helpers.** Single-instance handoff restricts endpoint access, validates commands, bounds request size and requires an acknowledgement. Clipboard reads and notification parsing have size limits. Window actions recheck the target, and packaging validates staged paths and bundle links.
- **Windows x86_64 backend.** The foundation includes non-activating Win32 surfaces, navigation and window shortcuts via `SendInput`, volume and mute on the default Core Audio endpoint, and a screenshot bridge to `ms-screenclip:`. The LLVM-MinGW Release bundle passed import checks for all 35 AMD64 PE files. Physical Windows 11 and mixed-DPI touchscreen acceptance remain pending. [Roadmap](TODO.md)

## v0.3.0 · 2026-12-02

The standalone macOS arm64 release added Developer ID signed and Apple notarized DMG and ZIP downloads, checksums and the `keithxc/tap/floatingball` Homebrew cask. [Release and downloads](https://github.com/keithxc/floatingball/releases/tag/v0.3.0)
