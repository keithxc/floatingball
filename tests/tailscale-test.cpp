#include "tailscale_logic.h"
#include "tailscale_service.h"
#include "uilanguage.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QDebug>
#include <memory>
#include <algorithm>

using namespace Tailscale;

namespace {
int failures = 0;
void check(bool condition, const char *description)
{
    if (!condition) {
        ++failures;
        qCritical() << "FAIL:" << description;
    }
}

const QByteArray fixture = R"json({
  "BackendState":"Running",
  "Self":{"HostName":"test-self","DNSName":"test-self.unit.ts.net.",
          "TailscaleIPs":["fd7a:115c:a1e0::1","192.0.2.1","100.70.0.1","100.70.0.9"]},
  "CurrentTailnet":{"Name":"unit-tailnet","MagicDNSSuffix":"unit.ts.net"},
  "ExitNodeStatus":{"ID":"selected","Online":false,
                    "TailscaleIPs":["fd7a:115c:a1e0::2/128","100.70.0.2/32"]},
  "Peer":{
    "key-selected":{"ID":"selected","HostName":"Zulu","DNSName":"zulu.unit.ts.net.",
      "TailscaleIPs":["100.70.0.2"],"ExitNodeOption":true,"ExitNode":true,
      "Online":false,"Active":true,"OS":"linux",
      "Location":{"Country":"Test Country","CountryCode":"TC","City":"Test City"}},
    "key-b":{"ID":"b","HostName":"Same","TailscaleIPs":["100.70.0.4"],
      "ExitNodeOption":true,"Online":true,"OS":"windows"},
    "key-a":{"ID":"a","HostName":"Same","TailscaleIPs":["100.70.0.3"],
      "ExitNodeOption":true,"Online":true,"OS":"macOS"},
    "key-alpha":{"ID":"alpha","HostName":"Alpha","TailscaleIPs":["100.70.0.5"],
      "ExitNodeOption":true,"Online":true},
    "key-offline":{"ID":"offline","HostName":"Aardvark","TailscaleIPs":["100.70.0.6"],
      "ExitNodeOption":true,"Online":false},
    "key-ordinary":{"ID":"ordinary","HostName":"Ordinary","Online":true}
  }
})json";
const QByteArray running = R"({"BackendState":"Running"})";

// Grow an ignored string property, keeping the actual peer count small.
QByteArray paddedObject(const QByteArray &object, qsizetype size)
{
    auto json = object.trimmed();
    json.chop(1);
    json.reserve(size);
    json += ",\"SyntheticPadding\":\"";
    const auto start = json.size();
    json.resize(size - 2);
    std::fill(json.begin() + start, json.end(), 'x');
    json += "\"}";
    return json;
}

