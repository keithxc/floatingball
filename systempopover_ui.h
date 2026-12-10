#pragma once

#include "uiicons.h"
#include <QColor>

class IosToggleSwitch;
class QLabel;
class QLayout;
class QScrollArea;
class QToolButton;
class QVBoxLayout;
class QWidget;

namespace SystemPopoverUi {
QToolButton *makeHeaderButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                            const QColor &ink, const QString &tip);
QWidget *makeIosSwitchCard(QWidget *parent, const QString &label, IosToggleSwitch **outToggle,
                           const QColor &onColor = QColor(QStringLiteral("#34c759")));
void clearLayout(QLayout *layout);
void repolish(QWidget *w);
QScrollArea *makeTouchScrollArea(QWidget *parent, QVBoxLayout **outInnerLayout);
void attachTouchScroll(QLayout *innerLayout, QWidget *row);
void styleCircleBadge(QLabel *badge, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                      int size = 34, const QColor &rimColor = QColor(255, 255, 255, 26));
void styleCircleOrbBtn(QToolButton *btn, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                       bool active, int size = 30);
QString elideText(const QString &text, int maxChars);
} // namespace SystemPopoverUi
