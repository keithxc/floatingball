#include "systempopover_tailscale.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "tailscale_service.h"
#include "panelkeyboard.h"
#include "uilanguage.h"
#include <QApplication>
#include <QEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>
#include <utility>

using namespace SystemPopoverUi;

namespace TailscaleUi {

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

QString targetFor(const Tailscale::Node &node)
{
    if (!node.ip.isEmpty()) return node.ip;
    return node.dnsName.isEmpty() ? node.hostName : node.dnsName;
}

bool isNodeSelected(const Tailscale::Status &status, const Tailscale::Node &node)
{
    return node.selected || (!status.exitId.isEmpty() && status.exitId == node.id)
        || (!status.exitIp.isEmpty() && status.exitIp == node.ip);
}

QString exitName(const Tailscale::Status &status)
{
    if (!status.exitLabel.isEmpty()) return status.exitLabel;
    if (!status.exitIp.isEmpty()) return status.exitIp;
    for (const auto &node : status.nodes)
        if (isNodeSelected(status, node)) return node.label();
    return status.exitId;
}

QLabel *makeLabel(QWidget *parent, const QString &text, const char *name)
{
    auto *result = new QLabel(parent);
    result->setObjectName(QString::fromLatin1(name));
    result->setTextFormat(Qt::PlainText);
    result->setText(text);
    AdaptiveUi::configureWrapLabel(result, 0);
    return result;
}

} // namespace TailscaleUi

namespace {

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
        for (auto *field : m_content->findChildren<QLabel *>()) {
            const QFontMetricsF fm(field->font(), field);
            const auto m = field->contentsMargins();
            const int need = qCeil(qMax(fm.horizontalAdvance(field->text()),
                                        fm.boundingRect(field->text()).width()))
                + m.left() + m.right() + 2 * field->margin() + 4;
            size.rwidth() += qMax(0, need - field->sizeHint().width());
        }
        return size;
    }
private:
    QWidget *m_content;
};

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
    m_pill = TailscaleUi::makeLabel(summary, UiLanguage::text("正在读取…"), "tailscalePill");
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

    m_host = TailscaleUi::makeLabel(summary, {}, "tailscaleHost");
    m_ip = TailscaleUi::makeLabel(summary, {}, "tailscaleIp");
    m_tailnet = TailscaleUi::makeLabel(summary, {}, "tailscaleTailnet");
    m_exit = TailscaleUi::makeLabel(summary, {}, "tailscaleCurrentExit");
    auto *identity = new AdaptiveUi::AdaptiveFlowLayout;
    identity->setSpacing(6);
    identity->addWidget(m_host);
    identity->addWidget(m_ip);
    sv->addLayout(identity);
    sv->addWidget(m_tailnet);
    sv->addWidget(m_exit);
    v->addWidget(summary);

    // ---- Alert / Status Message Card ----
    m_message = TailscaleUi::makeLabel(this, UiLanguage::text("正在读取 Tailscale 状态…"), "tailscaleMessage");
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
    m_directTitle = TailscaleUi::makeLabel(m_direct, UiLanguage::text("直连（不使用出口节点）"), "rowTitle");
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
    m_lanHint = TailscaleUi::makeLabel(m_exitsView, {}, "tailscaleLanHint");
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
    m_peersSummary = TailscaleUi::makeLabel(m_peersView, {}, "tailscalePeersSummary");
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
    for (const auto &node : m_status.nodes)
        if (TailscaleUi::isNodeSelected(m_status, node)) return TailscaleUi::targetFor(node);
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
