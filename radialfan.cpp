#include "floatingball.h"
#include "floatingwindow.h"
#include "motionpreferences.h"
#include <QGuiApplication>
#include <QLineF>
#include <QTimer>
#include <algorithm>
#include <cmath>

RadialFanOverlay::RadialFanOverlay(FloatingBall *owner)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint |
                       Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus),
      m_owner(owner)
{
    setObjectName(QStringLiteral("radialFanOverlay"));
    setProperty("floatingballSurface", true);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_AcceptTouchEvents);
    setMouseTracking(true);
    FloatingWindow::prepare(this, false);
    connect(MotionPreferences::instance(), &MotionPreferences::changed, this, [this] {
        refreshLiveLayout();
        update();
    });

    // Deliberate 850ms hold opens Level-3 DBusMenu on touchscreen without
    // hijacking normal swipe-release / left-click Activate!
    m_trayDwellTimer = new QTimer(this);
    m_trayDwellTimer->setSingleShot(true);
    m_trayDwellTimer->setInterval(850);
    connect(m_trayDwellTimer, &QTimer::timeout, this, [this] {
        if (!m_owner || (m_mode != FlickFanMode && m_mode != TapFanMode)) return;
        if (m_pendingTrayDwell.service.isEmpty() || m_pendingTrayDwell.menuPath.isEmpty()) return;
        if (!m_drillStack.isEmpty() && m_drillStack.last().key == QLatin1String("tray_menu")) return;
        const TrayItemInfo targetTray = m_pendingTrayDwell;
        const quint64 request = m_trayDwellRevision;
        QPointer<RadialFanOverlay> self(this);
        m_owner->statusMonitor()->fetchTrayMenuEntries(targetTray, [self, targetTray, request](const QList<TrayMenuEntry> &entries) {
            if (!self || self->m_trayDwellRevision != request || entries.isEmpty()) return;
            if (self->m_mode != FlickFanMode && self->m_mode != TapFanMode) return;
            if (self->m_drillStack.isEmpty() || self->m_drillStack.last().key != QLatin1String("tray")) return;
            auto slot = std::find_if(self->m_slots.cbegin(), self->m_slots.cend(), [&](const RadialSlotItem &s) {
                return s.kind == RadialSlotItem::TraySlot && s.trayItem.service == targetTray.service &&
                       s.trayItem.objectPath == targetTray.objectPath && s.trayItem.menuPath == targetTray.menuPath;
            });
            if (slot == self->m_slots.cend()) return;
            const QPointF targetPos = slot->centerGlobal;
            self->drillInto(QStringLiteral("tray_menu"), targetTray.title.left(6), QColor("#66d9ff"), targetPos, targetTray);
            if (!self->m_drillStack.isEmpty()) {
                self->m_drillStack.last().trayMenuItems = entries;
                self->recomputeFanLayout();
                self->updateHitMask();
                self->update();
            }
        });
    });
}

void RadialFanOverlay::cancelTrayDwell()
{
    m_trayDwellTimer->stop();
    m_pendingTrayDwell = {};
    ++m_trayDwellRevision;
}

QList<QRectF> RadialFanOverlay::slotGlobalRects() const
{
    QList<QRectF> inner;
    for (const RadialSlotItem &s : m_slots) {
        if (s.ringIndex == 0) inner.append(s.rectGlobal);
    }
    return inner;
}

QList<QRectF> RadialFanOverlay::allSlotGlobalRects() const
{
    QList<QRectF> all;
    all.reserve(m_slots.size());
    for (const RadialSlotItem &s : m_slots) all.append(s.rectGlobal);
    return all;
}

void RadialFanOverlay::drillInto(const QString &key, const QString &title, const QColor &accent,
                                 const QPointF &hubPos, const TrayItemInfo &traySource)
{
    if (!m_owner) return;
    cancelTrayDwell();
    QScreen *screen = m_owner->placementScreen();
    const QRect bounds = screen ? screen->availableGeometry() : geometry();

    const QPointF prevCenter = m_drillStack.isEmpty() ? m_ballCenterGlobal : m_drillStack.last().centerGlobal;
    // Clamp new center cleanly inside screen bounds so the full single ring fits comfortably!
    const qreal margin = 128.0 * m_owner->screenScale();
    const qreal marginX = qMin(margin, (bounds.width() - 1) * 0.5);
    const qreal marginY = qMin(margin, (bounds.height() - 1) * 0.5);
    const QPointF newCenter(
        qBound(bounds.left() + marginX, hubPos.x(), bounds.right() - marginX),
        qBound(bounds.top() + marginY, hubPos.y(), bounds.bottom() - marginY));

    // Place amber ← backtrack orb a crisp ~104px back toward prevCenter (clamped in-screen)
    QPointF backVec = prevCenter - newCenter;
    qreal vlen = std::hypot(backVec.x(), backVec.y());
    if (vlen < 1.0) {
        backVec = QPointF(0.0, -1.0);
        vlen = 1.0;
    }
    const qreal backDist = qBound(84.0, vlen, 108.0);
    QPointF backPos = newCenter + (backVec / vlen) * backDist;
    backPos.setX(qBound(bounds.left() + 34.0, backPos.x(), bounds.right() - 34.0));
    backPos.setY(qBound(bounds.top() + 34.0, backPos.y(), bounds.bottom() - 34.0));

    DrillFrame frame;
    frame.key = key;
    frame.title = title;
    frame.accentColor = accent;
    frame.centerGlobal = newCenter;
    frame.backGlobal = backPos;
    frame.traySource = traySource;
    m_drillStack.append(frame);
    m_drillCooldown.restart();
    m_highlightedSlot = -1;

    if (m_mode == TapFanMode || m_mode == FlickFanMode) {
        recomputeFanLayout();
        updateHitMask();
        update();
    }
}

