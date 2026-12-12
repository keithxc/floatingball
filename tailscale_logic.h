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

struct Node {
    QString id, hostName, dnsName, ip, country, countryCode, city, os;
    bool online = false, active = false, selected = false;
    QString label() const;
};

struct Status {
    State state = State::NoState;
    QString hostName, dnsName, ip, tailnet, magicDnsSuffix, exitId, exitLabel, exitIp, error;
    bool exitOnline = false;
    std::optional<bool> allowLan;
    QList<Node> nodes;
};

struct CommandResult {
    int exitCode = -1;
    QByteArray out, err;
};
using Completion = std::function<void(CommandResult)>;
using Runner = std::function<void(const QStringList &, Completion)>;

Status parseStatusJson(const QByteArray &json);
std::optional<bool> parseAllowLanPrefs(const QByteArray &json);
bool isValidExitNodeTarget(const QString &target);
// Invalid targets return an empty list and a localized error. nullopt preserves
// the CLI's existing LAN preference. Clearing only writes --exit-node=.
QStringList buildSetExitNodeArgs(const QString &target, std::optional<bool> allowLan,
                                 QString *error = nullptr);
QStringList buildSetExitNodeArgs(const QString &target, bool allowLan,
                                 QString *error = nullptr);

} // namespace Tailscale
