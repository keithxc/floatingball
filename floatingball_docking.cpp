#include "floatingball.h"
#include "screengeometry_p.h"
#include "motionpreferences.h"
#include <QGuiApplication>
#include <QMoveEvent>
#include <QPainterPath>
#include <QRegion>
#include <QResizeEvent>

QPointF FloatingBall::anchorCenterGlobal() const
{
    if (m_edgeTucked && !m_expandedDockGeometry.isEmpty())
        return QRectF(m_expandedDockGeometry).center();
    return QRectF(geometry()).center();
}

void FloatingBall::updateBallGeometry(const QSizeF &size, const QPointF &anchorGlobalPos,
                                      bool keepAnchor, bool animate)
{
    expandFromEdge();
    const int diameter = qBound(qRound(kMinDiameter * m_screenScale),
                                qRound(qMin(size.width(), size.height())),
                                qRound(kMaxDiameter * m_screenScale));
    m_preferredDiameter = diameter / m_screenScale;
    const QSize targetSize(diameter, diameter);

    QPoint targetPos = pos();
    if (keepAnchor) {
        targetPos = QPoint(qRound(anchorGlobalPos.x()) - targetSize.width() / 2,
                           qRound(anchorGlobalPos.y()) - targetSize.height() / 2);
    } else {
        const QPoint center = geometry().center();
        targetPos = QPoint(center.x() - targetSize.width() / 2,
                           center.y() - targetSize.height() / 2);
    }
    applyGeometry(QRect(targetPos, targetSize), animate);
    if (m_dockSide != 0) snapToEdge(false);
}

void FloatingBall::applyGeometry(const QRect &targetGeometry, bool animate)
{
    if (targetGeometry.isEmpty()) return;
    if (m_geometryAnimation && m_geometryAnimation->state() == QAbstractAnimation::Running)
        m_geometryAnimation->stop();

    if (animate && !MotionPreferences::reduced() && targetGeometry != geometry()) {
        m_geometryAnimation->setStartValue(geometry());
        m_geometryAnimation->setEndValue(targetGeometry);
        m_geometryAnimation->start();
        return;
    }
    setGeometry(targetGeometry);
    updateBallMask();
}

void FloatingBall::snapToEdge(bool animate)
{
    if (!m_snapEnabled || m_edgeTucked) {
        if (!m_snapEnabled) m_dockSide = DockFree;
        return;
    }
    QScreen *display = placementScreen();
    if (!display) return;
    const QRect bounds = display->availableGeometry();
    const int d = qMax(width(), height());
    const QPoint center = geometry().center();

    // Snap to whichever of the 4 screen edges (Top / Bottom / Left / Right) is closest!
    const int dLeft = qAbs(center.x() - bounds.left());
    const int dRight = qAbs(bounds.right() - center.x());
    const int dTop = qAbs(center.y() - bounds.top());
    const int dBottom = qAbs(bounds.bottom() - center.y());
    const int minDist = qMin(qMin(dLeft, dRight), qMin(dTop, dBottom));

    QRect targetRect;
    if (minDist == dTop) {
        m_dockSide = DockTop;
        const auto span = ScreenGeometry::span(bounds.left(), bounds.width(), d);
        const int minX = span.first, maxX = span.second;
        const int clampedX = qBound(minX, x(), maxX);
        m_verticalFraction = (maxX > minX) ? double(clampedX - minX) / double(maxX - minX) : 0.85;
        targetRect = QRect(clampedX, bounds.top(), d, d);
    } else if (minDist == dBottom) {
        m_dockSide = DockBottom;
        const auto span = ScreenGeometry::span(bounds.left(), bounds.width(), d);
        const int minX = span.first, maxX = span.second;
        const int clampedX = qBound(minX, x(), maxX);
        m_verticalFraction = (maxX > minX) ? double(clampedX - minX) / double(maxX - minX) : 0.50;
        targetRect = QRect(clampedX, bounds.bottom() - d + 1, d, d);
    } else if (minDist == dLeft) {
        m_dockSide = DockLeft;
        const auto span = ScreenGeometry::span(bounds.top(), bounds.height(), d);
        const int minY = span.first, maxY = span.second;
        const int clampedY = qBound(minY, y(), maxY);
        m_verticalFraction = (maxY > minY) ? double(clampedY - minY) / double(maxY - minY) : 0.58;
        targetRect = QRect(bounds.left(), clampedY, d, d);
    } else {
        m_dockSide = DockRight;
        const auto span = ScreenGeometry::span(bounds.top(), bounds.height(), d);
        const int minY = span.first, maxY = span.second;
        const int clampedY = qBound(minY, y(), maxY);
        m_verticalFraction = (maxY > minY) ? double(clampedY - minY) / double(maxY - minY) : 0.58;
        targetRect = QRect(bounds.right() - d + 1, clampedY, d, d);
    }

    m_screenBounds = bounds;
    m_expandedDockGeometry = targetRect;
    applyGeometry(targetRect, animate);
    refreshAttentionBearings();
}

