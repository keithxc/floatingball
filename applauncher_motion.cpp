#include "applauncher.h"
#include "floatingwindow.h"
#include "motionpreferences.h"
#include "panelbackdrop.h"

#include <QBoxLayout>
#include <QGuiApplication>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <cmath>

void AppLauncherPopover::applyDockEdge(AppLauncherWave::RailEdge dockEdge,
                                       AppLauncherWave::RailEdge railSide)
{
    m_dockEdge = dockEdge;
    // Always keep the A-Z wave rail vertical (Left or Right) so dragging along the rail
    // matches the vertical app list 1:1 with consistent upright chrome on all four edges.
    m_railSide = (railSide == AppLauncherWave::RailEdge::Left)
        ? AppLauncherWave::RailEdge::Left
        : AppLauncherWave::RailEdge::Right;
    if (!m_rootLayout || !m_listLayout || !m_gridScroll || !m_waveRail) return;

    m_waveRail->setRailEdge(m_railSide);

    m_listLayout->removeWidget(m_gridScroll);
    m_listLayout->removeWidget(m_waveRail);
    m_listLayout->setDirection(QBoxLayout::LeftToRight);
    if (m_railSide == AppLauncherWave::RailEdge::Left) {
        m_listLayout->addWidget(m_waveRail, 0);
        m_listLayout->addWidget(m_gridScroll, 1);
        m_listLayout->setContentsMargins(0, 0, 8, 0);
    } else {
        m_listLayout->addWidget(m_gridScroll, 1);
        m_listLayout->addWidget(m_waveRail, 0);
        m_listLayout->setContentsMargins(8, 0, 0, 0);
    }
}

void AppLauncherPopover::positionNear(const QPoint &anchorGlobal,
                                      std::optional<AppLauncherWave::RailEdge> preferredEdge)
{
    QScreen *screen = QGuiApplication::screenAt(anchorGlobal);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;

    setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
    const QRect b = screen->availableGeometry();
    const AppLauncherWave::RailEdge edge = preferredEdge.value_or(
        AppLauncherWave::nearestEdge(anchorGlobal, b));
    const AppLauncherWave::RailEdge railSide = (edge == AppLauncherWave::RailEdge::Left)
        ? AppLauncherWave::RailEdge::Left
        : ((edge == AppLauncherWave::RailEdge::Right)
               ? AppLauncherWave::RailEdge::Right
               : ((anchorGlobal.x() >= b.center().x())
                      ? AppLauncherWave::RailEdge::Right
                      : AppLauncherWave::RailEdge::Left));
    applyDockEdge(edge, railSide);

    const int targetW = qMin(qMax(444, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 31),
                             qMax(1, b.width() - 8));
    const int targetH = qMin(qMax(640, fontMetrics().height() * 37),
                             qMax(1, b.height() - 12));
    resize(targetW, targetH);

    // On Left/Right edges, dock flush to the side bezel.
    // On Top/Bottom edges, dock flush to the top/bottom bezel AND align the vertical A-Z wave rail
    // directly under anchorGlobal.x() so the thumb lands straight on the rail with zero horizontal reach.
    const int railCenterInWin = (m_railSide == AppLauncherWave::RailEdge::Right)
        ? (width() - 26)
        : 26;
    int x = b.left();
    int y = b.top();
    switch (edge) {
    case AppLauncherWave::RailEdge::Right:
        x = b.right() - width() + 1;
        y = qBound(b.top() + 4, anchorGlobal.y() - height() / 2,
                   qMax(b.top() + 4, b.bottom() - height() - 4));
        break;
    case AppLauncherWave::RailEdge::Left:
        x = b.left();
        y = qBound(b.top() + 4, anchorGlobal.y() - height() / 2,
                   qMax(b.top() + 4, b.bottom() - height() - 4));
        break;
    case AppLauncherWave::RailEdge::Top:
        y = b.top();
        x = qBound(b.left(), anchorGlobal.x() - railCenterInWin,
                   qMax(b.left(), b.right() - width() + 1));
        break;
    case AppLauncherWave::RailEdge::Bottom:
        y = b.bottom() - height() + 1;
        x = qBound(b.left(), anchorGlobal.x() - railCenterInWin,
                   qMax(b.left(), b.right() - width() + 1));
        break;
    }
    move(x, y);
}

