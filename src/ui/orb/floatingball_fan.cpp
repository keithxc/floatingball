#include "floatingball.h"
#include "panelbackdrop.h"
#include "motionpreferences.h"
#include <QEasingCurve>
#include <QSignalBlocker>
#include <QTimer>

QList<QRectF> FloatingBall::orbitSlotGlobalRects() const
{
    return m_fanOverlay ? m_fanOverlay->slotGlobalRects() : QList<QRectF>{};
}

QList<QRectF> FloatingBall::allOrbitSlotGlobalRects() const
{
    return m_fanOverlay ? m_fanOverlay->allSlotGlobalRects() : QList<QRectF>{};
}

void FloatingBall::animateFanTo(bool open)
{
    m_orbitVisible = open;
    if (MotionPreferences::reduced()) {
        if (m_orbitAnimation) m_orbitAnimation->stop();
        m_orbitProgress = open ? 1.0 : 0.0;
        if (m_fanOverlay) {
            m_fanOverlay->syncProgress(m_orbitProgress);
            if (!open && (m_fanOverlay->overlayMode() == RadialFanOverlay::TapFanMode ||
                          m_fanOverlay->overlayMode() == RadialFanOverlay::FlickFanMode))
                m_fanOverlay->dismissOverlay(true);
        }
        refreshBallOpacity();
        update();
        return;
    }
    if (!m_orbitAnimation) {
        m_orbitAnimation = new QVariantAnimation(this);
        connect(m_orbitAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_orbitProgress = v.toReal();
            if (m_fanOverlay) m_fanOverlay->syncProgress(m_orbitProgress);
            update();
        });
        connect(m_orbitAnimation, &QVariantAnimation::finished, this, [this] {
            if (!m_orbitVisible && m_fanOverlay &&
                (m_fanOverlay->overlayMode() == RadialFanOverlay::TapFanMode ||
                 m_fanOverlay->overlayMode() == RadialFanOverlay::FlickFanMode)) {
                m_fanOverlay->dismissOverlay(true);
            }
            refreshBallOpacity();
        });
    }
    m_orbitAnimation->stop();
    const qreal target = open ? 1.0 : 0.0;
    const QSignalBlocker b(m_orbitAnimation);
    m_orbitAnimation->setStartValue(m_orbitProgress);
    m_orbitAnimation->setEndValue(target);
    m_orbitAnimation->setDuration(qMax(70, qRound(qAbs(target - m_orbitProgress) * (open ? 175 : 130))));
    m_orbitAnimation->setEasingCurve(open ? QEasingCurve::OutBack : QEasingCurve::InCubic);
    m_orbitAnimation->setCurrentTime(0);
    m_orbitAnimation->start();
}

void FloatingBall::installOutsideDismissMonitor()
{
    if (m_outsideClickMonitor) return;
    QPointer<FloatingBall> self(this);
    m_outsideClickMonitor = PanelBackdrop::installGlobalPointerDownMonitor(this, [self](const QPoint &globalPos) {
        if (!self || !self->m_orbitVisible || self->m_menuOpen || self->m_settingsOpen) return;
        if (!self->m_fanOverlay || self->m_fanOverlay->overlayMode() != RadialFanOverlay::TapFanMode) return;
        if (self->m_fanOpenedTimer.isValid() && self->m_fanOpenedTimer.elapsed() < 140) return;
        if (self->geometry().adjusted(-6, -6, 6, 6).contains(globalPos)) return;
        if (self->m_fanOverlay->hitSlotAtGlobal(globalPos, false) >= 0) return;
        self->closeFan(false);
    });
}

void FloatingBall::removeOutsideDismissMonitor()
{
    if (!m_outsideClickMonitor) return;
    PanelBackdrop::removeGlobalPointerDownMonitor(m_outsideClickMonitor);
    m_outsideClickMonitor = nullptr;
}

void FloatingBall::openTapFan()
{
    expandFromEdge();
    refreshSystemAudioState();
    if (m_orbitVisible && m_fanOverlay->overlayMode() == RadialFanOverlay::TapFanMode) {
        closeFan(false);
        return;
    }
    closeOtherFans(this);
    m_fanOpenedTimer.restart();
    m_fanOverlay->openTapFan();
    animateFanTo(true);
    installOutsideDismissMonitor();
    raise();
    refreshBallOpacity();
}

void FloatingBall::closeFan(bool immediate)
{
    m_orbitVisible = false;
    removeOutsideDismissMonitor();
    if (immediate) {
        if (m_orbitAnimation) m_orbitAnimation->stop();
        m_orbitProgress = 0.0;
        if (m_fanOverlay) m_fanOverlay->dismissOverlay(true);
        update();
        refreshBallOpacity();
    } else {
        animateFanTo(false);
    }
}

void FloatingBall::startCrosshairDwell(const QPointF &globalPos)
{
    m_crosshairDwellOrigin = globalPos;
    m_dwellProgress = 0.0;
    m_dwellAnimation->stop();
    m_dwellAnimation->setCurrentTime(0);
    m_dwellAnimation->start();
}

void FloatingBall::stopCrosshairDwell()
{
    m_dwellAnimation->stop();
    m_dwellProgress = 0.0;
}

void FloatingBall::animateBallOpacity(qreal target, int duration)
{
    m_opacityAnimation->stop();
    if (MotionPreferences::reduced()) {
        m_ballOpacity = target;
        update();
        return;
    }
    if (qAbs(m_ballOpacity - target) < 0.001) return;
    const QSignalBlocker blocker(m_opacityAnimation);
    m_opacityAnimation->setStartValue(m_ballOpacity);
    m_opacityAnimation->setEndValue(target);
    m_opacityAnimation->setDuration(duration);
    m_opacityAnimation->setCurrentTime(0);
    m_opacityAnimation->start();
}

void FloatingBall::refreshBallOpacity()
{
    if (m_pointerInside || m_gestureMode != GestureIdle || m_isPinching || m_orbitVisible || m_menuOpen) {
        m_idleTimer->stop();
        const qreal target = (m_gestureMode != GestureIdle || m_isPinching) ? 0.96 : m_activeOpacity;
        animateBallOpacity(target, 110);
    } else if (!m_idleTimer->isActive()) {
        m_idleTimer->start();
    }
}
