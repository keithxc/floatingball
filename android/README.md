# FloatingBall Android

Standalone, zero-ADB, zero-Root Android companion inside the FloatingBall monorepo (`com.keithxc.floatingball`, **v0.2.0**). It brings desktop FloatingBall's visual language, Liquid Glass Bento Control Center, and fooView-inspired single-stroke ergonomics to Android 12+ (`minSdk 31`, `targetSdk 35`) alongside a high-density OLED launcher.

All permissions are standard reboot-persistent Android grants (`SYSTEM_ALERT_WINDOW`, `BIND_ACCESSIBILITY_SERVICE`, `WRITE_SETTINGS`, `PACKAGE_USAGE_STATS`). No ADB daemon or PC tether is ever required after installation.

---

## Surfaces & Features

### 1. Floating Obsidian Status Orb (`OrbView` + `OrbOverlayService` + `OverlayWindowHost`)
- Compact **`38dp`** circular 24H two-line clock orb (`1.5dp` edge padding) ported from desktop `floatingball_paint.cpp` and `statusorbrenderer.cpp`:
  - **Top 250° inner arc**: Battery % (emerald while charging, amber `< 25%`, red `< 15%`)
  - **Left outer arc**: Screen Brightness %
  - **Right outer 13-dot arc**: Media Volume %
  - **Bottom 5 dots**: Network status (sky-blue Wi-Fi, white cellular, red offline)
- Prefers **`TYPE_ACCESSIBILITY_OVERLAY`** when `FloatingBallAccessibilityService` is active so the orb remains visible even over Android Settings, permission dialogs, and the notification shade, falling back gracefully to `TYPE_APPLICATION_OVERLAY`.
- Registers edge `SystemGestureExclusionRects` so Android's edge-back swipe never hijacks orb gestures.
- Unified single-finger touch state machine:
  - **Tap**: toggles the 3-ring radial fan open/closed.
  - **Press & slide inward**: 1-stroke flick with luminous bearing ray, haptic detents, and floating caption pill; lift to execute or switch directly into the highlighted app.
  - **Stationary hold (`380ms`)**: drag anywhere and release to snap smoothly (`Spring1D`) to the left or right screen edge (persisted across restarts).
  - **Push outward toward bezel**: morphs into a slim **`18 × 48dp`** vertical Edge Capsule showing 24H clock + battery bar.

### 2. 3-Ring fooView-Dense Concentric Radial Fan (`RadialFanLayout` + `RadialFanOverlay`)
- **Ring 0 (Inner fixed hubs, `r = 60dp`, 6 slots)**: `启动器` (Launcher), `控制面板` (Control Center), `截屏` (Screenshot), `上一应用` (Last App), `通知栏` (Notifications), `返回` (Back) — automatically mirrored on left/right edges with consistent top-to-bottom muscle memory.
- **Ring 1 (`r = 96dp`, up to 9 apps) & Ring 2 (`r = 131dp`, auto-expanded up to 11 more apps)**: up to **20 live recently opened apps** tracked in real time by `FloatingBallAccessibilityService` (`TYPE_WINDOW_STATE_CHANGED`, package name only — zero window content reading) and cold-start seeded from `UsageStatsManager`.
- **Spotless native screenshot**: triggering `截屏` dismisses overlays, temporarily hides the orb (`220ms`), invokes `GLOBAL_ACTION_TAKE_SCREENSHOT`, and restores the orb cleanly with zero orb photobombing.

### 3. PC-Aligned Liquid Glass Bento Control Center (`ControlPanelOverlay` + `CapsuleSliderView`)
- Compact **`322dp`** floating Bento card (no app launcher inside) rendered over a full physical-screen (`[0,0][W,H]`) scrim covering both the Status Bar and Navigation Bar (`setFitInsetsTypes(0)` + `LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS` + `FLAG_LAYOUT_NO_LIMITS`); tapping anywhere outside or pressing Back dismisses immediately.
- Mirrors desktop FloatingBall's `SystemPopover`:
  - **Header**: Left `HH:mm · Battery · Temp` glass pill + Right 5 circular glass buttons (Notifications, Capsule toggle, FloatingBall Settings, Lock Screen, Close).
  - **Upper Bento (`56% / 44%`)**:
    - Left unified card with 5 circular jewel-orb rows: `Wi-Fi` (inline connectivity panel), `蓝牙`, `手电筒` (live `CameraManager.setTorchMode` + `TorchCallback`), `自动旋转` (live `ACCELEROMETER_ROTATION` toggle), and `快捷面板` (`GLOBAL_ACTION_QUICK_SETTINGS`).
    - Right column: top wide **`一键截屏`** card + dual slender vertical liquid-glass **`CapsuleSliderView`** controls for **Brightness** and **Volume** (tap bottom speaker icon to mute/unmute).
  - **Bottom card**: Music orb + live weather/RAM/storage telemetry + circular Prev / Play-Pause / Next media controls.

