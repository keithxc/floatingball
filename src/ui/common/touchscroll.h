#pragma once

#include "motionpreferences.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWidget>
#include <cmath>
#include <functional>

// Finger-locked 1:1 touch/drag vertical scrolling with smooth kinetic momentum
// AND axis-locked horizontal swipe detection across any QAbstractScrollArea
// (QScrollArea, QListWidget) or standalone swipe-back container widget.
// Uses window-local scenePosition() for Wayland LayerShellQt stability.
class TouchScrollController final : public QObject
{
public:
    explicit TouchScrollController(QAbstractScrollArea *area)
        : QObject(area), m_area(area), m_scrollAreaMode(true)
    {
        if (!area) return;
        if (QWidget *vp = area->viewport()) {
            vp->installEventFilter(this);
        }
        if (auto *sa = qobject_cast<QScrollArea *>(area)) {
            if (QWidget *w = sa->widget()) {
                w->installEventFilter(this);
            }
        }
    }

    explicit TouchScrollController(QWidget *swipeSurface)
        : QObject(swipeSurface)
    {
        if (swipeSurface) swipeSurface->installEventFilter(this);
    }

    void attachWidget(QWidget *child)
    {
        if (!child) return;
        child->installEventFilter(this);
    }

    void stopMomentum()
    {
        if (m_momentumAnim) {
            const QSignalBlocker blocker(m_momentumAnim);
            m_momentumAnim->stop();
        }
    }

    // Horizontal swipe callback:
    //   delta = +1 -> swiped RIGHT-to-LEFT (dx < 0, next tab / delete)
    //   delta = -1 -> swiped LEFT-to-RIGHT (dx > 0, prev tab / swipe back / pin)
    std::function<void(int delta)> onHorizontalSwipe;
    std::function<void()> onInteractionStart;

    static TouchScrollController *install(QAbstractScrollArea *area)
    {
        if (!area) return nullptr;
        for (QObject *child : area->children()) {
            if (child->objectName() == QLatin1String("floatingballTouchScroll")) {
                if (auto *existing = dynamic_cast<TouchScrollController *>(child))
                    return existing;
            }
        }
        auto *ctrl = new TouchScrollController(area);
        ctrl->setObjectName(QStringLiteral("floatingballTouchScroll"));
        return ctrl;
    }

    static TouchScrollController *installSwipeOnly(QWidget *surface, std::function<void(int)> callback)
    {
        if (!surface) return nullptr;
        auto *ctrl = new TouchScrollController(surface);
        ctrl->setObjectName(QStringLiteral("floatingballTouchSwipeOnly"));
        ctrl->onHorizontalSwipe = std::move(callback);
        return ctrl;
    }

protected:
    bool eventFilter(QObject *watched, QEvent *ev) override
    {
        auto *area = scrollArea();
        if (m_scrollAreaMode && !area) return false;
        QScrollBar *sb = area ? area->verticalScrollBar() : nullptr;

        switch (ev->type()) {
        case QEvent::MouseButtonPress: {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() != Qt::LeftButton) return false;
            stopMomentum();
            if (onInteractionStart) onInteractionStart();
            m_tracking = true;
            m_axis = AxisNone;
            m_pressPos = me->scenePosition();
            m_lastPos = m_pressPos;
            m_startScroll = sb ? sb->value() : 0;
            m_velocityY = 0.0;
            m_velocityX = 0.0;
            m_sampleTimer.restart();
            return false;
        }
        case QEvent::MouseMove: {
            if (!m_tracking) return false;
            auto *me = static_cast<QMouseEvent *>(ev);
            if (!(me->buttons() & Qt::LeftButton)) {
                m_tracking = false;
                m_axis = AxisNone;
                return false;
            }
            const QPointF cur = me->scenePosition();
            const qreal totalDx = cur.x() - m_pressPos.x();
            const qreal totalDy = cur.y() - m_pressPos.y();

            if (m_axis == AxisNone) {
                const qreal absX = std::abs(totalDx);
                const qreal absY = std::abs(totalDy);
                if (onHorizontalSwipe && absX >= 12.0 && absX > absY * 1.25) {
                    m_axis = AxisHorizontal;
                    if (auto *btn = qobject_cast<QAbstractButton *>(watched))
                        btn->setDown(false);
                    m_lastPos = cur;
                    m_sampleTimer.restart();
                } else if (sb && absY >= 9.0) {
                    m_axis = AxisVertical;
                    if (auto *btn = qobject_cast<QAbstractButton *>(watched))
                        btn->setDown(false);
                    m_lastPos = cur;
                    m_sampleTimer.restart();
                }
            }

            if (m_axis == AxisHorizontal) {
                const qreal dt = qMax<qreal>(1.0, m_sampleTimer.elapsed());
                const qreal stepDx = cur.x() - m_lastPos.x();
                m_velocityX = m_velocityX * 0.45 + (stepDx / dt) * 0.55;
                m_lastPos = cur;
                m_sampleTimer.restart();
                return true;
            }

            if (m_axis == AxisVertical && sb) {
                const qreal dt = qMax<qreal>(1.0, m_sampleTimer.elapsed());
                const qreal stepDy = cur.y() - m_lastPos.y();
                const qreal instantV = -stepDy / dt;
                m_velocityY = m_velocityY * 0.45 + instantV * 0.55;
                m_lastPos = cur;
                m_sampleTimer.restart();

                const double target = double(m_startScroll) - double(totalDy);
                if (std::isfinite(target)) {
                    const double bounded = qBound(double(sb->minimum()), std::round(target), double(sb->maximum()));
                    sb->setValue(static_cast<int>(bounded));
                }
                return true;
            }
            return false;
        }
        case QEvent::MouseButtonRelease: {
            if (!m_tracking) return false;
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() != Qt::LeftButton) return false;
            const Axis finishedAxis = m_axis;
            const qreal totalDx = me->scenePosition().x() - m_pressPos.x();
            m_tracking = false;
            m_axis = AxisNone;

            if (finishedAxis == AxisHorizontal) {
                if (auto *btn = qobject_cast<QAbstractButton *>(watched))
                    btn->setDown(false);
                const bool fastFlick = m_sampleTimer.isValid() && m_sampleTimer.elapsed() < 110 &&
                                       std::abs(totalDx) >= 24.0 && std::abs(m_velocityX) >= 0.30;
                if (onHorizontalSwipe && (std::abs(totalDx) >= 48.0 || fastFlick)) {
                    const auto callback = onHorizontalSwipe;
                    callback(totalDx < 0.0 ? 1 : -1);
                }
                return true;
            }

            if (finishedAxis == AxisVertical) {
                if (auto *btn = qobject_cast<QAbstractButton *>(watched))
                    btn->setDown(false);
                if (m_sampleTimer.isValid() && m_sampleTimer.elapsed() < 90 &&
                    std::abs(m_velocityY) > 0.14) {
                    startMomentum(m_velocityY);
                }
                return true;
            }
            return false;
        }
        case QEvent::Wheel: {
            if (!onHorizontalSwipe) return false;
            auto *we = static_cast<QWheelEvent *>(ev);
            const Qt::ScrollPhase phase = we->phase();
            if (phase == Qt::NoScrollPhase) {
                if (!m_wheelIdle.isValid() || m_wheelIdle.elapsed() > 180) {
                    m_wheelSwipeX = 0.0;
                    m_wheelSwipeFired = false;
                }
                m_wheelIdle.restart();
            }
            // macOS Magic Trackpad / laptop two-finger horizontal swipe gesture
            if (phase == Qt::ScrollBegin) {
                m_wheelSwipeX = 0.0;
                m_wheelSwipeFired = false;
                return false;
            }
            if (phase == Qt::ScrollEnd || phase == Qt::ScrollMomentum) {
                m_wheelSwipeX = 0.0;
                m_wheelSwipeFired = false;
                return false;
            }
            const QPoint pd = we->pixelDelta();
            const double absX = std::abs(double(pd.x()));
            const double absY = std::abs(double(pd.y()));
            if (!pd.isNull() && absX > absY * 1.35 && absX >= 2.0) {
                if (m_wheelSwipeFired) {
                    we->accept();
                    return true;
                }
                m_wheelSwipeX += pd.x();
                if (std::abs(m_wheelSwipeX) >= 48.0) {
                    const int delta = (m_wheelSwipeX < 0.0) ? 1 : -1;
                    m_wheelSwipeFired = true;
                    m_wheelSwipeX = 0.0;
                    const auto callback = onHorizontalSwipe;
                    callback(delta);
                }
                we->accept();
                return true;
            }
            return false;
        }
        default:
            return false;
        }
    }

