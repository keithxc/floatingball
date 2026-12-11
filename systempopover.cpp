#include "systempopover.h"
#include "floatingwindow.h"
#include "panelbackdrop.h"
#include "systemstatus.h"
#include <QApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>

SystemPopover::SystemPopover(SystemStatusMonitor *monitor, QWidget *parent)
    : QWidget(parent)
    , m_monitor(monitor)
    , m_net(new QNetworkAccessManager(this))
{
    setObjectName(QStringLiteral("systemPopover"));
    setProperty("floatingballSurface", true);
    setWindowTitle(QStringLiteral("FloatingBall · 控制中心"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedSize(358, 266);
    setProperty("panelBlurInset", 10);
    setProperty("panelBlurRadius", 24);

    initializeLayout();

    // Live 1s net speed/traffic sampler (runs only when visible on Wi-Fi / 4G / Hotspot page)
    m_netStatsTimer = new QTimer(this);
    m_netStatsTimer->setInterval(1000);
    connect(m_netStatsTimer, &QTimer::timeout, this, &SystemPopover::pollLiveNetStats);

    // Debounced live refresh when NetworkManager reports connectivity changes while visible
    m_netStatusRefreshDebounce = new QTimer(this);
    m_netStatusRefreshDebounce->setSingleShot(true);
    m_netStatusRefreshDebounce->setInterval(650);
    connect(m_netStatusRefreshDebounce, &QTimer::timeout, this, [this] {
        if (!isVisible()) return;
        if (m_currentPage == PageHome) {
            refreshWifi(false);
            refreshCellular();
            refreshHotspot();
        } else if (m_currentPage == PageWifi) {
            refreshWifi(false);
        } else if (m_currentPage == PageCellular) {
            refreshCellular();
        } else if (m_currentPage == PageHotspot) {
            refreshHotspot();
        }
    });

    if (m_monitor) {
        connect(m_monitor, &QObject::destroyed, this, [this] {
            setEnabled(false);
            hide();
        });
        connect(m_monitor, &SystemStatusMonitor::statusChanged, this, [this](const SystemStatusSnapshot &st) {
            syncHomeFromSnapshot();
            const QString netKey = QStringLiteral("%1|%2").arg(st.networkConnected ? 1 : 0).arg(st.networkText);
            if (netKey != m_lastMonitorNetKey) {
                m_lastMonitorNetKey = netKey;
                if (isVisible() && m_netStatusRefreshDebounce) {
                    m_netStatusRefreshDebounce->start();
                }
            }
        });
        connect(m_monitor, &SystemStatusMonitor::notificationsChanged, this, [this] {
            syncHomeFromSnapshot();
            if (m_currentPage == PageNotifications) rebuildNotificationsView();
        });
    }

    FloatingWindow::prepare(this, true);
    syncHomeFromSnapshot();
}

SystemPopover::~SystemPopover()
{
    removeOutsideDismissMonitor();
}

void SystemPopover::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (m_currentPage == PageWifi && m_wifiPassCard && m_wifiPassCard->isVisible()) {
            hideWifiPasswordPrompt();
            return;
        }
        if (m_currentPage != PageHome) showPage(PageHome);
        else hide();
        return;
    }
    QWidget::keyPressEvent(event);
}

void SystemPopover::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::ActivationChange && !isActiveWindow()) {
        if (isVisible() && m_autoDismissEnabled &&
            QGuiApplication::platformName() != QLatin1String("offscreen") &&
            m_openedTimer.isValid() && m_openedTimer.elapsed() > 260 &&
            !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) {
            hide();
        }
    }
    QWidget::changeEvent(event);
}

void SystemPopover::positionNear(const QPoint &anchorGlobal)
{
    adjustSize();
    QScreen *screen = QGuiApplication::screenAt(anchorGlobal);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
    const QRect b = screen->availableGeometry();
    const int margin = 12;
    const int h = qMax(height(), sizeHint().height());
    int x = (anchorGlobal.x() > b.center().x())
        ? (anchorGlobal.x() - width() - 26)
        : (anchorGlobal.x() + 28);
    int y = anchorGlobal.y() - h / 2;
    x = qBound(b.left() + margin, x, qMax(b.left() + margin, b.right() - width() - margin));
    y = qBound(b.top() + margin, y, qMax(b.top() + margin, b.bottom() - h - margin));
    move(x, y);
}

