#include "floatingball.h"
#include "floatingwindow.h"
#include "screengeometry_p.h"
#include <QCloseEvent>
#include <QGuiApplication>
#include <QScopedValueRollback>
#include <QSet>
#include <QShowEvent>
#include <QTimer>
#include <QWindow>

QList<FloatingBall *> FloatingBall::replicaBalls() const
{
    QList<FloatingBall *> list;
    for (auto it = m_screenReplicas.constBegin(); it != m_screenReplicas.constEnd(); ++it) {
        if (it.value()) list.append(it.value().data());
    }
    return list;
}

void FloatingBall::syncScreenReplicas()
{
    if (!isPrimaryBall()) return;

    const QList<QScreen *> allScreens = QGuiApplication::screens();
    QList<QScreen *> screens;
    for (QScreen *s : allScreens) {
        if (s) watchScreen(s);
        if (FloatingWindow::isValidScreen(s)) screens.append(s);
    }
    if (screens.isEmpty()) return;
    if (!m_assignedScreen || !screens.contains(m_assignedScreen)) {
        QScreen *prim = QGuiApplication::primaryScreen();
        m_assignedScreen = FloatingWindow::isValidScreen(prim) ? prim : screens.first();
        if (m_assignedScreen)
            setProperty("floatingballAssignedScreen", QVariant::fromValue(m_assignedScreen.data()));
    }

    const bool shouldShowReplicas = (isVisible() || m_hasBeenShown) && !m_userHiddenAll;
    QSet<QScreen *> keepScreens;
    if (m_multiScreenEnabled && screens.size() > 1) {
        for (QScreen *scr : screens) {
            if (!scr || scr == m_assignedScreen) continue;
            keepScreens.insert(scr);
            QPointer<FloatingBall> existing = m_screenReplicas.value(scr);
            if (!existing) {
                auto *replica = new FloatingBall(nullptr, scr, this);
                m_screenReplicas.insert(scr, replica);
                if (shouldShowReplicas && !replica->m_hiddenOnThisScreen) {
                    if (replica->windowHandle()) replica->windowHandle()->setScreen(scr);
                    replica->show();
                    replica->raise();
                    replica->adaptToScreen();
                    replica->refreshBallOpacity();
                }
            } else {
                existing->syncSharedPreferencesFrom(this);
                existing->watchScreen(scr);
                if (existing->m_assignedScreen != scr) {
                    existing->m_assignedScreen = scr;
                    existing->setProperty("floatingballAssignedScreen", QVariant::fromValue(scr));
                    existing->loadScreenPlacement();
                    existing->adaptToScreen();
                }
                if (shouldShowReplicas && !existing->m_hiddenOnThisScreen && !existing->isVisible()) {
                    if (existing->windowHandle()) existing->windowHandle()->setScreen(scr);
                    existing->show();
                    existing->raise();
                    existing->adaptToScreen();
                    existing->refreshBallOpacity();
                }
            }
        }
    }

    const QList<QScreen *> keys = m_screenReplicas.keys();
    for (QScreen *key : keys) {
        if (!keepScreens.contains(key)) {
            QPointer<FloatingBall> rep = m_screenReplicas.take(key);
            if (rep) delete rep.data();
        }
    }
}

void FloatingBall::closeOtherFans(FloatingBall *except)
{
    if (m_primaryPeer) {
        m_primaryPeer->closeOtherFans(except);
        return;
    }
    if (this != except && m_orbitVisible) closeFan(true);
    for (auto it = m_screenReplicas.begin(); it != m_screenReplicas.end(); ++it) {
        if (it.value() && it.value().data() != except && it.value()->isOrbitVisible())
            it.value()->closeFan(true);
    }
}

void FloatingBall::setMultiScreenEnabled(bool enabled)
{
    if (m_primaryPeer) {
        m_primaryPeer->setMultiScreenEnabled(enabled);
        return;
    }
    if (m_multiScreenEnabled == enabled) return;
    m_multiScreenEnabled = enabled;
    savePreferences();
    syncScreenReplicas();
    broadcastSharedPreferences();
}

void FloatingBall::setHiddenOnThisScreen(bool hidden)
{
    m_hiddenOnThisScreen = hidden;
    saveScreenPlacement();
    if (hidden) {
        closeFan(true);
        hide();
    } else if (!m_userHiddenAll) {
        expandFromEdge();
        show();
        raise();
        refreshBallOpacity();
    }
}

