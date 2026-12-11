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

## Run the regression gate

Configure with `-DFLOATINGBALL_BUILD_TESTS=ON`, build, then run
`ctest --test-dir <build> --output-on-failure -R adaptive`.
The surface tests run the production dialogs and panels with the app's
catalogs for English, Simplified and Traditional Chinese, Japanese, Korean and
German. Each locale runs at 100%, 125% and 150% application font size and at
widths of 360 and 600 logical pixels. Separate offscreen processes exercise
device pixel ratios 1, 1.5 and 2. The 108 combinations each paint 13 panel
states and check text rectangles, ancestor clipping, scroll reachability and siblings.
The primitive tests exercise live changes, geometry and overflow actions.
