#include "systempopover.h"
#include "systempopover_ui.h"
#include "panelkeyboard.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "floatingwindow.h"
#include "panelbackdrop.h"
#include "systemstatus.h"
#include <QApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QNetworkAccessManager>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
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
    setWindowTitle(UiLanguage::text("FloatingBall · 控制中心"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_TranslucentBackground);
    resize(384, 380);
    setMinimumSize(0, 0);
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
    setAutoFillBackground(false);
    syncHomeFromSnapshot();
    PanelKeyboard::install(this, [this] {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        keyPressEvent(&escape);
    });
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
    QScreen *screen = QGuiApplication::screenAt(anchorGlobal);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
    const QRect b = screen->availableGeometry();
    const int margin = 12;
    int naturalW = 384;
    if (m_stack && m_stack->count() > PageHome) {
        if (auto *scroll = qobject_cast<QScrollArea *>(m_stack->widget(PageHome))) {
            if (QWidget *page = scroll->widget())
                naturalW = qMax(naturalW, qMin(412, page->sizeHint().width() + 38));
        }
    }
    if (auto *header = findChild<QWidget *>(QStringLiteral("ccHeader")))
        naturalW = qMax(naturalW, qMin(412, header->sizeHint().width() + 38));
    resize(qMin(qMax(naturalW, width()), qMax(1, b.width() - 2 * margin)),
           qMin(height(), qMax(1, b.height() - 2 * margin)));
    updatePopoverHeight();
    const int h = height();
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
    if (m_statusBanner && m_statusBanner->isVisible()) m_statusBanner->hide();
    if (m_hsPassRevealed) {
        m_hsPassRevealed = false;
        rebuildHotspotView();
    }
    QWidget::hideEvent(event);
}

void SystemPopover::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
}

void SystemPopover::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    FloatingWindow::paintLiquidGlass(p, rect(), 10.0, 24.0);
}

void SystemPopover::updatePopoverHeight()
{
    // Page content scrolls independently of the available screen height. Respect
    // the selected screen even before the tool window has been shown there.
    QScreen *scr = property("floatingballAssignedScreen").value<QScreen *>();
    if (!FloatingWindow::isValidScreen(scr)) scr = screen();
    const int available = FloatingWindow::isValidScreen(scr)
        ? qMax(1, scr->availableGeometry().height() - 24) : 600;
    const int contentW = qMax(1, width() - 38);
    int preferred = m_currentPage == PageHome ? 340 : 500;
    if (m_currentPage == PageHome && m_stack && m_stack->currentWidget()) {
        if (auto *scroll = qobject_cast<QScrollArea *>(m_stack->currentWidget())) {
            if (QWidget *page = scroll->widget()) {
                if (QLayout *l = page->layout()) l->activate();
                const int contentH = page->hasHeightForWidth()
                    ? page->heightForWidth(contentW) : page->sizeHint().height();
                int chromeH = 42; // outer(20) + card top/bottom(20) + rounding(2)
                if (auto *card = findChild<QWidget *>(QStringLiteral("ccCard"), Qt::FindDirectChildrenOnly)) {
                    if (auto *cardLayout = card->layout()) {
                        for (int i = 0; i < cardLayout->count(); ++i) {
                            QWidget *w = cardLayout->itemAt(i)->widget();
                            if (!w || w == m_stack || w->isHidden()) continue;
                            const int wh = qMax(w->minimumHeight(), w->hasHeightForWidth()
                                ? w->heightForWidth(contentW)
                                : qMax(w->minimumSizeHint().height(), w->sizeHint().height()));
                            chromeH += wh + cardLayout->spacing();
                        }
                    }
                }
                preferred = qMax(320, contentH + chromeH);
            }
        }
    }
    int subpageBannerExtra = 0;
    if (m_currentPage != PageHome && m_statusBanner && !m_statusBanner->isHidden()) {
        const int bh = qMax(m_statusBanner->minimumHeight(), m_statusBanner->hasHeightForWidth()
            ? m_statusBanner->heightForWidth(contentW)
            : qMax(m_statusBanner->minimumSizeHint().height(), m_statusBanner->sizeHint().height()));
        subpageBannerExtra = bh + 8;
    }
    const int targetH = qMin(available, m_currentPage == PageHome
        ? preferred : qMax(preferred, fontMetrics().height() * 22) + subpageBannerExtra);
    resize(width(), targetH);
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
    // Managed by ccCard's bottom QVBoxLayout slot so the popover extends downward without covering content.
}