void FloatingBall::restoreAllScreenBalls()
{
    if (m_primaryPeer) {
        m_primaryPeer->restoreAllScreenBalls();
        return;
    }
    m_userHiddenAll = false;
    if (!m_multiScreenEnabled && QGuiApplication::screens().size() > 1) {
        m_multiScreenEnabled = true;
        savePreferences();
    }
    setHiddenOnThisScreen(false);
    syncScreenReplicas();
    for (auto it = m_screenReplicas.begin(); it != m_screenReplicas.end(); ++it) {
        if (it.value()) it.value()->setHiddenOnThisScreen(false);
    }
    broadcastSharedPreferences();
}

void FloatingBall::watchScreen(QScreen *display)
{
    if (!display) return;
    m_watchedScreens.removeIf([](const QPointer<QScreen> &p) { return p.isNull(); });
    for (const QPointer<QScreen> &existing : m_watchedScreens) {
        if (existing == display) return;
    }
    m_watchedScreens.append(display);

    auto onScreenGeometryChanged = [this, scrPtr = QPointer<QScreen>(display)] {
        if (isPrimaryBall()) {
            if (scrPtr && FloatingWindow::isValidScreen(scrPtr) &&
                m_multiScreenEnabled && scrPtr != m_assignedScreen &&
                !m_screenReplicas.contains(scrPtr.data())) {
                scheduleOutputRecovery(40, true);
            }
            if (!m_assignedScreen || scrPtr == m_assignedScreen) {
                scheduleScreenAdaptation();
            }
        } else {
            scheduleScreenAdaptation();
        }
    };
    connect(display, &QScreen::geometryChanged, this, onScreenGeometryChanged);
    connect(display, &QScreen::availableGeometryChanged, this, onScreenGeometryChanged);
    connect(display, &QScreen::logicalDotsPerInchChanged, this, [this, scrPtr = QPointer<QScreen>(display)] {
        if (!isPrimaryBall() || !m_assignedScreen || scrPtr == m_assignedScreen) {
            scheduleScreenAdaptation();
        }
    });
}

void FloatingBall::scheduleScreenAdaptation()
{
    if (m_screenAdaptationPending || m_adaptingScreen) return;
    m_screenAdaptationPending = true;
    QTimer::singleShot(0, this, [this] {
        m_screenAdaptationPending = false;
        adaptToScreen();
    });
}

void FloatingBall::scheduleOutputRecovery(int delayMs, bool scheduleSettle)
{
    if (!isPrimaryBall()) return;
    if (m_outputRecoveryTimer) {
        const int clamped = qMax(0, delayMs);
        if (!m_outputRecoveryTimer->isActive() || m_outputRecoveryTimer->remainingTime() > clamped) {
            m_outputRecoveryTimer->start(clamped);
        }
    }
    if (scheduleSettle && m_outputSettleTimer) {
        m_outputSettleTimer->start(420);
    }
}

QScreen *FloatingBall::placementScreen() const
{
    const auto screens = QGuiApplication::screens();
    auto usable = [&screens](QScreen *s) {
        return screens.contains(s) && FloatingWindow::isValidScreen(s);
    };
    if (m_multiScreenEnabled && usable(m_assignedScreen)) return m_assignedScreen;
    if (usable(m_currentScreen)) return m_currentScreen;
    if (QScreen *at = QGuiApplication::screenAt(anchorCenterGlobal().toPoint())) {
        if (usable(at)) return at;
    }
    if (usable(QGuiApplication::primaryScreen())) return QGuiApplication::primaryScreen();
    for (QScreen *s : screens) if (usable(s)) return s;
    return nullptr;
}

