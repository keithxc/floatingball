#pragma once

#include "uiicons.h"
#include "uikit_widgets.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include <QColor>
#include <QFont>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <functional>

class IosToggleSwitch;
class QLayout;
class QScrollArea;
class QVBoxLayout;
class QWidget;

namespace SystemPopoverUi {
using UiKit::LayoutButton;
using UiKit::SmoothCircleButton;
using UiKit::SmoothPillButton;
using UiKit::SmoothCircleBadge;
using UiKit::SmoothStatusPill;

QToolButton *makeHeaderButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                              const QColor &ink, const QString &tip);
void applyFontScale(QWidget *widget, qreal factor, QFont::Weight weight = QFont::Normal);
QWidget *makeIosSwitchCard(QWidget *parent, const QString &label, IosToggleSwitch **outToggle,
                           const QColor &onColor = QColor(QStringLiteral("#34c759")));
void clearLayout(QLayout *layout);
void repolish(QWidget *w);
QScrollArea *makeTouchScrollArea(QWidget *parent, QVBoxLayout **outInnerLayout);
void attachTouchScroll(QLayout *innerLayout, QWidget *row);
void styleCircleBadge(QLabel *badge, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                      int size = 34, const QColor &rimColor = QColor(255, 255, 255, 26));
void styleCircleOrbBtn(QToolButton *btn, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                       bool active, int size = 32);
QWidget *scrollablePage(QWidget *page, std::function<void()> onSwipeBack = {});
void fitPageControls(QWidget *page);
void setStatusText(QLabel *label, const QString &text);
void setDataButtonText(QAbstractButton *button, const QString &text);
} // namespace SystemPopoverUi
