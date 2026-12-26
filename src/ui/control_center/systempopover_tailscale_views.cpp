#include "systempopover.h"
#include "systempopover_tailscale.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "touchscroll.h"
#include "uilanguage.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

using namespace SystemPopoverUi;

namespace {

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

} // namespace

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
        m_directTitle->updateGeometry();
        m_direct->updateGeometry();
        if (QWidget *card = m_direct->parentWidget()) card->updateGeometry();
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
        : offlineExit ? UiLanguage::text("出口离线") : TailscaleUi::stateText(m_status.state));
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
        ? (hasExit() ? UiLanguage::text("当前出口 · %1").arg(TailscaleUi::exitName(m_status))
                     : UiLanguage::text("当前出口 · 直连")) : QString());
    m_pill->setToolTip(running && hasExit() ? Qt::convertFromPlainText(TailscaleUi::exitName(m_status)) : QString());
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
        m_nodes->addWidget(TailscaleUi::makeLabel(m_nodes->parentWidget(), m_status.state == Tailscale::State::Running
            ? UiLanguage::text("暂无可用出口节点。请在 Tailscale 中启用节点的出口功能后刷新。")
            : UiLanguage::text("连接 Tailscale 后，可在这里查看出口节点。"), "tailscaleEmpty"));
        return;
    }
    for (const auto &node : m_status.nodes) {
        auto *button = new LayoutButton(m_nodes->parentWidget());
        button->setObjectName(QStringLiteral("tailscaleExitNode"));
        button->setCursor(Qt::PointingHandCursor);
        const QString target = TailscaleUi::targetFor(node);
        const QString display = node.label();
        const bool current = TailscaleUi::isNodeSelected(m_status, node);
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
        auto *title = TailscaleUi::makeLabel(button, (current ? QStringLiteral("✓ ") : QString()) + display, "rowTitle");
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        v->addWidget(title);
        if (!location.isEmpty()) {
            auto *where = TailscaleUi::makeLabel(button, location);
            where->setAttribute(Qt::WA_TransparentForMouseEvents);
            v->addWidget(where);
        }
        auto *details = new AdaptiveUi::AdaptiveFlowLayout;
        details->setSpacing(6);
        for (auto *field : {TailscaleUi::makeLabel(button, ip), TailscaleUi::makeLabel(button, statusBadge)}) {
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
        auto *titleLbl = TailscaleUi::makeLabel(card, headTitle, "rowTitle");
        titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *badgeLbl = TailscaleUi::makeLabel(card, linkTag, "rowSub");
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
            auto *metaLbl = TailscaleUi::makeLabel(card, metaParts.join(QStringLiteral(" · ")), "ccSub");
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
        QString summary = TailscaleUi::stateText(status.state);
        if (running) summary = exit ? UiLanguage::text("已连接 · 出口：%1").arg(TailscaleUi::exitName(status)) : UiLanguage::text("已连接 · 直连");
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
