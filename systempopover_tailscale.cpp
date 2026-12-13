#include "systempopover.h"
#include "systempopover_tailscale.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "tailscale_service.h"
#include "panelkeyboard.h"
#include "touchscroll.h"
#include "uilanguage.h"
#include <QApplication>
#include <QClipboard>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

using namespace SystemPopoverUi;

namespace {
QString stateText(Tailscale::State state)
{
    using enum Tailscale::State;
    switch (state) {
    case Running: return UiLanguage::text("已连接");
    case Stopped: return UiLanguage::text("已停止");
    case NeedsLogin: return UiLanguage::text("需要登录");
    case Starting: return UiLanguage::text("正在启动");
    case NotInstalled: return UiLanguage::text("未安装");
    case Error: return UiLanguage::text("状态不可用");
    case NoState: return UiLanguage::text("尚未连接");
    }
    return UiLanguage::text("状态不可用");
}

QString explanation(Tailscale::State state)
{
    using enum Tailscale::State;
    switch (state) {
    case Running: return {};
    case NotInstalled: return UiLanguage::text("尚未安装 Tailscale。安装并登录后，请点击刷新。");
    case NeedsLogin: return UiLanguage::text("请先在 Tailscale 中登录，再刷新此页。");
    case Starting: return UiLanguage::text("Tailscale 正在启动，请稍后刷新。");
    case Stopped: return UiLanguage::text("Tailscale 已停止，可点击右上角开关重新连接。");
    case NoState: return UiLanguage::text("暂时没有连接信息，请稍后刷新。");
    case Error: return UiLanguage::text("暂时无法读取 Tailscale 状态，请稍后刷新。");
    }
    return {};
}

QString targetFor(const Tailscale::Node &node)
{
    if (!node.ip.isEmpty()) return node.ip;
    return node.dnsName.isEmpty() ? node.hostName : node.dnsName;
}

bool selected(const Tailscale::Status &status, const Tailscale::Node &node)
{
    return node.selected || (!status.exitId.isEmpty() && status.exitId == node.id)
        || (!status.exitIp.isEmpty() && status.exitIp == node.ip);
}

QString formatTraffic(quint64 bytes)
{
    static const char *units[]{"B", "KB", "MB", "GB", "TB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    if (unit == 0) return QStringLiteral("%1 B").arg(bytes);
    return QStringLiteral("%1 %2").arg(value, 0, 'f', value >= 100.0 ? 0 : 1).arg(QLatin1String(units[unit]));
}

QString exitNodeStatusBadge(const Tailscale::Node &node)
{
    if (!node.online) return UiLanguage::text("离线，仅供查看");
    switch (node.linkMode()) {
    case Tailscale::LinkMode::Direct:
        return UiLanguage::text("在线 · 直连");
    case Tailscale::LinkMode::PeerRelay:
        return UiLanguage::text("在线 · 节点中继");
    case Tailscale::LinkMode::Relay:
        return node.relay.isEmpty()
            ? UiLanguage::text("在线 · 中继")
            : UiLanguage::text("在线 · 中继 (%1)").arg(node.relay);
    case Tailscale::LinkMode::Idle:
    case Tailscale::LinkMode::Offline:
        return UiLanguage::text("在线");
    }
    return UiLanguage::text("在线");
}

QString peerLinkTag(const Tailscale::Node &peer, QString *colorOut = nullptr)
{
    switch (peer.linkMode()) {
    case Tailscale::LinkMode::Direct:
        if (colorOut) *colorOut = QStringLiteral("#6ee7b7");
        return UiLanguage::text("直连");
    case Tailscale::LinkMode::PeerRelay:
        if (colorOut) *colorOut = QStringLiteral("#fde68a");
        return UiLanguage::text("节点中继");
    case Tailscale::LinkMode::Relay:
        if (colorOut) *colorOut = QStringLiteral("#fde68a");
        return peer.relay.isEmpty()
            ? UiLanguage::text("中继转发")
            : UiLanguage::text("中继 · %1").arg(peer.relay);
    case Tailscale::LinkMode::Idle:
        if (colorOut) *colorOut = QStringLiteral("#93c5fd");
        return UiLanguage::text("待机");
    case Tailscale::LinkMode::Offline:
        if (colorOut) *colorOut = QStringLiteral("#94a3b8");
        return UiLanguage::text("离线");
    }
    if (colorOut) *colorOut = QStringLiteral("#94a3b8");
    return UiLanguage::text("离线");
}

// Flow using each card's measured one-line width, while retaining the shared
// layout's height-for-width wrapping when a localized card needs a whole row.
class NaturalCard final : public QWidget
{
public:
    explicit NaturalCard(QWidget *content, QWidget *parent) : QWidget(parent), m_content(content)
    {
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->addWidget(content);
    }
    QSize sizeHint() const override
    {
        QSize size = QWidget::sizeHint();
        for (auto *field : m_content->findChildren<QLabel *>())
            size.rwidth() += qMax(0, field->fontMetrics().horizontalAdvance(field->text())
                                      - field->sizeHint().width());
        return size;
    }
private:
    QWidget *m_content;
};

QLabel *label(QWidget *parent, const QString &text, const char *name = "rowSub")
{
    auto *result = new QLabel(parent);
    result->setObjectName(QString::fromLatin1(name));
    result->setTextFormat(Qt::PlainText);
    result->setText(text);
    AdaptiveUi::configureWrapLabel(result, 0);
    return result;
}

QString exitName(const Tailscale::Status &status)
{
    if (!status.exitLabel.isEmpty()) return status.exitLabel;
    if (!status.exitIp.isEmpty()) return status.exitIp;
    for (const auto &node : status.nodes)
        if (selected(status, node)) return node.label();
    return status.exitId;
}
} // namespace

TailscalePage::TailscalePage(QWidget *parent,
                             std::function<void(const Tailscale::Status &)> onStatus,
                             std::function<bool()> canRefresh,
                             std::function<void(const QString &, bool)> onFeedback)
    : QWidget(parent), m_service(new Tailscale::Service(this)), m_onStatus(std::move(onStatus)),
      m_canRefresh(std::move(canRefresh)), m_onFeedback(std::move(onFeedback))
{
    setObjectName(QStringLiteral("tailscalePage"));
    setAccessibleName(UiLanguage::text("Tailscale 出口节点"));
    setFocusPolicy(Qt::NoFocus);
    setMinimumSize(0, 0);
    setStyleSheet(QStringLiteral(
        "QWidget#tailscaleStatus { background:rgba(34,197,150,12); border:1px solid rgba(94,234,212,38); border-radius:14px; }"
        "QLabel#tailscaleHost { color:#f2f6fc; font-weight:600; }"
        "QLabel#tailscaleMessage { background:rgba(255,255,255,8); border:1px solid rgba(255,255,255,18); border-radius:11px; padding:6px 10px; color:#cbd5e1; }"
        "QLabel#tailscaleMessage[error=\"true\"] { background:rgba(244,63,94,28); border:1px solid rgba(251,113,133,125); color:#fecdd3; font-weight:600; }"
        "QPushButton[tailscaleAction=\"true\"] { background:rgba(255,255,255,8); border:1px solid rgba(255,255,255,20); border-radius:12px; }"
        "QPushButton[tailscaleAction=\"true\"]:hover { background:rgba(255,255,255,16); border-color:rgba(255,255,255,52); }"
        "QPushButton[tailscaleAction=\"true\"][connected=\"true\"] { background:rgba(16,185,129,28); border-color:rgba(94,234,212,110); }"
        "QPushButton[tailscaleAction=\"true\"]:focus { border:2px solid #7dd3fc; }"
        "QPushButton[tailscaleAction=\"true\"]:disabled { background:rgba(255,255,255,5); border-color:rgba(255,255,255,12); }"
        "QPushButton#tailscalePeerCard { background:rgba(255,255,255,8); border:1px solid rgba(255,255,255,18); border-radius:12px; text-align:left; }"
        "QPushButton#tailscalePeerCard:hover { background:rgba(255,255,255,16); border-color:rgba(124,200,255,75); }"
        "QPushButton#tailscalePeerCard:focus { border:2px solid #7dd3fc; }"));

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);

