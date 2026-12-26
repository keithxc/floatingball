#pragma once

#include "relative_slider_logic.h"
#include <QSlider>

// Inherits native keyboard, wheel, focus, accessibility and slider signals.
// Only the left-button pointer gesture differs from QSlider.
class RelativeHorizontalSlider final : public QSlider
{
public:
    explicit RelativeHorizontalSlider(QWidget *parent);

protected:
    bool event(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    RelativeSliderLogic::Mapping mapping() const;
    RelativeSliderLogic m_gesture;
};
