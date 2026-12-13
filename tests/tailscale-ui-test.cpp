// Synthetic widget integration only. Link with floatingball-core; no QtTest.
// argv[1] must be the coordinator's build-paths.py-resolved external tests dir.
#include "systempopover.h"
#include "panelkeyboard.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"
#include "tailscale_logic.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtMath>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <utility>

namespace {
void check(bool value, const char *message)
{
    if (!value) throw std::runtime_error(message);
}

bool eventually(const std::function<bool()> &predicate)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        if (predicate()) return true;
    } while (timer.elapsed() < 1000);
    return false;
}

void drain()
{
    for (int i = 0; i < 12; ++i) {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
}

template<class T> T *named(QWidget &parent, const char *name)
{
    auto *widget = dynamic_cast<T *>(parent.findChild<QWidget *>(QLatin1String(name)));
    check(widget, "named real widget exists");
    return widget;
}

void click(QWidget *widget)
{
    // Send the real mouse path, including clicks on disabled controls. Never
    // replace onToggled/clicked callbacks or call a service action directly.
    for (auto *parent = widget->parentWidget(); parent; parent = parent->parentWidget())
        if (auto *scroll = qobject_cast<QScrollArea *>(parent)) scroll->ensureWidgetVisible(widget);
    const QPointF point(widget->rect().center());
    const QPointF global(widget->mapToGlobal(point.toPoint()));
    QMouseEvent press(QEvent::MouseButtonPress, point, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, point, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(widget, &press);
    QCoreApplication::sendEvent(widget, &release);
}

QPushButton *node(QWidget &parent, const QString &ip)
{
    for (auto *button : parent.findChildren<QPushButton *>())
        if (button->property("tailscaleExitTarget").toString() == ip) return button;
    throw std::runtime_error("exit-node card exists");
}

struct Fake {
    QString backend = QStringLiteral("Running");
    QString exitIp;
    QString host = QStringLiteral("<b>Fixture Mac</b>");
    QString exitHost = QStringLiteral("Fixture exit with a naturally wrapping descriptive name");
    bool allowLan = true;
    bool unknownLan = false;
    bool missing = false;
    bool noNodes = false;
    bool noLocation = false;
    bool cityOnly = false;
    bool onlineAvailable = true;
    bool secondOnline = false;
    bool error = false;
    bool setError = false;
    bool advertiseExit = false;
    bool richPrefs = false;
    bool acceptRoutes = true;
    bool shieldsUp = false;
    bool holdStatus = false;
    bool holdSet = false;
    QList<QStringList> commands;
    struct Pending { Tailscale::Completion done; Tailscale::CommandResult result; };
    QList<Pending> reads;
    Tailscale::Completion writeDone;

    QByteArray status() const
    {
        const auto peer = [this](bool online) {
            const QString ip = online ? QStringLiteral("100.64.0.2") : QStringLiteral("100.64.0.3");
            return QJsonObject{{"ID", online ? "opaque-online-id" : "opaque-offline-id"},
                {"HostName", online ? exitHost : QStringLiteral("Offline exit")},
                {"DNSName", online ? "online.fixture.ts.net." : "offline.fixture.ts.net."},
                {"TailscaleIPs", QJsonArray{ip}}, {"Online", online ? onlineAvailable : secondOnline}, {"Active", online ? onlineAvailable : secondOnline},
                {"CurAddr", richPrefs && online ? QStringLiteral("192.168.1.2:41641") : QString()},
                {"Relay", richPrefs ? QStringLiteral("headscale") : QString()},
                {"RxBytes", richPrefs && online ? 2048 : 0},
                {"TxBytes", richPrefs && online ? 4096 : 0},
                {"ExitNodeOption", true}, {"ExitNode", exitIp == ip},
                {"Location", noLocation ? QJsonObject{} : cityOnly ? QJsonObject{{"City", "Taipei"}}
                    : QJsonObject{{"CountryCode", "TW"}, {"City", "Taipei"}}}};
        };
        QJsonObject self{{"HostName", host}, {"TailscaleIPs", QJsonArray{"100.64.0.1"}}, {"Online", true}};
        if (advertiseExit) self.insert("ExitNodeOption", true);
        if (richPrefs) self.insert("Relay", "headscale");
        QJsonObject root{{"BackendState", backend},
            {"Self", self},
            {"CurrentTailnet", QJsonObject{{"Name", "fixture.ts.net"}, {"MagicDNSSuffix", "fixture.ts.net"}}},
            {"Peer", noNodes ? QJsonObject{} : QJsonObject{{"peer-online", peer(true)}, {"peer-offline", peer(false)}}}};
        if (!exitIp.isEmpty()) root.insert("ExitNodeStatus", QJsonObject{
            {"ID", exitIp.endsWith(u'2') ? "opaque-online-id" : "opaque-offline-id"},
            {"TailscaleIPs", QJsonArray{exitIp}}, {"Online", exitIp.endsWith(u'2') ? onlineAvailable : secondOnline}});
        return QJsonDocument(root).toJson(QJsonDocument::Compact);
    }

    int writes() const
    {
        int count = 0;
        for (const auto &command : commands) if (command.value(0) == QLatin1String("set")) ++count;
        return count;
    }

    QStringList lastWrite() const
    {
        for (auto i = commands.crbegin(); i != commands.crend(); ++i)
            if (i->value(0) == QLatin1String("set")) return *i;
        return {};
    }

    Tailscale::Runner runner()
    {
        return [this](const QStringList &args, Tailscale::Completion done) {
            commands.append(args);
            if (missing) { done({-2, {}, {}}); return; } // Service's missing-executable sentinel.
            if (args.value(0) == QLatin1String("status")) {
                Tailscale::CommandResult result = error
                    ? Tailscale::CommandResult{1, {}, "permission denied: fixture status denied"}
                    : Tailscale::CommandResult{0, status(), {}};
                if (holdStatus) reads.append({std::move(done), std::move(result)});
                else done(std::move(result));
            } else if (args == QStringList{QStringLiteral("debug"), QStringLiteral("prefs")}) {
                QJsonObject prefs = unknownLan ? QJsonObject{} : QJsonObject{{"ExitNodeAllowLANAccess", allowLan}};
                if (richPrefs) {
                    prefs.insert("AdvertiseRoutes", advertiseExit ? QJsonArray{"0.0.0.0/0", "::/0"} : QJsonArray{});
                    prefs.insert("RouteAll", acceptRoutes);
                    prefs.insert("ShieldsUp", shieldsUp);
                }
                done({0, QJsonDocument(prefs).toJson(), {}});
            } else if (args.value(0) == QLatin1String("set")) {
                if (setError) {
                    done({1, {}, "Access denied: checkprefs access denied"});
                    return;
                }
                for (const auto &arg : args) {
                    if (arg.startsWith(QLatin1String("--exit-node="))) exitIp = arg.mid(12);
                    if (arg.startsWith(QLatin1String("--exit-node-allow-lan-access="))) allowLan = arg.endsWith(QLatin1String("true"));
                    if (arg.startsWith(QLatin1String("--advertise-exit-node="))) advertiseExit = arg.endsWith(QLatin1String("true"));
                    if (arg.startsWith(QLatin1String("--accept-routes="))) acceptRoutes = arg.endsWith(QLatin1String("true"));
                    if (arg.startsWith(QLatin1String("--shields-up="))) shieldsUp = arg.endsWith(QLatin1String("true"));
                }
                if (holdSet) writeDone = std::move(done);
                else done({0, {}, {}});
            } else if (args == QStringList{QStringLiteral("down")}) {
                backend = QStringLiteral("Stopped");
                done({0, {}, {}});
            } else if (args == QStringList{QStringLiteral("up")}) {
                backend = QStringLiteral("Running");
                done({0, {}, {}});
            } else throw std::runtime_error("unexpected fake command");
        };
    }
};

void exercise()
{
    Fake fake;
    SystemStatusMonitor monitor; // Deliberately never start any platform monitor.
    SystemPopover pop(&monitor);
    pop.setAutoDismissEnabled(false);
    QWidget foreground;
    foreground.show();
    foreground.activateWindow();
    drain();
    pop.showPage(SystemPopover::PageTailscale);
    pop.show();
    // Match revealTab: enter keyboard mode after showing the nonactivating
    // tool window, while a real foreground surface owns native focus.
    PanelKeyboard::begin(&pop);
    drain();
    check(pop.findChildren<QProcess *>().isEmpty(), "default offscreen service creates no CLI process");
    auto *direct = named<QPushButton>(pop, "tailscaleDirect");
    auto *lan = named<IosToggleSwitch>(pop, "tailscaleAllowLan");
    check(!direct->isEnabled() && !lan->isEnabled(), "uninjected offscreen state is read-only");
    pop.setTailscaleRunnerForTest(fake.runner());
    check(eventually([&] { return direct->isEnabled(); }), "injected Running status arrives");
    check(fake.writes() == 0, "refresh never writes a preference or selects an exit");
    check(direct->property("connected").toBool() && !lan->isEnabled(), "direct highlighted; LAN disabled without exit");
    auto *host = named<QLabel>(pop, "tailscaleHost");
    check(host->textFormat() == Qt::PlainText && host->text().contains(fake.host), "untrusted host stays literal PlainText");
    auto *summary = named<QWidget>(pop, "tailscaleStatus");
    auto *tailnet = named<QLabel>(pop, "tailscaleTailnet");
    auto *currentExit = named<QLabel>(pop, "tailscaleCurrentExit");
    const auto contentWidth = [](const QLabel *label) {
        return std::max(0, label->contentsRect().width() - 2 * label->margin()
                           - std::max(0, label->indent()));
    };
    const auto checkSummary = [&](QLabel *label, const QString &full, const char *message,
                                  bool fullVisible = false, int popoverWidth = 0,
                                  int requiredContentWidth = -1) {
        // Status completion precedes the deferred layout and adaptive label refresh.
        const bool settled = eventually([&] {
            const int width = contentWidth(label);
            const QString expected = AdaptiveUi::elidedDataText(QFontMetricsF(label->font(), label), full, width);
            return (!popoverWidth || pop.width() == popoverWidth)
                && (requiredContentWidth < 0 || (fullVisible ? width >= requiredContentWidth
                                                            : width == requiredContentWidth))
                && summary->isAncestorOf(label) && label->isVisible()
                && !label->contentsRect().isEmpty() && width > 0 && !label->text().isEmpty()
                && label->textFormat() == Qt::PlainText
                && label->accessibleName() == full && label->toolTip() == full
                && label->text() == expected && (!fullVisible || label->text() == full);
        });
        if (!settled) {
            const QString expected = AdaptiveUi::elidedDataText(
                QFontMetricsF(label->font(), label), full, contentWidth(label));
            std::fprintf(stderr, "%s: expected(full)='%s' actual='%s' displayed(expected)='%s' accessibility='%s' tooltip='%s' width=%d requiredContentWidth=%d labelWidth=%d popoverWidth=%d targetWidth=%d\n",
                         message, full.toUtf8().constData(), label->text().toUtf8().constData(),
                         expected.toUtf8().constData(), label->accessibleName().toUtf8().constData(),
                         label->toolTip().toUtf8().constData(), contentWidth(label), requiredContentWidth,
                         label->width(), pop.width(), popoverWidth);
        }
        check(settled, message);
    };
    const QString fullTailnet = UiLanguage::text("所属网络 · %1").arg(QStringLiteral("fixture.ts.net"));
    const QString directExit = UiLanguage::text("当前出口 · 直连");
    checkSummary(tailnet, fullTailnet, "top summary visibly renders fixture tailnet");
    checkSummary(currentExit, directExit, "running direct route is visible in top summary");

    // Independently prove the full identity is rendered when the real popover has room.
    const int initialWidth = pop.width();
    const int initialContentWidth = contentWidth(tailnet);
    const QFontMetricsF tailnetMetrics(tailnet->font(), tailnet);
    const int fullTextWidth = qCeil(std::max({tailnetMetrics.horizontalAdvance(fullTailnet),
        tailnetMetrics.boundingRect(QRectF(), Qt::TextSingleLine, fullTailnet).width(),
        tailnetMetrics.tightBoundingRect(fullTailnet).width()})) + 1;
    const int wideWidth = initialWidth + std::max(1, fullTextWidth - initialContentWidth);
    pop.resize(wideWidth, pop.height());
    checkSummary(tailnet, fullTailnet, "wide top summary renders full fixture tailnet", true, wideWidth,
                 std::max(fullTextWidth, initialContentWidth + 1));
    pop.resize(initialWidth, pop.height());
    checkSummary(tailnet, fullTailnet, "restored top summary renders correctly elided tailnet", false, initialWidth,
                 initialContentWidth);
    checkSummary(currentExit, directExit, "restored direct route matches summary geometry", false, initialWidth);
    auto *online = node(pop, QStringLiteral("100.64.0.2"));
    check(online->toolTip().contains("Taipei") && online->accessibleName().contains("TW"), "row exposes location and full accessible identity");
    click(online);
    check(!direct->isEnabled() && !lan->isEnabled(), "all actions disabled while selecting");
    check(eventually([&] { return lan->isEnabled(); }), "selected exit enables LAN after query");
    check(fake.writes() == 1 && fake.lastWrite().contains(QStringLiteral("--exit-node=100.64.0.2"))
          && !fake.lastWrite().join(u' ').contains("opaque-online-id"), "real click selects IP, never opaque ID");
    check(!direct->property("connected").toBool() && lan->isChecked(), "selection and known true LAN preference reflected");
    checkSummary(currentExit, UiLanguage::text("当前出口 · %1").arg(fake.exitHost),
                 "top summary visibly renders active exit even when its node is listed");
    click(lan);
    check(eventually([&] { return lan->isEnabled() && !lan->isChecked(); }), "LAN click changes and reconciles preference");
    check(fake.writes() == 2 && fake.lastWrite().contains(QStringLiteral("--exit-node-allow-lan-access=false")), "LAN click issued exactly one observed write");
    const int beforeOffline = fake.writes();
    auto *offline = node(pop, QStringLiteral("100.64.0.3"));
    check(!offline->isEnabled(), "offline node card is read-only");
    click(offline);
    drain();
    check(fake.writes() == beforeOffline, "offline click never issues a write");

    online = node(pop, QStringLiteral("100.64.0.2"));
    online->setFocus(Qt::TabFocusReason);
    check(QApplication::focusWidget() == online && pop.focusWidget() == online,
          "actual initial application and tool-window focus belong to online row");
    pop.refreshCurrentPage();
    check(eventually([&] { return node(pop, QStringLiteral("100.64.0.2"))->hasFocus(); }), "async row rebuild restores keyboard target");
    check(fake.writes() == beforeOffline, "focus-preserving refresh remains read-only");
    click(direct);
    check(eventually([&] { return direct->isEnabled() && direct->property("connected").toBool(); }), "Direct click clears exit and highlights direct");
    check(fake.lastWrite() == QStringList{QStringLiteral("set"), QStringLiteral("--exit-node=")}
          && !lan->isEnabled() && !fake.allowLan, "Direct has exact clear args and preserves known LAN preference");

    fake.unknownLan = true;
    fake.allowLan = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->isEnabled(); }), "unknown preference can still preserve routing via optional API");
    click(node(pop, QStringLiteral("100.64.0.2")));
    check(eventually([&] { return direct->isEnabled() && !direct->property("connected").toBool(); }), "unknown-LAN exit selection reconciles");
    check(fake.lastWrite() == QStringList{QStringLiteral("set"), QStringLiteral("--exit-node=100.64.0.2")}
          && fake.allowLan && !lan->isEnabled(), "unknown-LAN node switch preserves true stored preference with exact args");

    fake.secondOnline = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->isEnabled(); }), "second online node appears with unread LAN preference");
    click(node(pop, QStringLiteral("100.64.0.3")));
    check(eventually([&] { return direct->isEnabled(); }), "unknown-LAN node-to-node switch settles");
    check(fake.lastWrite() == QStringList{QStringLiteral("set"), QStringLiteral("--exit-node=100.64.0.3")}
          && fake.allowLan && !lan->isEnabled(), "node-to-node switch preserves unread LAN preference exactly");
    click(node(pop, QStringLiteral("100.64.0.2")));
    check(eventually([&] { return direct->isEnabled(); }), "restore primary exit after node-switch regression");
    fake.secondOnline = false;

    // A late response must preserve a user's new keyboard target.
    fake.holdStatus = true;
    online = node(pop, QStringLiteral("100.64.0.2"));
    online->setFocus(Qt::TabFocusReason);
    check(QApplication::focusWidget() == online, "late-refresh fixture starts on row");
    pop.refreshCurrentPage();
    check(fake.reads.size() == 1, "late refresh held");
    QWidget *lateTarget = nullptr;
    for (auto *candidate : PanelKeyboard::focusOrder(&pop))
        if (candidate != QApplication::focusWidget() && candidate->isEnabled() && candidate->isVisible()) {
            lateTarget = candidate;
            break;
        }
    check(lateTarget, "late fixture has a different actionable keyboard target");
    lateTarget->setFocus(Qt::TabFocusReason);
    check(QApplication::focusWidget() == lateTarget, "user moved focus to different actionable header");
    auto late = std::move(fake.reads.takeFirst());
    late.done(std::move(late.result));
    check(eventually([&] { return direct->isEnabled(); }), "late refresh settles");
    check(QApplication::focusWidget() == lateTarget, "late refresh preserves user's changed focus");
    fake.holdStatus = false;
    fake.unknownLan = false;
    fake.exitHost = QStringLiteral("Long descriptive exit name ").repeated(24);
    pop.showPage(SystemPopover::PageHome);
    auto *home = named<QLabel>(pop, "tailscaleHomeSummary");
    check(eventually([&] { return home->accessibleName() == UiLanguage::text("已连接 · 出口：%1").arg(fake.exitHost); }),
          "Home exposes connected state and full selected exit identity");
    check(named<QToolButton>(pop, "tailscaleHomeBadge")->styleSheet().contains("#406366f1"),
          "active exit has distinct indigo Home orb");
    check(eventually([&] { return home->text().size() < home->accessibleName().size(); }), "Home actually elides its bounded visible text");
    const int beforeOpen = fake.writes();
    click(named<QToolButton>(pop, "tailscaleHomeBadge"));
    check(pop.currentPage() == SystemPopover::PageTailscale, "Home orb opens Tailscale details");
    check(eventually([&] { return direct->isEnabled(); }), "detail query settles");
    check(fake.writes() == beforeOpen, "Home navigation never selects a node");
    pop.showPage(SystemPopover::PageHome);
    check(eventually([&] { return home->accessibleName().contains(fake.exitHost); }), "Home text summary refreshed");
    click(home->parentWidget());
    check(pop.currentPage() == SystemPopover::PageTailscale, "Home text opens Tailscale details");
    check(eventually([&] { return direct->isEnabled(); }), "text navigation query settles without a write");
    check(fake.writes() == beforeOpen, "Home text navigation remains read-only");

    fake.holdSet = true;
    click(direct);
    check(bool(fake.writeDone), "fake holds actual write completion");
    const int heldWrites = fake.writes();
    click(direct);
    click(node(pop, QStringLiteral("100.64.0.2")));
    check(!direct->isEnabled() && !lan->isEnabled() && fake.writes() == heldWrites, "busy actions cannot race a second write");
    pop.showPage(SystemPopover::PageHome);
    pop.showPage(SystemPopover::PageTailscale);
    auto completeWrite = std::move(fake.writeDone);
    fake.holdSet = false;
    completeWrite({0, {}, {}});
    check(eventually([&] { return direct->isEnabled() && direct->property("connected").toBool(); }), "return during pending operation triggers fresh reconciliation");

    // Staying on Home while a write finishes must reconcile Home as well.
    click(node(pop, QStringLiteral("100.64.0.2")));
    check(eventually([&] { return lan->isEnabled(); }), "exit ready for Home completion fixture");
    fake.holdSet = true;
    click(direct);
    check(bool(fake.writeDone), "Home fixture holds actual clear completion");
    pop.showPage(SystemPopover::PageHome);
    fake.holdSet = false;
    auto homeWrite = std::move(fake.writeDone);
    homeWrite({0, {}, {}});
    check(eventually([&] { return home->accessibleName() == UiLanguage::text("已连接 · 直连"); }),
          "write completion requeries and reconciles visible Home");
    const int homeWrites = fake.writes();
    click(direct);
    click(node(pop, QStringLiteral("100.64.0.2")));
    drain();
    check(fake.writes() == homeWrites, "hidden detail activation after navigation never mutates");
    pop.showPage(SystemPopover::PageTailscale);
    check(eventually([&] { return direct->isEnabled(); }), "detail ready after Home reconciliation");

    fake.holdStatus = true;
    pop.refreshCurrentPage();
    check(fake.reads.size() == 1, "old-page query held");
    fake.backend = QStringLiteral("Stopped");
    pop.showPage(SystemPopover::PageHome);
    check(fake.reads.size() == 2, "new-page query held separately");
    auto latest = std::move(fake.reads[1]);
    latest.done(std::move(latest.result));
    check(eventually([&] { return home->accessibleName() == UiLanguage::text("已停止"); }), "new route's status updates Home");
    auto obsolete = std::move(fake.reads[0]);
    obsolete.done(std::move(obsolete.result));
    drain();
    check(home->accessibleName() == UiLanguage::text("已停止"), "obsolete callback cannot overwrite current page or Home");
    fake.reads.clear();
    fake.holdStatus = false;
    pop.showPage(SystemPopover::PageTailscale);
    drain();
    check(!direct->isEnabled() && !direct->property("connected").toBool() && !lan->isEnabled(), "stopped state is not highlighted or writable");
    fake.backend = QStringLiteral("Running");
    fake.exitIp = QStringLiteral("100.64.0.3");
    pop.refreshCurrentPage();
    check(eventually([&] { return named<QLabel>(pop, "tailscalePill")->text() == UiLanguage::text("出口离线"); }), "offline current exit is shown distinctly");
    check(node(pop, fake.exitIp)->property("connected").toBool() && !node(pop, fake.exitIp)->isEnabled()
          && direct->isEnabled(), "offline selected card is read-only while Direct remains available");
    fake.exitIp.clear();
    fake.cityOnly = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->isEnabled(); }), "partial-location refresh settles");
    check(node(pop, QStringLiteral("100.64.0.2"))->accessibleName().contains("Taipei"),
          "city-only location remains visible and accessible");
    fake.cityOnly = false;
    fake.noLocation = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->isEnabled(); }), "no-location refresh settles");
    check(node(pop, QStringLiteral("100.64.0.2"))->findChildren<QLabel *>().size() == 3,
          "ordinary peer has title plus IP and badge without an empty location line");
    online = node(pop, QStringLiteral("100.64.0.2"));
    online->setFocus(Qt::TabFocusReason);
    check(QApplication::focusWidget() == online, "offline-focus fixture starts on row");
    fake.onlineAvailable = false;
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->hasFocus(); }), "now-offline keyboard target falls back to Direct");
    fake.onlineAvailable = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return node(pop, QStringLiteral("100.64.0.2"))->isEnabled(); }), "online row returns");
    online = node(pop, QStringLiteral("100.64.0.2"));
    online->setFocus(Qt::TabFocusReason);
    check(QApplication::focusWidget() == online, "vanished-focus fixture starts on row");
    fake.noNodes = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return pop.findChild<QLabel *>(QStringLiteral("tailscaleEmpty")) != nullptr; }), "empty exit list shows its polite state");
    check(direct->isEnabled() && !lan->isEnabled() && direct->hasFocus(),
          "empty list permits Direct and restores vanished item focus to action");
    fake.noNodes = false;
    fake.backend = QStringLiteral("NeedsLogin");
    pop.refreshCurrentPage();
    check(eventually([&] { return named<QLabel>(pop, "tailscalePill")->text() == UiLanguage::text("需要登录"); }), "login-required state shown politely");
    check(!direct->isEnabled() && !node(pop, QStringLiteral("100.64.0.2"))->isEnabled(), "login-required actions read-only");
    fake.missing = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return named<QLabel>(pop, "tailscalePill")->text() == UiLanguage::text("未安装"); }), "missing install fixture shown");
    for (const auto *name : {"tailscaleHost", "tailscaleIp", "tailscaleTailnet", "tailscaleCurrentExit"})
        check(named<QLabel>(pop, name)->isHidden() && named<QLabel>(pop, name)->text().isEmpty(),
              "absent state exposes neither stale data nor a fake placeholder");
    fake.missing = false;
    fake.error = true;
    pop.refreshCurrentPage();
    check(eventually([&] { return named<QLabel>(pop, "tailscalePill")->text() == UiLanguage::text("状态不可用"); }),
          "specific error fixture shown");
    const auto errorText = named<QLabel>(pop, "tailscaleMessage")->text();
    const auto permissionMessage = UiLanguage::text("Tailscale 权限不足，请在客户端授权当前用户后重试。");
    check(errorText.startsWith(permissionMessage)
          && !errorText.contains(QStringLiteral("fixture status denied"))
          && !errorText.contains(QStringLiteral("permission denied"))
          && !errorText.contains(UiLanguage::text("暂时无法读取 Tailscale 状态，请稍后刷新。")),
          "permission denial displays localized guidance without raw stderr or generic explanation");