void RadialFanOverlay::popDrill()
{
    cancelTrayDwell();
    if (m_drillStack.isEmpty()) return;
    m_drillStack.removeLast();
    m_drillCooldown.restart();
    m_highlightedSlot = -1;
    if (m_mode == TapFanMode || m_mode == FlickFanMode) {
        recomputeFanLayout();
        updateHitMask();
        update();
    }
}

void RadialFanOverlay::clearDrill()
{
    cancelTrayDwell();
    if (m_drillStack.isEmpty()) return;
    m_drillStack.clear();
    m_highlightedSlot = -1;
    if (m_mode == TapFanMode || m_mode == FlickFanMode) {
        recomputeFanLayout();
        updateHitMask();
        update();
    }
}

void RadialFanOverlay::handleContinuousDragAt(const QPointF &globalPt)
{
    const bool cooled = !m_drillCooldown.isValid() || m_drillCooldown.elapsed() >= 210;

    // 1. Instant backtrack when finger slides onto ← 返回 (without lifting!)
    if (!m_drillStack.isEmpty() && cooled) {
        const DrillFrame &top = m_drillStack.last();
        if (QLineF(globalPt, top.backGlobal).length() <= 34.0) {
            popDrill();
            return;
        }
    }

    // 2. NEVER auto-expand Ring 0 › sub-balls (托盘 › / 工具 ›) during a slide!
    //    Ring 0 sits directly along the swipe path to all outer-ring open windows; sub-balls
    //    only open when explicitly clicked (TapFanMode) or released upon (FlickFanMode).
    const int hit = hitSlotAtGlobal(globalPt, true);
    if (hit >= 0 && hit < m_slots.size()) {
        const RadialSlotItem &s = m_slots[hit];
        // Optional Level-3 Tray DBusMenu dwell (hold 850ms on a tray orb with menuPath)
        if (s.kind == RadialSlotItem::TraySlot && !s.trayItem.menuPath.isEmpty() &&
            s.trayItem.menuPath != QLatin1String("/NO_DBUSMENU") &&
            (!m_drillStack.isEmpty() && m_drillStack.last().key == QLatin1String("tray"))) {
            if (m_pendingTrayDwell.service != s.trayItem.service ||
                m_pendingTrayDwell.objectPath != s.trayItem.objectPath ||
                m_pendingTrayDwell.menuPath != s.trayItem.menuPath) {
                cancelTrayDwell();
                m_pendingTrayDwell = s.trayItem;
                m_trayDwellTimer->start();
            }
            return;
        }
    }
    cancelTrayDwell();
}

void RadialFanOverlay::openTapFan()
{
    m_mode = TapFanMode;
    m_drillStack.clear();
    cancelTrayDwell();
    m_highlightedSlot = -1;
    m_pressedTapSlot = -1;
    recomputeFanLayout();
    updateHitMask();
    show();
    updateHitMask();
    raise();
    update();
}

void RadialFanOverlay::openFlickFan(const QPointF &fingerGlobal)
{
    m_mode = FlickFanMode;
    m_drillStack.clear();
    cancelTrayDwell();
    m_drillCooldown.invalidate();
    m_fingerGlobal = fingerGlobal;
    recomputeFanLayout();
    m_highlightedSlot = hitSlotAtGlobal(fingerGlobal, true);
    updateHitMask();
    show();
    updateHitMask();
    raise();
    update();
}

void RadialFanOverlay::enterCrosshairAim(const QPointF &fingerGlobal, qreal dwellProgress)
{
    m_mode = CrosshairAimMode;
    m_fingerGlobal = fingerGlobal;
    m_dwellProgress = dwellProgress;
    m_highlightedSlot = -1;
    updateHitMask();
    show();
    updateHitMask();
    raise();
    update();
}

void RadialFanOverlay::updateCrosshairRect(const QPointF &anchorGlobal, const QPointF &fingerGlobal)
{
    m_mode = CrosshairRectMode;
    m_crosshairAnchorGlobal = anchorGlobal;
    m_fingerGlobal = fingerGlobal;
    m_highlightedSlot = -1;
    updateHitMask();
    show();
    updateHitMask();
    raise();
    update();
}

void RadialFanOverlay::updateFinger(const QPointF &fingerGlobal, int highlightedSlot, qreal dwellProgress)
{
    const bool slotChanged = (m_highlightedSlot != highlightedSlot);
    m_fingerGlobal = fingerGlobal;
    m_highlightedSlot = highlightedSlot;
    m_dwellProgress = dwellProgress;
#ifdef Q_OS_MACOS
    if (m_mode == TapFanMode && slotChanged) updateHitMask();
#else
    Q_UNUSED(slotChanged);
#endif
    update();
}

void RadialFanOverlay::syncProgress(qreal progress)
{
    m_progress = progress;
    if (m_mode == TapFanMode || m_mode == FlickFanMode) {
        recomputeFanLayout();
        updateHitMask();
    }
    update();
}

void RadialFanOverlay::refreshLiveLayout()
{
    if (m_mode == TapFanMode || m_mode == FlickFanMode) {
        recomputeFanLayout();
        updateHitMask();
        update();
    }
}

void RadialFanOverlay::dismissOverlay(bool immediate)
{
    cancelTrayDwell();
    if (immediate) {
        m_mode = HiddenMode;
        m_drillStack.clear();
        m_highlightedSlot = -1;
        m_pressedTapSlot = -1;
        m_progress = 0.0;
        hide();
    }
    update();
}