void FloatingBall::dragToScreen(const QPointF &globalPos)
{
    QScreen *display = placementScreen();
    if (!m_multiScreenEnabled) {
        // A gap is not a monitor: keep the last live output until the finger
        // actually enters another one. Per-screen replicas always stay pinned.
        QScreen *at = QGuiApplication::screenAt(globalPos.toPoint());
        if (FloatingWindow::isValidScreen(at)) display = at;
    }
    if (!display) return;
    const QRect bounds = display->availableGeometry();
    const qreal nextScale = ScreenGeometry::scale(display->geometry().size());
    const int d = ScreenGeometry::diameter(m_preferredDiameter, nextScale, bounds);
    if (width() > 0 && height() > 0) {
        m_dragOffset = QPointF(m_dragOffset.x() * d / width(), m_dragOffset.y() * d / height());
    }
    m_screenScale = nextScale;
    m_screenBounds = bounds;
    m_currentScreen = display;
    if (!m_multiScreenEnabled) {
        m_assignedScreen = display;
        setProperty("floatingballAssignedScreen", QVariant::fromValue(display));
    }
    const QPoint target = ScreenGeometry::clamp((globalPos - m_dragOffset).toPoint(), QSize(d, d), bounds);
    const QScopedValueRollback<bool> guard(m_adaptingScreen, true);
    if (!m_multiScreenEnabled && windowHandle() && windowHandle()->screen() != display)
        windowHandle()->setScreen(display);
    applyGeometry(QRect(target, QSize(d, d)), false);
    m_expandedDockGeometry = geometry();
}

void FloatingBall::adaptToScreen()
{
    if (m_gestureMode == GestureMoveBall) {
        dragToScreen(m_lastGlobalPos);
        return;
    }
    QScreen *display = placementScreen();
    if (!display) return;
    m_currentScreen = display;
    if (m_multiScreenEnabled && !m_assignedScreen) m_assignedScreen = display;
    fitToScreen(display->availableGeometry(), display->geometry().size());
}

void FloatingBall::recoverVisibleAfterOutputChange()
{
    if (!isPrimaryBall()) return;
    QList<QScreen *> screens;
    for (QScreen *s : QGuiApplication::screens()) {
        if (s) watchScreen(s);
        if (FloatingWindow::isValidScreen(s)) screens.append(s);
    }
    if (screens.isEmpty()) {
        // All outputs momentarily vanished (DPMS sleep / lid-close -> Wayland placeholder screen).
        // Mark surface closed so we recreate cleanly when a real output returns.
        m_waylandSurfaceClosed = true;
        for (FloatingBall *rep : replicaBalls()) {
            if (rep) rep->m_waylandSurfaceClosed = true;
        }
        return;
    }

    const bool assignedMissing = !m_assignedScreen || !screens.contains(m_assignedScreen);
    if (assignedMissing) {
        QScreen *prim = QGuiApplication::primaryScreen();
        m_assignedScreen = FloatingWindow::isValidScreen(prim) ? prim : screens.first();
        setProperty("floatingballAssignedScreen", QVariant::fromValue(m_assignedScreen.data()));
        m_currentScreen = m_assignedScreen;
        loadScreenPlacement();
    }

    if (screens.size() == 1 && m_hiddenOnThisScreen && !m_userHiddenAll) {
        // Never leave zero balls visible when docked in single-monitor clamshell mode!
        m_hiddenOnThisScreen = false;
    }

    adaptToScreen();

    const bool isWayland = QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
    const bool shouldShow = isVisible() || m_hasBeenShown;
    if (shouldShow && !m_userHiddenAll && !m_hiddenOnThisScreen && m_assignedScreen) {
        const bool needsRemap = !isVisible() || assignedMissing || m_waylandSurfaceClosed ||
            (isWayland && windowHandle() && windowHandle()->screen() != m_assignedScreen);
        if (needsRemap) {
            m_waylandSurfaceClosed = false;
            closeFan(true);
            if (isVisible()) hide();
            setProperty("floatingballAssignedScreen", QVariant::fromValue(m_assignedScreen.data()));
            if (windowHandle()) windowHandle()->setScreen(m_assignedScreen);
            show();
            raise();
            adaptToScreen();
            refreshBallOpacity();
        }
    }

    syncScreenReplicas();
    for (FloatingBall *rep : replicaBalls()) {
        if (!rep) continue;
        if (shouldShow && !m_userHiddenAll && !rep->m_hiddenOnThisScreen && rep->m_assignedScreen &&
            screens.contains(rep->m_assignedScreen)) {
            const bool repNeedsRemap = !rep->isVisible() || rep->m_waylandSurfaceClosed ||
                (isWayland && rep->windowHandle() && rep->windowHandle()->screen() != rep->m_assignedScreen);
            if (repNeedsRemap) {
                rep->m_waylandSurfaceClosed = false;
                rep->closeFan(true);
                if (rep->isVisible()) rep->hide();
                rep->setProperty("floatingballAssignedScreen", QVariant::fromValue(rep->m_assignedScreen.data()));
                if (rep->windowHandle()) rep->windowHandle()->setScreen(rep->m_assignedScreen);
                rep->show();
                rep->raise();
                rep->adaptToScreen();
                rep->refreshBallOpacity();
            }
        }
    }
}

