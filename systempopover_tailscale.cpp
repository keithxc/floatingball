#include "systempopover.h"
#include "systempopover_tailscale.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "tailscale_service.h"
#include "panelkeyboard.h"
#include "uilanguage.h"
#include <QApplication>
#include <QEvent>
#include <QFontMetrics>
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
    case Stopped: return UiLanguage::text("Tailscale 已停止。请在应用中连接后刷新。");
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
                           std::function<bool()> canRefresh)
    : QWidget(parent), m_service(new Tailscale::Service(this)), m_onStatus(std::move(onStatus)),
      m_canRefresh(std::move(canRefresh))
{
    setObjectName(QStringLiteral("tailscalePage"));
    setAccessibleName(UiLanguage::text("Tailscale 出口节点"));
    setFocusPolicy(Qt::NoFocus);
    setMinimumSize(0, 0);
    setStyleSheet(QStringLiteral(
        "QWidget#tailscaleStatus { background:rgba(34,197,150,12); border:1px solid rgba(94,234,212,36); border-radius:14px; }"
        "QLabel#tailscaleHost { color:#e2e8f0; font-weight:600; }"
        "QPushButton[tailscaleAction=\"true\"] { background:rgba(255,255,255,6); border:1px solid rgba(255,255,255,18); border-radius:12px; }"
        "QPushButton[tailscaleAction=\"true\"]:hover { background:rgba(255,255,255,12); border-color:rgba(255,255,255,52); }"
        "QPushButton[tailscaleAction=\"true\"][connected=\"true\"] { background:rgba(16,185,129,24); border-color:rgba(94,234,212,92); }"
        "QPushButton[tailscaleAction=\"true\"]:focus { border:2px solid #7dd3fc; }"
        "QPushButton[tailscaleAction=\"true\"]:disabled { border-color:rgba(255,255,255,10); }"));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    auto *summary = new QWidget(this);
    summary->setObjectName(QStringLiteral("tailscaleStatus"));
    auto *sv = new QVBoxLayout(summary);
    sv->setContentsMargins(10, 8, 10, 8);
    sv->setSpacing(3);
    m_pill = label(summary, UiLanguage::text("正在读取…"), "tailscalePill");
    m_pill->setContentsMargins(8, 3, 8, 3);
    sv->addWidget(m_pill);
    m_host = label(summary, {}, "tailscaleHost");
    m_ip = label(summary, {}, "tailscaleIp");
    m_tailnet = label(summary, {}, "tailscaleTailnet");
    m_exit = label(summary, {}, "tailscaleCurrentExit");
    auto *identity = new AdaptiveUi::AdaptiveFlowLayout;
    identity->addWidget(m_host);
    identity->addWidget(m_ip);
    sv->addLayout(identity);
    sv->addWidget(m_tailnet);
    sv->addWidget(m_exit);
    v->addWidget(summary);
    m_message = label(this, UiLanguage::text("正在读取 Tailscale 状态…"), "tailscaleMessage");
    v->addWidget(m_message);

    m_direct = new LayoutButton(this);
    m_direct->setObjectName(QStringLiteral("tailscaleDirect"));
    m_direct->setProperty("tailscaleAction", true);
    m_direct->setProperty("tailscaleFocusKey", QStringLiteral("direct"));
    m_direct->setAccessibleName(UiLanguage::text("直连，不使用出口节点"));
    m_direct->setToolTip(UiLanguage::text("直连，不使用出口节点"));
    m_direct->setCursor(Qt::PointingHandCursor);
    m_direct->setMinimumHeight(AdaptiveUi::minControlHeight(font(), 16));
    auto *dv = new QVBoxLayout(m_direct);
    dv->setContentsMargins(10, 6, 10, 6);
    auto *directTitle = label(m_direct, UiLanguage::text("直连（不使用出口节点）"), "rowTitle");
    directTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    dv->addWidget(directTitle);
    connect(m_direct, &QPushButton::clicked, this, [this] {
        if (hasExit()) select({}, std::nullopt);
    });
    auto *routes = new AdaptiveUi::AdaptiveFlowLayout;
    routes->addWidget(new NaturalCard(m_direct, this));
    auto *lanCard = makeIosSwitchCard(this, UiLanguage::text("允许访问局域网"), &m_lan);
    for (auto *field : lanCard->findChildren<QLabel *>()) {
        field->setTextFormat(Qt::PlainText);
        AdaptiveUi::configureWrapLabel(field, 0);
    }
    routes->addWidget(new NaturalCard(lanCard, this));
    v->addLayout(routes);
    m_lan->setObjectName(QStringLiteral("tailscaleAllowLan"));
    m_lan->setProperty("tailscaleFocusKey", QStringLiteral("lan"));
    m_lanHint = label(this, {}, "tailscaleLanHint");
    v->addWidget(m_lanHint);
    m_lan->onToggled = [this] {
        if (m_lan->isEnabled() && m_status.allowLan && !currentTarget().isEmpty())
            select(currentTarget(), !m_lan->isChecked());
    };
    v->addWidget(label(this, UiLanguage::text("出口节点"), "sectionLabel"));
    auto *nodes = new QWidget(this);
    m_nodes = new QVBoxLayout(nodes);
    m_nodes->setContentsMargins(0, 0, 0, 0);
    m_nodes->setSpacing(6);
    v->addWidget(nodes);
    v->addStretch(1);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *) {
        if (!m_internalFocus && (m_querying || m_mutating) && !m_focusKey.isEmpty()) m_focusMoved = true;
    });
    updateActions();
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
    render();
}

