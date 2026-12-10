#include "floatingball.h"
#include "applauncher.h"
#include "clipboardbubble.h"
#include "quickdeck.h"
#include "systempopover.h"
#include <QCursor>
#include <QGuiApplication>
#include <QLineF>
#include <QTimer>
#include <cmath>

namespace {
struct BezelGestureMetrics {
    qreal outFromPress = 0.0;
    qreal tanFromPress = 0.0;
    qreal outFromCenter = 0.0;
    qreal tanFromCenter = 0.0;
    qreal distToBezel = 1e6;
    qreal stepOutward = 0.0;
    qreal stepTangential = 0.0;
};

BezelGestureMetrics computeBezelMetrics(const FloatingBall *ball,
                                        QScreen *assignedScreen,
                                        const QRect &fallbackBounds,
                                        int dockSide,
                                        const QPointF &pressGlobalPos,
                                        const QPointF &prevGlobalPos,
                                        const QPointF &globalPos)
{
    BezelGestureMetrics m;
    const QPointF dPress = globalPos - pressGlobalPos;
    const QPointF dCenter = globalPos - ball->anchorCenterGlobal();
    const QPointF step = globalPos - prevGlobalPos;
    QScreen *scr = (assignedScreen && QGuiApplication::screens().contains(assignedScreen))
        ? assignedScreen
        : QGuiApplication::screenAt(ball->anchorCenterGlobal().toPoint());
    if (!scr) scr = ball->screen();
    const QRect bounds = scr ? scr->availableGeometry()
                             : (fallbackBounds.isEmpty() ? QRect(0, 0, 1920, 1080) : fallbackBounds);
    if (dockSide == FloatingBall::DockRight) {
        m.outFromPress = dPress.x(); m.tanFromPress = qAbs(dPress.y());
        m.outFromCenter = dCenter.x(); m.tanFromCenter = qAbs(dCenter.y());
        m.distToBezel = bounds.right() - globalPos.x();
        m.stepOutward = step.x(); m.stepTangential = qAbs(step.y());
    } else if (dockSide == FloatingBall::DockLeft) {
        m.outFromPress = -dPress.x(); m.tanFromPress = qAbs(dPress.y());
        m.outFromCenter = -dCenter.x(); m.tanFromCenter = qAbs(dCenter.y());
        m.distToBezel = globalPos.x() - bounds.left();
        m.stepOutward = -step.x(); m.stepTangential = qAbs(step.y());
    } else if (dockSide == FloatingBall::DockTop) {
        m.outFromPress = -dPress.y(); m.tanFromPress = qAbs(dPress.x());
        m.outFromCenter = -dCenter.y(); m.tanFromCenter = qAbs(dCenter.x());
        m.distToBezel = globalPos.y() - bounds.top();
        m.stepOutward = -step.y(); m.stepTangential = qAbs(step.x());
    } else if (dockSide == FloatingBall::DockBottom) {
        m.outFromPress = dPress.y(); m.tanFromPress = qAbs(dPress.x());
        m.outFromCenter = dCenter.y(); m.tanFromCenter = qAbs(dCenter.x());
        m.distToBezel = bounds.bottom() - globalPos.y();
        m.stepOutward = step.y(); m.stepTangential = qAbs(step.x());
    }
    return m;
}
} // namespace

void FloatingBall::beginPointerInteraction(const QPointF &globalPos, Qt::KeyboardModifiers modifiers)
{
    FloatingBall *primary = m_primaryPeer ? m_primaryPeer.data() : this;
    m_dismissedPanelOnPress = false;
    if (primary) {
        if (primary->m_systemPopover && primary->m_systemPopover->isVisible()) {
            primary->m_systemPopover->hide();
            m_dismissedPanelOnPress = true;
        }
        if (primary->m_appLauncher && primary->m_appLauncher->isVisible()) {
            primary->m_appLauncher->hide();
            m_dismissedPanelOnPress = true;
        }
        if (primary->m_quickDeck && primary->m_quickDeck->isVisible()) {
            primary->m_quickDeck->hide();
            m_dismissedPanelOnPress = true;
        }
        if (primary->m_clipboardBubble && primary->m_clipboardBubble->isVisible()) {
            primary->m_clipboardBubble->hide();
            m_dismissedPanelOnPress = true;
        }
    }

    m_startedInteractionTucked = m_edgeTucked;
    if (m_edgeTucked && !m_manualTucked && !m_fullscreenTucked) {
        expandFromEdge();
        m_startedInteractionTucked = false;
    }
    if (m_geometryAnimation && m_geometryAnimation->state() == QAbstractAnimation::Running)
        m_geometryAnimation->stop();

    m_pressGlobalPos = globalPos;
    m_lastGlobalPos = globalPos;
    m_recentOutwardStep = 0.0;
    m_outwardStroke = 0.0;
    m_outwardStrokeTan = 0.0;
    m_outwardMoveTimer.invalidate();
    m_bezelTuckArmed = false;
    m_idleTimer->stop();

    if (modifiers & (Qt::AltModifier | Qt::ControlModifier | Qt::MetaModifier)) {
        m_manualTucked = false;
        expandFromEdge();
        closeFan(true);
        m_gestureMode = GestureMoveBall;
        m_dragOffset = globalPos - QPointF(pos());
        setCursor(Qt::ClosedHandCursor);
        refreshBallOpacity();
        return;
    }

    m_gestureMode = GesturePressed;
    m_holdTimer->start();
    refreshBallOpacity();
    update();
}

