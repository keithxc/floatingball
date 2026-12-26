#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <functional>

class QWidget;

// One controller per surface. install() never activates a window; begin() is
// the explicit keyboard-mode opt-in for otherwise non-activating touch panels.
namespace PanelKeyboard {
void install(QWidget *panel, std::function<void()> dismiss = {});
void begin(QWidget *panel, QWidget *initial = nullptr);
void refresh(QWidget *panel);
QList<QWidget *> focusOrder(QWidget *panel);
void setActivation(QWidget *control, std::function<void()> activate);
bool active(QWidget *panel);
}
