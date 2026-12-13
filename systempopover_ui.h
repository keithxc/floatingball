#pragma once

#include "uiicons.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include <QColor>
#include <QFont>
#include <QPushButton>
#include <functional>

class IosToggleSwitch;
class QLabel;
class QLayout;
class QScrollArea;
class QToolButton;
class QVBoxLayout;
class QWidget;

namespace SystemPopoverUi {
// Content is painted by child widgets; native QPushButton hints only measure text().
class LayoutButton final : public QPushButton
{
public:
    explicit LayoutButton(QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
};

QToolButton *makeHeaderButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                              const QColor &ink, const QString &tip);
QToolButton *makeDockButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                            const QColor &ink, const QString &label, const QString &tip);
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