// Every operation is an in-process fake. This helper runs only Qt's event loop.
bool awaitCallback(const std::function<void(std::function<void()>)> &start, int limitMs = 300)
{
    QEventLoop loop;
    QTimer limit;
    limit.setSingleShot(true);
    auto done = std::make_shared<bool>(false);
    const QPointer<QEventLoop> guard(&loop);
    QObject::connect(&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
    start([done, guard] { *done = true; if (guard) guard->quit(); });
    if (!*done) {
        limit.start(limitMs);
        loop.exec();
    }
    return *done;
}

Status refresh(Service &service)
{
    Status result;
    check(awaitCallback([&](auto done) {
        service.refreshStatus([&, done](Status status) { result = std::move(status); done(); });
    }), "refresh callback completes");
    return result;
}

void testParsing()
{
    const auto status = parseStatusJson(fixture);
    check(status.state == State::Running && status.error.isEmpty(), "running parses");
    check(status.hostName == "test-self" && status.dnsName == "test-self.unit.ts.net."
          && status.ip == "100.70.0.1", "self hostname DNS and first 100 IPv4");
    check(status.tailnet == "unit-tailnet" && status.magicDnsSuffix == "unit.ts.net", "tailnet metadata");
    check(status.exitId == "selected" && status.exitIp == "100.70.0.2"
          && status.exitLabel == "Zulu" && !status.exitOnline, "exit status metadata");
    check(!status.allowLan.has_value(), "status does not invent LAN preference");
    check(status.nodes.size() == 5, "all exit options including offline, excludes ordinary peer");
    if (status.nodes.size() == 5) {
        const auto &node = status.nodes.front();
        check(node.selected && node.active && !node.online && node.os == "linux"
              && node.country == "Test Country" && node.countryCode == "TC"
              && node.city == "Test City", "selected offline node retains flags and full location");
        check(status.nodes[1].id == "alpha" && status.nodes[2].id == "a"
              && status.nodes[3].id == "b" && status.nodes[4].id == "offline",
              "order selected, online, case-folded name, stable ID tie-break");
    }
    check(parseStatusJson(fixture).nodes[2].id == "a", "repeated parses have deterministic ties");
    auto root = QJsonDocument::fromJson(fixture).object();
    root.remove("ExitNodeStatus");
    auto fallback = parseStatusJson(QJsonDocument(root).toJson());
    check(fallback.exitId == "selected" && fallback.exitLabel == "Zulu" && !fallback.exitOnline,
          "Peer.ExitNode supplies selection without ExitNodeStatus");
    auto peers = root.value("Peer").toObject();
    auto selected = peers.value("key-selected").toObject();
    selected.insert("ExitNodeOption", false);
    peers.insert("key-selected", selected);
    root.insert("Peer", peers);
    check(parseStatusJson(QJsonDocument(root).toJson()).nodes.front().selected,
          "selected peer is retained even without ExitNodeOption");
    root.insert("ExitNodeStatus", QJsonObject{{"ID", "key-selected"}, {"Online", true}});
    fallback = parseStatusJson(QJsonDocument(root).toJson());
    check(fallback.exitLabel == "Zulu" && fallback.exitOnline && fallback.exitIp == "100.70.0.2",
          "exit key matching, peer IP fallback and authoritative Online");
    root.remove("CurrentTailnet");
    root.insert("MagicDNSSuffix", "fallback.ts.net");
    check(parseStatusJson(QJsonDocument(root).toJson()).tailnet == "fallback.ts.net", "suffix fallback");
    root.insert("Self", QJsonObject{{"TailscaleIPs", QJsonArray{"100.999.0.1", "fd00::1", "100.9.0.1"}}});
    check(parseStatusJson(QJsonDocument(root).toJson()).ip == "100.9.0.1", "invalid IP entries ignored");
    Node node;
    node.id = "id";
    check(node.label() == "id", "label ID fallback");
    node.ip = "100.1.2.3";
    check(node.label() == node.ip, "label IP fallback");
    node.dnsName = "test.unit.ts.net.";
    check(node.label() == "test.unit.ts.net", "label removes DNS trailing dot");
    node.hostName = "Test";
    check(node.label() == "Test", "label prefers host name");
}

void testAddressSelection()
{
    QJsonObject root{{"BackendState", "Running"},
        {"Self", QJsonObject{{"TailscaleIPs", QJsonArray{"fd00::1"}}}},
        {"TailscaleIPs", QJsonArray{"100.70.1.1"}},
        {"ExitNodeStatus", QJsonObject{{"TailscaleIPs", QJsonArray{"FD00:0:0:0:0:0:0:2/128"}}}},
        {"Peer", QJsonObject{
            {"selected", QJsonObject{{"ID", "v6"}, {"TailscaleIPs", QJsonArray{"fd00::2"}},
                                    {"Online", false}}},
            {"conflict", QJsonObject{{"ID", "conflict"}, {"ExitNode", true},
                                    {"ExitNodeOption", true}, {"Online", true}}},
            {"ordinary", QJsonObject{{"ID", "ordinary"}, {"ExitNode", true}}}}}};
    const auto parse = [&] { return parseStatusJson(QJsonDocument(root).toJson()); };
    auto status = parse();
    check(status.ip == "100.70.1.1", "Self missing usable v4 uses root address");
    check(status.exitId == "v6" && status.exitIp == "FD00:0:0:0:0:0:0:2" && !status.exitOnline,
          "IPv6 Prefix matches equivalent peer Addr without exit option, offline");
    check(status.nodes.size() == 2 && status.nodes.front().id == "v6"
          && std::count_if(status.nodes.begin(), status.nodes.end(),
                           [](const Node &n) { return n.selected; }) == 1,
          "authoritative exit ignores conflicting flags and ordinary peers");
    root.remove("TailscaleIPs");
    check(parse().ip.isEmpty(), "IPv6-only Self has no specified 100.x display address");
    root.insert("ExitNodeStatus", QJsonObject{{"ID", "v6"}, {"Online", false}});
    check(parse().nodes.front().selected && parse().exitId == "v6",
          "authoritative ID keeps offline peer without ExitNodeOption or ExitNode flag");
    root.insert("Self", QJsonObject{{"TailscaleIPs", QJsonArray{"100.70.1.2"}}});
    root.insert("TailscaleIPs", QJsonArray{"100.70.1.3"});
    check(parse().ip == "100.70.1.2", "Self address precedes root address");
    for (const auto *prefix : {"fd00::2/64", "fd00::2/32", "fd00::2/0128", "fd00::2/128/128",
                               "100.70.1.2/128", "100.70.1.2/24"}) {
        root.insert("ExitNodeStatus", QJsonObject{{"TailscaleIPs", QJsonArray{prefix}}});
        status = parse();
        check(status.exitIp.isEmpty() && status.exitId.isEmpty() && status.nodes.size() == 1
              && !status.nodes.front().selected, "invalid exit prefix cannot select peer or stale flag");
    }
    root.insert("ExitNodeStatus", QJsonObject{{"ID", "gone"}, {"Online", false}});
    status = parse();
    check(status.exitId == "gone" && status.exitLabel == "gone" && !status.exitOnline
          && !status.nodes.front().selected, "missing offline selected ID preserved without selecting stale peer");
    root.insert("ExitNodeStatus", QJsonObject{});
    check(parse().exitId.isEmpty(), "empty authoritative status suppresses stale peer selection");
    root.insert("Self", QJsonObject{{"TailscaleIPs", QJsonArray{"100.70.1.2/32"}}});
    root.remove("TailscaleIPs");
    root.insert("Peer", QJsonObject{{"prefix-peer", QJsonObject{{"ExitNodeOption", true},
        {"TailscaleIPs", QJsonArray{"100.70.1.2/32", "fd00::2/128"}}}}});
    status = parse();
    check(status.ip.isEmpty() && status.nodes.front().ip.isEmpty(), "CIDR accepted only in ExitNodeStatus");
    root.remove("Self");
    root.insert("TailscaleIPs", QJsonArray{"100.70.1.4"});
    check(parse().ip == "100.70.1.4", "root address used when Self is absent");
    root.insert("Peer", QJsonObject{{"mapped", QJsonObject{{"ID", "mapped"},
        {"TailscaleIPs", QJsonArray{"::ffff:192.0.2.1"}}}}});
    root.insert("ExitNodeStatus", QJsonObject{{"TailscaleIPs", QJsonArray{"::ffff:c000:201/128"}}});
    status = parse();
    check(status.exitId == "mapped" && status.nodes.front().ip == "::ffff:192.0.2.1",
          "IPv4-embedded peer matches equivalent IPv6 Prefix and stays selectable");
    auto peers = QJsonDocument::fromJson(fixture).object().value("Peer").toObject();
    auto conflict = peers.value("key-a").toObject();
    conflict.insert("ExitNode", true);
    peers.insert("key-a", conflict);
    root = QJsonDocument::fromJson(fixture).object();
    root.insert("Peer", peers);
    status = parse();
    check(status.nodes.front().id == "selected"
          && std::count_if(status.nodes.begin(), status.nodes.end(),
                           [](const Node &n) { return n.selected; }) == 1,
          "authoritative ID wins over competing ExitNode flag");
    root.insert("ExitNodeStatus", QJsonObject{{"TailscaleIPs", QJsonArray{"100.70.0.2/32"}}});
    check(parse().exitId == "selected", "IPv4 /32 matches peer without authoritative ID");
}

void testStatesAndPrefs()
{
    const std::pair<const char *, State> states[] = {
        {"Running", State::Running}, {"Stopped", State::Stopped}, {"NeedsLogin", State::NeedsLogin},
        {"NeedsMachineAuth", State::NeedsLogin}, {"NoState", State::NoState}, {"Starting", State::Starting}
    };
    for (const auto &[name, expected] : states) {
        const auto json = QJsonDocument(QJsonObject{{"BackendState", name}}).toJson();
        const auto status = parseStatusJson(json);
        check(status.state == expected && status.error.isEmpty(), "supported backend state");
    }
    for (const QByteArray &json : {QByteArray(), QByteArray("not json"), QByteArray("[]"),
             QByteArray("null"), QByteArray("{}"), QByteArray(R"({"BackendState":null})"),
             QByteArray(R"({"BackendState":123})"), QByteArray(R"({"BackendState":""})"),
             QByteArray(R"({"BackendState":"NewState"})"),
             QByteArray(R"({"BackendState":"InUseOtherUser"})"),
             QByteArray(R"({"BackendState":"NoState","Err":"service unavailable"})"),
             QByteArray(R"({"BackendState":"Running","Error":true})"),
             QByteArray(R"({"BackendState":"Running","Peer":[]})")}) {
        const auto status = parseStatusJson(json);
        check(status.state == State::Error && !status.error.isEmpty(), "missing invalid error distinct from NoState");
    }
    check(parseAllowLanPrefs(R"({"ExitNodeAllowLANAccess":true})") == std::optional<bool>(true), "LAN true");
    check(parseAllowLanPrefs(R"({"ExitNodeAllowLANAccess":false})") == std::optional<bool>(false), "LAN false");
    for (const QByteArray &json : {QByteArray(), QByteArray("{}"), QByteArray("[]"),
             QByteArray(R"({"ExitNodeAllowLANAccess":"true"})"),
             QByteArray(R"({"ExitNodeAllowLANAccess":null})"),
             QByteArray(R"({"ExitNodeAllowLANAccess":true,"Err":"unavailable"})"),
             QByteArray(R"({"ExitNodeAllowLANAccess":1})")})
        check(!parseAllowLanPrefs(json).has_value(), "invalid or absent prefs remain unknown");
}

void testOutputBounds()
{
    static_assert(statusStdoutLimit == 16 * 1024 * 1024);
    static_assert(commandStdoutLimit == 1024 * 1024 && stderrLimit == 1024 * 1024);
    const auto tooLarge = UiLanguage::text("Tailscale 输出过大，请在终端检查客户端状态。");
    const QByteArray stderrAtLimit(stderrLimit, 'x');
    {
        // One large valid buffer exercises both parsers and callback delivery.
        auto large = paddedObject(fixture, statusStdoutLimit);
        check(large.size() == statusStdoutLimit && large.size() > commandStdoutLimit,
              "valid status fixture reaches exactly 16 MiB");
        const auto parsed = parseStatusJson(large);
        check(parsed.state == State::Running && parsed.nodes.size() == 5,
              "parser accepts exact status limit with few real nodes");
        Service service;
        int commands = 0, completions = 0;
        service.setRunnerForTest([&](const QStringList &args, Completion done) {
            ++commands;
            if (args.front() == "status") done({0, large, stderrAtLimit});
            else done({0, R"({"ExitNodeAllowLANAccess":true})", {}});
            done({1, {}, "ignored duplicate"});
        });
        check(awaitCallback([&](auto done) {
            service.refreshStatus([&, done](Status status) {
                ++completions;
                check(status.state == State::Running && status.nodes.size() == 5
                      && status.exitId == "selected" && status.allowLan == std::optional<bool>(true),
                      "valid large status and independent exact stderr survive callback and prefs");
                done();
            });
        }), "large status callback completes");
        QCoreApplication::processEvents();
        check(commands == 2 && completions == 1, "large status completes once and reads prefs once");

        large += ' '; // Still valid JSON; only its byte count now disqualifies it.
        const auto oversized = parseStatusJson(large);
        check(large.size() == statusStdoutLimit + 1 && oversized.state == State::Error
              && oversized.error == UiLanguage::text("Tailscale 状态过大，请在终端检查 tailscale status --json。"),
              "16 MiB plus one reports parser size diagnostic rather than malformed JSON");
        commands = completions = 0;
        service.setRunnerForTest([&](const QStringList &, Completion done) {
            ++commands;
            done({0, large, {}});
            done({0, running, {}});
        });
        check(awaitCallback([&](auto done) {
            service.refreshStatus([&, done](Status status) {
                ++completions;
                check(status.state == State::Error && status.error == tooLarge,
                      "injected status over limit reports command size diagnostic");
                done();
            });
        }), "oversized status callback completes");
        QCoreApplication::processEvents();
        check(commands == 1 && completions == 1, "oversized first result wins once without reading prefs");
    }

    auto prefs = paddedObject(R"({"ExitNodeAllowLANAccess":true})", commandStdoutLimit);
    check(prefs.size() == commandStdoutLimit && parseAllowLanPrefs(prefs) == std::optional<bool>(true),
          "prefs parser accepts valid JSON exactly at 1 MiB");
    prefs += ' ';
    check(!parseAllowLanPrefs(prefs).has_value(), "prefs parser rejects valid JSON at 1 MiB plus one");
    prefs.chop(1);
    Service service;
    service.setRunnerForTest([&](const QStringList &args, Completion done) {
        if (args.front() == "status") done({0, running, {}});
        else done({0, prefs, stderrAtLimit});
    });
    check(refresh(service).allowLan == std::optional<bool>(true),
          "prefs stdout and stderr can independently reach 1 MiB each");

    // Check stderr's ordinary 1 MiB cap even for the larger status allowance.
    service.setRunnerForTest([&](const QStringList &, Completion done) {
        done({0, running, stderrAtLimit + 'x'});
    });
    const auto badStderr = refresh(service);
    check(badStderr.state == State::Error && badStderr.error == tooLarge,
          "status stderr at 1 MiB plus one reports size diagnostic");
    for (bool overflowStderr : {false, true}) {
        int commands = 0;
        service.setRunnerForTest([&](const QStringList &args, Completion done) {
            ++commands;
            if (args.front() == "status") done({0, running, {}});
            else done({0, overflowStderr ? prefs : prefs + ' ',
                       overflowStderr ? stderrAtLimit + 'x' : stderrAtLimit});
        });
        const auto status = refresh(service);
        check(status.state == State::Running && !status.allowLan.has_value() && commands == 2,
              "prefs exceeding either channel limit leave LAN preference unknown");
    }
    for (int overflowChannel : {0, 1, 2}) {
        service.setRunnerForTest([&](const QStringList &, Completion done) {
            done({0, overflowChannel == 1 ? prefs + ' ' : prefs,
                   overflowChannel == 2 ? stderrAtLimit + 'x' : stderrAtLimit});
            done({0, {}, {}});
        });
        int completions = 0;
        check(awaitCallback([&](auto done) {
            service.selectExitNode("node", std::nullopt, [&, done](bool ok, QString error) {
                ++completions;
                check(overflowChannel == 0 ? ok && error.isEmpty() : !ok && error == tooLarge,
                      "set accepts independent exact limits and rejects either channel overflow");
                done();
            });
        }), "bounded set callback completes");
        QCoreApplication::processEvents();
        check(completions == 1, "bounded set result completes once despite duplicate runner callback");
    }
    check(service.findChildren<QProcess *>().isEmpty(), "output bound checks only use injected runner");
}

void testArguments()
{
    for (const auto *target : {"", "test-node", "node.unit.ts.net", "node.unit.ts.net.", "100.70.0.1",
                              "192.0.2.1", "fd7a:115c:a1e0::1", "::1", "::ffff:192.0.2.1", "::",
                              "n123", "A-b9.unit.", "1:2:3:4:5:6:7:8", "1:2:3:4:5:6:7::", "FFFF::ABCD",
                              "1:2:3:4:5:6:192.0.2.1", "1:2:3:4:5::192.0.2.1", "::192.0.2.1"})
        check(isValidExitNodeTarget(QString::fromLatin1(target)), "valid ASCII name or IP");
    for (const auto *target : {"--exit-node=bad", "-bad", "bad-", "bad..name", ".bad", "..", "bad/name",
             "bad;echo", "bad\nname", "bad\rname", "bad\tname", "bad name", "bad$name", "bad`name`",
             "bad&name", "bad|name", "bad=name", "bad_name", "bad:name", "[::1]", "fe80::1%en0",
             "1.2.3", "1.2.3.999", "100.01.0.1", "123", "1.2.3.4.5", "::ffff:999.1.1.1",
             "1:2:3:4:5:6:7", "1:2:3:4:5:6:7:8:9", "1::2::3", "https://node",
             "1:2:3:4:5:6:7::8", "1:2:3:4:5:6:7:8::", "::1:2:3:4:5:6:7:8",
             "1:2:3:4:5:6::192.0.2.1", "1:2:3:4:5:192.0.2.1", "::ffff:192.00.2.1",
             "1:192.0.2.1::", "::192.0.2.1:1", "1:::2", ":::1", "1:::", "::::", ":1",
             "1:", "12345::1", "::gggg", "::+1", "fd00::1/128", "100.70.0.1/32"}) {
        QString error;
        check(!isValidExitNodeTarget(QString::fromLatin1(target)), "reject malformed target or injection");
        check(buildSetExitNodeArgs(QString::fromLatin1(target), true, &error).isEmpty()
              && !error.isEmpty(), "invalid target gives actionable error and no args");
    }
    for (const auto &target : {QString::fromUtf8("节点"), QString(QChar(0)), QString(64, u'a'),
                               QString(254, u'a'), QString("node") + QChar(127)})
        check(!isValidExitNodeTarget(target), "reject unicode control and length overflow");
    QString error = "old error";
    check(buildSetExitNodeArgs("100.70.0.1", true, &error)
          == QStringList{"set", "--exit-node=100.70.0.1", "--exit-node-allow-lan-access=true"}
          && error.isEmpty(), "explicit LAN true arguments and clear stale error");
    check(buildSetExitNodeArgs("node", false).last() == "--exit-node-allow-lan-access=false", "explicit LAN false");
    check(buildSetExitNodeArgs("node", std::nullopt) == QStringList{"set", "--exit-node=node"},
          "unknown LAN preference omitted when switching");
    for (auto allow : {std::optional<bool>(true), std::optional<bool>(false), std::optional<bool>()})
        check(buildSetExitNodeArgs("", allow)
              == QStringList{"set", "--exit-node="}, "clearing only changes exit selection for any LAN preference");
}

void testService()
{
    Service service;
    QList<QStringList> commands;
    service.setRunnerForTest([&](const QStringList &args, Completion done) {
        commands.append(args);
        if (args.front() == "status") done({0, fixture, {}});
        else done({0, R"({"ExitNodeAllowLANAccess":true})", {}});
    });
    const auto status = refresh(service);
    check(status.state == State::Running && status.allowLan == std::optional<bool>(true), "fake status and prefs");
    check(commands == QList<QStringList>{{"status", "--json"}, {"debug", "prefs"}}, "read-only refresh commands");
    check(service.findChildren<QProcess *>().isEmpty(), "injected refresh creates no process");
    commands.clear();
    service.setRunnerForTest([&](const QStringList &args, Completion done) {
        commands.append(args);
        done({0, {}, {}});
        done({1, {}, "ignored second callback"});
    });
    int count = 0;
    bool success = false;
    QString message;
    check(awaitCallback([&](auto done) {
        service.selectExitNode(status.nodes.front().ip, status.allowLan, [&, done](bool ok, QString error) {
            ++count; success = ok; message = error; done();
        });
        check(count == 0, "synchronous runner still delivers async callback");
    }), "selection completes");
    QCoreApplication::processEvents();
    check(count == 1 && success && message.isEmpty(), "selection completion once");
    check(commands.size() == 1 && commands.front()[1] == "--exit-node=100.70.0.2", "selection uses IP, not opaque ID");
    check(awaitCallback([&](auto done) {
        service.selectExitNode("node", std::nullopt, [done](bool, QString) { done(); });
    }), "unknown preference selection completes");
    check(commands.last() == QStringList{"set", "--exit-node=node"}, "unknown preference preserved by service");
    check(awaitCallback([&](auto done) {
        service.selectExitNode("", true, [done](bool, QString) { done(); });
    }), "clear selection completes");
    check(commands.last() == QStringList{"set", "--exit-node="}, "clear explicit true preserves LAN preference");
    for (auto allow : {std::optional<bool>(false), std::optional<bool>()}) {
        check(awaitCallback([&](auto done) {
            service.selectExitNode("", allow, [done](bool, QString) { done(); });
        }), "clear false or unknown LAN completes");
        check(commands.last() == QStringList{"set", "--exit-node="}, "all service clears preserve LAN preference");
    }
    check(awaitCallback([&](auto done) {
        service.selectExitNode("node", false, [done](bool, QString) { done(); });
    }), "explicit LAN false completes");
    check(commands.last() == QStringList{"set", "--exit-node=node", "--exit-node-allow-lan-access=false"},
          "service preserves explicit LAN false");
    const auto beforeInvalid = commands.size();
    check(awaitCallback([&](auto done) {
        service.selectExitNode("bad;name", false, [&, done](bool ok, QString error) {
            check(!ok && !error.isEmpty(), "invalid selection returns localized error"); done();
        });
    }), "invalid selection async callback");
    check(commands.size() == beforeInvalid, "invalid selection never calls runner");

    for (const auto &prefs : {CommandResult{0, R"({"ExitNodeAllowLANAccess":false})", {}},
                             CommandResult{0, "{}", {}}, CommandResult{0, "invalid", {}},
                             CommandResult{1, {}, "permission denied"}}) {
        service.setRunnerForTest([prefs](const QStringList &args, Completion done) {
            done(args.front() == "status" ? CommandResult{0, running, {}} : prefs);
        });
        const auto value = refresh(service);
        check(value.state == State::Running && value.error.isEmpty(), "prefs failure does not discard valid status");
        check(value.allowLan == (prefs.out.contains("false") ? std::optional<bool>(false) : std::nullopt),
              "read exact LAN preference or retain unknown");
    }
}

void testErrorsAndLifetime()
{
    Service service;
    for (const auto &result : {CommandResult{-2, {}, {}}, CommandResult{-1, {}, "failure"},
             CommandResult{1, {}, "permission denied: private diagnostic"},
             CommandResult{1, {}, "login required"}, CommandResult{1, {}, "cannot connect to tailscaled"},
             CommandResult{0, "invalid", {}}}) {
        int calls = 0;
        service.setRunnerForTest([&](const QStringList &, Completion done) { ++calls; done(result); });
        const auto status = refresh(service);
        const auto expected = result.exitCode == -2 ? State::NotInstalled
            : result.err.contains("login") ? State::NeedsLogin
            : result.err.contains("tailscaled") ? State::Stopped : State::Error;
        check(status.state == expected && !status.error.isEmpty() && calls == 1,
              "missing, logged out, stopped and malformed status never read prefs");
        check(!status.error.contains("private diagnostic"), "raw diagnostics never leak into UI");
    }
    service.setRunnerForTest([](const QStringList &, Completion done) { done({1, {}, "Permission denied"}); });
    check(awaitCallback([&](auto done) {
        service.selectExitNode("node", true, [done](bool ok, QString error) {
            check(!ok && error.startsWith(UiLanguage::text("Tailscale 权限不足，请在客户端授权当前用户后重试。")),
                  "selection exposes localized actionable permission error");
#ifdef Q_OS_LINUX
            check(error.contains("sudo tailscale set --operator=$USER"), "Linux displays static operator hint");
#else
            check(!error.contains("sudo"), "operator hint is Linux only");
#endif
            done();
        });
    }), "failed selection callback");
    service.setCommandTimeoutForTest(5);
    Completion late;
    service.setRunnerForTest([&](const QStringList &, Completion done) { late = std::move(done); });
    int count = 0;
    check(awaitCallback([&](auto done) {
        service.selectExitNode("node", false, [&, done](bool ok, QString error) {
            ++count;
            check(!ok && error == UiLanguage::text("Tailscale 命令超时，请检查后台服务后重试。"), "fake runner timeout");
            done();
        });
    }), "short injected deadline completes");
    late({0, {}, {}});
    QCoreApplication::processEvents();
    check(count == 1, "late result after timeout cannot call twice");
    service.setRunnerForTest([](const QStringList &, Completion) {});
    check(refresh(service).state == State::Error, "fake status timeout is an error");
    service.setRunnerForTest([](const QStringList &args, Completion done) {
        if (args.front() == "status") done({0, running, {}});
    });
    const auto status = refresh(service);
    check(status.state == State::Running && !status.allowLan, "prefs timeout gracefully leaves preference unknown");
    Completion afterDestruction;
    count = 0;
    {
        auto owned = std::make_unique<Service>();
        owned->setRunnerForTest([&](const QStringList &, Completion done) { afterDestruction = std::move(done); });
        owned->refreshStatus([&](Status) { ++count; });
    }
    afterDestruction({0, running, {}});
    QCoreApplication::processEvents();
    check(count == 0, "destroyed service suppresses delayed runner callback");
    {
        Service owned;
        owned.setRunnerForTest([](const QStringList &, Completion done) { done({0, running, {}}); });
        owned.refreshStatus([&](Status) { ++count; });
    }
    QCoreApplication::processEvents();
    check(count == 0, "destroyed service suppresses already queued callback");
    auto *selfDeleting = new Service;
    selfDeleting->setRunnerForTest([](const QStringList &, Completion done) { done({0, {}, {}}); });
    QPointer<Service> guard(selfDeleting);
    check(awaitCallback([&](auto done) {
        selfDeleting->selectExitNode("node", false, [selfDeleting, done](bool, QString) {
            delete selfDeleting; done();
        });
    }) && !guard, "completion may safely destroy service");
}

QStringList capturedMessages;
void captureMessage(QtMsgType, const QMessageLogContext &, const QString &message)
{
    capturedMessages.append(message);
}

QStringList statusStrings(const Status &status)
{
    QStringList values{status.hostName, status.dnsName, status.ip, status.tailnet,
        status.magicDnsSuffix, status.exitId, status.exitLabel, status.exitIp, status.error};
    for (const auto &node : status.nodes)
        values << node.id << node.hostName << node.dnsName << node.ip << node.country
               << node.countryCode << node.city << node.os;
    return values;
}

void testPrivacyAndNonRunning()
{
    Service service;
    int calls = 0;
    for (const auto *state : {"Stopped", "NeedsLogin", "NeedsMachineAuth", "NoState", "Starting"}) {
        calls = 0;
        service.setRunnerForTest([&](const QStringList &args, Completion done) {
            ++calls;
            check(args == QStringList{"status", "--json"}, "non-running status never requests private prefs");
            done({0, QJsonDocument(QJsonObject{{"BackendState", state}}).toJson(), {}});
        });
        const auto value = refresh(service);
        check(value.state != State::Running && value.error.isEmpty() && !value.allowLan && calls == 1,
              "non-running state returns without reading preferences");
    }
    // Entirely synthetic markers, never real keys or credentials.
    const QByteArray secret = "SYNTHETIC_SECRET_DO_NOT_EXPOSE_729";
    auto privateRoot = QJsonDocument::fromJson(fixture).object();
    privateRoot.insert("PrivateKey", QString::fromLatin1(secret));
    const auto privateStatus = QJsonDocument(privateRoot).toJson();
    const auto privatePrefs = QByteArray("{\"ExitNodeAllowLANAccess\":true,\"Persist\":{\"PrivateNodeKey\":\"")
        + secret + "\"}}";
    capturedMessages.clear();
    const auto previous = qInstallMessageHandler(captureMessage);
    for (bool prefsOk : {true, false}) {
        service.setRunnerForTest([&](const QStringList &args, Completion done) {
            done(args.front() == "status" ? CommandResult{0, privateStatus, secret}
                 : CommandResult{prefsOk ? 0 : 1, privatePrefs, secret});
        });
        check(awaitCallback([&](auto done) {
            service.refreshStatus([&, done](Status value) {
                check(value.state == State::Running
                      && value.allowLan == (prefsOk ? std::optional<bool>(true) : std::nullopt),
                      "private prefs expose only boolean, failure stays unknown");
                check(!statusStrings(value).join(u'|').contains(QString::fromLatin1(secret)),
                      "private status and prefs never reach public status fields");
                for (auto *timer : service.findChildren<QTimer *>())
                    check(!timer->isActive(), "deadlines stopped before external callback");
                done();
            });
        }), "synthetic private prefs callback completes");
    }
    for (const auto &diagnostic : {QByteArray("Access denied: checkprefs access denied"),
                                   QByteArray("permission denied")}) {
        calls = 0;
        service.setRunnerForTest([&](const QStringList &, Completion done) {
            ++calls; done({1, secret, diagnostic + ": " + secret});
        });
        const auto value = refresh(service);
        check(value.state == State::Error && calls == 1
              && !statusStrings(value).join(u'|').contains(QString::fromLatin1(secret)),
              "permission status never exposes raw stderr or output");
        check(awaitCallback([&](auto done) {
            service.selectExitNode("node", std::nullopt, [&, done](bool ok, QString error) {
                check(!ok && !error.contains(QString::fromLatin1(secret))
                      && error.startsWith(UiLanguage::text("Tailscale 权限不足，请在客户端授权当前用户后重试。")),
                      "checkprefs access denied and permission denied are sanitized");
#ifdef Q_OS_LINUX
                check(error.contains("sudo tailscale set --operator=$USER"), "checkprefs error includes Linux hint");
#endif
                done();
            });
        }), "synthetic stderr callback completes");
        check(calls == 2, "operator hint never invokes a third or elevated command");
    }
    qInstallMessageHandler(previous);
    check(!capturedMessages.join(u'|').contains(QString::fromLatin1(secret)), "Qt messages contain no synthetic secrets");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(service.children().isEmpty(), "completed operations and timer ownership are cleaned up");
}

void testIsolation()
{
    const bool hadPlatform = qEnvironmentVariableIsSet("QT_QPA_PLATFORM");
    const auto oldPlatform = qgetenv("QT_QPA_PLATFORM");
    const bool hadTestMode = qEnvironmentVariableIsSet("FLOATINGBALL_TEST_MODE");
    const auto oldTestMode = qgetenv("FLOATINGBALL_TEST_MODE");
    const bool hadNoHardware = qEnvironmentVariableIsSet("FLOATINGBALL_TEST_NO_HARDWARE");
    const auto oldNoHardware = qgetenv("FLOATINGBALL_TEST_NO_HARDWARE");
    qunsetenv("FLOATINGBALL_TEST_NO_HARDWARE");
    for (const auto &platform : {QByteArray("offscreen"), QByteArray("minimal"), QByteArray("offscreen:extra")}) {
        qunsetenv("FLOATINGBALL_TEST_MODE");
        qputenv("QT_QPA_PLATFORM", platform);
        Service isolated;
        const auto status = refresh(isolated);
        check(status.state == State::Error && status.error.contains(QString::fromUtf8("测试")), "platform isolation guard");
        check(isolated.findChildren<QProcess *>().isEmpty(), "guard prevents process creation");
        check(awaitCallback([&](auto done) {
            isolated.selectExitNode("node", true, [done](bool ok, QString error) {
                check(!ok && !error.isEmpty(), "guard blocks real selection"); done();
            });
        }), "isolated selection completes");
    }
    qputenv("FLOATINGBALL_TEST_MODE", "1");
    qputenv("QT_QPA_PLATFORM", "unavailable-test-platform");
    Service isolated;
    check(refresh(isolated).state == State::Error && isolated.findChildren<QProcess *>().isEmpty(),
          "test env guard independent of platform");
    qunsetenv("FLOATINGBALL_TEST_MODE");
    qputenv("FLOATINGBALL_TEST_NO_HARDWARE", "1");
    {
        Service noHardware;
        const auto status = refresh(noHardware);
        check(status.state == State::Error && status.error.contains(QString::fromUtf8("测试")),
              "no hardware env guard independent of test mode and platform");
        check(noHardware.findChildren<QProcess *>().isEmpty(), "no hardware guard prevents process creation");
    }
    if (hadPlatform) qputenv("QT_QPA_PLATFORM", oldPlatform);
    else qunsetenv("QT_QPA_PLATFORM");
    if (hadTestMode) qputenv("FLOATINGBALL_TEST_MODE", oldTestMode);
    else qunsetenv("FLOATINGBALL_TEST_MODE");
    if (hadNoHardware) qputenv("FLOATINGBALL_TEST_NO_HARDWARE", oldNoHardware);
    else qunsetenv("FLOATINGBALL_TEST_NO_HARDWARE");
}
void testPeersAndToggles()
{
    const QByteArray rich = R"json({
      "BackendState":"Running",
      "Self":{"HostName":"pk4","Relay":"headscale","ExitNodeOption":true,"TailscaleIPs":["100.64.0.14"]},
      "CurrentTailnet":{"Name":"example.com"},
      "Peer":{
        "p-direct":{"ID":"1","HostName":"mm4","OS":"macOS","TailscaleIPs":["100.64.0.9"],
                    "Online":true,"Active":true,"CurAddr":"192.168.1.9:41641","Relay":"headscale",
                    "RxBytes":2048,"TxBytes":4096,"ExitNodeOption":true},
        "p-relay":{"ID":"2","HostName":"phone","OS":"iOS","TailscaleIPs":["100.64.0.7"],
                   "Online":true,"Active":true,"CurAddr":"","Relay":"hkg"},
        "p-peer-relay":{"ID":"3","HostName":"laptop","OS":"linux","TailscaleIPs":["100.64.0.15"],
                        "Online":true,"Active":true,"CurAddr":"","PeerRelay":"100.64.0.8:40000"},
        "p-idle":{"ID":"4","HostName":"rp4","OS":"linux","TailscaleIPs":["100.64.0.17"],
                  "Online":true,"Active":false,"CurAddr":"","Relay":"headscale","ExitNodeOption":true},
        "p-off":{"ID":"5","HostName":"wpc","OS":"linux","TailscaleIPs":["100.64.0.16"],
                 "Online":false,"Active":false}
      }
    })json";
    const auto st = parseStatusJson(rich);
    check(st.selfRelay == "headscale" && st.selfExitNodeOption && st.isAdvertisingExitNode(),
          "self relay and exit-node advertising parsed");
    check(st.nodes.size() == 2 && st.peers.size() == 5, "all peers retained separately from exit-node options");
    if (st.peers.size() == 5) {
        check(st.peers[0].hostName == "mm4" && st.peers[0].linkMode() == LinkMode::Direct
              && st.peers[0].rxBytes == 2048 && st.peers[0].txBytes == 4096, "direct peer sorted first with traffic");
        check(st.peers[1].hostName == "laptop" && st.peers[1].linkMode() == LinkMode::PeerRelay, "peer-relay classified");
        check(st.peers[2].hostName == "phone" && st.peers[2].linkMode() == LinkMode::Relay
              && st.peers[2].relay == "hkg", "DERP relay classified");
        check(st.peers[3].hostName == "rp4" && st.peers[3].linkMode() == LinkMode::Idle, "idle online peer classified");
        check(st.peers[4].hostName == "wpc" && st.peers[4].linkMode() == LinkMode::Offline, "offline peer sorted last");
    }

    const auto fullPrefs = parsePrefsJson(R"json({
      "ExitNodeAllowLANAccess":false,
      "AdvertiseRoutes":["0.0.0.0/0","::/0"],
      "RouteAll":true,
      "ShieldsUp":true
    })json");
    check(fullPrefs.available && fullPrefs.allowLan == std::optional<bool>(false)
          && fullPrefs.advertiseExitNode == std::optional<bool>(true)
          && fullPrefs.acceptRoutes == std::optional<bool>(true)
          && fullPrefs.shieldsUp == std::optional<bool>(true), "full prefs flags parsed");

    const auto clearedPrefs = parsePrefsJson(R"({"AdvertiseRoutes":null,"RouteAll":false,"ShieldsUp":false})");
    check(clearedPrefs.available && clearedPrefs.advertiseExitNode == std::optional<bool>(false)
          && clearedPrefs.acceptRoutes == std::optional<bool>(false)
          && clearedPrefs.shieldsUp == std::optional<bool>(false), "null AdvertiseRoutes parsed as false");

    check(buildSetExitNodeArgs("100.64.0.9", std::optional<bool>(true), true)
          == QStringList{"set", "--advertise-exit-node=false", "--exit-node=100.64.0.9", "--exit-node-allow-lan-access=true"},
          "remote exit selection can disable local exit advertising atomically");
    check(buildSetRunningArgs(true) == QStringList{"up"} && buildSetRunningArgs(false) == QStringList{"down"},
          "up/down command args built cleanly");
    check(buildSetAdvertiseExitNodeArgs(true, true) == QStringList{"set", "--exit-node=", "--advertise-exit-node=true"},
          "enabling advertise-exit-node clears current exit when requested");
    check(buildSetBoolPrefArgs(BoolPref::AcceptRoutes, true) == QStringList{"set", "--accept-routes=true"}
          && buildSetBoolPrefArgs(BoolPref::ShieldsUp, false) == QStringList{"set", "--shields-up=false"},
          "boolean preference args built cleanly");

    Service service;
    service.setRunnerForTest([](const QStringList &, Completion done) {
        done({1, {}, "cannot advertise an exit node and use an exit node at the same time"});
    });
    check(awaitCallback([&](auto done) {
        service.selectExitNode("100.64.0.9", std::nullopt, [done](bool ok, QString error) {
            check(!ok && error == UiLanguage::text("本机正在提供出口节点，无法同时使用其他出口节点，请先关闭本机出口宣告。"),
                  "exit-node advertising conflict produces localized guidance");
            done();
        });
    }), "exit-node conflict callback completes");
}
} // namespace

int main(int argc, char **argv)
{
    // Set before application construction; every test uses an injected runner
    // except the explicit guard checks, which must never create a QProcess.
    qputenv("FLOATINGBALL_TEST_MODE", "1");
    QCoreApplication app(argc, argv);
    testParsing();
    testAddressSelection();
    testStatesAndPrefs();
    testOutputBounds();
    testArguments();
    testService();
    testErrorsAndLifetime();
    testPrivacyAndNonRunning();
    testIsolation();
    testPeersAndToggles();
    if (failures) qCritical() << failures << "Tailscale checks failed";
    return failures ? 1 : 0;
}