void FloatingBall::updatePointerInteraction(const QPointF &globalPos)
{
    const QPointF prevGlobalPos = m_lastGlobalPos;
    m_lastGlobalPos = globalPos;

    if (m_gestureMode == GesturePressed) {
        const QPointF delta = globalPos - m_pressGlobalPos;
        const qreal dist = std::hypot(delta.x(), delta.y());
        if (dist >= 6.0) m_holdTimer->stop();

        if (!m_edgeTucked && m_dockSide != DockFree && dist >= 3.0) {
            const BezelGestureMetrics bm = computeBezelMetrics(this, m_assignedScreen.data(), m_screenBounds,
                                                               m_dockSide, m_pressGlobalPos, prevGlobalPos, globalPos);
            // Smooth direct push toward the docked screen bezel -> instant Edge Capsule morph!
            // Also handles clicks near the outer rim where only a few px of bezel runway remain.
            const bool pushedToBezel =
                (bm.outFromPress >= 7.0 && bm.outFromPress >= bm.tanFromPress * 0.72) ||
                (bm.outFromPress >= 3.0 && bm.distToBezel <= 6.0 && bm.outFromPress >= bm.tanFromPress * 0.5);
            if (pushedToBezel) {
                m_holdTimer->stop();
                m_gestureMode = GestureIdle;
                m_bezelTuckArmed = false;
                tuckToEdgeCapsule(true, true);
                return;
            }
            // User is clearly nudging outward toward the bezel (not inward) -> wait for 7px/bezel
            // instead of prematurely hijacking into GestureFlickFan!
            if (bm.outFromPress > 2.0 && bm.outFromPress >= bm.tanFromPress * 0.65) {
                return;
            }
        }

        if (dist >= 10.0) {
            m_holdTimer->stop();
            // Inward pull (even starting from the tucked Edge Capsule!) -> restore circle & open FlickFan!
            if (m_edgeTucked) {
                m_manualTucked = false;
                expandFromEdge();
                m_startedInteractionTucked = false;
            }
            closeOtherFans(this);
            m_gestureMode = GestureFlickFan;
            m_bezelTuckArmed = false;
            m_recentOutwardStep = 0.0;
            m_outwardStroke = 0.0;
            m_outwardStrokeTan = 0.0;
            m_outwardMoveTimer.invalidate();
            m_orbitVisible = true;
            m_orbitProgress = 1.0;
            m_fanOverlay->syncProgress(1.0);
            m_fanOverlay->openFlickFan(globalPos);
            raise();
            update();
        }
        return;
    }

    if (m_gestureMode == GestureMoveBall) {
        QPoint target = (globalPos - m_dragOffset).toPoint();
        if (m_multiScreenEnabled && m_assignedScreen && QGuiApplication::screens().size() > 1) {
            const QRect b = m_assignedScreen->availableGeometry();
            target.setX(qBound(b.left(), target.x(), qMax(b.left(), b.right() - width() + 1)));
            target.setY(qBound(b.top(), target.y(), qMax(b.top(), b.bottom() - height() + 1)));
        }
        move(target);
        return;
    }

    if (m_gestureMode == GestureFlickFan) {
        if (!m_fanOverlay->isDrilled() && m_dockSide != DockFree) {
            const BezelGestureMetrics bm = computeBezelMetrics(this, m_assignedScreen.data(), m_screenBounds,
                                                               m_dockSide, m_pressGlobalPos, prevGlobalPos, globalPos);
            if (m_outwardMoveTimer.isValid() && m_outwardMoveTimer.elapsed() > 160) {
                m_outwardStroke = 0.0;
                m_outwardStrokeTan = 0.0;
                m_recentOutwardStep = 0.0;
            }
            if (bm.stepOutward > 0.5) {
                m_outwardStroke += bm.stepOutward;
                m_outwardStrokeTan += bm.stepTangential;
                m_outwardMoveTimer.restart();
            } else if (bm.stepOutward < -1.5) {
                m_outwardStroke = 0.0;
                m_outwardStrokeTan = 0.0;
            }
            m_recentOutwardStep = m_recentOutwardStep * 0.45 + bm.stepOutward * 0.55;

            const qreal ballD = qMax(width(), height());
            const qreal tanLimit = qMax(ballD * 3.0, m_fanOverlay->fanOuterRadius() + 40.0);
            // Use direct orb hit (not wide ±34° magnetic sector cone) so flinging into the screen
            // bezel near top/bottom fan angles is never stolen by the top/bottom Ring 0 sector!
            const int directSlot = m_bezelTuckArmed ? -1 : m_fanOverlay->hitSlotAtGlobal(globalPos, false);
            const bool outwardDominantStep = bm.stepOutward >= bm.stepTangential * 0.75;

            // Moving inward first (even exploring fan slots vertically/diagonally) and then pushing or
            // flinging outward toward the docked screen bezel smoothly folds the fan and arms Edge Capsule!
            // Calm or even fast return strictly to ball center (outFromCenter <= 0) never false-triggers.
            const bool inBezelZone = (directSlot < 0) && (bm.tanFromCenter <= tanLimit) &&
                ((bm.distToBezel <= 14.0 && (bm.outFromCenter >= 2.0 || m_outwardStroke >= 14.0)) ||
                 (bm.outFromCenter >= 3.0 && bm.distToBezel <= ballD * 0.85 &&
                  ((outwardDominantStep && (bm.stepOutward >= 4.5 || m_recentOutwardStep >= 4.5)) ||
                   (m_outwardStroke >= 16.0 && m_outwardStroke >= m_outwardStrokeTan * 1.15))));

            if (inBezelZone) {
                if (!m_bezelTuckArmed) {
                    m_bezelTuckArmed = true;
                    m_orbitVisible = false;
                    m_fanOverlay->dismissOverlay(true);
                    update();
                }
                return;
            }
            if (m_bezelTuckArmed) {
                // Pulling back inward disarms capsule tuck and smoothly restores FlickFan
                if (bm.distToBezel > 24.0 && bm.outFromCenter < -4.0) {
                    m_bezelTuckArmed = false;
                    m_orbitVisible = true;
                    m_orbitProgress = 1.0;
                    m_fanOverlay->syncProgress(1.0);
                    m_fanOverlay->openFlickFan(globalPos);
                    raise();
                    update();
                } else {
                    return;
                }
            }
        }

        const qreal distFromBall = QLineF(anchorCenterGlobal(), globalPos).length();
        // Pull past the outermost active ring at Root -> seamless fooView Crosshair handoff!
        // Never steal continuous drags when drilled inside a branch ring!
        if (!m_fanOverlay->isDrilled() && m_crosshairPullEnabled &&
            distFromBall > m_fanOverlay->fanOuterRadius() + 50.0) {
            m_gestureMode = GestureCrosshairAim;
            m_orbitVisible = false;
            startCrosshairDwell(globalPos);
            m_fanOverlay->enterCrosshairAim(globalPos, m_dwellProgress);
            setCursor(Qt::CrossCursor);
            update();
            return;
        }
        m_fanOverlay->handleContinuousDragAt(globalPos);
        const int slot = m_fanOverlay->hitSlotAtGlobal(globalPos, true);
        m_fanOverlay->updateFinger(globalPos, slot);
        return;
    }

    if (m_gestureMode == GestureCrosshairAim) {
        const qreal distFromBall = QLineF(anchorCenterGlobal(), globalPos).length();
        if (distFromBall <= m_fanOverlay->fanOuterRadius() + 24.0) {
            stopCrosshairDwell();
            m_gestureMode = GestureFlickFan;
            m_orbitVisible = true;
            unsetCursor();
            m_fanOverlay->openFlickFan(globalPos);
            raise();
            update();
            return;
        }
        if (QLineF(globalPos, m_crosshairDwellOrigin).length() > 7.0) {
            startCrosshairDwell(globalPos);
        }
        m_fanOverlay->updateFinger(globalPos, -1, m_dwellProgress);
        return;
    }

    if (m_gestureMode == GestureCrosshairRect) {
        m_fanOverlay->updateCrosshairRect(m_crosshairAnchorGlobal, globalPos);
    }
}

