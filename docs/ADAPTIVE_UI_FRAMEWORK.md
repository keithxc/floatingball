# Adaptive Qt Widgets layouts

Copy `adaptive_ui.{h,cpp}`, `adaptive_overflow_bar.cpp` and
`adaptive_flow_layout.{h,cpp}` into a Qt 6.8+ Widgets target. FloatingBall builds
these files as C++20. They have no dependency on the app, its translations or a
particular platform style.

## Size controls from the text they paint

```cpp
#include "adaptive_ui.h"

AdaptiveUi::fitButton(saveButton);
AdaptiveUi::fitComboBox(themePicker);
AdaptiveUi::configureWrapLabel(instructions, 2);
AdaptiveUi::configureElidedDataLabel(networkName, ssid);
```

Call the helpers after setting the widget's text, icons and style. A binding
owned by the widget responds to font, language, style and screen/DPR changes.
The widget helpers measure against the paint device. They use font ascent,
descent and the ink bounds of mixed Latin, accented, Chinese and Hangul glyphs,
then round to logical pixels. `minControlHeight(font, extraPad)` provides the
same baseline for custom controls using the default font device.

* `fitButton` reserves space for the caption, indicator, icon placement and
  style chrome. Keep touch-target minimums where a control needs them.
* `fitComboBox` considers every option and its icon and updates when the model
  changes. The binding caches the widest option between model or font changes.
* `configureWrapLabel` uses QLabel's native painting and height-for-width.
  Qt's line-break rules determine its minimum width, including unbreakable
  words and CJK line breaks. The requested line count guides the preferred
  width. The label can grow to display the complete caption.
* `configureElidedDataLabel` fits unbounded data such as an SSID or track name
  into one line. Pass the original value at every update. The tooltip and
  accessible name retain it when the displayed value ends in an ellipsis.
  Custom painters and item delegates can call
  `elidedDataText(metrics, fullText, availableWidth)` with their paint-device
  metrics and provide the full value through the model's tooltip and accessibility roles.

## Fit actions into the available width

```cpp
#include "adaptive_flow_layout.h"

auto *presets = new AdaptiveUi::AdaptiveFlowLayout(presetHost, 6);
presets->addWidget(readingPreset);
presets->addWidget(workPreset);

auto *tools = new AdaptiveUi::AdaptiveOverflowBar(header, tr("More actions"));
tools->addButton(settings, 10);
tools->addButton(refresh, 5);
tools->addButton(clearHistory, 0);
headerLayout->addWidget(tools);
```

The flow layout measures and places rows with the same height-for-width
calculation. The overflow bar keeps higher-priority actions visible and uses
insertion order for ties. Menu entries invoke the original button and follow
its enabled and checked state. Supply an accessible name for icon actions.
Use `setButtonVisible(button, visible)` to change participation, including for
an action currently represented by a menu entry.

Apply these layouts to the whole chain of containers. Give wrapped labels
a usable column or their own row. For a short screen, place growing content
in a vertically scrolling viewport and size it to the viewport width.
An action wider than the entire available row needs another presentation,
such as a menu entry. Custom-painted text needs its own measured text area.
Keep unbounded data and translated command captions distinct at their setters.

## Coverage and recorded measurements

The [surface audit](../tests/adaptive-ui-guard-test.cpp) constructs production
Settings, Control Center, Clipboard, Quick Deck and Launcher widgets with the
application's actual translation catalogs. It verifies that representative
widgets receive the requested application font metrics and displayed translations.

| Dimension | Values | Count |
| --- | --- | --- |
| App language | English, Simplified Chinese, Traditional Chinese, Japanese, Korean, German | 6 |
| Application font scale | 100%, 125%, 150% | 3 |
| Width in logical pixels | 360, 600 | 2 |
| Device pixel ratio, separate offscreen processes | 1, 1.5, 2 | 3 |
| Total configurations | 6 × 3 × 2 × 3 | **108** |

Each configuration paints **21 panel states**. The 13 original states cover
Settings, the seven Control Center pages, Hotspot editing, the Wi-Fi password
prompt, Clipboard, Quick Deck and Launcher. Eight additional visits exercise
Settings and Control Center with a current, recommended, critical or ignored
release. The idle state uses an empty cache. Each available-update badge opens
the production Settings dialog. The audit checks the localized release notice,
the critical action and which actions appear in the overflow menu.
Together the 108 configurations cover **2,268 panel visits**.

