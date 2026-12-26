#include "capturecommands.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>

namespace CaptureCommands {
namespace {
QString prefix(Action action)
{
    return action == Action::Screenshot ? QStringLiteral("capture/screenshot/")
                                        : QStringLiteral("capture/recording/");
}
}

Command load(QSettings &settings, Action action, bool *validArguments)
{
    const QString key = prefix(action);
    Command command;
    const auto path = settings.value(key + QStringLiteral("executable"));
    if (path.metaType().id() == QMetaType::QString) command.executable = path.toString();
    const auto args = settings.value(key + QStringLiteral("arguments"));
    const bool hasPath = settings.contains(key + QStringLiteral("executable"));
    const bool hasArgs = settings.contains(key + QStringLiteral("arguments"));
    const bool parsed = args.metaType().id() == QMetaType::QString
        && parseArguments(args.toString(), &command.arguments);
    const bool ok = settings.status() == QSettings::NoError &&
        ((!hasPath && !hasArgs) ||
         (hasPath && path.metaType().id() == QMetaType::QString &&
          (command.executable.isEmpty() ? (!hasArgs || (parsed && command.arguments.isEmpty()))
                                        : parsed)));
    if (!ok) command.arguments.clear();
    if (validArguments) *validArguments = ok;
    return command;
}

void save(QSettings &settings, Action action, const Command &command)
{
    const QString key = prefix(action);
    if (command.executable.isEmpty()) {
        settings.remove(key.left(key.size() - 1));
        return;
    }
    settings.setValue(key + QStringLiteral("executable"), command.executable);
    // JSON preserves both [] and [""] across all QSettings storage formats.
    settings.setValue(key + QStringLiteral("arguments"), formatArguments(command.arguments));
}

QString validate(const Command &command)
{
    if (command.executable.isEmpty()) return {};
    const QFileInfo file(command.executable);
    if (command.executable.contains(QChar::Null) || !QDir::isAbsolutePath(command.executable)
        || !file.isFile() || !file.isExecutable()) return text("invalidPath");
#ifdef Q_OS_WIN
    // Batch scripts require a command interpreter and cannot promise literal argv.
    const QString suffix = file.suffix().toLower();
    if (suffix != QStringLiteral("exe") && suffix != QStringLiteral("com"))
        return text("invalidPath");
#endif
    for (const QString &argument : command.arguments)
        if (argument.contains(QChar::Null)) return text("invalidArgs");
    return {};
}

bool parseArguments(const QString &json, QStringList *arguments)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !document.isArray()) return false;
    QStringList result;
    for (const QJsonValue &value : document.array()) {
        if (!value.isString() || value.toString().contains(QChar::Null)) return false;
        result.append(value.toString());
    }
    if (arguments) *arguments = result;
    return true;
}

QString formatArguments(const QStringList &arguments)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(arguments))
                                 .toJson(QJsonDocument::Compact));
}

DesktopActions::Outcome runNative(Action action, const NativeBridge &bridge)
{
    const bool recording = action == Action::Recording;
    if (bridge.platform == Platform::MacOS) {
        if (bridge.macshotAvailable && bridge.macshotSchemeEnabled && bridge.openUrl
            && bridge.openUrl(recording ? QStringLiteral("macshot://record")
                                        : QStringLiteral("macshot://capture"))) return {true, {}};
        if (bridge.openScreenshotApp && bridge.openScreenshotApp()) return {true, {}};
    } else if (bridge.platform == Platform::Linux) {
        const QStringList names = recording
            ? QStringList{QStringLiteral("spectacle"), QStringLiteral("obs")}
            : QStringList{QStringLiteral("spectacle"), QStringLiteral("flameshot"),
                          QStringLiteral("gnome-screenshot")};
        for (const QString &name : names) {
            const QString path = bridge.findExecutable ? bridge.findExecutable(name) : QString();
            QStringList args;
            if (name == QStringLiteral("flameshot")) args << QStringLiteral("gui");
            if (name == QStringLiteral("gnome-screenshot")) args << QStringLiteral("-a");
            if (!path.isEmpty() && bridge.launch && bridge.launch(path, args)) return {true, {}};
        }
    } else if (bridge.platform == Platform::Windows && !recording && bridge.openUrl
               && bridge.openUrl(QStringLiteral("ms-screenclip:"))) return {true, {}};
    return {false, text(recording ? "recordUnavailable" : "shotUnavailable")};
}

DesktopActions::Outcome run(Action action, QSettings &settings,
    const std::function<bool(const QString &, const QStringList &)> &launch,
    const std::function<DesktopActions::Outcome()> &native)
{
    bool validArguments = false;
    const Command command = load(settings, action, &validArguments);
    auto fallback = [&]() -> DesktopActions::Outcome {
        return native ? native() : DesktopActions::Outcome{false,
            text(action == Action::Recording ? "recordUnavailable" : "shotUnavailable")};
    };
    if (validArguments && command.executable.isEmpty()) return fallback();
    if (validArguments && validate(command).isEmpty() && launch
        && launch(command.executable, command.arguments))
        return {true, {}};
    auto result = fallback();
    result.message = text(result.ok ? "fallback" : "fallbackFailed")
        + (result.message.isEmpty() ? QString() : QStringLiteral("\n") + result.message);
    return result;
}
} // namespace CaptureCommands
