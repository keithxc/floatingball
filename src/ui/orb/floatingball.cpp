#include "floatingball.h"
#include "./ui_floatingball.h"
#include "fb_spec_gen.h"
#include "applauncher.h"
#include "clipboardbubble.h"
#include "desktopactions.h"
#include "floatingwindow.h"
#include "motionpreferences.h"
#include "quickdeck.h"
#include "systempopover.h"
#include <QCursor>
#include <QAbstractAnimation>
#include <QApplication>
#include <QEasingCurve>
#include <QTimer>

FloatingBall::FloatingBall(QWidget *parent,
                           QScreen *assignedScreen, FloatingBall *primaryPeer)
    : QWidget(parent),
      ui(new Ui::FloatingBall),
      m_assignedScreen(assignedScreen),
      m_primaryPeer(primaryPeer)
{
    ui->setupUi(this);
    setObjectName(m_primaryPeer ? QStringLiteral("floatingBallReplica") : QStringLiteral("floatingBallMain"));
    setProperty("floatingballSurface", true);
    if (!m_assignedScreen) m_assignedScreen = QGuiApplication::primaryScreen();
    if (m_assignedScreen)
        setProperty("floatingballAssignedScreen", QVariant::fromValue(m_assignedScreen.data()));

    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                   Qt::Tool | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_AcceptTouchEvents);
    setMouseTracking(true);
    setAccessibleName(QStringLiteral("FloatingBall"));
    setToolTip(tr("短按展开多层扇形（含悬浮 Dock）· 按住内拉一划即选 / 拉出外环变准星 · 原地长按移动位置"));

    m_geometryAnimation = new QPropertyAnimation(this, "geometry", this);
    m_geometryAnimation->setDuration(150);
    m_geometryAnimation->setEasingCurve(QEasingCurve::OutCubic);

    m_opacityAnimation = new QVariantAnimation(this);
    m_opacityAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_opacityAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_ballOpacity = v.toReal();
        update();
    });

    m_pickupAnimation = new QVariantAnimation(this);
    m_pickupAnimation->setDuration(240);
    m_pickupAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_pickupAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_pickupPulse = MotionPreferences::reduced() ? 0.0 : v.toReal();
        update();
    });

    // Xiaomi Mi 5 stationary hold timer (synced from spec/interaction.json)
    m_holdTimer = new QTimer(this);
    m_holdTimer->setSingleShot(true);
    m_holdTimer->setInterval(FbSpec::kHoldToDragMs);
    connect(m_holdTimer, &QTimer::timeout, this, [this] {
        if (m_gestureMode != GesturePressed) return;
        closeFan(true);
        m_gestureMode = GestureMoveBall;
        m_dragOffset = m_pressGlobalPos - QPointF(pos());
        setCursor(Qt::ClosedHandCursor);
        m_pickupAnimation->stop();
        m_pickupPulse = 0.0;
        if (!MotionPreferences::reduced()) {
            m_pickupAnimation->setStartValue(1.0);
            m_pickupAnimation->setEndValue(0.0);
            m_pickupAnimation->start();
        }
        refreshBallOpacity();
        DesktopActions::showToast(QStringLiteral("已抓起悬浮球 · 拖动到顺手边缘松开"), geometry().center());
    });

    // fooView crosshair dwell timer (320ms steady -> arm live crop box!)
    m_dwellAnimation = new QVariantAnimation(this);
    m_dwellAnimation->setStartValue(0.0);
    m_dwellAnimation->setEndValue(1.0);
    m_dwellAnimation->setDuration(320);
    m_dwellAnimation->setEasingCurve(QEasingCurve::Linear);
    connect(m_dwellAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_dwellProgress = v.toReal();
        if (m_gestureMode == GestureCrosshairAim && m_fanOverlay) {
            m_fanOverlay->updateFinger(m_lastGlobalPos, -1, m_dwellProgress);
        }
    });
    connect(m_dwellAnimation, &QVariantAnimation::finished, this, [this] {
        if (m_gestureMode != GestureCrosshairAim) return;
        m_gestureMode = GestureCrosshairRect;
        m_crosshairAnchorGlobal = m_lastGlobalPos;
        if (m_fanOverlay) {
            m_fanOverlay->updateCrosshairRect(m_crosshairAnchorGlobal, m_lastGlobalPos);
        }
    });

    m_idleTimer = new QTimer(this);
    m_idleTimer->setSingleShot(true);
    m_idleTimer->setInterval(2200);
    connect(m_idleTimer, &QTimer::timeout, this, [this] {
        animateBallOpacity(m_idleOpacity, 420);
        if (m_autoHideEnabled && m_dockSide != 0 && !m_pointerInside &&
            m_gestureMode == GestureIdle && !m_orbitVisible && !m_menuOpen && !m_settingsOpen) {
            collapseToEdge();
        }
    });

    // Live 24H two-line clock refresh + transient IME flash timer
    m_clockTimer = new QTimer(this);
    m_clockTimer->setInterval(10000);
    connect(m_clockTimer, &QTimer::timeout, this, [this] {
        if (isVisible()) update();
    });
    m_clockTimer->start();

    m_imeFlashTimer = new QTimer(this);
    m_imeFlashTimer->setSingleShot(true);
    connect(m_imeFlashTimer, &QTimer::timeout, this, [this] {
        m_imeFlashLabel.clear();
        update();
    });

    // Live system mute/volume badge synchronization on the ball itself (primary only)
    if (isPrimaryBall()) {
        m_audioPollTimer = new QTimer(this);
        m_audioPollTimer->setInterval(6000);
        connect(m_audioPollTimer, &QTimer::timeout, this, [this] {
            if (isVisible()) refreshSystemAudioState();
        });
    }

    m_fanOverlay = new RadialFanOverlay(this);
    connect(m_fanOverlay, &RadialFanOverlay::slotMiddleClicked, this, [this](int slot) {
        const auto slotsData = m_fanOverlay->slotsData();
        if (slot < 0 || slot >= slotsData.size()) return;
        const RadialSlotItem item = slotsData[slot];
        if (item.kind == RadialSlotItem::NotificationSlot) {
            statusMonitor()->markNotificationsReadForApp(
                item.notificationItem.desktopEntry,
                item.notificationItem.appName,
                item.notificationItem.desktopEntry);
            statusMonitor()->markNotificationRead(item.notificationItem.seqId);
            DesktopActions::showToast(tr("✓ 已标为已读 · %1").arg(item.notificationItem.displayAppName()),
                                      anchorCenterGlobal().toPoint());
            m_fanOverlay->refreshLiveLayout();
            refreshAttentionBearings();
            return;
        }
        if (item.kind != RadialSlotItem::AppSlot) return;
        const auto out = dockModel()->quitApp(item.app);
        if (!out.message.isEmpty()) DesktopActions::showToast(out.message, anchorCenterGlobal().toPoint());
        m_fanOverlay->refreshLiveLayout();
        refreshAttentionBearings();
    });
    connect(m_fanOverlay, &RadialFanOverlay::slotTapped, this, [this](int slot) {
        const auto slotsData = m_fanOverlay->slotsData();
        if (slot < 0 || slot >= slotsData.size()) return;
        const RadialSlotItem item = slotsData[slot];
        if (item.kind == RadialSlotItem::BackSlot || item.kind == RadialSlotItem::CenterSlot) {
            m_fanOverlay->popDrill();
            return;
        }
        if (!item.drillKey.isEmpty()) {
            QString title = item.shortLabel;
            title.remove(QStringLiteral(" ›")).remove(QStringLiteral("›"));
            m_fanOverlay->drillInto(item.drillKey, title.trimmed(), item.accentColor, item.centerGlobal);
            return;
        }
        // Safe reversible toggles update in-place without closing the control ring.
        // Wi-Fi / Bluetooth / Mihomo open the dedicated SystemPopover instead so
        // swiping never accidentally drops active radios or peripherals.
        if (item.kind == RadialSlotItem::SystemSlot &&
            (item.id == QLatin1String("sys_dnd") ||
             item.id == QLatin1String("sys_nightlight") || item.id == QLatin1String("sys_power"))) {
            executeSlotItem(item);
            m_fanOverlay->refreshLiveLayout();
            return;
        }
        closeFan(false);
        executeSlotItem(item);
    });
    connect(m_fanOverlay, &RadialFanOverlay::slotContextMenuRequested, this, &FloatingBall::showSlotContextMenu);
    connect(m_fanOverlay, &RadialFanOverlay::ringCountStepRequested, this, [this](int delta) {
        const int next = qBound(kMinRingCount, m_ringCount + delta, kMaxRingCount);
        if (next != m_ringCount) {
            setRingCount(next);
            DesktopActions::showToast(QStringLiteral("外围悬浮层数：%1 层").arg(next), anchorCenterGlobal().toPoint());
        }
    });
    connect(m_fanOverlay, &RadialFanOverlay::dismissedByUser, this, [this] { closeFan(false); });

    connect(MotionPreferences::instance(), &MotionPreferences::changed, this, [this] {
        if (MotionPreferences::reduced()) {
            if (m_geometryAnimation->state() == QAbstractAnimation::Running) {
                const QRect target = m_geometryAnimation->endValue().toRect();
                m_geometryAnimation->stop();
                setGeometry(target);
                updateBallMask();
            }
            if (m_opacityAnimation->state() == QAbstractAnimation::Running) {
                m_ballOpacity = m_opacityAnimation->endValue().toReal();
                m_opacityAnimation->stop();
            }
            m_pickupAnimation->stop();
            m_pickupPulse = 0.0;
            if (m_fanOverlay->overlayMode() == RadialFanOverlay::TapFanMode ||
                m_fanOverlay->overlayMode() == RadialFanOverlay::FlickFanMode)
                animateFanTo(m_orbitVisible);
        }
        // Functional hold/dwell timers continue with their original deadlines.
        update();
    });

    if (m_primaryPeer) {
        m_preferredDiameter = m_primaryPeer->m_preferredDiameter;
        m_dockSide = m_primaryPeer->m_dockSide;
        m_verticalFraction = m_primaryPeer->m_verticalFraction;
        syncSharedPreferencesFrom(m_primaryPeer);
        loadScreenPlacement();
        m_ballOpacity = m_idleOpacity;
    } else {
        loadPreferences();
        loadScreenPlacement();
    }
    // Size the sphere cleanly before FloatingWindow::prepare, then let adaptToScreen()
    // place it directly on its configured dock edge (never snap against the 400x400 .ui stub!).
    const int initDiam = qBound(kMinDiameter, qRound(m_preferredDiameter), kMaxDiameter);
    resize(initDiam, initDiam);
    updateBallMask();

    grabGesture(Qt::PinchGesture);
    FloatingWindow::prepare(this, false);

    m_currentScreen = m_assignedScreen ? m_assignedScreen.data() : screen();
    if (isPrimaryBall()) {
        m_outputRecoveryTimer = new QTimer(this);
        m_outputRecoveryTimer->setSingleShot(true);
        connect(m_outputRecoveryTimer, &QTimer::timeout, this, &FloatingBall::recoverVisibleAfterOutputChange);

        m_outputSettleTimer = new QTimer(this);
        m_outputSettleTimer->setSingleShot(true);
        connect(m_outputSettleTimer, &QTimer::timeout, this, &FloatingBall::recoverVisibleAfterOutputChange);

        for (QScreen *display : QGuiApplication::screens()) watchScreen(display);
        connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *display) {
            if (display) watchScreen(display);
            scheduleOutputRecovery(80, true);
        });
        connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *removed) {
            if (m_assignedScreen == removed) {
                m_assignedScreen = nullptr;
                setProperty("floatingballAssignedScreen", QVariant());
            }
            if (QPointer<FloatingBall> rep = m_screenReplicas.take(removed)) {
                delete rep.data();
            }
            m_watchedScreens.removeAll(QPointer<QScreen>(removed));
            scheduleOutputRecovery(100, true);
        });
        connect(qApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen *) {
            scheduleOutputRecovery(80, true);
        });

        adaptToScreen();
        refreshBallOpacity();

        statusMonitor()->setEnabled(m_statusOrbMode);
        if (m_dockModeEnabled) dockModel();
        refreshAttentionBearings();
        if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
            refreshSystemAudioState();
            if (m_audioPollTimer) m_audioPollTimer->start();
        }
        syncScreenReplicas();
    } else {
        if (m_assignedScreen) watchScreen(m_assignedScreen);
        if (SystemStatusMonitor *mon = statusMonitor()) {
            if (m_statusOrbMode) {
                const QString tipStr = StatusOrbRenderer::buildTooltip(mon->snapshot(), m_orbFaceConfig);
                if (!tipStr.isEmpty()) setToolTip(tipStr);
            }
            connect(mon, &SystemStatusMonitor::statusChanged, this, [this](const SystemStatusSnapshot &) {
                refreshAttentionBearings();
                update();
                if (m_orbitVisible && m_fanOverlay) m_fanOverlay->update();
            });
            connect(mon, &SystemStatusMonitor::notificationsChanged, this, [this] {
                refreshAttentionBearings();
                update();
                if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
            });
            connect(mon, &SystemStatusMonitor::inputMethodActivity, this, [this](const QString &lbl) {
                triggerImeFlash(lbl);
            });
        }
        if (AppDockModel *dock = dockModel()) {
            connect(dock, &AppDockModel::appsChanged, this, [this] {
                refreshAttentionBearings();
                if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
            });
            connect(dock, &AppDockModel::activeFullscreenChanged, this, [this](bool fs) {
                m_fullscreenTucked = (m_autoTuckFullscreen && fs);
                if (m_fullscreenTucked) tuckToEdgeCapsule(false, true);
                else if (!m_manualTucked) expandFromEdge();
            });
        }
        adaptToScreen();
        refreshAttentionBearings();
        refreshBallOpacity();
    }
}

FloatingBall::~FloatingBall()
{
    if (m_outputRecoveryTimer) m_outputRecoveryTimer->stop();
    if (m_outputSettleTimer) m_outputSettleTimer->stop();
    if (isPrimaryBall()) {
        const auto replicas = m_screenReplicas.values();
        m_screenReplicas.clear();
        for (const auto &rep : replicas) {
            if (rep) delete rep.data();
        }
    }
    removeOutsideDismissMonitor();
    m_idleTimer->stop();
    m_holdTimer->stop();
    if (m_clockTimer) m_clockTimer->stop();
    if (m_imeFlashTimer) m_imeFlashTimer->stop();
    if (m_audioPollTimer) m_audioPollTimer->stop();
    m_dwellAnimation->stop();
    m_opacityAnimation->stop();
    if (m_orbitAnimation) m_orbitAnimation->stop();
    if (m_geometryAnimation && m_geometryAnimation->state() == QAbstractAnimation::Running)
        m_geometryAnimation->stop();

    delete m_fanOverlay;
    if (isPrimaryBall()) {
        delete m_clipboardBubble;
        delete m_quickDeck;
        delete m_systemPopover;
        delete m_appLauncher;
    }
    delete ui;
}