void FloatingBall::endPointerInteraction(const QPointF &globalPos)
{
    m_holdTimer->stop();
    stopCrosshairDwell();
    unsetCursor();

    const GestureMode finishedMode = m_gestureMode;
    m_gestureMode = GestureIdle;

    if (finishedMode == GesturePressed) {
        if (m_dismissedPanelOnPress) {
            m_dismissedPanelOnPress = false;
            refreshBallOpacity();
            update();
            return;
        }
        if (m_startedInteractionTucked && m_edgeTucked) {
            // Clicking / tapping the tucked Edge Capsule restores the Primary Round Ball!
            m_manualTucked = false;
            expandFromEdge();
            refreshBallOpacity();
            return;
        }
        openTapFan();
        return;
    }

    if (finishedMode == GestureMoveBall) {
        snapToEdge(true);
        savePreferences();
        refreshBallOpacity();
        update();
        return;
    }

    if (finishedMode == GestureFlickFan) {
        const int directReleaseSlot = m_bezelTuckArmed ? -1 : m_fanOverlay->hitSlotAtGlobal(globalPos, false);
        if (!m_bezelTuckArmed && directReleaseSlot < 0 && !m_fanOverlay->isDrilled() && m_dockSide != DockFree) {
            const BezelGestureMetrics bm = computeBezelMetrics(this, m_assignedScreen.data(), m_screenBounds,
                                                               m_dockSide, m_pressGlobalPos, m_lastGlobalPos, globalPos);
            const qreal ballD = qMax(width(), height());
            const qreal tanLimit = qMax(ballD * 3.0, m_fanOverlay->fanOuterRadius() + 40.0);
            const bool recentOutward = !m_outwardMoveTimer.isValid() || m_outwardMoveTimer.elapsed() <= 160;
            const bool outwardDominantStep = bm.stepOutward >= bm.stepTangential * 0.75;
            const bool releasedAtBezel = (bm.tanFromCenter <= tanLimit) &&
                ((bm.distToBezel <= 14.0 && (bm.outFromCenter >= 2.0 || m_outwardStroke >= 14.0)) ||
                 (recentOutward && bm.outFromCenter >= 3.0 && bm.distToBezel <= ballD * 0.85 &&
                  ((outwardDominantStep && (bm.stepOutward >= 4.5 || m_recentOutwardStep >= 4.5)) ||
                   (m_outwardStroke >= 16.0 && m_outwardStroke >= m_outwardStrokeTan * 1.15))));
            if (releasedAtBezel) {
                m_bezelTuckArmed = true;
            }
        }
        if (m_bezelTuckArmed && m_dockSide != DockFree) {
            m_bezelTuckArmed = false;
            m_outwardStroke = 0.0;
            m_outwardStrokeTan = 0.0;
            m_outwardMoveTimer.invalidate();
            closeFan(true);
            tuckToEdgeCapsule(true, true);
            refreshBallOpacity();
            return;
        }
        m_bezelTuckArmed = false;
        m_outwardStroke = 0.0;
        m_outwardStrokeTan = 0.0;
        m_outwardMoveTimer.invalidate();
        const int slot = m_fanOverlay->hitSlotAtGlobal(globalPos, true);
        const auto slotsData = m_fanOverlay->slotsData();
        const bool valid = (slot >= 0 && slot < slotsData.size());
        const RadialSlotItem chosen = valid ? slotsData[slot] : RadialSlotItem{};
        if (valid && !chosen.drillKey.isEmpty()) {
            QString title = chosen.shortLabel;
            title.remove(QStringLiteral(" ›")).remove(QStringLiteral("›"));
            m_orbitVisible = true;
            m_orbitProgress = 1.0;
            m_fanOpenedTimer.restart();
            m_fanOverlay->openTapFan();
            m_fanOverlay->syncProgress(1.0);
            m_fanOverlay->drillInto(chosen.drillKey, title.trimmed(), chosen.accentColor, chosen.centerGlobal);
            installOutsideDismissMonitor();
            raise();
            refreshBallOpacity();
            update();
            return;
        }
        const bool isControlNode = valid && (chosen.kind == RadialSlotItem::BackSlot ||
                                             chosen.kind == RadialSlotItem::CenterSlot);
        closeFan(true);
        refreshBallOpacity();
        update();
        if (valid && !isControlNode) executeSlotItem(chosen);
        return;
    }

    if (finishedMode == GestureCrosshairAim) {
        closeFan(true);
        refreshBallOpacity();
        update();
        captureRegion();
        return;
    }

    if (finishedMode == GestureCrosshairRect) {
        const QRect cropRect = QRectF(m_crosshairAnchorGlobal, globalPos).normalized().toAlignedRect();
        closeFan(true);
        refreshBallOpacity();
        update();
        if (cropRect.width() >= 8 && cropRect.height() >= 8) {
            captureRegion();
        }
        return;
    }

    refreshBallOpacity();
    update();
}

void FloatingBall::cancelPointerInteraction()
{
    m_holdTimer->stop();
    stopCrosshairDwell();
    unsetCursor();
    m_gestureMode = GestureIdle;
    m_bezelTuckArmed = false;
    m_recentOutwardStep = 0.0;
    m_outwardStroke = 0.0;
    m_outwardStrokeTan = 0.0;
    m_outwardMoveTimer.invalidate();
    m_activeTouchId = -1;
    m_isPinching = false;
    closeFan(true);
    refreshBallOpacity();
    update();
}
