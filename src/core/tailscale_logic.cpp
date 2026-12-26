#include "tailscale_logic.h"
#include "uilanguage.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <tuple>

namespace {
bool ipv4(const QString &value)
{
    const auto parts = value.split(QLatin1Char('.'));
    if (parts.size() != 4) return false;
    for (const auto &part : parts) {
        if (part.isEmpty() || part.size() > 3 || (part.size() > 1 && part.front() == u'0'))
            return false;
        for (const auto c : part)
            if (c < u'0' || c > u'9') return false;
        if (part.toInt() > 255) return false;
    }
    return true;
}

// RFC 4291: eight 16-bit groups; one :: must replace at least one group.
// An RFC 3986 IPv4 tail occupies the final two groups, never before ::.
bool ipv6(const QString &value, std::array<quint16, 8> *address = nullptr)
{
    if (!value.contains(u':')) return false;
    const auto compression = value.indexOf(QLatin1String("::"));
    if (compression >= 0 && value.indexOf(QLatin1String("::"), compression + 2) >= 0)
        return false;
    QList<quint16> left, right;
    const auto parse = [](const QString &part, QList<quint16> &groups, bool tailAllowed) {
        if (part.isEmpty()) return true;
        const auto tokens = part.split(u':');
        for (qsizetype i = 0; i < tokens.size(); ++i) {
            const auto &token = tokens[i];
            if (token.contains(u'.')) {
                if (!tailAllowed || i != tokens.size() - 1 || !ipv4(token)) return false;
                const auto bytes = token.split(u'.');
                groups << quint16((bytes[0].toUInt() << 8) | bytes[1].toUInt())
                       << quint16((bytes[2].toUInt() << 8) | bytes[3].toUInt());
                continue;
            }
            if (token.isEmpty() || token.size() > 4) return false;
            for (const auto c : token)
                if (!(c >= u'0' && c <= u'9') && !(c >= u'a' && c <= u'f')
                    && !(c >= u'A' && c <= u'F')) return false;
            groups << token.toUShort(nullptr, 16);
        }
        return true;
    };
    if (compression < 0) {
        if (!parse(value, left, true) || left.size() != 8) return false;
    } else {
        if (!parse(value.left(compression), left, false)
            || !parse(value.mid(compression + 2), right, true)
            || left.size() + right.size() >= 8) return false;
    }
    if (address) {
        address->fill(0);
        std::copy(left.begin(), left.end(), address->begin());
        std::copy(right.begin(), right.end(), address->end() - right.size());
    }
    return true;
}

QStringList addresses(const QJsonValue &value, bool prefixes = false)
{
    QStringList result;
    for (const auto &entry : value.toArray()) {
        auto ip = entry.toString();
        const auto slash = ip.indexOf(u'/');
        if (slash >= 0) {
            if (!prefixes) continue;
            const auto suffix = ip.mid(slash + 1);
            ip.truncate(slash);
            if (!((suffix == QLatin1String("32") && ipv4(ip))
                  || (suffix == QLatin1String("128") && ipv6(ip)))) continue;
        }
        if (ipv4(ip) || ipv6(ip)) result.append(ip);
    }
    return result;
}

QString firstIp(const QStringList &ips, bool allowV6 = true)
{
    for (const auto &ip : ips)
        if (ip.startsWith(QLatin1String("100.")) && ipv4(ip)) return ip;
    if (allowV6)
        for (const auto &ip : ips)
            if (ipv6(ip)) return ip;
    return {};
}

bool sameIp(const QString &a, const QString &b)
{
    if (a == b) return true;
    std::array<quint16, 8> left{}, right{};
    return ipv6(a, &left) && ipv6(b, &right) && left == right;
}

QString withoutFinalDot(QString name)
{
    if (name.endsWith(u'.')) name.chop(1);
    return name;
}

Tailscale::Status invalidStatus(const QString &message)
{
    Tailscale::Status status;
    status.state = Tailscale::State::Error;
    status.error = message;
    return status;
}
} // namespace

