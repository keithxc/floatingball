#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systemstatus.h"
#include <QHBoxLayout>
#include <QFontMetrics>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>

using namespace SystemPopoverUi;

namespace {
// The two tiles share the available width, or stack when their preferred
// widths no longer fit. Unlike a row of indivisible tiles, each stacked tile
// can still shrink with the viewport at large system font sizes.
class BentoLayout final : public QLayout
{
public:
    explicit BentoLayout(bool equalSplit = false) : m_equalSplit(equalSplit)
    {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(10);
    }
    ~BentoLayout() override { while (auto *item = takeAt(0)) delete item; }
    void addItem(QLayoutItem *item) override { m_items.append(item); invalidate(); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int i) const override { return m_items.value(i); }
    QLayoutItem *takeAt(int i) override
    {
        if (i < 0 || i >= count()) return nullptr;
        auto *item = m_items.takeAt(i);
        invalidate();
        return item;
    }
    QSize minimumSize() const override
    {
        QSize result;
        for (auto *item : m_items) result = result.expandedTo(item->minimumSize());
        // The page can always scroll vertically.
        return QSize(0, result.height());
    }
    QSize sizeHint() const override
    {
        if (count() != 2) return QSize(370, 0);
        const int natural = itemAt(0)->sizeHint().expandedTo(itemAt(0)->minimumSize()).width()
            + spacing() + itemAt(1)->sizeHint().expandedTo(itemAt(1)->minimumSize()).width();
        const int w = qMax(368, natural);
        return QSize(w, heightForWidth(w));
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, width, 0), false); }
    void setGeometry(const QRect &rect) override { QLayout::setGeometry(rect); arrange(rect, true); }
private:
    int arrange(const QRect &rect, bool apply) const
    {
        if (count() != 2) return 0;
        const int width = qMax(0, rect.width());
        // Measure the real cards, including translated titles, fallback tiles,
        // toggle badges and the font-scaled slider minima.
        const int leftNeed = qMax(1, itemAt(0)->sizeHint().expandedTo(itemAt(0)->minimumSize()).width());
        const int rightNeed = qMax(1, itemAt(1)->sizeHint().expandedTo(itemAt(1)->minimumSize()).width());
        const bool split = width >= leftNeed + spacing() + rightNeed;
        auto itemHeight = [](QLayoutItem *item, int w) {
            return qMax(item->minimumSize().height(), item->hasHeightForWidth()
                ? item->heightForWidth(w) : item->sizeHint().height());
        };
        if (split) {
            const int avail = width - spacing();
            const int targetLeft = m_equalSplit ? (avail / 2) : (avail * 56 / 100);
            const int leftWidth = qBound(leftNeed, targetLeft, avail - rightNeed);
            const int rightWidth = avail - leftWidth;
            const int tallest = qMax(itemHeight(itemAt(0), leftWidth), itemHeight(itemAt(1), rightWidth));
            if (apply) {
                const QRect parentRect(rect.x(), rect.y(), width, tallest);
                const Qt::LayoutDirection dir = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
                itemAt(0)->setGeometry(QStyle::visualRect(dir, parentRect, QRect(rect.x(), rect.y(), leftWidth, tallest)));
                itemAt(1)->setGeometry(QStyle::visualRect(dir, parentRect, QRect(rect.x() + leftWidth + spacing(), rect.y(), rightWidth, tallest)));
            }
            return tallest;
        }
        int y = 0;
        for (int i = 0; i < count(); ++i) {
            auto *item = itemAt(i);
            const int h = itemHeight(item, width);
            if (apply) {
                const QRect logical(rect.x(), rect.y() + y, width, h);
                item->setGeometry(QStyle::visualRect(parentWidget() ? parentWidget()->layoutDirection()
                    : Qt::LeftToRight, QRect(rect.x(), rect.y(), width, h), logical));
            }
            y += h + spacing();
        }
        return qMax(0, y - spacing());
    }
    bool m_equalSplit = false;
    QList<QLayoutItem *> m_items;
};
} // namespace

