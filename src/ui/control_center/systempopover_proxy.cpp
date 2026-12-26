#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "touchscroll.h"
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <algorithm>

using namespace SystemPopoverUi;

QWidget *SystemPopover::buildMihomoPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    // Prominent 3-way Quick Proxy Mode Switcher (走规则 / 全局代理 / 全部直连)
    auto *modeRow = new AdaptiveUi::AdaptiveFlowLayout();
    modeRow->setSpacing(6);
    static const char *kModeIds[3]{"rule", "global", "direct"};
    static const char *kModeLabels[3]{"走规则", "全局代理", "全部直连"};
    static const char *kModeTones[3]{"green", "blue", "amber"};
    for (int i = 0; i < 3; ++i) {
        auto *mb = new QToolButton(page);
        mb->setObjectName(QStringLiteral("modeBtn"));
        mb->setProperty("tone", QString::fromLatin1(kModeTones[i]));
        mb->setText(UiLanguage::text(kModeLabels[i]));
        mb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        mb->setMinimumHeight(36);
        mb->setCursor(Qt::PointingHandCursor);
        const QString modeId = QString::fromLatin1(kModeIds[i]);
        connect(mb, &QToolButton::clicked, this, [this, modeId] { setMihomoMode(modeId); });
        modeRow->addWidget(mb);
        m_mhModeBtns[i] = mb;
    }
    v->addLayout(modeRow);

    // Compact iOS TUN toggle + Delay test bar
    auto *tunCard = new QWidget(page);
    tunCard->setObjectName(QStringLiteral("bentoGroup"));
    tunCard->setMinimumHeight(AdaptiveUi::minControlHeight(font(), 16));
    auto *tunLayout = new QVBoxLayout(tunCard);
    tunLayout->setContentsMargins(12, 6, 10, 6);
    tunLayout->setSpacing(8);
    m_mhSummaryLbl = new QLabel(UiLanguage::text("TUN 透明代理"), tunCard);
    m_mhSummaryLbl->setObjectName(QStringLiteral("rowTitle"));
    tunLayout->addWidget(m_mhSummaryLbl);

    auto *tunRow = new QHBoxLayout();
    tunRow->setContentsMargins(0, 0, 0, 0);
    tunRow->setSpacing(8);
    tunRow->addStretch();

    m_mhDelayBtn = new QToolButton(tunCard);
    m_mhDelayBtn->setObjectName(QStringLiteral("tabBtn"));
    m_mhDelayBtn->setText(UiLanguage::text("测速"));
    m_mhDelayBtn->setCursor(Qt::PointingHandCursor);
    connect(m_mhDelayBtn, &QToolButton::clicked, this, [this] {
        if (!m_mhSelectedGroup.isEmpty()) testMihomoGroupDelay(m_mhSelectedGroup);
    });
    tunRow->addWidget(m_mhDelayBtn);

    m_mhTunToggle = new IosToggleSwitch(tunCard);
    m_mhTunToggle->setAccessibleName(UiLanguage::text("TUN 透明代理"));
    m_mhSummaryLbl->setBuddy(m_mhTunToggle);
    m_mhTunToggle->setOnColor(QColor("#10b981"));
    m_mhTunToggle->onToggled = [this] { toggleMihomoTun(); };
    tunRow->addWidget(m_mhTunToggle);
    tunLayout->addLayout(tunRow);
    v->addWidget(tunCard);

    // Group selector pills container
    auto *groupHost = new QWidget(page);
    m_mhGroupBarLayout = new QVBoxLayout(groupHost);
    m_mhGroupBarLayout->setContentsMargins(0, 0, 0, 0);
    m_mhGroupBarLayout->setSpacing(6);
    v->addWidget(groupHost);

    // Node scroll list
    auto *scroll = makeTouchScrollArea(page, &m_mhNodeListLayout);
    if (auto *ts = TouchScrollController::install(scroll)) {
        ts->onHorizontalSwipe = [this](int d) { if (d < 0) showPage(PageHome); };
    }
    v->addWidget(scroll, 1);
    return page;
}

QString SystemPopover::mihomoBaseUrl() const
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    QString url = s.value("mihomo/url", QStringLiteral("http://127.0.0.1:9090")).toString().trimmed();
    while (url.endsWith(QLatin1Char('/'))) url.chop(1);
    return url.isEmpty() ? QStringLiteral("http://127.0.0.1:9090") : url;
}