    // ---- Top Status Summary + Master Power Toggle (up / down) ----
    auto *summary = new QWidget(this);
    summary->setObjectName(QStringLiteral("tailscaleStatus"));
    auto *sv = new QVBoxLayout(summary);
    sv->setContentsMargins(10, 7, 10, 7);
    sv->setSpacing(2);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);
    m_pill = label(summary, UiLanguage::text("正在读取…"), "tailscalePill");
    m_pill->setContentsMargins(0, 2, 0, 2);
    topRow->addWidget(m_pill, 1, Qt::AlignVCenter);

    m_powerToggle = new IosToggleSwitch(summary);
    m_powerToggle->setObjectName(QStringLiteral("tailscalePowerToggle"));
    m_powerToggle->setProperty("tailscaleFocusKey", QStringLiteral("power"));
    m_powerToggle->setOnColor(QColor(QStringLiteral("#14b8a6")));
    m_powerToggle->setAccessibleName(UiLanguage::text("Tailscale 连接开关"));
    m_powerToggle->setToolTip(UiLanguage::text("快速开启或暂停 Tailscale 连接"));
    m_powerToggle->onToggled = [this] {
        if (!m_powerToggle->isEnabled()) return;
        const bool wantUp = (m_status.state != Tailscale::State::Running);
        runMutation(
            wantUp ? UiLanguage::text("正在连接 Tailscale…") : UiLanguage::text("正在暂停 Tailscale…"),
            wantUp ? UiLanguage::text("Tailscale 已连接") : UiLanguage::text("Tailscale 已暂停"),
            [this, wantUp](auto done) { m_service->setRunning(wantUp, std::move(done)); });
    };
    topRow->addWidget(m_powerToggle, 0, Qt::AlignRight | Qt::AlignVCenter);
    sv->addLayout(topRow);

    m_host = label(summary, {}, "tailscaleHost");
    m_ip = label(summary, {}, "tailscaleIp");
    m_tailnet = label(summary, {}, "tailscaleTailnet");
    m_exit = label(summary, {}, "tailscaleCurrentExit");
    auto *identity = new AdaptiveUi::AdaptiveFlowLayout;
    identity->setSpacing(6);
    identity->addWidget(m_host);
    identity->addWidget(m_ip);
    sv->addLayout(identity);
    sv->addWidget(m_tailnet);
    sv->addWidget(m_exit);
    v->addWidget(summary);

    // ---- Alert / Status Message Card ----
    m_message = label(this, UiLanguage::text("正在读取 Tailscale 状态…"), "tailscaleMessage");
    v->addWidget(m_message);

    // ---- Common Quick Feature Toggles (shown when prefs expose them) ----
    m_quickBar = new QWidget(this);
    m_quickBar->setObjectName(QStringLiteral("tailscaleQuickBar"));
    auto *quickFlow = new AdaptiveUi::AdaptiveFlowLayout(m_quickBar, 6);
    auto makeQuickBtn = [&](const char *objName, const QString &text, const QString &tip,
                            const char *tone, const char *focusKey, std::function<void()> onClick) {
        auto *b = new QToolButton(m_quickBar);
        b->setObjectName(QStringLiteral("modeBtn"));
        b->setProperty("tailscaleQuickId", QString::fromLatin1(objName));
        b->setProperty("tailscaleFocusKey", QString::fromLatin1(focusKey));
        b->setProperty("tone", QString::fromLatin1(tone));
        b->setText(text);
        b->setToolTip(tip);
        b->setAccessibleName(text);
        b->setCursor(Qt::PointingHandCursor);
        b->setMinimumHeight(AdaptiveUi::minControlHeight(font(), 10));
        AdaptiveUi::fitButton(b);
        connect(b, &QToolButton::clicked, this, std::move(onClick));
        quickFlow->addWidget(b);
        return b;
    };
    m_advExitBtn = makeQuickBtn(
        "tailscaleAdvertiseExit", UiLanguage::text("提供出口"),
        UiLanguage::text("允许其他设备将本机作为出口节点"), "green", "advExit", [this] {
            if (!m_advExitBtn->isEnabled()) return;
            const bool next = !m_status.isAdvertisingExitNode();
            const bool clearExit = next && hasExit();
            runMutation(
                next ? UiLanguage::text("正在开启本机出口宣告…") : UiLanguage::text("正在关闭本机出口宣告…"),
                clearExit ? UiLanguage::text("已切回直连并开启本机出口宣告")
                          : (next ? UiLanguage::text("已开启本机出口宣告") : UiLanguage::text("已关闭本机出口宣告")),
                [this, next, clearExit](auto done) {
                    m_service->setAdvertiseExitNode(next, clearExit, std::move(done));
                });
        });
    m_acceptRoutesBtn = makeQuickBtn(
        "tailscaleAcceptRoutes", UiLanguage::text("子网路由"),
        UiLanguage::text("接受其他节点宣告的子网路由"), "blue", "acceptRoutes", [this] {
            if (!m_acceptRoutesBtn->isEnabled() || !m_status.acceptRoutes) return;
            const bool next = !*m_status.acceptRoutes;
            runMutation(
                UiLanguage::text("正在更新子网路由设置…"),
                next ? UiLanguage::text("已开启接受子网路由") : UiLanguage::text("已关闭接受子网路由"),
                [this, next](auto done) {
                    m_service->setBoolPref(Tailscale::BoolPref::AcceptRoutes, next, std::move(done));
                });
        });
    m_shieldsUpBtn = makeQuickBtn(
        "tailscaleShieldsUp", UiLanguage::text("拒绝入站"),
        UiLanguage::text("屏蔽来自 Tailnet 的主动入站连接（Shields Up）"), "amber", "shieldsUp", [this] {
            if (!m_shieldsUpBtn->isEnabled() || !m_status.shieldsUp) return;
            const bool next = !*m_status.shieldsUp;
            runMutation(
                UiLanguage::text("正在更新入站防护…"),
                next ? UiLanguage::text("已开启拒绝入站连接") : UiLanguage::text("已允许入站连接"),
                [this, next](auto done) {
                    m_service->setBoolPref(Tailscale::BoolPref::ShieldsUp, next, std::move(done));
                });
        });
    m_quickBar->hide();
    v->addWidget(m_quickBar);

    // ---- View Switcher Tabs (Exit Nodes vs Peer Link Status) ----
    m_tabsHost = new QWidget(this);
    m_tabsHost->setObjectName(QStringLiteral("tailscaleViewTabs"));
    auto *tabsLayout = new AdaptiveUi::AdaptiveFlowLayout(m_tabsHost, 6);
    m_exitTabBtn = new QToolButton(m_tabsHost);
    m_exitTabBtn->setObjectName(QStringLiteral("tabBtn"));
    m_exitTabBtn->setProperty("tailscaleFocusKey", QStringLiteral("tab:exits"));
    m_exitTabBtn->setText(UiLanguage::text("出口节点"));
    m_exitTabBtn->setAccessibleName(UiLanguage::text("出口节点"));
    m_exitTabBtn->setCursor(Qt::PointingHandCursor);
    AdaptiveUi::fitButton(m_exitTabBtn);
    connect(m_exitTabBtn, &QToolButton::clicked, this, [this] { setActiveTab(ViewTab::Exits); });
    tabsLayout->addWidget(m_exitTabBtn);

    m_peersTabBtn = new QToolButton(m_tabsHost);
    m_peersTabBtn->setObjectName(QStringLiteral("tabBtn"));
    m_peersTabBtn->setProperty("tailscaleFocusKey", QStringLiteral("tab:peers"));
    m_peersTabBtn->setText(UiLanguage::text("设备联机"));
    m_peersTabBtn->setAccessibleName(UiLanguage::text("设备联机"));
    m_peersTabBtn->setCursor(Qt::PointingHandCursor);
    AdaptiveUi::fitButton(m_peersTabBtn);
    connect(m_peersTabBtn, &QToolButton::clicked, this, [this] { setActiveTab(ViewTab::Peers); });
    tabsLayout->addWidget(m_peersTabBtn);
    m_tabsHost->hide();
    v->addWidget(m_tabsHost);

    // ---- Tab 1: Exit Nodes View ----
    m_exitsView = new QWidget(this);
    auto *ev = new QVBoxLayout(m_exitsView);
    ev->setContentsMargins(0, 0, 0, 0);
    ev->setSpacing(6);

    m_direct = new LayoutButton(m_exitsView);
    m_direct->setObjectName(QStringLiteral("tailscaleDirect"));
    m_direct->setProperty("tailscaleAction", true);
    m_direct->setProperty("tailscaleFocusKey", QStringLiteral("direct"));
    m_direct->setAccessibleName(UiLanguage::text("直连，不使用出口节点"));
    m_direct->setToolTip(UiLanguage::text("直连，不使用出口节点"));
    m_direct->setCursor(Qt::PointingHandCursor);
    m_direct->setMinimumHeight(AdaptiveUi::minControlHeight(font(), 14));
    auto *dv = new QVBoxLayout(m_direct);
    dv->setContentsMargins(10, 5, 10, 5);
    m_directTitle = label(m_direct, UiLanguage::text("直连（不使用出口节点）"), "rowTitle");
    m_directTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    dv->addWidget(m_directTitle);
    connect(m_direct, &QPushButton::clicked, this, [this] {
        if (hasExit()) {
            select({}, std::nullopt, false, UiLanguage::text("直连"));
        } else if (m_onFeedback) {
            m_onFeedback(UiLanguage::text("当前已为直连模式"), false);
        }
    });

    auto *routes = new AdaptiveUi::AdaptiveFlowLayout;
    routes->setSpacing(6);
    routes->addWidget(new NaturalCard(m_direct, m_exitsView));
    auto *lanCard = makeIosSwitchCard(m_exitsView, UiLanguage::text("允许访问局域网"), &m_lan);
    for (auto *field : lanCard->findChildren<QLabel *>()) {
        field->setTextFormat(Qt::PlainText);
        AdaptiveUi::configureWrapLabel(field, 0);
        m_lanTitle = field;
    }
    routes->addWidget(new NaturalCard(lanCard, m_exitsView));
    ev->addLayout(routes);
    m_lan->setObjectName(QStringLiteral("tailscaleAllowLan"));
    m_lan->setProperty("tailscaleFocusKey", QStringLiteral("lan"));
    m_lanHint = label(m_exitsView, {}, "tailscaleLanHint");
    ev->addWidget(m_lanHint);
    m_lan->onToggled = [this] {
        if (m_lan->isEnabled() && m_status.allowLan && !currentTarget().isEmpty()) {
            const bool next = !m_lan->isChecked();
            select(currentTarget(), next, false,
                   next ? UiLanguage::text("已允许访问局域网") : UiLanguage::text("已关闭局域网访问"));
        }
    };

    auto *nodes = new QWidget(m_exitsView);
    m_nodes = new QVBoxLayout(nodes);
    m_nodes->setContentsMargins(0, 0, 0, 0);
    m_nodes->setSpacing(6);
    ev->addWidget(nodes);
    v->addWidget(m_exitsView);

    // ---- Tab 2: All Peers Link Status View (Direct / Relay / Idle / Offline) ----
    m_peersView = new QWidget(this);
    m_peersView->setObjectName(QStringLiteral("tailscalePeersView"));
    auto *pv = new QVBoxLayout(m_peersView);
    pv->setContentsMargins(0, 0, 0, 0);
    pv->setSpacing(6);
    m_peersSummary = label(m_peersView, {}, "tailscalePeersSummary");
    pv->addWidget(m_peersSummary);
    auto *peersHost = new QWidget(m_peersView);
    m_peersLayout = new QVBoxLayout(peersHost);
    m_peersLayout->setContentsMargins(0, 0, 0, 0);
    m_peersLayout->setSpacing(6);
    pv->addWidget(peersHost);
    m_peersView->hide();
    v->addWidget(m_peersView);

    v->addStretch(1);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *) {
        if (!m_internalFocus && (m_querying || m_mutating) && !m_focusKey.isEmpty()) m_focusMoved = true;
    });
    setActiveTab(ViewTab::Exits);
    updateActions();
}