bool AppLauncherPopover::isInDockedBezelZone(const QPointF &windowPos) const
{
    if (!m_waveRail || !m_waveRail->isVisible()) return false;
    const QRect railRect(m_waveRail->mapTo(this, QPoint(0, 0)), m_waveRail->size());
    constexpr qreal kBezelStripPx = 18.0;
    constexpr qreal kSpanPadPx = 12.0;
    if (m_railSide == AppLauncherWave::RailEdge::Left) {
        return windowPos.x() <= kBezelStripPx
            && windowPos.y() >= railRect.top() - kSpanPadPx
            && windowPos.y() <= railRect.bottom() + kSpanPadPx;
    }
    return windowPos.x() >= width() - kBezelStripPx
        && windowPos.y() >= railRect.top() - kSpanPadPx
        && windowPos.y() <= railRect.bottom() + kSpanPadPx;
}

bool AppLauncherPopover::tryForwardBezelEvent(QWidget *source, QMouseEvent *event)
{
    if (!m_waveRail || !m_waveRail->isVisible()) return false;
    const QPointF winPos = (source == this)
        ? event->position()
        : QPointF(source->mapTo(this, event->position().toPoint()));
    const QPointF railPos = QPointF(m_waveRail->mapFrom(this, winPos.toPoint()));

    if (event->type() == QEvent::MouseButtonPress) {
        if (event->button() != Qt::LeftButton || !isInDockedBezelZone(winPos)) return false;
        m_edgeForwarding = true;
        m_waveRail->beginExternalScrub(railPos);
        event->accept();
        return true;
    }
    if (!m_edgeForwarding) return false;
    if (event->type() == QEvent::MouseMove) {
        m_waveRail->moveExternalScrub(railPos);
        event->accept();
        return true;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        m_edgeForwarding = false;
        m_waveRail->endExternalScrub(railPos);
        event->accept();
        return true;
    }
    return false;
}

void AppLauncherPopover::mousePressEvent(QMouseEvent *event)
{
    if (!tryForwardBezelEvent(this, event)) QWidget::mousePressEvent(event);
}

void AppLauncherPopover::mouseMoveEvent(QMouseEvent *event)
{
    if (!tryForwardBezelEvent(this, event)) QWidget::mouseMoveEvent(event);
}

void AppLauncherPopover::mouseReleaseEvent(QMouseEvent *event)
{
    if (!tryForwardBezelEvent(this, event)) QWidget::mouseReleaseEvent(event);
}

QPointF AppLauncherPopover::currentOpenSlideOffset() const
{
    const qreal p = m_openSpring.value;
    const qreal dist = (1.0 - p) * (AppLauncherWave::isHorizontalEdge(m_dockEdge) ? 32.0 : 40.0);
    switch (m_dockEdge) {
    case AppLauncherWave::RailEdge::Right:  return QPointF(dist, 0.0);
    case AppLauncherWave::RailEdge::Left:   return QPointF(-dist, 0.0);
    case AppLauncherWave::RailEdge::Top:    return QPointF(0.0, -dist);
    case AppLauncherWave::RailEdge::Bottom: return QPointF(0.0, dist);
    }
    return QPointF();
}

void AppLauncherPopover::applyOpenSpringOffset()
{
    const QPointF off = currentOpenSlideOffset();
    const qreal progress = m_openSpring.value;
    const bool active = std::abs(progress - 1.0) > 0.002;
    if (QLayout *outer = layout()) outer->setEnabled(!active);
    if (m_contentScroll) {
        if (active) {
            m_contentScroll->setGeometry(6 + qRound(off.x()), 6 + qRound(off.y()),
                                         qMax(1, width() - 12), qMax(1, height() - 12));
        } else {
            m_contentScroll->move(6, 6);
        }
    }
    if (active) {
        PanelBackdrop::setTransientTransform(
            this, off, 1.0, QPointF(), qBound(0.20, 0.20 + progress * 0.95, 1.0));
    } else {
        PanelBackdrop::setTransientTransform(this, QPointF(), 1.0, QPointF(), 1.0);
    }
}

void AppLauncherPopover::startOpenSpring()
{
    const bool animate = !MotionPreferences::reduced()
        && QGuiApplication::platformName() != QLatin1String("offscreen");
    if (!animate) {
        m_openSpring.snap(1.0);
        if (m_openSpringTimer) m_openSpringTimer->stop();
        applyOpenSpringOffset();
        update();
        return;
    }
    m_openSpring.stiffness = 440.0;
    m_openSpring.damping = 24.5;
    m_openSpring.value = 0.0;
    m_openSpring.velocity = 2.8;
    m_openSpring.target = 1.0;
    m_openClock.restart();
    applyOpenSpringOffset();
    if (m_openSpringTimer && !m_openSpringTimer->isActive()) m_openSpringTimer->start();
    update();
}