namespace Tailscale {
QString Node::label() const
{
    if (!hostName.isEmpty()) return hostName;
    if (!dnsName.isEmpty()) return withoutFinalDot(dnsName);
    if (!ip.isEmpty()) return ip;
    return id;
}

LinkMode Node::linkMode() const
{
    if (!online) return LinkMode::Offline;
    if (!curAddr.isEmpty()) return LinkMode::Direct;
    if (!peerRelay.isEmpty()) return LinkMode::PeerRelay;
    if (active && !relay.isEmpty()) return LinkMode::Relay;
    return LinkMode::Idle;
}

bool Status::isAdvertisingExitNode() const
{
    return advertiseExitNode.value_or(selfExitNodeOption);
}

Status parseStatusJson(const QByteArray &json)
{
    if (json.size() > statusStdoutLimit)
        return invalidStatus(UiLanguage::text("Tailscale 状态过大，请在终端检查 tailscale status --json。"));
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return invalidStatus(UiLanguage::text("Tailscale 状态格式无效，请重试或更新 Tailscale。"));
    const auto root = document.object();
    if ((!root.value("Err").isNull() && !root.value("Err").isUndefined()
         && root.value("Err") != QJsonValue(QString()))
        || (!root.value("Error").isNull() && !root.value("Error").isUndefined()
            && root.value("Error") != QJsonValue(QString())
            && root.value("Error") != QJsonValue(false)))
        return invalidStatus(UiLanguage::text("Tailscale 报告错误，请检查客户端或后台服务后重试。"));
    const auto backend = root.value("BackendState");
    if (!backend.isString() || backend.toString().isEmpty())
        return invalidStatus(UiLanguage::text("Tailscale 状态缺少 BackendState，请检查客户端版本。"));
    Status result;
    const auto state = backend.toString();
    if (state == QLatin1String("Running")) result.state = State::Running;
    else if (state == QLatin1String("Stopped")) result.state = State::Stopped;
    else if (state == QLatin1String("NeedsLogin") || state == QLatin1String("NeedsMachineAuth"))
        result.state = State::NeedsLogin;
    else if (state == QLatin1String("NoState")) result.state = State::NoState;
    else if (state == QLatin1String("Starting")) result.state = State::Starting;
    else return invalidStatus(UiLanguage::text("Tailscale 状态不受支持，请检查客户端或重新登录。"));

    for (const auto *key : {"Self", "CurrentTailnet", "ExitNodeStatus", "Peer"}) {
        const auto value = root.value(QLatin1String(key));
        if (!value.isUndefined() && !value.isNull() && !value.isObject())
            return invalidStatus(UiLanguage::text("Tailscale 状态格式无效，请重试或更新 Tailscale。"));
    }
    const auto self = root.value("Self").toObject();
    result.hostName = self.value("HostName").toString();
    result.dnsName = self.value("DNSName").toString();
    result.ip = firstIp(addresses(self.value("TailscaleIPs")), false);
    if (result.ip.isEmpty()) result.ip = firstIp(addresses(root.value("TailscaleIPs")), false);
    result.selfRelay = self.value("Relay").toString();
    result.selfExitNodeOption = self.value("ExitNodeOption").toBool();
    result.magicDnsSuffix = root.value("MagicDNSSuffix").toString();
    const auto tailnet = root.value("CurrentTailnet").toObject();
    if (result.magicDnsSuffix.isEmpty())
        result.magicDnsSuffix = tailnet.value("MagicDNSSuffix").toString();
    result.tailnet = tailnet.value("Name").toString();
    if (result.tailnet.isEmpty()) result.tailnet = result.magicDnsSuffix;
    const auto exit = root.value("ExitNodeStatus").toObject();
    result.exitId = exit.value("ID").toString();
    result.exitOnline = exit.value("Online").toBool();
    const auto exitIps = addresses(exit.value("TailscaleIPs"), true);
    result.exitIp = firstIp(exitIps);
    const auto peers = root.value("Peer").toObject();
    // An explicitly present status object is authoritative, even if empty.
    // Resolve one peer before building rows so stale ExitNode flags cannot win.
    const bool authoritative = root.value("ExitNodeStatus").isObject();
    QString selectedKey;
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        const auto peer = it.value().toObject();
        bool selected = false;
        if (!authoritative) selected = peer.value("ExitNode").toBool();
        else if (!result.exitId.isEmpty())
            selected = peer.value("ID").toString() == result.exitId || it.key() == result.exitId;
        else {
            const auto ips = addresses(peer.value("TailscaleIPs"));
            for (const auto &ip : ips)
                for (const auto &exitIp : exitIps)
                    if (sameIp(ip, exitIp)) selected = true;
        }
        if (selected) { selectedKey = it.key(); break; }
    }
    // QJsonObject keys give a stable final tie-break and fallback selection.
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        const auto peer = it.value().toObject();
        const QString id = peer.value("ID").toString();
        const QString ip = firstIp(addresses(peer.value("TailscaleIPs")));
        const bool selected = !selectedKey.isEmpty() && it.key() == selectedKey;
        const bool exitOption = peer.value("ExitNodeOption").toBool();
        Node node;
        node.id = id.isEmpty() ? it.key() : id;
        node.hostName = peer.value("HostName").toString();
        node.dnsName = peer.value("DNSName").toString();
        node.ip = ip;
        const auto location = peer.value("Location").toObject();
        node.country = location.value("Country").toString();
        node.countryCode = location.value("CountryCode").toString();
        node.city = location.value("City").toString();
        node.os = peer.value("OS").toString();
        node.curAddr = peer.value("CurAddr").toString().trimmed();
        node.relay = peer.value("Relay").toString().trimmed();
        node.peerRelay = peer.value("PeerRelay").toString().trimmed();
        node.rxBytes = quint64(qMax<qint64>(0, peer.value("RxBytes").toInteger()));
        node.txBytes = quint64(qMax<qint64>(0, peer.value("TxBytes").toInteger()));
        node.online = peer.value("Online").toBool();
        node.active = peer.value("Active").toBool();
        node.selected = selected;
        node.exitOption = exitOption;
        result.peers.append(node);
        if (!exitOption && !selected) continue;
        result.nodes.append(node);
        if (selected) {
            result.exitLabel = node.label();
            if (result.exitId.isEmpty()) result.exitId = node.id;
            if (result.exitIp.isEmpty()) result.exitIp = node.ip;
            if (!exit.value("Online").isBool()) result.exitOnline = node.online;
        }
    }
    std::stable_sort(result.nodes.begin(), result.nodes.end(), [](const Node &a, const Node &b) {
        return std::tuple(!a.selected, !a.online, a.label().toCaseFolded(), a.label(),
                          a.id, a.dnsName, a.ip)
            < std::tuple(!b.selected, !b.online, b.label().toCaseFolded(), b.label(),
                         b.id, b.dnsName, b.ip);
    });
    auto linkRank = [](LinkMode m) {
        switch (m) {
        case LinkMode::Direct: return 0;
        case LinkMode::PeerRelay: return 1;
        case LinkMode::Relay: return 2;
        case LinkMode::Idle: return 3;
        case LinkMode::Offline: return 4;
        }
        return 4;
    };
    std::stable_sort(result.peers.begin(), result.peers.end(), [&](const Node &a, const Node &b) {
        return std::tuple(!a.selected, linkRank(a.linkMode()), a.label().toCaseFolded(), a.label(),
                          a.id, a.dnsName, a.ip)
            < std::tuple(!b.selected, linkRank(b.linkMode()), b.label().toCaseFolded(), b.label(),
                         b.id, b.dnsName, b.ip);
    });
    if (result.exitLabel.isEmpty()) result.exitLabel = result.exitIp;
    if (result.exitLabel.isEmpty()) result.exitLabel = result.exitId;
    return result;
}