void SystemPopover::installOutsideDismissMonitor()
{
    if (m_outsideClickMonitor) return;
    QPointer<SystemPopover> self(this);
    m_outsideClickMonitor = PanelBackdrop::installGlobalPointerDownMonitor(this, [self](const QPoint &globalPos) {
        if (!self || !self->isVisible() || !self->m_autoDismissEnabled) return;
        if (self->m_openedTimer.isValid() && self->m_openedTimer.elapsed() < 180) return;
        if (QApplication::activePopupWidget() || QApplication::activeModalWidget()) return;
        if (self->geometry().adjusted(-4, -4, 4, 4).contains(globalPos)) return;
        self->hide();
    });
}

void SystemPopover::removeOutsideDismissMonitor()
{
    if (!m_outsideClickMonitor) return;
    PanelBackdrop::removeGlobalPointerDownMonitor(m_outsideClickMonitor);
    m_outsideClickMonitor = nullptr;
}

void SystemPopover::hideEvent(QHideEvent *event)
{
    removeOutsideDismissMonitor();
    if (m_netStatsTimer) m_netStatsTimer->stop();
    m_hasLastStats = false;
    QWidget::hideEvent(event);
}

void SystemPopover::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    FloatingWindow::paintLiquidGlass(p, rect(), 10.0, 24.0);
}

void SystemPopover::updatePopoverHeight()
{
    int targetH = 396;
    if (m_currentPage == PageHome) {
        const bool hasWwan = m_wwanAvailable || (m_homeWwanRow && m_homeWwanRow->isVisible());
        const bool hasNotif = m_notifHomeCard && !m_notifHomeCard->isHidden();
        const bool hasMpris = m_mprisVisible && m_mprisCard && !m_mprisCard->isHidden();
        targetH = (hasWwan ? 314 : 276)
                + (hasNotif ? 54 : 0)
                + (hasMpris ? 56 : 0);
    }
    if (height() == targetH) {
        if (m_statusBanner && m_statusBanner->isVisible()) positionStatusBanner();
        return;
    }
    setFixedHeight(targetH);
    if (m_statusBanner && m_statusBanner->isVisible()) positionStatusBanner();
    if (isVisible()) {
        QScreen *scr = QGuiApplication::screenAt(geometry().center());
        if (!FloatingWindow::isValidScreen(scr)) scr = screen();
        if (FloatingWindow::isValidScreen(scr)) {
            const QRect b = scr->availableGeometry();
            const int margin = 12;
            const int clampedY = qBound(b.top() + margin, y(), qMax(b.top() + margin, b.bottom() - targetH - margin));
            if (clampedY != y()) move(x(), clampedY);
        }
    }
}

void SystemPopover::positionStatusBanner()
{
    if (!m_statusBanner) return;
    m_statusBanner->adjustSize();
    const int maxW = qMax(120, width() - 40);
    const int w = qMin(maxW, qMax(84, m_statusBanner->sizeHint().width() + 4));
    const int h = qMax(26, m_statusBanner->sizeHint().height());
    m_statusBanner->setGeometry((width() - w) / 2, height() - h - 18, w, h);
    m_statusBanner->raise();
}

void SystemPopover::showStatusBanner(const QString &msg, bool isError)
{
    if (!m_statusBanner) return;
    if (msg.trimmed().isEmpty()) {
        m_statusBanner->hide();
        return;
    }
    const quint64 seq = ++m_statusBannerSeq;
    m_statusBanner->setStyleSheet(isError
        ? QStringLiteral("QLabel#floatingStatusPill { background:rgba(44,16,24,242); color:#fda4af;"
                         " border:1px solid rgba(251,113,133,130); border-radius:13px;"
                         " padding:4px 12px; font-size:11.5px; font-weight:600; }")
        : QStringLiteral("QLabel#floatingStatusPill { background:rgba(16,20,28,240); color:#93d5ff;"
                         " border:1px solid rgba(124,200,255,105); border-radius:13px;"
                         " padding:4px 12px; font-size:11.5px; font-weight:600; }"));
    const QFontMetrics fm(m_statusBanner->font());
    const QString clipped = fm.elidedText(msg.simplified(), Qt::ElideRight, qMax(100, width() - 68));
    m_statusBanner->setText(clipped);
    positionStatusBanner();
    m_statusBanner->show();
    m_statusBanner->raise();
    QPointer<SystemPopover> self(this);
    QTimer::singleShot(2200, this, [self, seq] {
        if (self && self->m_statusBanner && self->m_statusBannerSeq == seq) {
            self->m_statusBanner->hide();
        }
    });
}