void TailscalePage::setActiveTab(ViewTab tab)
{
    m_activeTab = tab;
    const bool showExits = (tab == ViewTab::Exits);
    if (m_exitsView) m_exitsView->setVisible(showExits);
    if (m_peersView) m_peersView->setVisible(!showExits);
    if (m_exitTabBtn) {
        m_exitTabBtn->setProperty("active", showExits);
        repolish(m_exitTabBtn);
    }
    if (m_peersTabBtn) {
        m_peersTabBtn->setProperty("active", !showExits);
        repolish(m_peersTabBtn);
    }
}

bool TailscalePage::hasExit() const
{
    if (!m_status.exitId.isEmpty() || !m_status.exitIp.isEmpty() || !m_status.exitLabel.isEmpty()) return true;
    for (const auto &node : m_status.nodes) if (node.selected) return true;
    return false;
}

QString TailscalePage::currentTarget() const
{
    if (!m_status.exitIp.isEmpty()) return m_status.exitIp;
    for (const auto &node : m_status.nodes) if (selected(m_status, node)) return targetFor(node);
    return {};
}

void TailscalePage::invalidate()
{
    ++m_generation;
    m_querying = false;
    m_loaded = false;
    m_focusKey.clear();
    render();
}

bool TailscalePage::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Hide) invalidate();
    return QWidget::eventFilter(watched, event);
}