void AppLauncherPopover::stepOpenSpring()
{
    const qreal dt = m_openClock.isValid()
        ? qBound(0.001, m_openClock.restart() / 1000.0, 0.033)
        : 0.008;
    const bool moving = m_openSpring.step(dt, 0.002, 0.012);
    applyOpenSpringOffset();
    if (!moving && m_openSpringTimer) m_openSpringTimer->stop();
    update();
}

void AppLauncherPopover::scrollWidgetIntoViewSmooth(QWidget *targetWidget, int yMargin)
{
    if (!targetWidget || !m_gridScroll || !m_gridScroll->verticalScrollBar()) return;
    QScrollBar *sb = m_gridScroll->verticalScrollBar();
    const int vpH = qMax(1, m_gridScroll->viewport()->height());
    const QPoint pt = targetWidget->mapTo(m_gridScroll->widget(), QPoint(0, 0));
    const int itemTop = pt.y();
    const int itemBottom = itemTop + targetWidget->height();
    const int cur = sb->value();
    int desired = cur;
    if (itemTop - yMargin < cur) {
        desired = qMax(0, itemTop - yMargin);
    } else if (itemBottom + yMargin > cur + vpH) {
        desired = qMin(sb->maximum(), itemBottom + yMargin - vpH);
    }
    desired = qBound(sb->minimum(), desired, sb->maximum());

    const bool animate = !MotionPreferences::reduced()
        && QGuiApplication::platformName() != QLatin1String("offscreen");
    if (!animate || qAbs(desired - cur) <= 2) {
        if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        m_scrollSpring.snap(desired);
        sb->setValue(desired);
        return;
    }
    if (!m_scrollSpringTimer || !m_scrollSpringTimer->isActive()) {
        m_scrollSpring.snap(cur);
        m_scrollClock.restart();
    }
    m_scrollSpring.target = desired;
    if (m_scrollSpringTimer && !m_scrollSpringTimer->isActive()) m_scrollSpringTimer->start();
}

void AppLauncherPopover::stepScrollSpring()
{
    if (!m_gridScroll || !m_gridScroll->verticalScrollBar()) {
        if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        return;
    }
    const qreal dt = m_scrollClock.isValid()
        ? qBound(0.001, m_scrollClock.restart() / 1000.0, 0.033)
        : 0.008;
    const bool moving = m_scrollSpring.step(dt, 0.6, 2.0);
    QScrollBar *sb = m_gridScroll->verticalScrollBar();
    sb->setValue(qBound(sb->minimum(), qRound(m_scrollSpring.value), sb->maximum()));
    if (!moving && m_scrollSpringTimer) m_scrollSpringTimer->stop();
}

void AppLauncherPopover::stopMotionSprings()
{
    if (m_openSpringTimer) m_openSpringTimer->stop();
    m_openSpring.snap(1.0);
    applyOpenSpringOffset();
    if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
}

void AppLauncherPopover::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal progress = m_openSpring.value;
    if (std::abs(progress - 1.0) > 0.002) {
        const bool nativeMacGlass =
            property("panelBackdropBlurStatus").toString() == QLatin1String("macos-liquid-glass");
        if (!nativeMacGlass) p.setOpacity(qBound(0.0, progress * 1.45, 1.0));
        p.translate(currentOpenSlideOffset());
        if (!nativeMacGlass) {
            const qreal elastic = qBound(0.92, 0.94 + 0.06 * progress, 1.02);
            QPointF anchor(width() - 6.0, height() * 0.5);
            if (m_dockEdge == AppLauncherWave::RailEdge::Left) anchor = QPointF(6.0, height() * 0.5);
            else if (m_dockEdge == AppLauncherWave::RailEdge::Top) anchor = QPointF(width() * 0.5, 6.0);
            else if (m_dockEdge == AppLauncherWave::RailEdge::Bottom) anchor = QPointF(width() * 0.5, height() - 6.0);
            p.translate(anchor);
            p.scale(elastic, elastic);
            p.translate(-anchor);
        }
    }
    FloatingWindow::paintLiquidGlass(p, rect(), 6.0, 22.0);
}
