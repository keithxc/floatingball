#include "systempopover.h"
#include "systempopover_ui.h"
#include "systemstatus.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>

using namespace SystemPopoverUi;

QWidget *SystemPopover::buildHomePage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    // ---- Upper Bento Row: Left Connectivity Card + Right Toggles Column ----
    auto *upper = new QHBoxLayout();
    upper->setSpacing(10);

    // Left Bento Card: Wi-Fi / 4G (when present) / Hotspot / Bluetooth / Mihomo
    auto *connCard = new QWidget(page);
    connCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *connCol = new QVBoxLayout(connCard);
    connCol->setContentsMargins(7, 6, 7, 6);
    connCol->setSpacing(2);

    auto makeConnRow = [&](const QString &title, const QString &initSub, FloatingIcons::Icon icon,
                           const QColor &badgeBg, QToolButton **outBadge, QLabel **outSub,
                           const QString &orbTip, std::function<void()> onOrbToggle,
                           std::function<void()> onOpenDetail) {
        auto *rowHost = new QWidget(connCard);
        rowHost->setMinimumHeight(37);
        auto *hl = new QHBoxLayout(rowHost);
        hl->setContentsMargins(3, 1, 2, 1);
        hl->setSpacing(6);

        // Left circular Liquid Glass orb: direct 1-tap toggle!
        auto *orbBtn = new QToolButton(rowHost);
        orbBtn->setCursor(Qt::PointingHandCursor);
        orbBtn->setToolTip(orbTip);
        styleCircleOrbBtn(orbBtn, icon, badgeBg, QColor("#e2e8f0"), false, 30);
        connect(orbBtn, &QToolButton::clicked, this, [onOrbToggle] { onOrbToggle(); });
        hl->addWidget(orbBtn);

        // Right text + chevron area: drill smoothly into dedicated detail subpage!
        auto *detailBtn = new QPushButton(rowHost);
        detailBtn->setObjectName(QStringLiteral("connRow"));
        detailBtn->setCursor(Qt::PointingHandCursor);
        detailBtn->setMinimumHeight(35);
        auto *dl = new QHBoxLayout(detailBtn);
        dl->setContentsMargins(3, 1, 3, 1);
        dl->setSpacing(2);

        auto *textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(0);
        auto *tLbl = new QLabel(title, detailBtn);
        tLbl->setObjectName(QStringLiteral("rowTitle"));
        tLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *sLbl = new QLabel(initSub, detailBtn);
        sLbl->setObjectName(QStringLiteral("rowSub"));
        sLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        textCol->addWidget(tLbl);
        textCol->addWidget(sLbl);
        dl->addLayout(textCol, 1);

        auto *chev = new QLabel(detailBtn);
        chev->setPixmap(FloatingIcons::make(FloatingIcons::ChevronRight, QColor(226, 232, 240, 140), 13).pixmap(13, 13));
        chev->setAttribute(Qt::WA_TransparentForMouseEvents);
        dl->addWidget(chev);

        connect(detailBtn, &QPushButton::clicked, this, [onOpenDetail] { onOpenDetail(); });
        hl->addWidget(detailBtn, 1);

        if (outBadge) *outBadge = orbBtn;
        if (outSub) *outSub = sLbl;
        return rowHost;
    };

    connCol->addWidget(makeConnRow(QStringLiteral("Wi-Fi"), QStringLiteral("检测中…"),
                                   FloatingIcons::Wifi, QColor("#2563eb"),
                                   &m_homeWifiBadge, &m_homeWifiSub,
                                   QStringLiteral("点击圆标一键开关 Wi-Fi"),
                                   [this] { toggleWifiRadio(); },
                                   [this] { showPage(PageWifi); }));
    m_homeWwanRow = makeConnRow(QStringLiteral("4G 网络"), QStringLiteral("已关闭"),
                                FloatingIcons::Cellular, QColor(255, 255, 255, 28),
                                &m_homeWwanBadge, &m_homeWwanSub,
                                QStringLiteral("点击圆标一键开关 4G 网络"),
                                [this] { toggleWwanRadio(); },
                                [this] { showPage(PageCellular); });
    m_homeWwanRow->hide();
    connCol->addWidget(m_homeWwanRow);
    connCol->addWidget(makeConnRow(
#ifdef Q_OS_MACOS
                                   QStringLiteral("互联网共享"), QStringLiteral("未开启"),
                                   FloatingIcons::Hotspot, QColor(255, 255, 255, 28),
                                   &m_homeHotspotBadge, &m_homeHotspotSub,
                                   QStringLiteral("点击打开 macOS 互联网共享设置"),
                                   [this] { toggleHotspot(); },
                                   [this] { toggleHotspot(); }
#else
                                   QStringLiteral("个人热点"), m_hsSsid + QStringLiteral(" · WPA3"),
                                   FloatingIcons::Hotspot, QColor(255, 255, 255, 28),
                                   &m_homeHotspotBadge, &m_homeHotspotSub,
                                   QStringLiteral("点击圆标一键开关个人热点"),
                                   [this] { toggleHotspot(); },
                                   [this] { showPage(PageHotspot); }
#endif
                                   ));
    connCol->addWidget(makeConnRow(QStringLiteral("蓝牙"), QStringLiteral("检测中…"),
                                   FloatingIcons::Bluetooth, QColor("#3b82f6"),
                                   &m_homeBtBadge, &m_homeBtSub,
                                   QStringLiteral("点击圆标一键开关蓝牙"),
                                   [this] { toggleBluetoothPower(); },
                                   [this] { showPage(PageBluetooth); }));
    connCol->addWidget(makeConnRow(QStringLiteral("Mihomo"), QStringLiteral("规则 · 检测中"),
                                   FloatingIcons::Proxy, QColor("#10b981"),
                                   &m_homeMhBadge, &m_homeMhSub,
                                   QStringLiteral("点击圆标轮切 规则 / 全局 / 直连"),
                                   [this] {
                                       const QString next = (m_mhMode == QLatin1String("rule"))
                                           ? QStringLiteral("global")
                                           : (m_mhMode == QLatin1String("global")
                                                  ? QStringLiteral("direct")
                                                  : QStringLiteral("rule"));
                                       setMihomoMode(next);
                                   },
                                   [this] { showPage(PageMihomo); }));
    upper->addWidget(connCard, 168);

    // Right Bento Column: DND wide pill on top + two slender iOS-style vertical sliders below
    auto *rightCol = new QVBoxLayout();
    rightCol->setSpacing(9);

    // DND Wide Card (distinct crescent Moon icon so it never duplicates the header Bell)
    m_dndTile = new QPushButton(page);
    m_dndTile->setObjectName(QStringLiteral("dndCard"));
    m_dndTile->setCursor(Qt::PointingHandCursor);
    m_dndTile->setFixedHeight(48);
    auto *dndRow = new QHBoxLayout(m_dndTile);
    dndRow->setContentsMargins(8, 5, 8, 5);
    dndRow->setSpacing(7);
    m_dndBadge = new QLabel(m_dndTile);
    m_dndBadge->setAttribute(Qt::WA_TransparentForMouseEvents);
    styleCircleBadge(m_dndBadge, FloatingIcons::Moon, QColor(255, 255, 255, 12), QColor("#cbd5e1"), 28);
    dndRow->addWidget(m_dndBadge);
    auto *dndText = new QVBoxLayout();
    dndText->setContentsMargins(0, 0, 0, 0);
    dndText->setSpacing(1);
    auto *dndTitle = new QLabel(QStringLiteral("勿扰模式"), m_dndTile);
    dndTitle->setObjectName(QStringLiteral("rowTitle"));
    dndTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dndSub = new QLabel(QStringLiteral("已关闭"), m_dndTile);
    m_dndSub->setObjectName(QStringLiteral("rowSub"));
    m_dndSub->setAttribute(Qt::WA_TransparentForMouseEvents);
    dndText->addWidget(dndTitle);
    dndText->addWidget(m_dndSub);
    dndRow->addLayout(dndText, 1);
    connect(m_dndTile, &QPushButton::clicked, this, [this] {
        if (!m_monitor) return;
        showStatusBanner(m_monitor->toggleDoNotDisturb());
        syncHomeFromSnapshot();
    });
    rightCol->addWidget(m_dndTile);

    auto *slidersRow = buildHomeSliders(page);

    rightCol->addLayout(slidersRow, 1);

    upper->addLayout(rightCol, 122);
    v->addLayout(upper);

    // ---- Auto-Hiding Unread Notification Banner (replaces system notification bar) ----
    m_notifHomeCard = new QPushButton(page);
    m_notifHomeCard->setObjectName(QStringLiteral("notifBanner"));
    m_notifHomeCard->setCursor(Qt::PointingHandCursor);
    m_notifHomeCard->setMinimumHeight(46);
    auto *nRow = new QHBoxLayout(m_notifHomeCard);
    nRow->setContentsMargins(9, 6, 9, 6);
    nRow->setSpacing(8);

    m_notifHomeIcon = new QLabel(m_notifHomeCard);
    m_notifHomeIcon->setFixedSize(28, 28);
    m_notifHomeIcon->setAlignment(Qt::AlignCenter);
    m_notifHomeIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
    nRow->addWidget(m_notifHomeIcon);

    auto *nText = new QVBoxLayout();
    nText->setContentsMargins(0, 0, 0, 0);
    nText->setSpacing(1);
    m_notifHomeTitle = new QLabel(m_notifHomeCard);
    m_notifHomeTitle->setObjectName(QStringLiteral("rowTitle"));
    m_notifHomeTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_notifHomeSub = new QLabel(m_notifHomeCard);
    m_notifHomeSub->setObjectName(QStringLiteral("rowSub"));
    m_notifHomeSub->setAttribute(Qt::WA_TransparentForMouseEvents);
    nText->addWidget(m_notifHomeTitle);
    nText->addWidget(m_notifHomeSub);
    nRow->addLayout(nText, 1);

    auto *nChev = new QLabel(m_notifHomeCard);
    nChev->setPixmap(FloatingIcons::make(FloatingIcons::ChevronRight, QColor("#fda4af"), 14).pixmap(14, 14));
    nChev->setAttribute(Qt::WA_TransparentForMouseEvents);
    nRow->addWidget(nChev);

    connect(m_notifHomeCard, &QPushButton::clicked, this, [this] { showPage(PageNotifications); });
    m_notifHomeCard->hide();
    v->addWidget(m_notifHomeCard);

    buildMediaCard(page);
    v->addWidget(m_mprisCard);
    v->addStretch(1);

    return page;
}