void FloatingBall::tuckToEdgeCapsule(bool manual, bool animate)
{
    if (m_dockSide == DockFree) return;
    closeFan(true);
    if (manual) m_manualTucked = true;

    if (!m_edgeTucked) {
        m_expandedDockGeometry = geometry();
    }
    m_edgeTucked = true;

    const QRect bounds = m_screenBounds.isEmpty()
        ? (screen() ? screen()->availableGeometry() : QRect(0, 0, 1920, 1080))
        : m_screenBounds;
    const int d = qMax(m_expandedDockGeometry.width(), m_expandedDockGeometry.height());
    // Supplement Edge Capsule morph: slim vertical capsule on Left/Right edges (~26x84),
    // slim horizontal capsule on Top/Bottom edges (~84x26).
    const bool horizontal = m_dockSide == DockTop || m_dockSide == DockBottom;
    const int capThick = qMin(qBound(24, qRound(d * 0.44), 30),
                              horizontal ? bounds.height() : bounds.width());
    const int capLen = qMin(qBound(74, qRound(d * 1.38), 102),
                            horizontal ? bounds.width() : bounds.height());

    QRect target;
    if (m_dockSide == DockTop) {
        const int cx = m_expandedDockGeometry.center().x();
        const int x = qBound(bounds.left() + 6, cx - capLen / 2, qMax(bounds.left() + 6, bounds.right() - capLen - 6));
        target = QRect(x, bounds.top(), capLen, capThick);
    } else if (m_dockSide == DockBottom) {
        const int cx = m_expandedDockGeometry.center().x();
        const int x = qBound(bounds.left() + 6, cx - capLen / 2, qMax(bounds.left() + 6, bounds.right() - capLen - 6));
        target = QRect(x, bounds.bottom() - capThick + 1, capLen, capThick);
    } else if (m_dockSide == DockLeft) {
        const int cy = m_expandedDockGeometry.center().y();
        const int y = qBound(bounds.top() + 6, cy - capLen / 2, qMax(bounds.top() + 6, bounds.bottom() - capLen - 6));
        target = QRect(bounds.left(), y, capThick, capLen);
    } else {
        const int cy = m_expandedDockGeometry.center().y();
        const int y = qBound(bounds.top() + 6, cy - capLen / 2, qMax(bounds.top() + 6, bounds.bottom() - capLen - 6));
        target = QRect(bounds.right() - capThick + 1, y, capThick, capLen);
    }

    target.moveTopLeft(ScreenGeometry::clamp(target.topLeft(), target.size(), bounds));
    applyGeometry(target, animate);
    update();
}

void FloatingBall::collapseToEdge()
{
    if (m_edgeTucked || !m_autoHideEnabled || m_dockSide == DockFree || m_orbitVisible || m_gestureMode != GestureIdle)
        return;
    tuckToEdgeCapsule(false, false);
}

void FloatingBall::expandFromEdge()
{
    if (!m_edgeTucked) return;
    m_edgeTucked = false;
    applyGeometry(m_expandedDockGeometry, false);
    update();
}

void FloatingBall::updateBallMask()
{
    if (width() != height() || m_edgeTucked) {
        const qreal r = qMin(width(), height()) * 0.5;
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()), r, r);
        const QRegion reg(path.toFillPolygon().toPolygon());
        setMask(reg.isEmpty() ? QRegion(rect()) : reg);
    } else {
        setMask(QRegion(rect(), QRegion::Ellipse));
    }
}

void FloatingBall::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateBallMask();
    if (m_orbitVisible && m_fanOverlay) m_fanOverlay->syncProgress(m_orbitProgress);
}

void FloatingBall::moveEvent(QMoveEvent *event)
{
    QWidget::moveEvent(event);
    if (!m_adaptingScreen && !m_edgeTucked) {
        if (!(m_multiScreenEnabled && m_assignedScreen && QGuiApplication::screens().size() > 1)) {
            if (QScreen *display = QGuiApplication::screenAt(geometry().center())) {
                if (m_currentScreen != display) {
                    m_currentScreen = display;
                    m_screenBounds = display->availableGeometry();
                }
            }
        }
    }
    if (m_orbitVisible && m_fanOverlay) m_fanOverlay->syncProgress(m_orbitProgress);
}