Prefs parsePrefsJson(const QByteArray &json)
{
    Prefs prefs;
    if (json.size() > commandStdoutLimit) return prefs;
    const auto document = QJsonDocument::fromJson(json);
    if (!document.isObject()) return prefs;
    const auto root = document.object();
    for (const auto *key : {"Err", "Error"}) {
        const auto error = root.value(QLatin1String(key));
        if (!error.isUndefined() && !error.isNull() && error != QJsonValue(false)
            && error != QJsonValue(QString())) return prefs;
    }
    prefs.available = true;
    if (const auto v = root.value("ExitNodeAllowLANAccess"); v.isBool())
        prefs.allowLan = v.toBool();
    if (const auto v = root.value("RouteAll"); v.isBool())
        prefs.acceptRoutes = v.toBool();
    if (const auto v = root.value("ShieldsUp"); v.isBool())
        prefs.shieldsUp = v.toBool();
    if (const auto v = root.value("OperatorUser"); v.isString())
        prefs.operatorUser = v.toString().trimmed();
    if (root.contains("AdvertiseRoutes")) {
        const auto v = root.value("AdvertiseRoutes");
        if (v.isNull()) {
            prefs.advertiseExitNode = false;
        } else if (v.isArray()) {
            bool advertises = false;
            for (const auto &route : v.toArray()) {
                const auto r = route.toString();
                if (r == QLatin1String("0.0.0.0/0") || r == QLatin1String("::/0")) {
                    advertises = true;
                    break;
                }
            }
            prefs.advertiseExitNode = advertises;
        }
    }
    return prefs;
}