void SystemPopover::showStatusBanner(const QString &msg, bool isError)
{
    if (!m_statusBanner) return;
    if (msg.trimmed().isEmpty()) {
        if (m_statusBanner->isVisible()) {
            m_statusBanner->hide();
            updatePopoverHeight();
        }
        return;
    }
    const quint64 seq = ++m_statusBannerSeq;
    if (auto *pill = dynamic_cast<SystemPopoverUi::SmoothStatusPill *>(m_statusBanner)) {
        pill->setErrorTone(isError);
    } else {
        m_statusBanner->setStyleSheet(isError
            ? QStringLiteral("QLabel#floatingStatusPill { background:rgba(44,16,24,242); color:#fda4af;"
                             " border:1px solid rgba(251,113,133,130); border-radius:13px;"
                             " padding:5px 14px; font-weight:600; }")
            : QStringLiteral("QLabel#floatingStatusPill { background:rgba(16,20,28,240); color:#93d5ff;"
                             " border:1px solid rgba(124,200,255,105); border-radius:13px;"
                             " padding:5px 14px; font-weight:600; }"));
    }
    m_statusBanner->setTextFormat(Qt::PlainText);
    m_statusBanner->setText(msg.simplified());
    m_statusBanner->ensurePolished();
    m_statusBanner->show();
    updatePopoverHeight();
    QPointer<SystemPopover> self(this);
    QTimer::singleShot(2200, this, [self, seq] {
        if (self && self->m_statusBanner && self->m_statusBannerSeq == seq) {
            self->m_statusBanner->hide();
            self->updatePopoverHeight();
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
    const Page target = static_cast<Page>(qBound(0, static_cast<int>(tab), static_cast<int>(PageTailscale)));
    if (isVisible() && toggle && m_currentPage == target) {
        hide();
        return;
    }
    m_openedTimer.restart();
    showPage(target);
    positionNear(anchorGlobal);
    show();
    raise();
    PanelKeyboard::begin(this);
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
    if (page != PageHotspot && m_hsPassRevealed) {
        m_hsPassRevealed = false;
        rebuildHotspotView();
    }
    if (page != PageWifi) {
        hideWifiPasswordPrompt();
    }
    syncHeaderForPage();
    syncNetStatsTimer();
    refreshCurrentPage();
    updatePopoverHeight();
    PanelKeyboard::refresh(this);
    if (PanelKeyboard::active(this)) {
        QTimer::singleShot(0, this, [this] {
            if (!isVisible()) return;
            const auto order = PanelKeyboard::focusOrder(this);
            if (!order.isEmpty()) order.first()->setFocus(Qt::TabFocusReason);
        });
    }
}

void SystemPopover::syncHeaderForPage()
{
    const bool isHome = (m_currentPage == PageHome);
    m_backBtn->setVisible(!isHome);
    m_titleLbl->setVisible(!isHome);
    if (m_headerUtilities) m_headerUtilities->setVisible(isHome);
    if (m_powerPill) m_powerPill->setVisible(isHome);
    if (m_refreshBtn) m_refreshBtn->setVisible(!isHome && m_currentPage != PageNotifications);
    if (m_currentPage == PageWifi) m_titleLbl->setText(QStringLiteral("Wi-Fi"));
    else if (m_currentPage == PageCellular) m_titleLbl->setText(UiLanguage::text("4G 网络"));
    else if (m_currentPage == PageHotspot) m_titleLbl->setText(UiLanguage::text("个人热点"));
    else if (m_currentPage == PageBluetooth) m_titleLbl->setText(UiLanguage::text("蓝牙"));
    else if (m_currentPage == PageMihomo) m_titleLbl->setText(QStringLiteral("Mihomo"));
    else if (m_currentPage == PageNotifications) m_titleLbl->setText(UiLanguage::text("通知中心"));
    else if (m_currentPage == PageDisplay) m_titleLbl->setText(UiLanguage::text("多显示器亮度"));
    else if (m_currentPage == PageTailscale) m_titleLbl->setText(QStringLiteral("Tailscale"));
    if (m_titleLbl && m_titleLbl->parentWidget() && m_titleLbl->parentWidget()->layout())
        m_titleLbl->parentWidget()->layout()->invalidate();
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
        refreshTailscale();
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
    } else if (m_currentPage == PageDisplay) {
        syncBrightness();
    } else if (m_currentPage == PageTailscale) {
        refreshTailscale();
    } else if (m_currentPage == PageMihomo) {
        refreshMihomo();
    }
    pollLiveNetStats();
}