#ifndef Q_OS_LINUX
    check(errorText == permissionMessage, "non-Linux permission guidance has no operator command suffix");
#endif
    check(named<QLabel>(pop, "tailscaleIp")->isHidden() && named<QLabel>(pop, "tailscaleCurrentExit")->isHidden(),
          "error state hides stale IP and route");
    const int beforeMissing = fake.writes();
    click(direct);
    click(lan);
    drain();
    check(fake.writes() == beforeMissing && !direct->isEnabled() && !lan->isEnabled(), "missing install never enables a mutation");
    fake.error = false;
    fake.backend = QStringLiteral("Running");
    fake.host = QStringLiteral("Fixture Mac");
    fake.exitHost = QStringLiteral("Office gateway");
    fake.noLocation = true;
    fake.noNodes = false;
    pop.resize(360, 500);
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->isEnabled(); }), "compact desktop fixture settles");
    drain();
    for (const auto &ip : {QStringLiteral("100.64.0.2"), QStringLiteral("100.64.0.3")}) {
        auto *row = node(pop, ip);
        for (auto *parent = row->parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto *scroll = qobject_cast<QScrollArea *>(parent)) {
                scroll->verticalScrollBar()->setValue(0);
                const QRect exposed(row->mapTo(scroll->viewport(), QPoint()), row->size());
                check(scroll->viewport()->rect().contains(exposed),
                      "360x500 first screen exposes multiple complete node options without scrolling");
            }
        }
    }

    // Exercise power toggle (down/up), advertise-exit-node auto-clear, quick toggles, peer link tab, and error banner.
    fake.richPrefs = true;
    fake.advertiseExit = true;
    fake.exitIp.clear();
    pop.refreshCurrentPage();
    check(eventually([&] { return direct->isEnabled() && named<QWidget>(pop, "tailscaleQuickBar")->isVisible(); }),
          "rich prefs reveal quick feature toggles");
    click(node(pop, QStringLiteral("100.64.0.2")));
    check(eventually([&] { return lan->isEnabled() && !fake.advertiseExit; }),
          "selecting remote exit automatically disables local exit advertising");
    check(fake.lastWrite().contains(QStringLiteral("--advertise-exit-node=false"))
          && fake.lastWrite().contains(QStringLiteral("--exit-node=100.64.0.2")),
          "exit selection sends atomic --advertise-exit-node=false alongside --exit-node");

    // Permission failure displays floating status banner and styled error message.
    fake.setError = true;
    click(direct);
    check(eventually([&] {
        auto *msg = named<QLabel>(pop, "tailscaleMessage");
        auto *banner = named<QLabel>(pop, "floatingStatusPill");
        return msg->isVisible() && msg->property("error").toBool() && banner->isVisible();
    }), "failed Tailscale write surfaces both styled alert and floating status banner");
    fake.setError = false;

    // Master power switch toggles down -> Stopped -> up -> Running.
    auto *power = named<IosToggleSwitch>(pop, "tailscalePowerToggle");
    check(power->isEnabled() && power->isChecked(), "power switch reflects Running state");
    click(power);
    check(eventually([&] { return power->isEnabled() && !power->isChecked() && !direct->isEnabled(); }),
          "power switch down pauses Tailscale and stays enabled to reconnect");
    click(power);
    check(eventually([&] { return power->isEnabled() && power->isChecked() && direct->isEnabled(); }),
          "power switch up reconnects Tailscale");

    // Switch to Peers link-status tab and verify direct/offline summary and peer cards.
    auto *tabs = named<QWidget>(pop, "tailscaleViewTabs");
    QToolButton *peersTab = nullptr;
    for (auto *btn : tabs->findChildren<QToolButton *>())
        if (btn->property("tailscaleFocusKey").toString() == QLatin1String("tab:peers")) peersTab = btn;
    check(peersTab != nullptr && peersTab->isVisible(), "peers link-status tab visible");
    click(peersTab);
    drain();
    auto *peersSummary = named<QLabel>(pop, "tailscalePeersSummary");
    check(peersSummary->isVisible() && peersSummary->text().contains(QStringLiteral("DERP headscale")),
          "peers tab displays direct/relay summary and home DERP");
    check(pop.findChildren<QPushButton *>(QStringLiteral("tailscalePeerCard")).size() == 2,
          "peers tab renders all tailnet peers with link badges");

    check(pop.findChildren<QProcess *>().isEmpty(), "all captures and clicks stayed on fake runner");
}
} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("FLOATINGBALL_TEST_MODE", "1");
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
    if (argc != 2 || !QDir::isAbsolutePath(QString::fromLocal8Bit(argv[1]))) return 2;
    const QString root = QString::fromLocal8Bit(argv[1]);
    if (!QDir().mkpath(root)) return 2;
    QTemporaryDir run(QDir(root).filePath(QStringLiteral("tailscale-ui-XXXXXX")));
    if (!run.isValid()) return 2;
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(run.path()));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(run.path()));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, run.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, run.path());
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    try {
        exercise();
        std::puts("PASS: synthetic Tailscale UI workflow");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
