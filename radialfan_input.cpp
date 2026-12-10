#include "floatingball.h"
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QTimer>
#include <QWheelEvent>

QPointF RadialFanOverlay::pointerGlobalPos(const QPointF &localPos, const QPointF &eventGlobalPos) const
{
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland")))
        return QPointF(geometry().topLeft()) + localPos;
    return eventGlobalPos;
}

bool RadialFanOverlay::event(QEvent *ev)
{
    // Safety net on Wayland: if compositor routes touch updates/ends to RadialFanOverlay
    // while m_owner is in FlickFan/Crosshair, forward straight to m_owner so drags never stall!
    if (m_mode != TapFanMode && m_mode != HiddenMode && m_owner &&
        (ev->type() == QEvent::TouchUpdate || ev->type() == QEvent::TouchEnd)) {
        auto *te = static_cast<QTouchEvent *>(ev);
        if (!te->points().isEmpty()) {
            const auto &pt = te->points().first();
            const QPointF globalPt = pointerGlobalPos(pt.position(), pt.globalPosition());
            if (ev->type() == QEvent::TouchUpdate) m_owner->updatePointerInteraction(globalPt);
            else m_owner->endPointerInteraction(globalPt);
            return true;
        }
    }

    if (m_mode == TapFanMode &&
        (ev->type() == QEvent::TouchBegin || ev->type() == QEvent::TouchUpdate ||
         ev->type() == QEvent::TouchEnd)) {
        auto *te = static_cast<QTouchEvent *>(ev);
        if (!te->points().isEmpty()) {
            const auto &pt = te->points().first();
            const QPointF globalPt = pointerGlobalPos(pt.position(), pt.globalPosition());
            const int slot = hitSlotAtGlobal(globalPt, false);
            const qreal distFromBall = QLineF(m_ballCenterGlobal, globalPt).length();
            if (ev->type() == QEvent::TouchBegin) {
                if (slot < 0 && distFromBall > m_outermostRadius + 28.0) {
                    emit dismissedByUser();
                    return true;
                }
                m_tapPressGlobal = globalPt;
                m_tapDragged = false;
                m_highlightedSlot = slot;
                updateHitMask();
                update();
            } else if (ev->type() == QEvent::TouchUpdate) {
                if (QLineF(globalPt, m_tapPressGlobal).length() >= 8.0) m_tapDragged = true;
                handleContinuousDragAt(globalPt);
                const int refreshedSlot = hitSlotAtGlobal(globalPt, true);
                if (refreshedSlot != m_highlightedSlot) {
                    m_highlightedSlot = refreshedSlot;
                    updateHitMask();
                    update();
                }
            } else if (ev->type() == QEvent::TouchEnd) {
                if (m_trayDwellTimer) m_trayDwellTimer->stop();
                const int target = m_tapDragged ? hitSlotAtGlobal(globalPt, true)
                                                : (slot >= 0 ? slot : m_highlightedSlot);
                m_highlightedSlot = -1;
                m_tapDragged = false;
                if (target >= 0) emit slotTapped(target);
                else emit dismissedByUser();
            }
            return true;
        }
    }
    return QWidget::event(ev);
}

