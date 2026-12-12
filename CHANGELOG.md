# Changelog

## v0.4.0 candidate

- **Profile backup and restore.** Settings can export and preview a versioned JSON profile containing orb slots, per-screen placements, themes, Quick Deck macros and capture commands. Save applies the draft. Cancel restores the previous appearance.
- **Quick Deck macros.** Name a sequence of up to eight Back, Forward, Next Tab or Copy actions, edit it from the deck and include it in backups.
- **Reduced motion and keyboard access.** Settings offers a system motion preference and explicit overrides. Panel controls support keyboard traversal and activation, and provide names and descriptions to accessibility clients.
- **Windows backend tests.** Geometry, DPI tolerance, virtual-desktop membership, foreground-window identity, non-activation and endpoint volume conversion are tested on macOS and Linux using the same policies as the Win32 backend.

- **Screenshot and recording commands.** Choose a different executable for each action and supply its arguments as a JSON array. Each string is passed literally. Reset either action to its native default. If a configured tool fails to start, FloatingBall tries that default. [Capture settings](README.md#screenshot--screen-recording-configuration)
- **Mixed-DPI dragging.** The orb keeps its position under the pointer as it crosses displays with different scaling. Dragging through a desktop gap, docking to any edge, and disconnecting a screen during a drag are covered by synthetic multi-monitor tests. Per-screen replicas keep their own placements.
- **Adaptive Qt 6 layouts.** Settings, Control Center, Clipboard, Quick Deck and Launcher now wrap labels, reflow controls and move lower-priority actions into overflow menus. The offscreen suite exercises six app languages, three font scales, two widths and three device pixel ratios. [Coverage and measurements](docs/ADAPTIVE_UI_FRAMEWORK.md#coverage-and-recorded-measurements)
- **Local IPC and system helpers.** Single-instance handoff restricts endpoint access, validates commands, bounds request size and requires an acknowledgement. Clipboard reads and notification parsing have size limits. Window actions recheck the target, and packaging validates staged paths and bundle links.
- **Input and layout fixes.** A malformed capture configuration now reports the native fallback and preserves the saved settings. Windows clipboard helpers preserve binary data containing line breaks. Extreme layout sizes use bounded arithmetic, and closing a scroll area releases it safely during gesture handling. Linux desktop catalog refreshes use a BLAKE2b-256 cache fingerprint to avoid retaining an OpenSSL provider with Qt 6.12.1.
- **Windows x86_64 backend.** The foundation includes non-activating Win32 surfaces, navigation and window shortcuts via `SendInput`, volume and mute on the default Core Audio endpoint, and a screenshot bridge to `ms-screenclip:`. The LLVM-MinGW build on wmn completed all 204 steps. All 35 bundled AMD64 PE files and 23 test executables passed the DLL import audit. Native Windows 11 and physical mixed-DPI touchscreen checks remain pending. [Roadmap](TODO.md)
- **Candidate builds.** On `8372344`, macOS arm64 Release passed 29/29 CTests on mm4. Linux x86_64 passed 28/28 on wmn in both Release and ASan/UBSan builds with leak detection enabled. The extracted Linux bundle passed dependency checks for all 117 ELF objects and launched with host glibc 2.44. Its conventional Linux entry point requires glibc 2.43 or newer. The manual release workflow records package checksums and build provenance. [Release workflow](.github/workflows/release.yml)

## v0.3.0 · 2026-12-02

The standalone macOS arm64 release added Developer ID signed and Apple notarized DMG and ZIP downloads, checksums and the `keithxc/tap/floatingball` Homebrew cask. [Release and downloads](https://github.com/keithxc/floatingball/releases/tag/v0.3.0)