void TailscalePage::setRunnerForTest(Tailscale::Runner runner)
{
    invalidate();
    ++m_operation;
    m_mutating = false;
    m_service->setRunnerForTest(std::move(runner));
    m_status = {};
    m_actionError.clear();
    setActiveTab(ViewTab::Exits);
    render();
}

void TailscalePage::refresh() { query(false); }

void TailscalePage::query(bool preserveFocus)
{
    if (m_mutating || m_querying) return;
    if (!preserveFocus) { rememberFocus(); m_actionError.clear(); }
    const bool hadLoaded = m_loaded;
    const auto generation = ++m_generation;
    m_querying = true;
    m_loaded = false;
    if (!hadLoaded) {
        { QScopedValueRollback guard(m_internalFocus, true); render(); }
        m_message->setProperty("error", false);
        repolish(m_message);
        m_message->setText(UiLanguage::text("正在读取 Tailscale 状态…"));
        m_message->show();
    }
    updateActions();
    QPointer<TailscalePage> self(this);
    m_service->refreshStatus([self, generation](Tailscale::Status status) {
        if (!self || self->m_generation != generation || self->m_mutating) return;
        self->m_querying = false;
        self->m_loaded = true;
        self->m_status = std::move(status);
        self->render();
        if (self->m_onStatus) self->m_onStatus(self->m_status);
        self->restoreFocus();
    });
}