QWidget *SystemPopover::buildHomePage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    auto makeConnRow = [&](QWidget *hostParent, const QString &title, const QString &initSub,
                           FloatingIcons::Icon icon, const QColor &badgeBg,
                           QToolButton **outBadge, QLabel **outSub,
                           const QString &orbTip, std::function<void()> onOrbToggle,
                           std::function<void()> onOpenDetail) {
        auto *rowHost = new QWidget(hostParent);
        rowHost->setMinimumHeight(40);
        auto *hl = new QHBoxLayout(rowHost);
        hl->setContentsMargins(3, 2, 2, 2);
        hl->setSpacing(7);

        // Left circular Liquid Glass orb: direct 1-tap toggle!
        auto *orbBtn = new QToolButton(rowHost);
        orbBtn->setCursor(Qt::PointingHandCursor);
        orbBtn->setToolTip(orbTip);
        styleCircleOrbBtn(orbBtn, icon, badgeBg, QColor("#e2e8f0"), false, 32);
        connect(orbBtn, &QToolButton::clicked, this, [onOrbToggle] { onOrbToggle(); });
        hl->addWidget(orbBtn);

        // Right text + chevron area: drill smoothly into dedicated detail subpage!
        auto *detailBtn = new LayoutButton(rowHost);
        detailBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        detailBtn->setObjectName(QStringLiteral("connRow"));
        detailBtn->setCursor(Qt::PointingHandCursor);
        detailBtn->setMinimumHeight(36);
        auto *dl = new QHBoxLayout(detailBtn);
        dl->setContentsMargins(4, 2, 3, 2);
        dl->setSpacing(3);

        auto *textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(1);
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

    // ---- Upper Bento Row: Hardware Connectivity Card + Right DND & Sliders ----
    auto *upper = new BentoLayout(false);
    upper->setSpacing(10);

    auto *connCard = new QWidget(page);
    connCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *connCol = new QVBoxLayout(connCard);
    connCol->setContentsMargins(8, 7, 8, 7);
    connCol->setSpacing(3);

    connCol->addWidget(makeConnRow(connCard, QStringLiteral("Wi-Fi"), UiLanguage::text("检测中…"),
                                   FloatingIcons::Wifi, QColor("#2563eb"),
                                   &m_homeWifiBadge, &m_homeWifiSub,
                                   UiLanguage::text("点击圆标一键开关 Wi-Fi"),
                                   [this] { toggleWifiRadio(); },
                                   [this] { showPage(PageWifi); }));
    m_homeWwanRow = makeConnRow(connCard, UiLanguage::text("4G 网络"), UiLanguage::text("已关闭"),
                                FloatingIcons::Cellular, QColor(255, 255, 255, 28),
                                &m_homeWwanBadge, &m_homeWwanSub,
                                UiLanguage::text("点击圆标一键开关 4G 网络"),
                                [this] { toggleWwanRadio(); },
                                [this] { showPage(PageCellular); });
    m_homeWwanRow->hide();
    connCol->addWidget(m_homeWwanRow);
    connCol->addWidget(makeConnRow(connCard,
#ifdef Q_OS_MACOS
                                   UiLanguage::text("互联网共享"), UiLanguage::text("未开启"),
                                   FloatingIcons::Hotspot, QColor(255, 255, 255, 28),
                                   &m_homeHotspotBadge, &m_homeHotspotSub,
                                   UiLanguage::text("点击打开 macOS 互联网共享设置"),
                                   [this] { toggleHotspot(); },
                                   [this] { toggleHotspot(); }
#else
                                   UiLanguage::text("个人热点"), m_hsSsid + QStringLiteral(" · WPA3"),
                                   FloatingIcons::Hotspot, QColor(255, 255, 255, 28),
                                   &m_homeHotspotBadge, &m_homeHotspotSub,
                                   UiLanguage::text("点击圆标一键开关个人热点"),
                                   [this] { toggleHotspot(); },
                                   [this] { showPage(PageHotspot); }
#endif
                                   ));
    connCol->addWidget(makeConnRow(connCard, UiLanguage::text("蓝牙"), UiLanguage::text("检测中…"),
                                   FloatingIcons::Bluetooth, QColor("#3b82f6"),
                                   &m_homeBtBadge, &m_homeBtSub,
                                   UiLanguage::text("点击圆标一键开关蓝牙"),
                                   [this] { toggleBluetoothPower(); },
                                   [this] { showPage(PageBluetooth); }));
    upper->addWidget(connCard);

    // Right Bento Column: DND wide pill on top + two slender iOS-style vertical sliders below
    auto *rightHost = new QWidget(page);
    auto *rightCol = new QVBoxLayout(rightHost);
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->setSpacing(9);

    // DND Wide Card (distinct crescent Moon icon so it never duplicates the header Bell)
    m_dndTile = new LayoutButton(page);
    m_dndTile->setObjectName(QStringLiteral("dndCard"));
    m_dndTile->setCursor(Qt::PointingHandCursor);
    m_dndTile->setMinimumHeight(AdaptiveUi::minControlHeight(font(), 24));
    auto *dndRow = new QHBoxLayout(m_dndTile);
    dndRow->setContentsMargins(9, 6, 9, 6);
    dndRow->setSpacing(8);
    m_dndBadge = new QLabel(m_dndTile);
    m_dndBadge->setAttribute(Qt::WA_TransparentForMouseEvents);
    styleCircleBadge(m_dndBadge, FloatingIcons::Moon, QColor(255, 255, 255, 12), QColor("#cbd5e1"), 30);
    dndRow->addWidget(m_dndBadge);
    auto *dndText = new QVBoxLayout();
    dndText->setContentsMargins(0, 0, 0, 0);
    dndText->setSpacing(1);
    auto *dndTitle = new QLabel(UiLanguage::text("勿扰模式"), m_dndTile);
    dndTitle->setObjectName(QStringLiteral("rowTitle"));
    dndTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dndSub = new QLabel(UiLanguage::text("已关闭"), m_dndTile);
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

    upper->addWidget(rightHost);
    v->addLayout(upper);

    // ---- Network Routing & Overlay Strip (Mihomo + Tailscale side-by-side Bento cards) ----
    auto *netStrip = new BentoLayout(true);
    netStrip->setSpacing(10);

    auto *mhCard = new QWidget(page);
    mhCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *mhLay = new QVBoxLayout(mhCard);
    mhLay->setContentsMargins(7, 5, 7, 5);
    mhLay->setSpacing(0);
    mhLay->addWidget(makeConnRow(mhCard, QStringLiteral("Mihomo"), UiLanguage::text("规则 · 检测中"),
                                 FloatingIcons::Proxy, QColor("#10b981"),
                                 &m_homeMhBadge, &m_homeMhSub,
                                 UiLanguage::text("点击圆标轮切 规则 / 全局 / 直连"),
                                 [this] {
                                     const QString next = (m_mhMode == QLatin1String("rule"))
                                         ? QStringLiteral("global")
                                         : (m_mhMode == QLatin1String("global")
                                                ? QStringLiteral("direct")
                                                : QStringLiteral("rule"));
                                     setMihomoMode(next);
                                 },
                                 [this] { showPage(PageMihomo); }));
    netStrip->addWidget(mhCard);

    auto *tsCard = new QWidget(page);
    tsCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *tsLay = new QVBoxLayout(tsCard);
    tsLay->setContentsMargins(7, 5, 7, 5);
    tsLay->setSpacing(0);
    auto *tsRow = makeConnRow(tsCard, UiLanguage::text("Tailscale"), UiLanguage::text("检测中…"),
                              FloatingIcons::Globe, QColor(255, 255, 255, 28),
                              &m_homeTsBadge, &m_homeTsSub,
                              UiLanguage::text("打开 Tailscale 出口节点"),
                              [this] { showPage(PageTailscale); },
                              [this] { showPage(PageTailscale); });
    tsRow->setObjectName(QStringLiteral("tailscaleHomeRow"));
    m_homeTsBadge->setObjectName(QStringLiteral("tailscaleHomeBadge"));
    m_homeTsBadge->setAccessibleName(UiLanguage::text("打开 Tailscale 出口节点"));
    m_homeTsSub->setObjectName(QStringLiteral("tailscaleHomeSummary"));
    m_homeTsSub->setProperty("systemPopoverDataLabel", true);
    AdaptiveUi::configureElidedDataLabel(m_homeTsSub, UiLanguage::text("检测中…"));
    m_homeTsSub->parentWidget()->setAccessibleName(UiLanguage::text("打开 Tailscale 出口节点"));
    tsLay->addWidget(tsRow);
    netStrip->addWidget(tsCard);
    v->addLayout(netStrip);

    // ---- Auto-Hiding Unread Notification Banner (replaces system notification bar) ----
    m_notifHomeCard = new LayoutButton(page);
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
    AdaptiveUi::configureWrapLabel(m_notifHomeSub);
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

    // ---- Bottom System Action Dock (generous tactile Settings / Lock / Power buttons) ----
    v->addWidget(buildHomeActionDock(page));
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
                      wifiOn ? QColor("#bae6fd") : QColor("#94a3b8"), wifiOn, 32);
    if (m_hsActive) {
        setStatusText(m_homeWifiSub, UiLanguage::text("热点共享中"));
    } else if (wifiOn) {
        AdaptiveUi::configureElidedDataLabel(m_homeWifiSub, QStringLiteral("%1 · %2%").arg(m_cachedWifiSsid).arg(m_cachedWifiSignal));
    } else {
        setStatusText(m_homeWifiSub, m_wifiRadioEnabled ? UiLanguage::text("未连接") : UiLanguage::text("已关闭"));
    }

    // Home 4G WWAN row
    if (m_homeWwanRow) {
        m_homeWwanRow->setVisible(m_wwanAvailable);
        styleCircleOrbBtn(m_homeWwanBadge, FloatingIcons::Cellular,
                          m_wwanEnabled ? QColor(52, 211, 153, 56) : QColor(255, 255, 255, 12),
                          m_wwanEnabled ? QColor("#a7f3d0") : QColor("#94a3b8"), m_wwanEnabled, 32);
        if (!m_wwanEnabled) setStatusText(m_homeWwanSub, UiLanguage::text("已关闭"));
        else if (m_wwanConnected) {
            const QString tech = m_cellTech.isEmpty() ? QStringLiteral("4G") : m_cellTech;
            AdaptiveUi::configureElidedDataLabel(m_homeWwanSub, m_cellSignal >= 0
                ? QStringLiteral("%1 · %2%").arg(tech).arg(m_cellSignal)
                : UiLanguage::text("已连接 · %1").arg(tech));
        } else setStatusText(m_homeWwanSub, UiLanguage::text("已开启"));
    }

    // Home Hotspot row
    styleCircleOrbBtn(m_homeHotspotBadge, FloatingIcons::Hotspot,
                      m_hsActive ? QColor(52, 211, 153, 56) : QColor(255, 255, 255, 12),
                      m_hsActive ? QColor("#a7f3d0") : QColor("#94a3b8"), m_hsActive, 32);