void SystemPopover::syncHomeFromSnapshot()
{
    if (!m_monitor) return;
    const SystemStatusSnapshot &st = m_monitor->snapshot();

    syncPowerPill(st);

    // Home Wi-Fi row (harmonized Obsidian Jewel Glass orb)
    const bool wifiOn = !m_cachedWifiSsid.isEmpty() && m_wifiRadioEnabled && !m_hsActive;
    styleCircleOrbBtn(m_homeWifiBadge, FloatingIcons::Wifi,
                      wifiOn ? QColor(56, 152, 255, 62) : QColor(255, 255, 255, 12),
                      wifiOn ? QColor("#bae6fd") : QColor("#94a3b8"), wifiOn, 30);
    if (m_hsActive) {
        m_homeWifiSub->setText(QStringLiteral("热点共享中"));
    } else if (wifiOn) {
        m_homeWifiSub->setText(elideText(QStringLiteral("%1 · %2%").arg(m_cachedWifiSsid).arg(m_cachedWifiSignal), 19));
    } else {
        m_homeWifiSub->setText(m_wifiRadioEnabled ? QStringLiteral("未连接") : QStringLiteral("已关闭"));
    }

    // Home 4G WWAN row
    if (m_homeWwanRow) {
        m_homeWwanRow->setVisible(m_wwanAvailable);
        styleCircleOrbBtn(m_homeWwanBadge, FloatingIcons::Cellular,
                          m_wwanEnabled ? QColor(52, 211, 153, 56) : QColor(255, 255, 255, 12),
                          m_wwanEnabled ? QColor("#a7f3d0") : QColor("#94a3b8"), m_wwanEnabled, 30);
        if (!m_wwanEnabled) m_homeWwanSub->setText(QStringLiteral("已关闭"));
        else if (m_wwanConnected) {
            const QString tech = m_cellTech.isEmpty() ? QStringLiteral("4G") : m_cellTech;
            m_homeWwanSub->setText(m_cellSignal >= 0
                ? QStringLiteral("%1 · %2%").arg(tech).arg(m_cellSignal)
                : QStringLiteral("已连接 · %1").arg(tech));
        } else m_homeWwanSub->setText(QStringLiteral("已开启"));
    }

    // Home Hotspot row
    styleCircleOrbBtn(m_homeHotspotBadge, FloatingIcons::Hotspot,
                      m_hsActive ? QColor(52, 211, 153, 56) : QColor(255, 255, 255, 12),
                      m_hsActive ? QColor("#a7f3d0") : QColor("#94a3b8"), m_hsActive, 30);
#ifdef Q_OS_MACOS
    m_homeHotspotSub->setText(m_hsActive ? QStringLiteral("共享中") : QStringLiteral("未开启"));
#else
    if (m_hsActive) {
        const QString sec = m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2");
        const QString sub = m_hsClients.isEmpty()
            ? QStringLiteral("%1 · %2").arg(m_hsSsid, sec)
            : QStringLiteral("%1 · %2台").arg(m_hsSsid).arg(m_hsClients.size());
        m_homeHotspotSub->setText(elideText(sub, 19));
    } else {
        m_homeHotspotSub->setText(QStringLiteral("已关闭"));
    }
#endif

    // Home Bluetooth row
    const bool btOn = st.bluetoothPowered || m_btPowered;
    styleCircleOrbBtn(m_homeBtBadge, FloatingIcons::Bluetooth,
                      btOn ? QColor(56, 152, 255, 62) : QColor(255, 255, 255, 12),
                      btOn ? QColor("#bae6fd") : QColor("#94a3b8"), btOn, 30);
    if (!btOn) m_homeBtSub->setText(QStringLiteral("已关闭"));
    else if (!m_cachedBtSummary.isEmpty()) m_homeBtSub->setText(elideText(m_cachedBtSummary, 19));
    else m_homeBtSub->setText(QStringLiteral("已开启"));

    // Home Mihomo row
    const QColor mhBg = !m_mhReachable ? QColor(255, 255, 255, 12)
                        : (m_mhMode == QLatin1String("direct") ? QColor(245, 158, 11, 58)
                           : (m_mhMode == QLatin1String("global") ? QColor(56, 152, 255, 62)
                                                                  : QColor(52, 211, 153, 56)));
    const QColor mhFg = !m_mhReachable ? QColor("#94a3b8")
                        : (m_mhMode == QLatin1String("direct") ? QColor("#fde68a")
                           : (m_mhMode == QLatin1String("global") ? QColor("#bae6fd")
                                                                  : QColor("#a7f3d0")));
    styleCircleOrbBtn(m_homeMhBadge, FloatingIcons::Proxy, mhBg, mhFg, m_mhReachable, 30);
    if (m_mhReachable) {
        const QString modeCn = (m_mhMode == QLatin1String("global")) ? QStringLiteral("全局")
                             : (m_mhMode == QLatin1String("direct") ? QStringLiteral("直连") : QStringLiteral("规则"));
        const QString tunTxt = m_mhTunEnabled ? QStringLiteral("TUN 开") : QStringLiteral("无TUN");
        m_homeMhSub->setText(QStringLiteral("%1 · %2").arg(modeCn, tunTxt));
    } else {
        m_homeMhSub->setText(QStringLiteral("本地未连接"));
    }

    // DND Wide Card (distinct Moon icon)
    m_dndTile->setProperty("on", st.dndEnabled);
    repolish(m_dndTile);
    styleCircleBadge(m_dndBadge, FloatingIcons::Moon,
                     st.dndEnabled ? QColor(139, 92, 246, 68) : QColor(255, 255, 255, 12),
                     st.dndEnabled ? QColor("#ede9fe") : QColor("#94a3b8"), 28,
                     st.dndEnabled ? QColor(167, 139, 250, 150) : QColor(255, 255, 255, 24));
    m_dndSub->setText(st.dndEnabled ? QStringLiteral("已开启") : QStringLiteral("已关闭"));

    // Header Bell Button + Auto-Hiding Unread Notification Banner
    const QList<NotificationItem> unreadList = m_monitor->unreadNotifications();
    const int unreadCount = qMax(unreadList.size(), st.unreadNotifications);
    if (m_hdrNotifBtn) {
        m_hdrNotifBtn->setProperty("unread", unreadCount > 0 ? QStringLiteral("true") : QStringLiteral("false"));
        m_hdrNotifBtn->setIcon(FloatingIcons::make(
            FloatingIcons::Bell, unreadCount > 0 ? QColor("#ff6b8a") : QColor("#e2e8f0"), 15));
        m_hdrNotifBtn->setToolTip(unreadCount > 0
            ? QStringLiteral("通知中心 · %1 条未读消息").arg(unreadCount)
            : QStringLiteral("通知中心"));
        repolish(m_hdrNotifBtn);
    }
    if (m_notifHomeCard) {
        if (unreadCount > 0) {
            if (!unreadList.isEmpty()) {
                const NotificationItem &latest = unreadList.first();
                const QIcon ico = latest.icon.isNull()
                    ? FloatingIcons::make(FloatingIcons::Bell, QColor("#ff6b8a"), 22)
                    : latest.icon;
                m_notifHomeIcon->setPixmap(ico.pixmap(26, 26));
                const QString preview = latest.previewText();
                m_notifHomeTitle->setText(elideText(
                    preview.isEmpty() ? latest.displayAppName()
                                      : QStringLiteral("%1 · %2").arg(latest.displayAppName(), preview),
                    24));
            } else {
                m_notifHomeIcon->setPixmap(
                    FloatingIcons::make(FloatingIcons::Bell, QColor("#ff6b8a"), 22).pixmap(22, 22));
                m_notifHomeTitle->setText(elideText(
                    st.lastNotificationSummary.isEmpty() ? QStringLiteral("收到新通知") : st.lastNotificationSummary,
                    24));
            }
            m_notifHomeSub->setText(QStringLiteral("%1 条未读消息 · 点按查看全部").arg(unreadCount));
            m_notifHomeCard->show();
        } else {
            m_notifHomeCard->hide();
        }
    }
    updatePopoverHeight();
}
