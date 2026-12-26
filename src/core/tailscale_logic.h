#pragma once

#include <QByteArray>
#include <QList>
#include <QStringList>
#include <functional>
#include <optional>

namespace Tailscale {

// Independent byte limits; large Mullvad status responses need more stdout.
inline constexpr qsizetype statusStdoutLimit = 16 * 1024 * 1024;
inline constexpr qsizetype commandStdoutLimit = 1024 * 1024;
inline constexpr qsizetype stderrLimit = 1024 * 1024;

enum class State { Running, Stopped, NeedsLogin, NoState, Starting, NotInstalled, Error };

enum class LinkMode { Offline, Direct, PeerRelay, Relay, Idle };

enum class BoolPref { AcceptRoutes, ShieldsUp };

struct Node {
    QString id, hostName, dnsName, ip, country, countryCode, city, os;
    QString curAddr, relay, peerRelay;
    quint64 rxBytes = 0, txBytes = 0;
    bool online = false, active = false, selected = false, exitOption = false;
    QString label() const;
    LinkMode linkMode() const;
};

struct Prefs {
    bool available = false;
    std::optional<bool> allowLan;
    std::optional<bool> advertiseExitNode;
    std::optional<bool> acceptRoutes;
    std::optional<bool> shieldsUp;
    QString operatorUser;
};

struct Status {
    State state = State::NoState;
    QString hostName, dnsName, ip, tailnet, magicDnsSuffix, selfRelay, exitId, exitLabel, exitIp, error;
    bool exitOnline = false;
    bool selfExitNodeOption = false;
    bool prefsLoaded = false;
    std::optional<bool> allowLan;
    std::optional<bool> advertiseExitNode;
    std::optional<bool> acceptRoutes;
    std::optional<bool> shieldsUp;
    QString operatorUser;
    QList<Node> nodes; // Exit-node options
    QList<Node> peers; // All peers in the tailnet
    bool isAdvertisingExitNode() const;
};

struct CommandResult {
    int exitCode = -1;
    QByteArray out, err;
};
using Completion = std::function<void(CommandResult)>;
using Runner = std::function<void(const QStringList &, Completion)>;

Status parseStatusJson(const QByteArray &json);
Prefs parsePrefsJson(const QByteArray &json);
std::optional<bool> parseAllowLanPrefs(const QByteArray &json);
bool isValidExitNodeTarget(const QString &target);
// Invalid targets return an empty list and a localized error. nullopt preserves
// the CLI's existing LAN preference. Clearing only writes --exit-node=.
QStringList buildSetExitNodeArgs(const QString &target, std::optional<bool> allowLan,
                                 QString *error = nullptr);
QStringList buildSetExitNodeArgs(const QString &target, std::optional<bool> allowLan,
                                 bool disableAdvertiseExitNode, QString *error = nullptr);
QStringList buildSetExitNodeArgs(const QString &target, bool allowLan,
                                 QString *error = nullptr);
QStringList buildSetRunningArgs(bool up);
QStringList buildSetAdvertiseExitNodeArgs(bool advertise, bool clearExitNode = false);
QStringList buildSetBoolPrefArgs(BoolPref pref, bool enabled);

} // namespace Tailscale