void FloatingBall::fitToScreen(const QRect &bounds, const QSize &screenSize)
{
    if (bounds.isEmpty()) return;
    const bool wasTucked = m_edgeTucked;
    if (wasTucked) expandFromEdge();
    const QScopedValueRollback<bool> guard(m_adaptingScreen, true);

    m_screenBounds = bounds;
    const QSize logicalSize = screenSize.isEmpty() ? bounds.size() : screenSize;
    m_screenScale = ScreenGeometry::scale(logicalSize);
    const int diameter = ScreenGeometry::diameter(m_preferredDiameter, m_screenScale, bounds);

    QPoint targetPos;
    if (m_snapEnabled && m_dockSide != DockFree) {
        if (m_dockSide == DockTop || m_dockSide == DockBottom) {
            const auto span = ScreenGeometry::span(bounds.left(), bounds.width(), diameter);
            const int minX = span.first, maxX = span.second;
            const int x = minX + qRound(m_verticalFraction * (maxX - minX));
            const int y = (m_dockSide == DockTop) ? bounds.top() : (bounds.bottom() - diameter + 1);
            targetPos = QPoint(x, y);
        } else {
            const auto span = ScreenGeometry::span(bounds.top(), bounds.height(), diameter);
            const int minY = span.first, maxY = span.second;
            const int y = minY + qRound(m_verticalFraction * (maxY - minY));
            const int x = (m_dockSide == DockLeft) ? bounds.left() : (bounds.right() - diameter + 1);
            targetPos = QPoint(x, y);
        }
    } else {
        const QPointF c = QRectF(geometry()).center();
        targetPos = ScreenGeometry::clamp(QPoint(qRound(c.x() - diameter * 0.5),
                                                  qRound(c.y() - diameter * 0.5)),
                                              QSize(diameter, diameter), bounds);
    }

    applyGeometry(QRect(targetPos, QSize(diameter, diameter)), false);
    m_expandedDockGeometry = geometry();
    if (m_orbitVisible && m_fanOverlay) m_fanOverlay->syncProgress(m_orbitProgress);
    if (wasTucked) tuckToEdgeCapsule(m_manualTucked, false);
}

void FloatingBall::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_hasBeenShown = true;
    if (isPrimaryBall() && m_multiScreenEnabled && !m_userHiddenAll) {
        syncScreenReplicas();
        for (FloatingBall *rep : replicaBalls()) {
            if (!rep->m_hiddenOnThisScreen && !rep->m_hiddenForLauncher && !rep->isVisible())
                rep->show();
        }
    }
}

void FloatingBall::closeEvent(QCloseEvent *event)
{
    // On Wayland, KWin sends zwlr_layer_surface_v1.closed whenever a display
    // output is disabled/hot-unplugged (e.g. lid close or DeskPort disconnect).
    // Never let an output-closed event permanently hide or terminate FloatingBall!
    if (QCoreApplication::closingDown()) {
        QWidget::closeEvent(event);
        return;
    }
    event->ignore();
    m_waylandSurfaceClosed = true;
    FloatingBall *primary = m_primaryPeer ? m_primaryPeer.data() : this;
    if (primary) primary->scheduleOutputRecovery(140, true);
}

void FloatingBall::setBallVisible(bool visible)
{
    if (m_primaryPeer) {
        m_primaryPeer->setBallVisible(visible);
        return;
    }
    m_userHiddenAll = !visible;
    if (visible) {
        if (!m_hiddenOnThisScreen) {
            expandFromEdge();
            show();
            raise();
            refreshBallOpacity();
        }
        syncScreenReplicas();
        for (FloatingBall *rep : replicaBalls()) {
            if (!rep->m_hiddenOnThisScreen) {
                rep->expandFromEdge();
                rep->show();
                rep->raise();
                rep->refreshBallOpacity();
            }
        }
        refreshSystemAudioState();
    } else {
        closeFan(true);
        hide();
        for (FloatingBall *rep : replicaBalls()) {
            rep->closeFan(true);
            rep->hide();
        }
    }
}