void RadialFanOverlay::mouseMoveEvent(QMouseEvent *event)
{
    if (m_mode != TapFanMode && m_mode != HiddenMode && m_owner &&
        (event->buttons() & (Qt::LeftButton | Qt::MiddleButton))) {
        m_owner->updatePointerInteraction(pointerGlobalPos(event->position(), event->globalPosition()));
        event->accept();
        return;
    }
    if (m_mode == TapFanMode) {
        const QPointF globalPt = pointerGlobalPos(event->position(), event->globalPosition());
        if (event->buttons() & Qt::LeftButton) {
            if (QLineF(globalPt, m_tapPressGlobal).length() >= 8.0) m_tapDragged = true;
            handleContinuousDragAt(globalPt);
            const int next = hitSlotAtGlobal(globalPt, true);
            if (next != m_highlightedSlot) {
                m_highlightedSlot = next;
                updateHitMask();
                update();
            }
            return;
        }
        // Pure hover (button NOT held): highlight cleanly with ZERO auto-branch flicker!
        const int next = hitSlotAtGlobal(globalPt, false);
        if (next != m_highlightedSlot) {
            m_highlightedSlot = next;
            setCursor(next >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
            updateHitMask();
            update();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void RadialFanOverlay::mousePressEvent(QMouseEvent *event)
{
    if (m_mode == TapFanMode) {
        const QPointF globalPt = pointerGlobalPos(event->position(), event->globalPosition());
        const int slot = hitSlotAtGlobal(globalPt, false);
        const qreal distFromBall = QLineF(m_ballCenterGlobal, globalPt).length();
        if (slot < 0 && (event->button() != Qt::LeftButton || distFromBall > m_outermostRadius + 28.0)) {
            emit dismissedByUser();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton && slot >= 0) {
            emit slotContextMenuRequested(slot, globalPt.toPoint());
            event->accept();
            return;
        }
        if (event->button() == Qt::MiddleButton && slot >= 0 && slot < m_slots.size() &&
            (m_slots[slot].kind == RadialSlotItem::AppSlot ||
             m_slots[slot].kind == RadialSlotItem::NotificationSlot)) {
            m_pressedTapSlot = slot;
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            m_tapPressGlobal = globalPt;
            m_tapDragged = false;
            m_pressedTapSlot = slot;
            m_highlightedSlot = m_pressedTapSlot;
            updateHitMask();
            update();
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void RadialFanOverlay::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_mode != TapFanMode && m_mode != HiddenMode && m_owner &&
        (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)) {
        m_owner->endPointerInteraction(pointerGlobalPos(event->position(), event->globalPosition()));
        event->accept();
        return;
    }
    if (m_mode == TapFanMode && event->button() == Qt::MiddleButton) {
        const QPointF globalPt = pointerGlobalPos(event->position(), event->globalPosition());
        const int slot = hitSlotAtGlobal(globalPt, false);
        m_pressedTapSlot = -1;
        if (slot >= 0 && slot < m_slots.size() &&
            (m_slots[slot].kind == RadialSlotItem::AppSlot ||
             m_slots[slot].kind == RadialSlotItem::NotificationSlot)) {
            emit slotMiddleClicked(slot);
        }
        event->accept();
        return;
    }
    if (m_mode == TapFanMode && event->button() == Qt::LeftButton) {
        if (m_trayDwellTimer) m_trayDwellTimer->stop();
        const QPointF globalPt = pointerGlobalPos(event->position(), event->globalPosition());
        const int slot = m_tapDragged ? hitSlotAtGlobal(globalPt, true) : hitSlotAtGlobal(globalPt, false);
        m_highlightedSlot = -1;
        m_pressedTapSlot = -1;
        m_tapDragged = false;
        updateHitMask();
        update();
        if (slot >= 0) emit slotTapped(slot);
        else emit dismissedByUser();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void RadialFanOverlay::wheelEvent(QWheelEvent *event)
{
    if (m_mode == TapFanMode && event->angleDelta().y() != 0) {
        emit ringCountStepRequested(event->angleDelta().y() > 0 ? 1 : -1);
        event->accept();
        return;
    }
    QWidget::wheelEvent(event);
}

void RadialFanOverlay::leaveEvent(QEvent *event)
{
    if (m_mode == TapFanMode && m_highlightedSlot >= 0) {
#ifdef Q_OS_MACOS
        // Updating setMask() on Cocoa refreshes NSTrackingArea and can emit a
        // synthetic Leave while the pointer is still squarely over a slot.
        if (hitSlotAtGlobal(QCursor::pos(), false) >= 0) {
            QWidget::leaveEvent(event);
            return;
        }
#endif
        m_highlightedSlot = -1;
        updateHitMask();
        update();
    }
    QWidget::leaveEvent(event);
}

void RadialFanOverlay::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        emit dismissedByUser();
        return;
    }
    QWidget::keyPressEvent(event);
}