QString SystemPopover::mihomoSecret() const
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    return s.value("mihomo/secret").toString().trimmed();
}

void SystemPopover::refreshMihomo()
{
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    auto makeReq = [this](const QString &path) {
        QNetworkRequest req(QUrl(mihomoBaseUrl() + path));
        req.setTransferTimeout(2000);
        const QString sec = mihomoSecret();
        if (!sec.isEmpty())
            req.setRawHeader("Authorization", QByteArray("Bearer ") + sec.toUtf8());
        return req;
    };

    // 1. Fetch /configs (mode + tun status)
    QNetworkReply *cfgReply = m_net->get(makeReq(QStringLiteral("/configs")));
    QPointer<SystemPopover> self(this);
    connect(cfgReply, &QNetworkReply::finished, this, [self, cfgReply] {
        const auto err = cfgReply->error();
        const QByteArray body = cfgReply->readAll();
        cfgReply->deleteLater();
        if (!self) return;
        if (err != QNetworkReply::NoError) {
            self->m_mhReachable = false;
            AdaptiveUi::configureElidedDataLabel(self->m_mhSummaryLbl, UiLanguage::text("Mihomo 未响应 (%1)").arg(self->mihomoBaseUrl()));
            self->syncHomeFromSnapshot();
            return;
        }
        self->m_mhReachable = true;
        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        self->m_mhMode = obj.value(QStringLiteral("mode")).toString(QStringLiteral("rule")).toLower();
        const QJsonObject tun = obj.value(QStringLiteral("tun")).toObject();
        self->m_mhTunEnabled = tun.value(QStringLiteral("enable")).toBool();
        self->m_mhTunDevice = tun.value(QStringLiteral("device")).toString(QStringLiteral("TUN"));
        self->rebuildMihomoView();
        self->syncHomeFromSnapshot();
    });

    // 2. Fetch /proxies (groups + active node + latest delay)
    QNetworkReply *prxReply = m_net->get(makeReq(QStringLiteral("/proxies")));
    connect(prxReply, &QNetworkReply::finished, this, [self, prxReply] {
        const auto err = prxReply->error();
        const QByteArray body = prxReply->readAll();
        prxReply->deleteLater();
        if (!self) return;
        if (err != QNetworkReply::NoError) return;

        const QJsonObject allProxies = QJsonDocument::fromJson(body).object().value(QStringLiteral("proxies")).toObject();
        QList<MihomoGroup> groups;
        for (auto it = allProxies.begin(); it != allProxies.end(); ++it) {
            const QString gName = it.key();
            if (gName == QLatin1String("GLOBAL")) continue;
            const QJsonObject gObj = it.value().toObject();
            const QString type = gObj.value(QStringLiteral("type")).toString();
            if (type != QLatin1String("Selector") && type != QLatin1String("URLTest") &&
                type != QLatin1String("Fallback") && type != QLatin1String("LoadBalance"))
                continue;
            MihomoGroup g;
            g.name = gName;
            g.type = type;
            g.now = gObj.value(QStringLiteral("now")).toString();
            const QJsonArray candidates = gObj.value(QStringLiteral("all")).toArray();
            for (const QJsonValue &cv : candidates) {
                const QString nName = cv.toString();
                if (nName.isEmpty()) continue;
                MihomoNode node;
                node.name = nName;
                const QJsonArray hist = allProxies.value(nName).toObject().value(QStringLiteral("history")).toArray();
                if (!hist.isEmpty()) {
                    node.delayMs = hist.last().toObject().value(QStringLiteral("delay")).toInt(-1);
                }
                g.nodes.append(node);
            }
            groups.append(g);
        }
        std::sort(groups.begin(), groups.end(), [](const MihomoGroup &a, const MihomoGroup &b) {
            const bool aMain = (a.name.compare(QStringLiteral("PROXY"), Qt::CaseInsensitive) == 0);
            const bool bMain = (b.name.compare(QStringLiteral("PROXY"), Qt::CaseInsensitive) == 0);
            if (aMain != bMain) return aMain;
            const bool aSel = (a.type == QLatin1String("Selector"));
            const bool bSel = (b.type == QLatin1String("Selector"));
            if (aSel != bSel) return aSel;
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });

        self->m_mhGroups = groups;
        bool hasSelected = false;
        for (const MihomoGroup &g : groups) {
            if (g.name == self->m_mhSelectedGroup) { hasSelected = true; break; }
        }
        if (!hasSelected && !groups.isEmpty()) self->m_mhSelectedGroup = groups.first().name;
        self->rebuildMihomoView();
    });
}

