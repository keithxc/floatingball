#pragma once

#include "uiicons.h"
#include <QCheckBox>
#include <QColor>
#include <QFont>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>

namespace UiKit {

// Shared visual tokens used across macOS, Linux, and Windows floating panels so
// self-drawn QPainter chrome never drifts across native OS QStyle implementations.
namespace DesignTokens {
inline QColor focusRing() { return QColor(124, 200, 255, 220); }
inline QColor accentSky() { return QColor(QStringLiteral("#7cc8ff")); }
inline QColor accentTeal() { return QColor(QStringLiteral("#5eead4")); }
inline QColor accentAmber() { return QColor(QStringLiteral("#fbbf24")); }
inline QColor inkPrimary() { return QColor(QStringLiteral("#f2f6fc")); }
inline QColor inkMuted() { return QColor(QStringLiteral("#cbd5e1")); }
QFont monospaceFont(QFont::Weight weight = QFont::Bold, int pixelSize = 0);
} // namespace DesignTokens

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

// Smooth capsule transient status pill laid out at the bottom of a card.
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

// QCheckBox that paints a crisp vector checkmark inside QSS-styled indicators on all OSes.
class CrispCheckBox final : public QCheckBox
{
public:
    using QCheckBox::QCheckBox;

protected:
    void paintEvent(QPaintEvent *e) override;
};

} // namespace UiKit