#ifdef Q_OS_MACOS
    setStatusText(m_homeHotspotSub, m_hsActive ? UiLanguage::text("共享中") : UiLanguage::text("未开启"));
#else
    if (m_hsActive) {
        const QString sec = m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2");
        const QString sub = m_hsClients.isEmpty()
            ? QStringLiteral("%1 · %2").arg(m_hsSsid, sec)
            : UiLanguage::text("%1 · %2台").arg(m_hsSsid).arg(m_hsClients.size());
        AdaptiveUi::configureElidedDataLabel(m_homeHotspotSub, sub);
    } else {
        setStatusText(m_homeHotspotSub, UiLanguage::text("已关闭"));
    }
#endif

    // Home Bluetooth row
    const bool btOn = st.bluetoothPowered || m_btPowered;
    styleCircleOrbBtn(m_homeBtBadge, FloatingIcons::Bluetooth,
                      btOn ? QColor(56, 152, 255, 62) : QColor(255, 255, 255, 12),
                      btOn ? QColor("#bae6fd") : QColor("#94a3b8"), btOn, 32);
    if (!btOn) setStatusText(m_homeBtSub, UiLanguage::text("已关闭"));
    else if (!m_cachedBtSummary.isEmpty()) AdaptiveUi::configureElidedDataLabel(m_homeBtSub, m_cachedBtSummary);
    else setStatusText(m_homeBtSub, UiLanguage::text("已开启"));

    // Home Mihomo row
    const QColor mhBg = !m_mhReachable ? QColor(255, 255, 255, 12)
                        : (m_mhMode == QLatin1String("direct") ? QColor(245, 158, 11, 58)
                           : (m_mhMode == QLatin1String("global") ? QColor(56, 152, 255, 62)
                                                                  : QColor(52, 211, 153, 56)));
    const QColor mhFg = !m_mhReachable ? QColor("#94a3b8")
                        : (m_mhMode == QLatin1String("direct") ? QColor("#fde68a")
                           : (m_mhMode == QLatin1String("global") ? QColor("#bae6fd")
                                                                  : QColor("#a7f3d0")));
    styleCircleOrbBtn(m_homeMhBadge, FloatingIcons::Proxy, mhBg, mhFg, m_mhReachable, 32);
    if (m_mhReachable) {
        const QString modeCn = (m_mhMode == QLatin1String("global")) ? UiLanguage::text("全局")
                             : (m_mhMode == QLatin1String("direct") ? UiLanguage::text("直连") : UiLanguage::text("规则"));
        const QString tunTxt = m_mhTunEnabled ? UiLanguage::text("TUN 开") : UiLanguage::text("无TUN");
        setStatusText(m_homeMhSub, QStringLiteral("%1 · %2").arg(modeCn, tunTxt));
    } else {
        setStatusText(m_homeMhSub, UiLanguage::text("本地未连接"));
    }

    // DND Wide Card (distinct Moon icon)
    m_dndTile->setProperty("on", st.dndEnabled);
    repolish(m_dndTile);
    styleCircleBadge(m_dndBadge, FloatingIcons::Moon,
                     st.dndEnabled ? QColor(139, 92, 246, 68) : QColor(255, 255, 255, 12),
                     st.dndEnabled ? QColor("#ede9fe") : QColor("#94a3b8"), 30,
                     st.dndEnabled ? QColor(167, 139, 250, 150) : QColor(255, 255, 255, 24));
    setStatusText(m_dndSub, st.dndEnabled ? UiLanguage::text("已开启") : UiLanguage::text("已关闭"));

    // Header Bell Button + Auto-Hiding Unread Notification Banner
    const QList<NotificationItem> unreadList = m_monitor->unreadNotifications();
    const int unreadCount = qMax(unreadList.size(), st.unreadNotifications);
    if (m_hdrNotifBtn) {
        m_hdrNotifBtn->setProperty("unread", unreadCount > 0 ? QStringLiteral("true") : QStringLiteral("false"));
        m_hdrNotifBtn->setIcon(FloatingIcons::make(
            FloatingIcons::Bell, unreadCount > 0 ? QColor("#ff6b8a") : QColor("#e2e8f0"), 16));
        m_hdrNotifBtn->setToolTip(unreadCount > 0
            ? UiLanguage::text("通知中心 · %1 条未读消息").arg(unreadCount)
            : UiLanguage::text("通知中心"));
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
                AdaptiveUi::configureElidedDataLabel(m_notifHomeTitle, preview.isEmpty() ? latest.displayAppName()
                                      : QStringLiteral("%1 · %2").arg(latest.displayAppName(), preview));
            } else {
                m_notifHomeIcon->setPixmap(
                    FloatingIcons::make(FloatingIcons::Bell, QColor("#ff6b8a"), 22).pixmap(22, 22));
                if (st.lastNotificationSummary.isEmpty()) setStatusText(m_notifHomeTitle, UiLanguage::text("收到新通知"));
                else AdaptiveUi::configureElidedDataLabel(m_notifHomeTitle, st.lastNotificationSummary);
            }
            m_notifHomeSub->setText(UiLanguage::text("%1 条未读消息 · 点按查看全部").arg(unreadCount));
            m_notifHomeCard->show();
        } else {
            m_notifHomeCard->hide();
        }
    }
    updatePopoverHeight();
}
