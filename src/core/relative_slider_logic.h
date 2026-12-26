#pragma once

#include <algorithm>
#include <cmath>

// Axis coordinates are logical pixels. Both widget adapters use this Qt-free
// gesture state; perpendicular movement never participates in the threshold.
class RelativeSliderLogic
{
public:
    struct Mapping {
        int minimum;
        int maximum;
        double start; // Axis coordinate of the low end of the physical track.
        double span;
        bool reversed; // Values increase towards decreasing axis coordinates.
    };
    struct Result {
        bool hasValue = false;
        bool tapped = false;
        int value = 0;
    };

    static constexpr double dragThreshold = 5.0;

    void press(double axis, int currentValue)
    {
        m_pressed = true;
        m_dragging = false;
        m_pressAxis = m_anchorAxis = axis;
        m_pressStartValue = currentValue;
    }

    Result move(double axis, const Mapping &mapping)
    {
        if (!m_pressed || !std::isfinite(axis)) return {};
        if (!m_dragging) {
            if (std::abs(axis - m_pressAxis) < dragThreshold) return {};
            // Anchor at this event, even when it overshoots 5px. The crossing
            // itself must not change the value. The value remains based on press.
            m_dragging = true;
            m_anchorAxis = axis;
            return {};
        }
        if (!valid(mapping)) return {};
        const double delta = (axis - m_anchorAxis) / mapping.span
            * (double(mapping.maximum) - mapping.minimum)
            * (mapping.reversed ? -1.0 : 1.0);
        return {true, false, rounded(m_pressStartValue + delta, mapping)};
    }

    Result release(double axis, const Mapping &mapping)
    {
        if (!m_pressed) return {};
        Result result;
        // Release ends a drag without introducing movement. A release-only
        // threshold crossing is neither a value edit nor a tap.
        if (!m_dragging && std::isfinite(axis)
            && std::abs(axis - m_pressAxis) < dragThreshold) {
            result.tapped = true;
            if (valid(mapping)) {
                double fraction = std::clamp((axis - mapping.start) / mapping.span, 0.0, 1.0);
                if (mapping.reversed) fraction = 1.0 - fraction;
                result.hasValue = true;
                result.value = rounded(mapping.minimum
                    + fraction * (double(mapping.maximum) - mapping.minimum), mapping);
            }
        }
        cancel();
        return result;
    }

    void cancel() { m_pressed = m_dragging = false; }
    bool pressed() const { return m_pressed; }
    bool dragging() const { return m_dragging; }

private:
    static bool valid(const Mapping &mapping)
    {
        return mapping.maximum >= mapping.minimum && mapping.span > 0.0
            && std::isfinite(mapping.span) && std::isfinite(mapping.start);
    }
    static int rounded(double value, const Mapping &mapping)
    {
        return int(std::round(std::clamp(value, double(mapping.minimum), double(mapping.maximum))));
    }

    bool m_pressed = false;
    bool m_dragging = false;
    double m_pressAxis = 0.0;
    double m_anchorAxis = 0.0;
    int m_pressStartValue = 0;
};