private:
    friend class UxSecurityTest;
    enum Axis {
        AxisNone = 0,
        AxisVertical,
        AxisHorizontal
    };

    QAbstractScrollArea *scrollArea() const
    {
        // QWidget destroys children after the QAbstractScrollArea destructor has run.
        // Keep the guarded pointer untyped until its current dynamic type is checked.
        return qobject_cast<QAbstractScrollArea *>(m_area.data());
    }

    void startMomentum(qreal pxPerMs)
    {
        if (MotionPreferences::reduced()) return;
        auto *area = scrollArea();
        if (!area || !std::isfinite(pxPerMs)) return;
        QScrollBar *sb = area->verticalScrollBar();
        if (!sb || sb->maximum() <= sb->minimum()) return;

        const qreal clampedV = qBound(-3.2, pxPerMs, 3.2);
        const int delta = qRound(clampedV * 240.0);
        if (std::abs(delta) < 12) return;

        const int startVal = sb->value();
        const int endVal = static_cast<int>(qBound(qint64(sb->minimum()), qint64(startVal) + delta, qint64(sb->maximum())));
        if (endVal == startVal) return;

        if (!m_momentumAnim) {
            m_momentumAnim = new QVariantAnimation(this);
            m_momentumAnim->setEasingCurve(QEasingCurve::OutCubic);
            connect(m_momentumAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
                if (auto *area = scrollArea()) {
                    if (auto *sb = area->verticalScrollBar())
                        sb->setValue(v.toInt());
                }
            });
        }
        {
            const QSignalBlocker blocker(m_momentumAnim);
            m_momentumAnim->stop();
            m_momentumAnim->setStartValue(startVal);
            m_momentumAnim->setEndValue(endVal);
            m_momentumAnim->setDuration(qRound(qBound(180.0, std::abs(qint64(endVal) - startVal) * 0.9, 480.0)));
        }
        m_momentumAnim->start(); // May synchronously delete the controller; no access afterward.
    }

    QPointer<QObject> m_area;
    QVariantAnimation *m_momentumAnim = nullptr;
    QElapsedTimer m_sampleTimer;
    QElapsedTimer m_wheelIdle;
    QPointF m_pressPos;
    QPointF m_lastPos;
    int m_startScroll = 0;
    qreal m_velocityY = 0.0;
    qreal m_velocityX = 0.0;
    qreal m_wheelSwipeX = 0.0;
    bool m_wheelSwipeFired = false;
    bool m_tracking = false;
    bool m_scrollAreaMode = false;
    Axis m_axis = AxisNone;
};