void SystemPopover::revealHome(const QPoint &anchorGlobal, bool toggle)
{
    revealTab(TabHome, anchorGlobal, toggle);
}

void SystemPopover::revealTab(Tab tab, const QPoint &anchorGlobal, bool toggle)
{
    if (!m_monitor) return;
    const Page target = static_cast<Page>(qBound(0, static_cast<int>(tab), static_cast<int>(PageNotifications)));
    if (isVisible() && toggle && m_currentPage == target) {
        hide();
        return;
    }
    m_openedTimer.restart();
    showPage(target);
    positionNear(anchorGlobal);
    show();
    raise();
    activateWindow();
    installOutsideDismissMonitor();
    syncNetStatsTimer();
}

void SystemPopover::showPage(Page page)
{
    m_currentPage = page;
    m_stack->setCurrentIndex(static_cast<int>(page));
    if (page != PageHotspot && m_hsEditing) {
        m_hsEditing = false;
        if (m_hsViewCard) m_hsViewCard->show();
        if (m_hsEditCard) m_hsEditCard->hide();
    }
    if (page != PageWifi) {
        hideWifiPasswordPrompt();
    }
    syncHeaderForPage();
    syncNetStatsTimer();
    refreshCurrentPage();
    updatePopoverHeight();
}

void SystemPopover::syncHeaderForPage()
{
    const bool isHome = (m_currentPage == PageHome);
    m_backBtn->setVisible(!isHome);
    m_titleLbl->setVisible(!isHome);
    if (m_powerPill) m_powerPill->setVisible(isHome);
    if (m_hdrNotifBtn) m_hdrNotifBtn->setVisible(isHome);
    if (m_hdrOrbSettingsBtn) m_hdrOrbSettingsBtn->setVisible(isHome);
    if (m_hdrSettingsBtn) m_hdrSettingsBtn->setVisible(isHome);
    if (m_hdrLockBtn) m_hdrLockBtn->setVisible(isHome);
    if (m_hdrPowerBtn) m_hdrPowerBtn->setVisible(isHome);
    if (m_refreshBtn) m_refreshBtn->setVisible(!isHome && m_currentPage != PageNotifications);
    if (m_currentPage == PageWifi) m_titleLbl->setText(QStringLiteral("Wi-Fi"));
    else if (m_currentPage == PageCellular) m_titleLbl->setText(QStringLiteral("4G 网络"));
    else if (m_currentPage == PageHotspot) m_titleLbl->setText(QStringLiteral("个人热点"));
    else if (m_currentPage == PageBluetooth) m_titleLbl->setText(QStringLiteral("蓝牙"));
    else if (m_currentPage == PageMihomo) m_titleLbl->setText(QStringLiteral("Mihomo"));
    else if (m_currentPage == PageNotifications) m_titleLbl->setText(QStringLiteral("通知中心"));
}

void SystemPopover::refreshCurrentPage()
{
    syncHomeFromSnapshot();
    if (m_currentPage == PageHome) {
        syncVolume();
        syncBrightness();
        refreshMpris();
        refreshWifi(false);
        refreshCellular();
        refreshHotspot();
        refreshBluetooth();
        refreshMihomo();
    } else if (m_currentPage == PageWifi) {
        refreshWifi(false);
    } else if (m_currentPage == PageCellular) {
        refreshCellular();
    } else if (m_currentPage == PageHotspot) {
        refreshHotspot();
    } else if (m_currentPage == PageBluetooth) {
        refreshBluetooth();
    } else if (m_currentPage == PageNotifications) {
        rebuildNotificationsView();
    } else {
        refreshMihomo();
    }
    pollLiveNetStats();
}