### 4. Standalone High-Density OLED Launcher (`LauncherHomeActivity`)
- Dual left & right `Spring1D` frosted A–Z wave scrub rails with edge gesture exclusion, inward bucket-lock, and cross-centerline cancel.
- Direct-commit live search across English, Chinese Pinyin, initials, Xiaohe Shuangpin, camelCase, and ICU Traditional/Simplified normalization.
- Real `UsageStatsManager`-backed frequent apps strip (strictly real usage, capped at 2 rows × 5 columns) with log-normalized row frequency heatmap tinting.
- Live Open-Meteo weather chip (1-tap custom city override) and device telemetry header (battery, temperature, RAM, free storage, next alarm).
- Automatic installed/updated/removed app catalog sync (`CatalogWatcher` + resume staleness fingerprint) and isolated rasterized bitmap icons.

---

## Module Layout

| Package / Path | Responsibility |
| --- | --- |
| `app/src/main/java/com/keithxc/floatingball/core/` | `LauncherConfig` persistent preferences (haptics, orb enabled/edge/Y-fraction/tucked). |
| `app/src/main/java/com/keithxc/floatingball/orb/` | `OrbOverlayService`, `OverlayWindowHost`, `OrbView`, `RadialFanLayout`, `RadialFanOverlay`, `ControlPanelOverlay`, `CapsuleSliderView`, `CircleIconView`, `OrbIconPainter`, `OrbStatusReader`, `RecentAppsTracker`, `FloatingBallAccessibilityService`, `BootReceiver`. |
| `app/src/main/java/com/keithxc/floatingball/home/` | `LauncherHomeActivity`, `AlphabetWaveBar`, `Spring1D`, `AppIndex`, `AppCatalogLoader`, `CatalogWatcher`, `UsageStatsReader`, `LauncherStore`, `FrequencyTint`, `WeatherClient`, `DeviceStatusReader`, `XiaoheShuangpin`. |
| `app/src/main/java/com/keithxc/floatingball/ui/` | `SettingsActivity` standalone permissions & orb/launcher dashboard. |
| `app/src/test/java/com/keithxc/floatingball/` | Host-only JUnit 4 unit test suites & 10k-app search benchmark (106 tests). |
| `scripts/` | Pure-SDK build (`aapt2`/`javac`/`d8`/`zipalign`/`apksigner`), JVM test runner, manifest/APK verifier. |

---

## Minimal Permission Inventory

| Permission | Purpose | Survives Reboot |
| --- | --- | --- |
| `SYSTEM_ALERT_WINDOW` | Fallback overlay window when Accessibility overlay is not active | Yes |
| `BIND_ACCESSIBILITY_SERVICE` | Real-time foreground package tracking (no content retrieval), `TYPE_ACCESSIBILITY_OVERLAY`, and native global actions (Screenshot, Back, Notifications, Quick Settings, Recents, Lock) | Yes (OS auto-binds) |
| `WRITE_SETTINGS` | Live Screen Brightness slider and Auto-Rotate toggle | Yes |
| `PACKAGE_USAGE_STATS` | Real frequent apps, row heatmap depth, and cold-start recent-app seeding | Yes |
| `FOREGROUND_SERVICE` / `FOREGROUND_SERVICE_SPECIAL_USE` | Keeps persistent orb service alive cleanly on Android 14+ | Yes |
| `RECEIVE_BOOT_COMPLETED` | Auto-restarts `OrbOverlayService` after reboot or package update | Yes |
| `POST_NOTIFICATIONS` | Low-priority ongoing status notification for foreground service | Yes |
| `VIBRATE` | Linear haptic feedback for wave scrubber and radial fan detents | Install-time |
| `INTERNET` / `ACCESS_NETWORK_STATE` | Key-free Open-Meteo weather fetch and orb network status dots | Install-time |

---

## Build, Test & Deploy

Requires JDK 11+ and an Android SDK with `build-tools`, `platforms` (API 35+), and `platform-tools` (`ANDROID_HOME` / `ANDROID_SDK_ROOT`, or auto-detected via `scripts/build-env.sh`). No Gradle or Android Studio is required.

```bash
cd android

# 1. Run host-only JVM unit tests (106 tests, including 10k-app search benchmark)
./scripts/test-jvm.sh

# 2. Build signed debug APK (outputs outside checkout via build-env.sh)
./scripts/build-and-run.sh

# 3. Verify APK v3 signature, zipalign, and strict manifest/permission inventory
./scripts/verify-apk.sh /path/to/floatingball-android-0.2.0-debug.apk

# 4. Build, install to connected USB device, grant persistent permissions (safely appending
#    to existing accessibility services), and set FloatingBall as default Home
./scripts/build-and-run.sh --deploy --set-home
```