void TailscalePage::runMutation(const QString &progressText,
                                const QString &successText,
                                const std::function<void(std::function<void(bool, QString)>)> &start)
{
    if (!isVisible() || !m_loaded || m_querying || m_mutating) return;
    rememberFocus();
    const auto generation = ++m_generation;
    const auto operation = ++m_operation;
    m_mutating = true;
    m_actionError.clear();
    m_message->setProperty("error", false);
    repolish(m_message);
    m_message->setText(progressText);
    m_message->show();
    if (m_onFeedback) m_onFeedback(progressText, false);
    updateActions();
    QPointer<TailscalePage> self(this);
    start([self, generation, operation, successText](bool ok, QString error) {
        if (!self || self->m_operation != operation) return;
        self->m_mutating = false;
        if (self->m_generation != generation) {
            // A write cannot be cancelled. Reconcile only if the user returned;
            // never apply the old callback's status, message or focus to a new page.
            if (self->m_canRefresh && self->m_canRefresh()) self->query(false);
            return;
        }
        if (!ok) {
            self->m_actionError = error.trimmed().isEmpty()
                ? UiLanguage::text("未能更新连接，请刷新后重试。") : error.trimmed();
            if (self->m_onFeedback) {
                const QString firstLine = self->m_actionError.section(QLatin1Char('\n'), 0, 0);
                self->m_onFeedback(firstLine, true);
            }
        } else if (self->m_onFeedback && !successText.isEmpty()) {
            self->m_onFeedback(successText, false);
        }
        self->query(true);
    });
}

void TailscalePage::select(const QString &target, std::optional<bool> allowLan,
                           bool disableAdvertise, const QString &label)
{
    if (m_status.state != Tailscale::State::Running) return;
    const QString progress = disableAdvertise
        ? UiLanguage::text("已暂停本机出口宣告，正在切换连接…")
        : UiLanguage::text("正在更新连接，请稍候…");
    QString doneMsg;
    if (target.isEmpty()) {
        doneMsg = UiLanguage::text("已切换为直连模式");
    } else if (disableAdvertise) {
        doneMsg = UiLanguage::text("已关闭本机出口宣告并切换至 %1").arg(label.isEmpty() ? target : label);
    } else if (!label.isEmpty() && target == currentTarget()) {
        doneMsg = label;
    } else {
        doneMsg = UiLanguage::text("出口节点已切换为 %1").arg(label.isEmpty() ? target : label);
    }
    runMutation(progress, doneMsg, [this, target, allowLan, disableAdvertise](auto done) {
        m_service->selectExitNode(target, allowLan, disableAdvertise, std::move(done));
    });
}

void TailscalePage::rememberFocus()
{
    auto *focus = QApplication::focusWidget();
    m_focusKey = focus && isAncestorOf(focus) ? focus->property("tailscaleFocusKey").toString() : QString();
    m_focusMoved = false;
}

void TailscalePage::restoreFocus()
{
    if (m_focusKey.isEmpty() || m_focusMoved || !isVisible()) return;
    QScopedValueRollback guard(m_internalFocus, true);
    for (auto *widget : findChildren<QWidget *>()) {
        if (widget->property("tailscaleFocusKey").toString() == m_focusKey && widget->isEnabled() && widget->isVisible()) {
            widget->setFocus(Qt::OtherFocusReason);
            m_focusKey.clear();
            return;
        }
    }
    const auto order = PanelKeyboard::focusOrder(window());
    if (m_direct->isEnabled() && m_direct->isVisible()) m_direct->setFocus(Qt::OtherFocusReason);
    else if (!order.isEmpty()) order.first()->setFocus(Qt::OtherFocusReason);
    m_focusKey.clear();
}

void TailscalePage::updateQuickToggles()
{
    const bool running = m_loaded && m_status.state == Tailscale::State::Running;
    const bool showAdv = running && (m_status.advertiseExitNode.has_value() || m_status.selfExitNodeOption);
    const bool showRoutes = running && m_status.acceptRoutes.has_value();
    const bool showShields = running && m_status.shieldsUp.has_value();
    const bool any = showAdv || showRoutes || showShields;
    m_quickBar->setVisible(any);
    if (!any) return;

    const bool ready = running && !m_querying && !m_mutating;
    m_advExitBtn->setVisible(showAdv);
    if (showAdv) {
        const bool advOn = m_status.isAdvertisingExitNode();
        m_advExitBtn->setEnabled(ready);
        m_advExitBtn->setProperty("active", advOn);
        m_advExitBtn->setText((advOn ? QStringLiteral("✓ ") : QString()) + UiLanguage::text("提供出口"));
        m_advExitBtn->setAccessibleName(m_advExitBtn->text());
        repolish(m_advExitBtn);
    }
    m_acceptRoutesBtn->setVisible(showRoutes);
    if (showRoutes) {
        const bool on = m_status.acceptRoutes.value_or(false);
        m_acceptRoutesBtn->setEnabled(ready);
        m_acceptRoutesBtn->setProperty("active", on);
        m_acceptRoutesBtn->setText((on ? QStringLiteral("✓ ") : QString()) + UiLanguage::text("子网路由"));
        m_acceptRoutesBtn->setAccessibleName(m_acceptRoutesBtn->text());
        repolish(m_acceptRoutesBtn);
    }
    m_shieldsUpBtn->setVisible(showShields);
    if (showShields) {
        const bool on = m_status.shieldsUp.value_or(false);
        m_shieldsUpBtn->setEnabled(ready);
        m_shieldsUpBtn->setProperty("active", on);
        m_shieldsUpBtn->setText((on ? QStringLiteral("✓ ") : QString()) + UiLanguage::text("拒绝入站"));
        m_shieldsUpBtn->setAccessibleName(m_shieldsUpBtn->text());
        repolish(m_shieldsUpBtn);
    }
}

