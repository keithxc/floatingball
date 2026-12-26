#pragma once

#include "uiicons.h"
#include "relative_slider_logic.h"

#include <QColor>
#include <QWidget>
#include <functional>

// Internal controls shared by the control-center page translation units.
// Keep their original class names and QWidget identity (no new Q_OBJECT).
class CapsuleSlider final : public QWidget
{
public:
    CapsuleSlider(FloatingIcons::Icon icon, const QColor &fillColor,
                  const QColor &emptyIconColor, QWidget *parent = nullptr);
    void setRange(int minVal, int maxVal);
    void setValue(int val);
    int value() const;
    int minimum() const { return m_min; }
    int maximum() const { return m_max; }
    void setUserValue(int value);
    void activateIcon();
    void setIcon(FloatingIcons::Icon icon);
    void setBadgeText(const QString &text);
    QString badgeText() const { return m_badgeText; }
    QFont badgeFont() const;
    QRectF badgeRect() const;
    void setMutedAppearance(bool muted);
    std::function<void(int)> onValueChanged;
    std::function<void()> onIconTapped;

protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    RelativeSliderLogic::Mapping sliderMapping() const;
    void updateBadgeMinimum();
    int m_min = 0;
    int m_max = 100;
    int m_value = 50;
    bool m_muted = false;
    bool m_dragging = false;
    bool m_pressedIconZone = false;
    RelativeSliderLogic m_gesture;
    FloatingIcons::Icon m_icon;
    QColor m_fillColor;
    QColor m_emptyIconColor;
    QString m_badgeText;
};

class IosToggleSwitch final : public QWidget
{
public:
    explicit IosToggleSwitch(QWidget *parent = nullptr);
    void setChecked(bool checked);
    bool isChecked() const;
    void toggle();
    void setOnColor(const QColor &color);
    std::function<void()> onToggled;

protected:
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    bool m_checked = false;
    QColor m_onColor{QStringLiteral("#34c759")};
};

// Registers value/action interfaces for the two custom-painted controls.
void installSystemPopoverAccessibility();