std::optional<bool> parseAllowLanPrefs(const QByteArray &json)
{
    return parsePrefsJson(json).allowLan;
}

bool isValidExitNodeTarget(const QString &target)
{
    if (target.isEmpty()) return true;
    if (target.size() > 253) return false;
    for (const auto c : target)
        if (c.unicode() > 127 || c.unicode() <= 32 || c.unicode() == 127) return false;
    if (target.contains(u':')) return ipv6(target);
    bool numeric = true;
    for (const auto c : target)
        if ((c < u'0' || c > u'9') && c != u'.') numeric = false;
    if (numeric) return ipv4(target);
    const QString name = withoutFinalDot(target);
    for (const auto &label : name.split(u'.')) {
        if (label.isEmpty() || label.size() > 63 || label.startsWith(u'-') || label.endsWith(u'-'))
            return false;
        for (const auto c : label)
            if (!(c >= u'a' && c <= u'z') && !(c >= u'A' && c <= u'Z')
                && !(c >= u'0' && c <= u'9') && c != u'-') return false;
    }
    return true;
}

QStringList buildSetExitNodeArgs(const QString &target, std::optional<bool> allowLan,
                                 bool disableAdvertiseExitNode, QString *error)
{
    if (error) error->clear();
    if (!isValidExitNodeTarget(target)) {
        if (error) *error = UiLanguage::text("出口节点地址无效，请使用有效的 IP 地址或主机名。");
        return {};
    }
    QStringList args{QStringLiteral("set")};
    if (disableAdvertiseExitNode && !target.isEmpty())
        args.append(QStringLiteral("--advertise-exit-node=false"));
    args.append(QStringLiteral("--exit-node=") + target);
    if (!target.isEmpty() && allowLan.has_value())
        args.append(QStringLiteral("--exit-node-allow-lan-access=")
                    + (*allowLan ? QStringLiteral("true") : QStringLiteral("false")));
    return args;
}

QStringList buildSetExitNodeArgs(const QString &target, std::optional<bool> allowLan, QString *error)
{
    return buildSetExitNodeArgs(target, allowLan, false, error);
}

QStringList buildSetExitNodeArgs(const QString &target, bool allowLan, QString *error)
{
    return buildSetExitNodeArgs(target, std::optional<bool>(allowLan), false, error);
}

QStringList buildSetRunningArgs(bool up)
{
    return {up ? QStringLiteral("up") : QStringLiteral("down")};
}

QStringList buildSetAdvertiseExitNodeArgs(bool advertise, bool clearExitNode)
{
    QStringList args{QStringLiteral("set")};
    if (advertise && clearExitNode)
        args.append(QStringLiteral("--exit-node="));
    args.append(QStringLiteral("--advertise-exit-node=")
                + (advertise ? QStringLiteral("true") : QStringLiteral("false")));
    return args;
}

QStringList buildSetBoolPrefArgs(BoolPref pref, bool enabled)
{
    const QString flag = (pref == BoolPref::AcceptRoutes)
        ? QStringLiteral("--accept-routes=")
        : QStringLiteral("--shields-up=");
    return {QStringLiteral("set"), flag + (enabled ? QStringLiteral("true") : QStringLiteral("false"))};
}
} // namespace Tailscale