void TailscalePage::refresh() { query(false); }

void TailscalePage::query(bool preserveFocus)
{
    if (m_mutating || m_querying) return;
    if (!preserveFocus) { rememberFocus(); m_actionError.clear(); }
    const auto generation = ++m_generation;
    m_querying = true;
    m_loaded = false;
    { QScopedValueRollback guard(m_internalFocus, true); render(); }
    m_message->setText(UiLanguage::text("正在读取 Tailscale 状态…"));
    m_message->show();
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

void TailscalePage::select(const QString &target, std::optional<bool> allowLan)
{
    if (!isVisible() || !m_loaded || m_querying || m_mutating
        || m_status.state != Tailscale::State::Running) return;
    rememberFocus();
    const auto generation = ++m_generation;
    const auto operation = ++m_operation;
    m_mutating = true;
    m_actionError.clear();
    m_message->setText(UiLanguage::text("正在更新连接，请稍候…"));
    m_message->show();
    updateActions();
    QPointer<TailscalePage> self(this);
    m_service->selectExitNode(target, allowLan, [self, generation, operation](bool ok, QString error) {
        if (!self || self->m_operation != operation) return;
        self->m_mutating = false;
        if (self->m_generation != generation) {
            // A write cannot be cancelled. Reconcile only if the user returned;
            // never apply the old callback's status, message or focus to a new page.
            if (self->m_canRefresh && self->m_canRefresh()) self->query(false);
            return;
        }
        if (!ok) self->m_actionError = error.trimmed().isEmpty()
            ? UiLanguage::text("未能更新连接，请刷新后重试。") : error.trimmed();
        self->query(true);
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
    if (m_direct->isEnabled()) m_direct->setFocus(Qt::OtherFocusReason);
    else if (!order.isEmpty()) order.first()->setFocus(Qt::OtherFocusReason);
    m_focusKey.clear();
}

void TailscalePage::updateActions()
{
    QScopedValueRollback guard(m_internalFocus, true);
    const bool ready = m_loaded && !m_querying && !m_mutating && m_status.state == Tailscale::State::Running;
    m_direct->setEnabled(ready);
    m_direct->setProperty("connected", m_loaded && m_status.state == Tailscale::State::Running && !hasExit());
    m_direct->setProperty("active", m_direct->property("connected"));
    repolish(m_direct);
    const bool canLan = ready && hasExit() && m_status.allowLan.has_value() && !currentTarget().isEmpty();
    m_lan->setEnabled(canLan);
    {
        const QSignalBlocker blocker(m_lan);
        m_lan->setChecked(m_loaded && m_status.allowLan.value_or(false));
    }
    const QString hint = !m_status.allowLan && hasExit()
        ? UiLanguage::text("暂时无法读取局域网访问偏好，请刷新后重试。")
        : UiLanguage::text("使用出口节点时，允许同时访问本地网络。");
    m_lanHint->setText(hint);
    m_lanHint->setVisible(m_loaded && !m_status.allowLan && hasExit()
                          && m_status.state == Tailscale::State::Running);
    m_lan->setToolTip(hint);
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
    const QString ink = running && !offlineExit ? QStringLiteral("#99f6e4") : QStringLiteral("#fde68a");
    m_pill->setStyleSheet(QStringLiteral("color:%1; background:rgba(255,255,255,9); border-radius:9px; font-weight:600;").arg(ink));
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
    if (!m_actionError.isEmpty()) message = m_actionError;
    else if (m_loaded && !m_status.error.trimmed().isEmpty()) message = m_status.error.trimmed();
    else if (offlineExit) message = UiLanguage::text("当前出口暂时离线，可选择其他在线节点或切回直连。");
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());
    rebuildNodes();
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
        const bool current = selected(m_status, node);
        button->setProperty("tailscaleAction", true);
        button->setProperty("tailscaleExitTarget", target);
        button->setProperty("tailscaleOnline", node.online);
        button->setProperty("tailscaleFocusKey", QStringLiteral("node:") + target);
        button->setProperty("connected", current);
        QString location = node.country.isEmpty() ? node.countryCode : node.country;
        if (!node.city.isEmpty()) location += (location.isEmpty() ? QString() : QStringLiteral(" · ")) + node.city;
        const QString online = node.online ? UiLanguage::text("在线") : UiLanguage::text("离线，仅供查看");
        const QString ip = node.ip.isEmpty() ? UiLanguage::text("IP 暂不可用") : node.ip;
        const QString full = node.label() + (location.isEmpty() ? QString() : QLatin1Char('\n') + location)
            + QStringLiteral("\n%1 · %2%3").arg(ip, online,
                current ? UiLanguage::text(" · 当前出口") : QString());
        button->setAccessibleName(full);
        button->setToolTip(Qt::convertFromPlainText(full));
        auto *v = new QVBoxLayout(button);
        v->setContentsMargins(10, 7, 10, 7);
        v->setSpacing(2);
        auto *title = label(button, (current ? QStringLiteral("✓ ") : QString()) + node.label(), "rowTitle");
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        v->addWidget(title);
        if (!location.isEmpty()) {
            auto *where = label(button, location);
            where->setAttribute(Qt::WA_TransparentForMouseEvents);
            v->addWidget(where);
        }
        auto *details = new AdaptiveUi::AdaptiveFlowLayout;
        for (auto *field : {label(button, ip), label(button, online)}) {
            field->setAttribute(Qt::WA_TransparentForMouseEvents);
            details->addWidget(field);
        }
        v->addLayout(details);
        connect(button, &QPushButton::clicked, this, [this, target, current] {
            if (!current) select(target, m_status.allowLan);
        });
        attachTouchScroll(m_nodes, button);
        m_nodes->addWidget(button);
        // Restoration below must see rows before their posted Show events.
        if (m_nodes->parentWidget()->isVisible()) button->show();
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
        detail->setToolTip(Qt::convertFromPlainText(summary));
    }, [this] { return isVisible() && (m_currentPage == PageHome || m_currentPage == PageTailscale); });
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