void SystemPopover::rebuildMihomoView()
{
    static const char *kModes[3]{"rule", "global", "direct"};
    for (int i = 0; i < 3; ++i) {
        if (!m_mhModeBtns[i]) continue;
        m_mhModeBtns[i]->setProperty("active", m_mhMode == QLatin1String(kModes[i]));
        repolish(m_mhModeBtns[i]);
    }

    if (m_mhTunToggle) m_mhTunToggle->setChecked(m_mhTunEnabled);

    setStatusText(m_mhSummaryLbl, m_mhTunEnabled
        ? UiLanguage::text("TUN 透明代理 · 已开启")
        : UiLanguage::text("TUN 透明代理 · 已关闭"));

    clearLayout(m_mhGroupBarLayout);
    if (!m_mhGroups.isEmpty()) {
        auto *rowHost = new QWidget(this);
        auto *row = new AdaptiveUi::AdaptiveFlowLayout(rowHost);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        for (const MihomoGroup &g : m_mhGroups) {
            auto *gb = new LayoutButton(rowHost);
            gb->setObjectName(QStringLiteral("tabBtn"));
            setDataButtonText(gb, QStringLiteral("%1 (%2)").arg(g.name, g.now.isEmpty() ? g.type : g.now));
            gb->setMinimumWidth(fontMetrics().horizontalAdvance(UiLanguage::text("策略组名称")) + 24);
            gb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
            gb->setProperty("active", g.name == m_mhSelectedGroup);
            gb->setCursor(Qt::PointingHandCursor);
            const QString gName = g.name;
            connect(gb, &QPushButton::clicked, this, [this, gName] {
                m_mhSelectedGroup = gName;
                rebuildMihomoView();
            });
            row->addWidget(gb);
        }

        m_mhGroupBarLayout->addWidget(rowHost);
    }

    clearLayout(m_mhNodeListLayout);
    const MihomoGroup *activeGroup = nullptr;
    for (const MihomoGroup &g : m_mhGroups) {
        if (g.name == m_mhSelectedGroup) { activeGroup = &g; break; }
    }
    if (!activeGroup) {
        auto *lbl = new QLabel(UiLanguage::text("未检测到 Mihomo 策略组（默认端口 127.0.0.1:9090）"), this);
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_mhNodeListLayout->addWidget(lbl);
        m_mhNodeListLayout->addStretch(1);
        return;
    }

    const bool selectable = (activeGroup->type == QLatin1String("Selector"));
    for (const MihomoNode &node : activeGroup->nodes) {
        auto *btn = new LayoutButton(this);
        btn->setObjectName(QStringLiteral("rowBtn"));
        const bool isCurrent = (node.name == activeGroup->now);
        btn->setProperty("connected", isCurrent);
        btn->setMinimumHeight(46);
        QString delayStr;
        if (node.delayMs > 0) delayStr = QStringLiteral(" · %1 ms").arg(node.delayMs);
        else if (node.delayMs == 0) delayStr = UiLanguage::text(" · 超时");
        const QString prefix = isCurrent ? QStringLiteral("✓ ") : QStringLiteral("○ ");
        const QString suffix = (!selectable && isCurrent) ? UiLanguage::text(" [自动]") : QString();
        setDataButtonText(btn, prefix + node.name + delayStr + suffix);
        const QString gName = activeGroup->name;
        const QString nName = node.name;
        connect(btn, &QPushButton::clicked, this, [this, selectable, gName, nName, activeType = activeGroup->type] {
            if (!selectable) {
                showStatusBanner(UiLanguage::text("%1 为 %2 自动策略组，点「测速」可刷新延迟").arg(gName, activeType));
                return;
            }
            selectMihomoNode(gName, nName);
        });
        attachTouchScroll(m_mhNodeListLayout, btn);
        m_mhNodeListLayout->addWidget(btn);
    }
    m_mhNodeListLayout->addStretch(1);
}

