#pragma once

#include "desktopactions.h"
#include <QSettings>
#include <functional>

namespace CaptureCommands {
enum class Action { Screenshot, Recording };
enum class Platform { Linux, MacOS, Windows, Other };
struct Command {
    QString executable;
    QStringList arguments;
};
// Empty executable means native defaults; arguments never pass through a shell.
// The validity flag also rejects malformed/missing executable fields and settings errors.
// Callers must check it before treating an empty executable as native defaults.
Command load(QSettings &settings, Action action, bool *validArguments = nullptr);
void save(QSettings &settings, Action action, const Command &command);
QString validate(const Command &command);
bool parseArguments(const QString &json, QStringList *arguments);
QString formatArguments(const QStringList &arguments);
QString text(const char *key);

struct NativeBridge {
    Platform platform = Platform::Other;
    bool macshotAvailable = false;
    bool macshotSchemeEnabled = false;
    std::function<QString(const QString &)> findExecutable;
    std::function<bool(const QString &, const QStringList &)> launch;
    std::function<bool(const QString &)> openUrl;
    std::function<bool()> openScreenshotApp;
};
DesktopActions::Outcome runNative(Action action, const NativeBridge &bridge);
DesktopActions::Outcome run(Action action, QSettings &settings,
    const std::function<bool(const QString &, const QStringList &)> &launch,
    const std::function<DesktopActions::Outcome()> &native);
} // namespace CaptureCommands