void TailscalePage::updateActions()
{
    QScopedValueRollback guard(m_internalFocus, true);
    const bool running = m_loaded && m_status.state == Tailscale::State::Running;
    const bool ready = running && !m_querying && !m_mutating;
    const bool canPower = m_loaded && !m_querying && !m_mutating
        && (m_status.state == Tailscale::State::Running || m_status.state == Tailscale::State::Stopped);
    if (m_powerToggle) {
        m_powerToggle->setVisible(m_status.state != Tailscale::State::NotInstalled);
        m_powerToggle->setEnabled(canPower);
        const QSignalBlocker blocker(m_powerToggle);
        m_powerToggle->setChecked(m_loaded && (m_status.state == Tailscale::State::Running
                                               || m_status.state == Tailscale::State::Starting));
    }
    const bool directSelected = running && !hasExit();
    m_direct->setEnabled(ready);
    m_direct->setProperty("connected", directSelected);
    m_direct->setProperty("active", directSelected);
    if (m_directTitle) {
        m_directTitle->setText((directSelected ? QStringLiteral("✓ ") : QString())
                               + UiLanguage::text("直连（不使用出口节点）"));
    }
    repolish(m_direct);

    const bool canLan = ready && hasExit() && m_status.allowLan.has_value() && !currentTarget().isEmpty();
    m_lan->setEnabled(canLan);
    if (m_lanTitle) {
        m_lanTitle->setStyleSheet(canLan ? QString() : QStringLiteral("color:rgba(196,206,220,130);"));
    }
    {
        const QSignalBlocker blocker(m_lan);
        m_lan->setChecked(m_loaded && m_status.allowLan.value_or(false));
    }
    const QString hint = !m_status.allowLan && hasExit()
        ? UiLanguage::text("暂时无法读取局域网访问偏好，请刷新后重试。")
        : (!hasExit() ? UiLanguage::text("选择出口节点后可开启局域网访问。")
                      : UiLanguage::text("使用出口节点时，允许同时访问本地网络。"));
    m_lanHint->setText(hint);
    m_lanHint->setVisible(m_loaded && !m_status.allowLan && hasExit() && running);
    m_lan->setToolTip(hint);

    updateQuickToggles();
    for (auto *button : m_nodes->parentWidget()->findChildren<QPushButton *>())
        button->setEnabled(ready && button->property("tailscaleOnline").toBool()
                           && !button->property("tailscaleExitTarget").toString().isEmpty());
}

void TailscalePage::render()
{
    QScopedValueRollback guard(m_internalFocus, true);
    const bool running = m_loaded && m_status.state == Tailscale::State::Running;
    const bool readable = m_loaded && m_status.state != Tailscale::State::NotInstalled
        && m_status.state != Tailscale::State::Error && m_status.state != Tailscale::State::NoState;
    const bool offlineExit = running && hasExit() && !m_status.exitOnline;
    m_pill->setText(!m_loaded ? UiLanguage::text("正在读取…")
        : offlineExit ? UiLanguage::text("出口离线") : stateText(m_status.state));
    const QString ink = running && !offlineExit ? QStringLiteral("#5eead4") : QStringLiteral("#fde68a");
    m_pill->setStyleSheet(QStringLiteral("color:%1; background:transparent; font-weight:700;").arg(ink));

    const QString host = m_status.hostName.isEmpty() ? m_status.dnsName : m_status.hostName;
    m_host->setText(readable ? host : QString());
    m_ip->setText(readable ? m_status.ip : QString());
    m_host->setVisible(!m_host->text().isEmpty());
    m_ip->setVisible(!m_ip->text().isEmpty());

    const QString tailnet = m_status.tailnet.isEmpty() ? m_status.magicDnsSuffix : m_status.tailnet;
    m_host->parentWidget()->setToolTip(readable ? Qt::convertFromPlainText(tailnet) : QString());
    AdaptiveUi::configureElidedDataLabel(m_tailnet, readable && !tailnet.isEmpty()
        ? UiLanguage::text("所属网络 · %1").arg(tailnet) : QString());
    m_tailnet->setVisible(readable && !tailnet.isEmpty());

    AdaptiveUi::configureElidedDataLabel(m_exit, running
        ? (hasExit() ? UiLanguage::text("当前出口 · %1").arg(exitName(m_status))
                     : UiLanguage::text("当前出口 · 直连")) : QString());
    m_pill->setToolTip(running && hasExit() ? Qt::convertFromPlainText(exitName(m_status)) : QString());
    m_exit->setVisible(running);

    QString message = m_loaded ? explanation(m_status.state) : QString();
    bool isErr = false;
    if (!m_actionError.isEmpty()) {
        message = m_actionError;
        isErr = true;
    } else if (m_loaded && !m_status.error.trimmed().isEmpty()) {
        message = m_status.error.trimmed();
        isErr = true;
    } else if (offlineExit) {
        message = UiLanguage::text("当前出口暂时离线，可选择其他在线节点或切回直连。");
        isErr = true;
    }
    m_message->setProperty("error", isErr);
    repolish(m_message);
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());

    // Show Exits / Peers tab bar whenever peers exist and Tailscale status is readable
    const bool hasPeers = readable && !m_status.peers.isEmpty();
    m_tabsHost->setVisible(hasPeers);
    if (hasPeers) {
        int onlinePeers = 0;
        for (const auto &p : m_status.peers) if (p.online) ++onlinePeers;
        m_exitTabBtn->setText(m_status.nodes.isEmpty()
            ? UiLanguage::text("出口节点")
            : UiLanguage::text("出口节点 (%1)").arg(m_status.nodes.size()));
        m_exitTabBtn->setAccessibleName(m_exitTabBtn->text());
        m_peersTabBtn->setText(UiLanguage::text("设备联机 (%1/%2)").arg(onlinePeers).arg(m_status.peers.size()));
        m_peersTabBtn->setAccessibleName(m_peersTabBtn->text());
        AdaptiveUi::fitButton(m_exitTabBtn);
        AdaptiveUi::fitButton(m_peersTabBtn);
    } else if (m_activeTab == ViewTab::Peers) {
        setActiveTab(ViewTab::Exits);
    }

    rebuildNodes();
    rebuildPeers();
    updateActions();
}

