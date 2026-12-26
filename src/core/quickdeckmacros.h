#pragma once

#include "desktopactions.h"
#include <QJsonArray>
#include <QString>
#include <functional>

class QWidget;

namespace QuickDeckMacros {

// Strict profile and storage schema validation. An empty collection is valid.
bool validate(const QJsonArray &macros);

// Dispatch is deliberately separate from the editor. Call only in response to
// an explicit run gesture; the callbacks are resolved against the current target.
using Action = std::function<DesktopActions::Outcome()>;
struct Actions {
    Action back;
    Action forward;
    Action nextTab;
    Action copy;
};
DesktopActions::Outcome run(const QJsonArray &macros, int index, const Actions &actions);

// The menu reloads saved macros each time it opens, including after a profile import.
QWidget *createWidget(QWidget *parent);

} // namespace QuickDeckMacros