The expanded macOS arm64 audit passed all 108 configurations. It checked 50,994 accessible controls and recorded 102,528 focus visits. Each test process prints its per-DPR totals.

| DPR | Recorded checks |
| --- | ---: |
| 1 | 929,726 |
| 1.5 | 929,726 |
| 2 | 930,797 |
| **Total** | **2,790,249** |

The [audit implementation](../tests/adaptive-ui-audit.cpp) uses paint-device
font metrics and actual style/delegate text rectangles, including mixed-script
ink bounds, wrapping and line heights. It checks ancestor rectangles/masks,
sibling overlap, reachability through scroll viewports and nonempty offscreen
painting at the requested width. It inspects scroll content without scrolling
it into view to hide a layout problem. Elided data must retain its full identity
in tooltips/accessibility. Production clipboard delegates and custom slider
badges are included. Fixtures check for backend processes/network replies and
hardware-write signals/timers rather than activating real system actions.

The keyboard audit queries the production Qt accessibility interfaces for each visible control, checks names, descriptions and roles, and sends Tab and Shift+Tab through the focusable controls. Each process reports its accessible-control and keyboard-visit counts alongside geometry failures. The separate panel keyboard test exercises activation, text entry and dismissal.

## Drag geometry audit

The separate [mixed-DPI tests](../tests/multiscreen-test.cpp) enter production
touch handlers using registered synthetic QScreens through a
[test-only QPA fixture](../tests/multiscreen-fixture.cpp). The mixed-DPI suite reports its geometry results separately from the adaptive UI matrix.

| Synthetic output | Native rectangle (x, y, width, height) | DPR | Qt logical rectangle |
| --- | --- | --- | --- |
| Left | (-2400, -1600, 1920, 1080) | 1 | (-2400, -1600, 1920, 1080) |
| Retina | (0, -1600, 2560, 1600) | 2 | (0, -1600, 1280, 800) |
| Fractional right | (2000, -1400, 1536, 960) | 1.5 | (2000, -1400, 1024, 640) |

Origins remain in Qt's virtual desktop coordinate system; physical sizes and
reserved work areas are scaled by Qt. Screen/event/window coordinates must not
be multiplied by DPR again. The production
[geometry helpers](../screengeometry_p.h) compute screen-size adaptation as
`clamp(min(logicalWidth / 1280, logicalHeight / 800), 0.6, 1.0)`, bound the
orb diameter to the work area, and reduce docking padding when space is small.

The audit covers all four edges and corners, root/drilled fan hit testing,
24 fixture windows, virtual-desktop gaps, independent replicas, unrelated touch
IDs, removal during a drag, reconnect, a 64×64 transient work area, and manual
capsule preservation. The adjacent-seam case temporarily places a 1024×640
logical 1× screen beside the 2× screen, producing 64/80 logical-pixel orb
diameters. It checks 13 pointer positions per sweep, three sweeps per drop
direction and two drop directions: **78 updates**, followed by docking checks.
It also checks that the native window's screen follows handoff and that reverse
handoff restores size without cumulative scaling drift.

In [production dragging](../floatingball_screens.cpp), single-ball mode follows
the screen under the pointer, retains the last usable screen through a gap,
rescales the finger-relative offset with the diameter and clamps the full orb
to the available work area. Thus the center is constrained near a bezel.
Per-screen replicas remain pinned to their assigned displays. An active drag
is reapplied during screen adaptation rather than snapped prematurely.
Physical mixed-DPI touchscreen and live Windows tests remain pending.

## Run the regression gate

Configure with `-DFLOATINGBALL_BUILD_TESTS=ON`
and an external build directory, build, then run
`ctest --test-dir <build> --output-on-failure -R adaptive`.
The three surface processes each run 36 language/font/width combinations at
their assigned DPR. The primitive tests exercise live changes, geometry and
overflow actions. Mixed-DPI layout/topology tests are separate:
`ctest --test-dir <build> --output-on-failure -R mixed-dpi`.

See [README](../README.md) for capture configuration and platform boundaries,
[CHANGELOG](../CHANGELOG.md) for candidate scope and
[TODO](../TODO.md) for outstanding release/runtime acceptance.
