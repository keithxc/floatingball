#pragma once

#include "uiicons.h"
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

// Mathematically smooth anti-aliased circular icon button (no QSS border-radius kinks).
class SmoothCircleButton final : public QToolButton
{
public:
    explicit SmoothCircleButton(QWidget *parent = nullptr);
    void setCircleColors(const QColor &bg, const QColor &border,
                         const QColor &hoverBg, const QColor &hoverBorder);
    void setVectorIcon(FloatingIcons::Icon icon, const QColor &ink, int px);
    void setSupportsUnread(bool enabled);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    QColor m_bg{255, 255, 255, 11};
    QColor m_border{255, 255, 255, 24};
    QColor m_hoverBg{255, 255, 255, 24};
    QColor m_hoverBorder{255, 255, 255, 48};
    bool m_hasVectorIcon = false;
    FloatingIcons::Icon m_icon = FloatingIcons::Orb;
    QColor m_iconInk{QStringLiteral("#e2e8f0")};
    int m_iconPx = 16;
    bool m_supportsUnread = false;
};

// Mathematically smooth anti-aliased capsule pill button (power pill, back pill).
class SmoothPillButton final : public QToolButton
{
public:
    explicit SmoothPillButton(QWidget *parent = nullptr);
    void setVectorIcon(FloatingIcons::Icon icon, const QColor &ink, int px);
    void setAccentAware(bool enabled);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    bool m_hasVectorIcon = false;
    FloatingIcons::Icon m_icon = FloatingIcons::ChevronLeft;
    QColor m_iconInk{QStringLiteral("#f2f6fc")};
    int m_iconPx = 15;
    bool m_accentAware = false;
};

// Mathematically smooth anti-aliased circular icon badge (DND moon, media art badge).
class SmoothCircleBadge final : public QLabel
{
public:
    explicit SmoothCircleBadge(QWidget *parent = nullptr);
    void setCircleVisual(FloatingIcons::Icon icon, const QColor &bg,
                         const QColor &fg, const QColor &rim, int iconPx);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    bool m_hasVectorIcon = false;
    FloatingIcons::Icon m_icon = FloatingIcons::Moon;
    QColor m_bg{255, 255, 255, 12};
    QColor m_fg{QStringLiteral("#cbd5e1")};
    QColor m_rim{255, 255, 255, 26};
    int m_iconPx = 14;
};

// Smooth capsule transient status pill laid out at the bottom of the Control Center card.
class SmoothStatusPill final : public QLabel
{
public:
    explicit SmoothStatusPill(QWidget *parent = nullptr);
    void setErrorTone(bool isError);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    bool m_error = false;
};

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
