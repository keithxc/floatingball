#include "floatingball.h"
#include "desktopactions.h"
#include <QCursor>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QLineF>
#include <QMouseEvent>
#include <QPinchGesture>
#include <QTimer>
#include <QWheelEvent>

bool FloatingBall::event(QEvent *ev)
{
    if (ev->type() == QEvent::ScreenChangeInternal) scheduleScreenAdaptation();
    if (ev->type() == QEvent::TouchBegin || ev->type() == QEvent::TouchUpdate ||
        ev->type() == QEvent::TouchEnd || ev->type() == QEvent::TouchCancel) {
        return handleTouchEvent(static_cast<QTouchEvent *>(ev));
    }
    if (ev->type() == QEvent::Gesture) {
        return gestureEvent(static_cast<QGestureEvent *>(ev));
    }
    return QWidget::event(ev);
}

QPointF FloatingBall::pointerGlobalPos(const QPointF &localPos, const QPointF &eventGlobalPos) const
{
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland")))
        return QPointF(pos()) + localPos;
    return eventGlobalPos;
}

bool FloatingBall::handleTouchEvent(QTouchEvent *event)
{
    const auto points = event->points();
    if (event->type() == QEvent::TouchCancel) {
        cancelPointerInteraction();
        return true;
    }

    if (points.size() >= 2 &&
        (m_gestureMode == GestureCrosshairAim || m_gestureMode == GestureCrosshairRect ||
         m_gestureMode == GestureFlickFan)) {
        cancelPointerInteraction();
        DesktopActions::showToast(QStringLiteral("已取消准星选择"), geometry().center());
        return true;
    }

    if (event->type() == QEvent::TouchBegin) {
        if (points.size() >= 2) {
            m_holdTimer->stop();
            m_gestureMode = GestureIdle;
            m_isPinching = true;
            m_activeTouchId = -1;
            const QPointF p0 = pointerGlobalPos(points.at(0).position(), points.at(0).globalPosition());
            const QPointF p1 = pointerGlobalPos(points.at(1).position(), points.at(1).globalPosition());
            m_initialPinchDistance = QLineF(p0, p1).length();
            m_initialPinchSize = QSizeF(size());
            refreshBallOpacity();
            return true;
        }
        if (points.size() == 1) {
            m_isPinching = false;
            m_activeTouchId = points.first().id();
            beginPointerInteraction(
                pointerGlobalPos(points.first().position(), points.first().globalPosition()),
                Qt::NoModifier);
            return true;
        }
    }

    if (event->type() == QEvent::TouchUpdate) {
        if (points.size() >= 2 && m_isPinching && m_initialPinchDistance > 0) {
            const QPointF p0 = pointerGlobalPos(points.at(0).position(), points.at(0).globalPosition());
            const QPointF p1 = pointerGlobalPos(points.at(1).position(), points.at(1).globalPosition());
            const qreal d = QLineF(p0, p1).length();
            if (d > 0) {
                const qreal scale = d / m_initialPinchDistance;
                const QPointF mid = (p0 + p1) * 0.5;
                updateBallGeometry(m_initialPinchSize * scale, mid, true, false);
            }
            return true;
        }
        for (const auto &pt : points) {
            if (pt.id() == m_activeTouchId) {
                updatePointerInteraction(pointerGlobalPos(pt.position(), pt.globalPosition()));
                return true;
            }
        }
    }

    if (event->type() == QEvent::TouchEnd) {
        if (m_isPinching) {
            m_isPinching = false;
            snapToEdge(true);
            savePreferences();
            refreshBallOpacity();
            return true;
        }
        for (const auto &pt : points) {
            if (pt.id() == m_activeTouchId) {
                m_activeTouchId = -1;
                endPointerInteraction(pointerGlobalPos(pt.position(), pt.globalPosition()));
                return true;
            }
        }
        m_activeTouchId = -1;
        endPointerInteraction(m_lastGlobalPos);
        return true;
    }
    return true;
}

bool FloatingBall::gestureEvent(QGestureEvent *event)
{
    if (QPinchGesture *pinch = qobject_cast<QPinchGesture *>(event->gesture(Qt::PinchGesture))) {
        m_isPinching = pinch->state() != Qt::GestureFinished && pinch->state() != Qt::GestureCanceled;
        refreshBallOpacity();
        if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged) {
            const qreal factor = pinch->totalScaleFactor();
            if (factor > 0) updateBallGeometry(QSizeF(size()) * factor, QPointF(), false, false);
        }
    }
    return true;
}

void FloatingBall::enterEvent(QEnterEvent *event)
{
    Q_UNUSED(event);
    // Only auto-expand on passive mouse hover if tucked due to idle auto-hide;
    // when tucked intentionally (fullscreen video/game or manual bezel push), stay
    // unobtrusive as a slim capsule until clicked or pulled!
    if (m_edgeTucked && !m_manualTucked && !m_fullscreenTucked) {
        expandFromEdge();
    }
    m_pointerInside = true;
    refreshSystemAudioState();
    refreshBallOpacity();
    update();
}

void FloatingBall::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    m_pointerInside = false;
    refreshBallOpacity();
    update();
}

void FloatingBall::mousePressEvent(QMouseEvent *event)
{
    const QPointF gPos = pointerGlobalPos(event->position(), event->globalPosition());
    if (event->button() == Qt::RightButton) {
        if (m_gestureMode != GestureIdle) {
            cancelPointerInteraction();
            return;
        }
        showContextMenu(gPos.toPoint());
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        expandFromEdge();
        closeFan(true);
        m_gestureMode = GestureMoveBall;
        m_dragOffset = gPos - QPointF(pos());
        setCursor(Qt::ClosedHandCursor);
        refreshBallOpacity();
        return;
    }
    if (event->button() == Qt::LeftButton) {
        beginPointerInteraction(gPos, event->modifiers());
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FloatingBall::mouseMoveEvent(QMouseEvent *event)
{
    if (m_gestureMode != GestureIdle && (event->buttons() & (Qt::LeftButton | Qt::MiddleButton))) {
        updatePointerInteraction(pointerGlobalPos(event->position(), event->globalPosition()));
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FloatingBall::mouseReleaseEvent(QMouseEvent *event)
{
    if ((event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) &&
        m_gestureMode != GestureIdle) {
        endPointerInteraction(pointerGlobalPos(event->position(), event->globalPosition()));
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void FloatingBall::wheelEvent(QWheelEvent *event)
{
    if (m_orbitVisible && event->angleDelta().y() != 0) {
        const int next = qBound(kMinRingCount, m_ringCount + (event->angleDelta().y() > 0 ? 1 : -1), kMaxRingCount);
        if (next != m_ringCount) {
            setRingCount(next);
            DesktopActions::showToast(QStringLiteral("外围悬浮层数：%1 层").arg(next), anchorCenterGlobal().toPoint());
        }
        event->accept();
        return;
    }
    expandFromEdge();
    closeFan(true);
    const int delta = event->angleDelta().y() > 0 ? 8 : -8;
    updateBallGeometry(QSizeF(width() + delta, height() + delta), QPointF(), false, true);
    animateBallOpacity(m_activeOpacity, 120);
    refreshBallOpacity();
    savePreferences();
    event->accept();
}