void TailscalePage::rebuildNodes()
{
    clearLayout(m_nodes);
    if (!m_loaded || m_status.state == Tailscale::State::NotInstalled
        || m_status.state == Tailscale::State::Error || m_status.state == Tailscale::State::NoState) return;
    if (m_status.nodes.isEmpty()) {
        m_nodes->addWidget(label(m_nodes->parentWidget(), m_status.state == Tailscale::State::Running
            ? UiLanguage::text("暂无可用出口节点。请在 Tailscale 中启用节点的出口功能后刷新。")
            : UiLanguage::text("连接 Tailscale 后，可在这里查看出口节点。"), "tailscaleEmpty"));
        return;
    }
    for (const auto &node : m_status.nodes) {
        auto *button = new LayoutButton(m_nodes->parentWidget());
        button->setObjectName(QStringLiteral("tailscaleExitNode"));
        button->setCursor(Qt::PointingHandCursor);
        const QString target = targetFor(node);
        const QString display = node.label();
        const bool current = selected(m_status, node);
        button->setProperty("tailscaleAction", true);
        button->setProperty("tailscaleExitTarget", target);
        button->setProperty("tailscaleOnline", node.online);
        button->setProperty("tailscaleFocusKey", QStringLiteral("node:") + target);
        button->setProperty("connected", current);
        QString location = node.country.isEmpty() ? node.countryCode : node.country;
        if (!node.city.isEmpty()) location += (location.isEmpty() ? QString() : QStringLiteral(" · ")) + node.city;
        const QString statusBadge = exitNodeStatusBadge(node);
        const QString ip = node.ip.isEmpty() ? UiLanguage::text("IP 暂不可用") : node.ip;
        const QString full = display + (location.isEmpty() ? QString() : QLatin1Char('\n') + location)
            + QStringLiteral("\n%1 · %2%3").arg(ip, statusBadge,
                current ? UiLanguage::text(" · 当前出口") : QString());
        button->setAccessibleName(full);
        button->setToolTip(Qt::convertFromPlainText(full));
        auto *v = new QVBoxLayout(button);
        v->setContentsMargins(10, 6, 10, 6);
        v->setSpacing(2);
        auto *title = label(button, (current ? QStringLiteral("✓ ") : QString()) + display, "rowTitle");
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        v->addWidget(title);
        if (!location.isEmpty()) {
            auto *where = label(button, location);
            where->setAttribute(Qt::WA_TransparentForMouseEvents);
            v->addWidget(where);
        }
        auto *details = new AdaptiveUi::AdaptiveFlowLayout;
        details->setSpacing(6);
        for (auto *field : {label(button, ip), label(button, statusBadge)}) {
            field->setAttribute(Qt::WA_TransparentForMouseEvents);
            details->addWidget(field);
        }
        v->addLayout(details);
        connect(button, &QPushButton::clicked, this, [this, target, display, current] {
            if (!current) {
                select(target, m_status.allowLan, m_status.isAdvertisingExitNode(), display);
            } else if (m_onFeedback) {
                m_onFeedback(UiLanguage::text("当前已使用出口节点：%1").arg(display), false);
            }
        });
        attachTouchScroll(m_nodes, button);
        m_nodes->addWidget(button);
        // Restoration below must see rows before their posted Show events.
        if (m_nodes->parentWidget()->isVisible()) button->show();
    }
}