void SystemPopover::setMihomoMode(const QString &mode)
{
    QNetworkRequest req(QUrl(mihomoBaseUrl() + QStringLiteral("/configs")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QString sec = mihomoSecret();
    if (!sec.isEmpty()) req.setRawHeader("Authorization", QByteArray("Bearer ") + sec.toUtf8());
    const QByteArray payload = QJsonDocument(QJsonObject{{QStringLiteral("mode"), mode}}).toJson(QJsonDocument::Compact);
    QNetworkReply *r = m_net->sendCustomRequest(req, "PATCH", payload);
    QPointer<SystemPopover> self(this);
    connect(r, &QNetworkReply::finished, this, [self, r, mode] {
        const bool ok = (r->error() == QNetworkReply::NoError);
        r->deleteLater();
        if (!self) return;
        if (ok) {
            self->m_mhMode = mode;
            self->showStatusBanner(UiLanguage::text("✓ Mihomo 已切到 %1 模式").arg(mode.toUpper()));
            self->rebuildMihomoView();
            self->syncHomeFromSnapshot();
        } else {
            self->showStatusBanner(UiLanguage::text("切换模式失败"), true);
        }
    });
}

void SystemPopover::toggleMihomoTun()
{
    const bool nextEnable = !m_mhTunEnabled;
    QNetworkRequest req(QUrl(mihomoBaseUrl() + QStringLiteral("/configs")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QString sec = mihomoSecret();
    if (!sec.isEmpty()) req.setRawHeader("Authorization", QByteArray("Bearer ") + sec.toUtf8());
    const QByteArray payload = QJsonDocument(
        QJsonObject{{QStringLiteral("tun"), QJsonObject{{QStringLiteral("enable"), nextEnable}}}}).toJson(QJsonDocument::Compact);
    QNetworkReply *r = m_net->sendCustomRequest(req, "PATCH", payload);
    QPointer<SystemPopover> self(this);
    connect(r, &QNetworkReply::finished, this, [self, r, nextEnable] {
        const bool ok = (r->error() == QNetworkReply::NoError);
        r->deleteLater();
        if (!self) return;
        if (ok) {
            self->m_mhTunEnabled = nextEnable;
            self->showStatusBanner(nextEnable ? UiLanguage::text("✓ Mihomo TUN 已开启") : UiLanguage::text("✓ Mihomo TUN 已关闭"));
            self->rebuildMihomoView();
            self->syncHomeFromSnapshot();
        } else {
            self->showStatusBanner(UiLanguage::text("切换 TUN 失败"), true);
        }
    });
}

void SystemPopover::selectMihomoNode(const QString &group, const QString &node)
{
    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(group));
    QNetworkRequest req(QUrl(mihomoBaseUrl() + QStringLiteral("/proxies/") + encoded));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QString sec = mihomoSecret();
    if (!sec.isEmpty()) req.setRawHeader("Authorization", QByteArray("Bearer ") + sec.toUtf8());
    const QByteArray payload = QJsonDocument(QJsonObject{{QStringLiteral("name"), node}}).toJson(QJsonDocument::Compact);
    QNetworkReply *r = m_net->put(req, payload);
    QPointer<SystemPopover> self(this);
    connect(r, &QNetworkReply::finished, this, [self, r, group, node] {
        const bool ok = (r->error() == QNetworkReply::NoError);
        r->deleteLater();
        if (!self) return;
        if (ok) {
            self->showStatusBanner(QStringLiteral("✓ %1 → %2").arg(group, node));
            self->refreshMihomo();
        } else {
            self->showStatusBanner(UiLanguage::text("切换节点失败"), true);
        }
    });
}

void SystemPopover::testMihomoGroupDelay(const QString &group)
{
    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(group));
    QUrl url(mihomoBaseUrl() + QStringLiteral("/group/") + encoded + QStringLiteral("/delay"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("timeout"), QStringLiteral("3500"));
    q.addQueryItem(QStringLiteral("url"), QStringLiteral("http://www.gstatic.com/generate_204"));
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setTransferTimeout(4500);
    const QString sec = mihomoSecret();
    if (!sec.isEmpty()) req.setRawHeader("Authorization", QByteArray("Bearer ") + sec.toUtf8());
    showStatusBanner(UiLanguage::text("正在测试 %1 延迟…").arg(group));

    QNetworkReply *r = m_net->get(req);
    QPointer<SystemPopover> self(this);
    connect(r, &QNetworkReply::finished, this, [self, r, group] {
        const bool ok = (r->error() == QNetworkReply::NoError);
        r->deleteLater();
        if (!self) return;
        if (ok) {
            self->showStatusBanner(UiLanguage::text("✓ %1 测速完成").arg(group));
            self->refreshMihomo();
        } else {
            self->showStatusBanner(UiLanguage::text("测速超时或失败"), true);
        }
    });
}