void TailscalePage::rebuildPeers()
{
    if (!m_peersLayout) return;
    clearLayout(m_peersLayout);
    if (!m_loaded || m_status.peers.isEmpty()) {
        if (m_peersSummary) m_peersSummary->setText({});
        return;
    }

    int directCount = 0, relayCount = 0, idleCount = 0, offlineCount = 0;
    for (const auto &peer : m_status.peers) {
        switch (peer.linkMode()) {
        case Tailscale::LinkMode::Direct: ++directCount; break;
        case Tailscale::LinkMode::PeerRelay:
        case Tailscale::LinkMode::Relay: ++relayCount; break;
        case Tailscale::LinkMode::Idle: ++idleCount; break;
        case Tailscale::LinkMode::Offline: ++offlineCount; break;
        }
    }
    QString summaryTxt = UiLanguage::text("直连 %1 · 转发 %2 · 待机 %3 · 离线 %4")
                             .arg(directCount).arg(relayCount).arg(idleCount).arg(offlineCount);
    if (!m_status.selfRelay.isEmpty())
        summaryTxt += QStringLiteral(" · DERP %1").arg(m_status.selfRelay);
    m_peersSummary->setText(summaryTxt);

    for (const auto &peer : m_status.peers) {
        auto *card = new LayoutButton(m_peersLayout->parentWidget());
        card->setObjectName(QStringLiteral("tailscalePeerCard"));
        card->setProperty("tailscaleFocusKey", QStringLiteral("peer:") + peer.id);
        card->setCursor(Qt::PointingHandCursor);

        QString tagColor;
        const QString linkTag = peerLinkTag(peer, &tagColor);
        const QString name = peer.label();
        const QString ip = peer.ip.isEmpty() ? UiLanguage::text("IP 暂不可用") : peer.ip;

        QString endpoint;
        if (peer.linkMode() == Tailscale::LinkMode::Direct && !peer.curAddr.isEmpty()) {
            endpoint = peer.curAddr;
        } else if (peer.linkMode() == Tailscale::LinkMode::PeerRelay && !peer.peerRelay.isEmpty()) {
            endpoint = peer.peerRelay;
        } else if (!peer.relay.isEmpty() && peer.online) {
            endpoint = QStringLiteral("DERP %1").arg(peer.relay);
        }

        QStringList metaParts;
        if (peer.rxBytes > 0 || peer.txBytes > 0) {
            metaParts.append(QStringLiteral("↓ %1 · ↑ %2")
                                 .arg(formatTraffic(peer.rxBytes), formatTraffic(peer.txBytes)));
        }
        if (peer.selected) metaParts.append(UiLanguage::text("当前出口"));
        else if (peer.exitOption) metaParts.append(UiLanguage::text("可作出口"));

        const QString fullTip = QStringLiteral("%1 (%2)\n%3%4%5")
            .arg(name, linkTag, ip,
                 endpoint.isEmpty() ? QString() : QStringLiteral(" · ") + endpoint,
                 metaParts.isEmpty() ? QString() : QLatin1Char('\n') + metaParts.join(QStringLiteral(" · ")));
        card->setAccessibleName(fullTip);
        card->setToolTip(Qt::convertFromPlainText(fullTip));

        auto *cv = new QVBoxLayout(card);
        cv->setContentsMargins(10, 6, 10, 6);
        cv->setSpacing(2);

        auto *head = new AdaptiveUi::AdaptiveFlowLayout;
        head->setSpacing(6);
        const QString headTitle = peer.os.isEmpty() ? name : QStringLiteral("%1 · %2").arg(name, peer.os);
        auto *titleLbl = label(card, headTitle, "rowTitle");
        titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *badgeLbl = label(card, linkTag, "rowSub");
        badgeLbl->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(tagColor));
        badgeLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        head->addWidget(titleLbl);
        head->addWidget(badgeLbl);
        cv->addLayout(head);

        auto *addrLbl = new QLabel(card);
        addrLbl->setObjectName(QStringLiteral("rowSub"));
        addrLbl->setProperty("systemPopoverDataLabel", true);
        addrLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        const QString addrLine = endpoint.isEmpty() ? ip : QStringLiteral("%1 · %2").arg(ip, endpoint);
        AdaptiveUi::configureElidedDataLabel(addrLbl, addrLine);
        cv->addWidget(addrLbl);

        if (!metaParts.isEmpty()) {
            auto *metaLbl = label(card, metaParts.join(QStringLiteral(" · ")), "ccSub");
            metaLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
            cv->addWidget(metaLbl);
        }

        const QString copyIp = peer.ip;
        connect(card, &QPushButton::clicked, this, [this, name, copyIp] {
            if (copyIp.isEmpty()) return;
            if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(copyIp);
            if (m_onFeedback)
                m_onFeedback(UiLanguage::text("已复制 %1 (%2)").arg(name, copyIp), false);
        });
        attachTouchScroll(m_peersLayout, card);
        m_peersLayout->addWidget(card);
        if (m_peersLayout->parentWidget()->isVisible()) card->show();
    }
}

QWidget *SystemPopover::buildTailscalePage(QWidget *parent)
{
    m_tailscalePage = new TailscalePage(parent, [this](const Tailscale::Status &status) {
        const bool running = status.state == Tailscale::State::Running;
        bool exit = !status.exitId.isEmpty() || !status.exitIp.isEmpty() || !status.exitLabel.isEmpty();
        for (const auto &node : status.nodes) exit = exit || node.selected;
        const bool good = running && (!exit || status.exitOnline);
        styleCircleOrbBtn(m_homeTsBadge, FloatingIcons::Globe,
            good ? (exit ? QColor(99, 102, 241, 64) : QColor(20, 184, 166, 56)) : QColor(255, 255, 255, 12),
            good ? (exit ? QColor("#c7d2fe") : QColor("#99f6e4")) : QColor("#94a3b8"), good, 30);
        QString summary = stateText(status.state);
        if (running) summary = exit ? UiLanguage::text("已连接 · 出口：%1").arg(exitName(status)) : UiLanguage::text("已连接 · 直连");
        if (running && exit && !status.exitOnline) summary += UiLanguage::text(" · 离线");
        if (!m_homeTsSub) return;
        m_homeTsSub->setProperty("systemPopoverDataLabel", true);
        AdaptiveUi::configureElidedDataLabel(m_homeTsSub, summary);
        auto *detail = m_homeTsSub->parentWidget();
        detail->setAccessibleName(UiLanguage::text("Tailscale · %1").arg(summary));
        QString tip = summary;
        if (running && !status.peers.isEmpty()) {
            int directCnt = 0, relayCnt = 0;
            for (const auto &p : status.peers) {
                if (p.linkMode() == Tailscale::LinkMode::Direct) ++directCnt;
                else if (p.linkMode() == Tailscale::LinkMode::Relay || p.linkMode() == Tailscale::LinkMode::PeerRelay) ++relayCnt;
            }
            tip += QLatin1Char('\n') + UiLanguage::text("联机：直连 %1 · 转发 %2").arg(directCnt).arg(relayCnt);
        }
        detail->setToolTip(Qt::convertFromPlainText(tip));
    }, [this] { return isVisible() && (m_currentPage == PageHome || m_currentPage == PageTailscale); },
    [this](const QString &msg, bool isError) { showStatusBanner(msg, isError); });
    // Every route transition invalidates reads, even Home -> another page -> Home.
    connect(m_stack, &QStackedWidget::currentChanged, m_tailscalePage, [page = m_tailscalePage](int) { page->invalidate(); });
    installEventFilter(m_tailscalePage);
    return m_tailscalePage;
}

void SystemPopover::refreshTailscale()
{
    if (m_tailscalePage) m_tailscalePage->refresh();
}

void SystemPopover::setTailscaleRunnerForTest(Tailscale::Runner runner)
{
    if (!m_tailscalePage) return;
    m_tailscalePage->setRunnerForTest(std::move(runner));
    refreshTailscale();
}
