#include "profile_validation_p.h"
#include "profile.h"
#include "floatingball.h"
#include "quickdeckmacros.h"
#include "statusorbrenderer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <cmath>
#include <cstddef>
#include <iterator>

namespace ProfileValidation {
namespace {
constexpr int maxExecutableLength = 4096;
constexpr int maxArguments = 128;
constexpr int maxArgumentLength = 8192;
} // namespace

QString text(const char *source)
{
    return QCoreApplication::translate("FloatingBallUi", source);
}

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

void clearError(QString *error)
{
    if (error)
        error->clear();
}

namespace {
bool keys(const QJsonObject &object, std::initializer_list<const char *> names)
{
    if (object.size() != static_cast<qsizetype>(names.size()))
        return false;
    for (const char *name : names) {
        if (!object.contains(QLatin1String(name)))
            return false;
    }
    return true;
}

bool number(const QJsonValue &value, double low, double high, bool integer = false)
{
    if (!value.isDouble())
        return false;
    const double n = value.toDouble();
    return std::isfinite(n) && n >= low && n <= high
        && (!integer || std::floor(n) == n);
}

bool clean(const QString &value, qsizetype maxLength)
{
    if (value.size() > maxLength)
        return false;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar ch = value.at(i);
        char32_t scalar = ch.unicode();
        if (ch.isHighSurrogate()) {
            if (i + 1 == value.size() || !value.at(i + 1).isLowSurrogate())
                return false;
            scalar = QChar::surrogateToUcs4(ch, value.at(++i));
        } else if (ch.isLowSurrogate()) {
            return false;
        }
        const auto category = QChar::category(scalar);
        if (category == QChar::Other_Control || category == QChar::Other_Format)
            return false;
    }
    return true;
}
} // namespace

QJsonObject commandJson(const CaptureCommands::Command &command)
{
    return {{"executable", command.executable},
            {"arguments", QJsonArray::fromStringList(command.arguments)}};
}

bool parseCommand(const QJsonValue &value, CaptureCommands::Command *command)
{
    if (!value.isObject())
        return false;
    const auto object = value.toObject();
    if (!keys(object, {"executable", "arguments"})
        || !object.value("executable").isString()
        || !object.value("arguments").isArray())
        return false;

    command->executable = object.value("executable").toString();
    command->arguments.clear();
    const auto arguments = object.value("arguments").toArray();
    if (command->executable.size() > maxExecutableLength || arguments.size() > maxArguments)
        return false;
    for (const auto &argument : arguments) {
        if (!argument.isString() || argument.toString().size() > maxArgumentLength)
            return false;
        command->arguments.append(argument.toString());
    }
    if (command->executable.isEmpty())
        return command->arguments.isEmpty();
    return true;
}

namespace {
QString executableName(const QString &path)
{
    const QString normalized = QDir::fromNativeSeparators(path);
    QString name = normalized.mid(normalized.lastIndexOf(QLatin1Char('/')) + 1).toCaseFolded();
    if (name.endsWith(QLatin1String(".exe")) || name.endsWith(QLatin1String(".com")))
        name.chop(4);
    return name;
}

bool versionedName(const QString &name, const char *base, bool allowDash = false)
{
    const QString prefix = QString::fromLatin1(base);
    if (!name.startsWith(prefix))
        return false;
    for (qsizetype i = prefix.size(); i < name.size(); ++i) {
        const QChar ch = name.at(i);
        if (!(ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
            && ch != QLatin1Char('.') && !(allowDash && ch == QLatin1Char('-')))
            return false;
    }
    return true;
}

bool isInterpreter(const QString &name)
{
    static const QStringList names = {
        "sh", "dash", "fish", "csh", "tcsh", "ash", "busybox", "node", "nodejs",
        "deno", "bun", "awk", "gawk", "sed", "wish", "powershell", "pwsh", "cmd",
        "wscript", "cscript", "osascript"
    };
    if (names.contains(name))
        return true;
    for (const char *base : {"bash", "zsh", "ksh"}) {
        if (versionedName(name, base, true))
            return true;
    }
    for (const char *base : {"perl", "python", "ruby", "php", "lua", "tclsh"}) {
        if (versionedName(name, base))
            return true;
    }
    return false;
}

bool isCommandLauncher(const QString &name)
{
    static const QStringList names = {
        "env", "sudo", "su", "doas", "open", "xargs", "find", "make", "cmake",
        "ninja", "ssh", "start", "explorer", "systemd-run", "launchctl", "docker",
        "podman", "flatpak", "snap", "rundll32", "regsvr32", "mshta", "wmic"
    };
    return names.contains(name);
}

bool isSystemUtility(const QString &name)
{
    static const QStringList names = {
        "scp", "sftp", "curl", "wget", "nc", "ncat", "netcat", "socat", "rm",
        "rmdir", "mv", "cp", "chmod", "chown", "chgrp", "dd", "tar", "unzip",
        "rsync", "kill", "killall", "pkill", "reboot", "shutdown", "diskutil",
        "hdiutil", "mount", "umount", "defaults", "security", "git", "certutil",
        "bitsadmin"
    };
    return names.contains(name);
}

bool restrictedExecutable(const QString &path)
{
    const QString name = executableName(path);
    return isInterpreter(name) || isCommandLauncher(name) || isSystemUtility(name);
}

bool networkOrDevicePath(const QString &path)
{
    // Lexical only: do not construct QFileInfo for an untrusted path here.
    QString normalized = path;
    normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return normalized.startsWith(QLatin1String("//"))
        || normalized.startsWith(QLatin1String("/?" "?/"))
        || normalized.startsWith(QLatin1String("/global?" "?/"), Qt::CaseInsensitive)
        || normalized.startsWith(QLatin1String("/dosdevices/"), Qt::CaseInsensitive)
        || normalized.startsWith(QLatin1String("/device/"), Qt::CaseInsensitive);
}

bool commandPolicy(const CaptureCommands::Command &command, bool imported, bool trusted)
{
    if (command.executable.isEmpty())
        return true; // Structural parsing already required empty arguments.
    if (command.executable.contains(QChar::Null) || !QDir::isAbsolutePath(command.executable))
        return false;
    // Exact local compatibility never exempts an imported network/device path.
    if (imported && networkOrDevicePath(command.executable))
        return false;
#ifdef Q_OS_WIN
    // Match CaptureCommands' literal-argv executable policy before file queries.
    if (!command.executable.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)
        && !command.executable.endsWith(QLatin1String(".com"), Qt::CaseInsensitive))
        return false;
#endif
    for (const auto &argument : command.arguments) {
        if (argument.contains(QChar::Null))
            return false;
    }
    if (!imported || trusted)
        return true;
    if (!clean(command.executable, maxExecutableLength) || restrictedExecutable(command.executable))
        return false;
    for (const auto &argument : command.arguments) {
        if (!clean(argument, maxArgumentLength))
            return false;
    }
    return true;
}

bool importSafeTarget(const CaptureCommands::Command &command)
{
    if (command.executable.isEmpty())
        return true;
    const QString canonical = QFileInfo(command.executable).canonicalFilePath();
    // The selected path passed lexical policy before any filesystem access.
    // A resolved target still needs the same category guard; exact local approval
    // of the complete command remains the security boundary.
    return !canonical.isEmpty() && !networkOrDevicePath(canonical)
        && !restrictedExecutable(canonical);
}

bool validateBall(const QJsonObject &ball, QString *error)
{
    if (!keys(ball, {"quickFanActions", "ringCount", "dockModeEnabled", "statusOrbMode",
                     "multiScreenEnabled", "diameter", "idleOpacity", "activeOpacity",
                     "snapToEdge", "autoHide", "autoTuckFullscreen", "crosshairPull",
                     "dockSide", "verticalFraction"}))
        return fail(error, text("悬浮球设置缺少字段或包含未知字段。"));
    for (const char *key : {"dockModeEnabled", "statusOrbMode", "multiScreenEnabled",
                            "snapToEdge", "autoHide", "autoTuckFullscreen", "crosshairPull"}) {
        if (!ball.value(key).isBool())
            return fail(error, text("悬浮球设置 %1 必须是布尔值。").arg(QLatin1String(key)));
    }
    if (!number(ball.value("ringCount"), FloatingBall::kMinRingCount, FloatingBall::kMaxRingCount, true)
        || !number(ball.value("diameter"), FloatingBall::kMinDiameter, FloatingBall::kMaxDiameter)
        || !number(ball.value("idleOpacity"), .15, 1)
        || !number(ball.value("activeOpacity"), ball.value("idleOpacity").toDouble(), 1)
        || !number(ball.value("dockSide"), -2, 2, true)
        || !number(ball.value("verticalFraction"), 0, 1))
        return fail(error, text("悬浮球的大小、位置、环数或不透明度超出范围。"));
    if (!ball.value("quickFanActions").isArray())
        return fail(error, text("快捷扇形菜单的操作必须是数组。"));
    const auto actions = ball.value("quickFanActions").toArray();
    if (actions.size() != FloatingBall::kOrbitSlotCount)
        return fail(error, text("快捷扇形菜单的操作槽数量不正确。"));
    QSet<QString> seen;
    const auto available = FloatingBall::availableActions();
    for (const auto &action : actions) {
        if (!action.isString() || !available.contains(action.toString()) || seen.contains(action.toString()))
            return fail(error, text("快捷扇形菜单包含未知或重复的操作。"));
        seen.insert(action.toString());
    }
    return true;
}

bool validateFace(const QJsonObject &face, QString *error)
{
    using namespace StatusOrbRenderer;
    if (!keys(face, {"topArc", "leftArc", "rightArc", "bottomDots", "centerMode", "accentTheme",
                     "showPrivacyDots", "showRadarDots"}))
        return fail(error, text("球面设置缺少字段或包含未知字段。"));
    for (const char *key : {"topArc", "leftArc", "rightArc", "bottomDots"}) {
        const auto value = face.value(key);
        if (!value.isString() || metricSlotId(metricSlotFromId(value.toString())) != value.toString())
            return fail(error, text("球面指标 %1 无效。").arg(QLatin1String(key)));
    }
    const auto center = face.value("centerMode");
    const auto accent = face.value("accentTheme");
    if (!center.isString() || centerModeId(centerModeFromId(center.toString())) != center.toString()
        || !accent.isString() || accentThemeId(accentThemeFromId(accent.toString())) != accent.toString()
        || !face.value("showPrivacyDots").isBool() || !face.value("showRadarDots").isBool())
        return fail(error, text("球心、强调色或隐私指示器设置无效。"));
    return true;
}

bool validateAppearance(const QJsonObject &appearance, QString *error)
{
    if (!keys(appearance, {"panelTintOpacity", "panelBlurEnabled"})
        || !number(appearance.value("panelTintOpacity"), Profile::minPanelTintOpacity, Profile::maxPanelTintOpacity)
        || !appearance.value("panelBlurEnabled").isBool())
        return fail(error, text("外观设置要求面板色调不透明度为 0.10 至 0.88，模糊选项为布尔值。"));
    return true;
}

bool validScreenId(const QString &id)
{
    if (id.isEmpty() || !clean(id, 128))
        return false;
    const QString folded = id.toCaseFolded();
    if (folded == QLatin1String("__proto__") || folded == QLatin1String("prototype")
        || folded == QLatin1String("constructor"))
        return false;
    for (const QChar ch : id) {
        if (!(ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('_')))
            return false;
    }
    return true;
}

bool validateScreens(const QJsonObject &screens, QString *error)
{
    if (screens.size() > maxScreens)
        return fail(error, text("一个配置最多可包含 128 个屏幕。"));
    QSet<QString> ids;
    for (auto it = screens.begin(); it != screens.end(); ++it) {
        const QString identity = settingsKeyIdentity(it.key());
        if (!validScreenId(it.key()) || ids.contains(identity))
            return fail(error, text("屏幕 ID %1 已保留、无效或与其他屏幕冲突。").arg(it.key()));
        ids.insert(identity);
        if (!it.value().isObject())
            return fail(error, text("屏幕 %1 必须包含一个对象。").arg(it.key()));
        const auto screen = it.value().toObject();
        if (!keys(screen, {"dockSide", "verticalFraction", "diameter", "hidden"})
            || !number(screen.value("dockSide"), -2, 2, true)
            || !number(screen.value("verticalFraction"), 0, 1)
            || !number(screen.value("diameter"), FloatingBall::kMinDiameter, FloatingBall::kMaxDiameter)
            || !screen.value("hidden").isBool())
            return fail(error, text("屏幕 %1 的位置、大小或可见性设置无效。").arg(it.key()));
    }
    return true;
}

bool validateCapture(const QJsonObject &capture, CommandPolicy policy,
                     const QJsonObject &trustedCapture, QString *error)
{
    if (!keys(capture, {"screenshot", "recording"}))
        return fail(error, text("捕获设置需要截图和录屏命令。"));
    struct ParsedCommand {
        CaptureCommands::Command command;
        bool trusted = false;
    };
    ParsedCommand parsed[std::size(captureActions)];
    // Validate the entire command structure before considering any path policy.
    for (std::size_t i = 0; i < std::size(captureActions); ++i) {
        const auto &entry = captureActions[i];
        const QJsonValue value = capture.value(entry.name);
        if (!parseCommand(value, &parsed[i].command))
            return fail(error, text("捕获命令 %1 的可执行文件或参数列表无效。").arg(QLatin1String(entry.name)));
        parsed[i].trusted = trustedCapture.contains(entry.name) && trustedCapture.value(entry.name) == value;
    }
    const bool imported = policy == CommandPolicy::Imported;
    // No QFileInfo, canonicalization or existence checks until every command's
    // lexical path and argument policy has passed, including exact local matches.
    for (std::size_t i = 0; i < std::size(captureActions); ++i) {
        if (!commandPolicy(parsed[i].command, imported, parsed[i].trusted))
            return fail(error, imported
                ? text("导入的配置不允许包含捕获命令 %1。").arg(QLatin1String(captureActions[i].name))
                : text("捕获命令 %1 的可执行文件或参数列表无效。").arg(QLatin1String(captureActions[i].name)));
    }
    for (std::size_t i = 0; i < std::size(captureActions); ++i) {
        const auto &entry = parsed[i];
        if (!CaptureCommands::validate(entry.command).isEmpty())
            return fail(error, text("捕获命令 %1 的可执行文件或参数列表无效。").arg(QLatin1String(captureActions[i].name)));
        if (imported && !entry.trusted && !importSafeTarget(entry.command))
            return fail(error, text("导入的配置不允许包含捕获命令 %1。").arg(QLatin1String(captureActions[i].name)));
    }
    return true;
}

bool validateMacros(const QJsonArray &macros, QString *error)
{
    if (!QuickDeckMacros::validate(macros))
        return fail(error, text("快捷面板宏的名称、操作或限制无效。"));
    // Macro structure, action IDs and limits belong to QuickDeckMacros. Retain
    // only the profile's stricter Unicode policy for imported/stored names.
    for (const auto &value : macros) {
        if (!clean(value.toObject().value("name").toString(), 64))
            return fail(error, text("快捷面板宏包含无效字段或名称字符。"));
    }
    return true;
}

} // namespace

QString settingsKeyIdentity(const QString &key)
{
#ifdef Q_OS_WIN
    // Both native registry settings and Qt's Windows INI backend ignore case.
    return key.toCaseFolded();
#else
    return key;
#endif
}

bool validateProfile(const QJsonObject &profile, CommandPolicy policy,
                     const QJsonObject &trustedCapture, QString *error)
{
    auto required = profile;
    required.remove("updates");
    if (!keys(required, {"schemaVersion", "ball", "orbFace", "appearance", "screens", "capture",
                        "motion", "quickDeckMacros"}))
        return fail(error, text("配置缺少字段或包含未知字段。"));
    if (profile.contains("updates")) {
        const auto value = profile.value("updates");
        const auto updates = value.toObject();
        if (!value.isObject() || (!updates.isEmpty() && !keys(updates, {"autoCheckUpdates"}))
            || (updates.contains("autoCheckUpdates") && !updates.value("autoCheckUpdates").isBool()))
            return fail(error, text("配置字段 %1 无效。").arg(QStringLiteral("updates.autoCheckUpdates")));
    }
    if (!number(profile.value("schemaVersion"), 1, 1, true))
        return fail(error, text("仅支持配置架构版本 1。"));
    for (const char *key : {"ball", "orbFace", "appearance", "screens", "capture"}) {
        if (!profile.value(key).isObject())
            return fail(error, text("配置字段 %1 必须是对象。").arg(QLatin1String(key)));
    }
    if (!profile.value("motion").isString()
        || !QStringList{"system", "reduced", "full"}.contains(profile.value("motion").toString()))
        return fail(error, text("动画效果必须为 system、reduced 或 full。"));
    if (!profile.value("quickDeckMacros").isArray())
        return fail(error, text("快捷面板宏必须是数组。"));
    if (QJsonDocument(profile).toJson(QJsonDocument::Compact).size() > Profile::maxBytes)
        return fail(error, text("配置超过 256 KiB 大小限制。"));

    return validateBall(profile.value("ball").toObject(), error)
        && validateFace(profile.value("orbFace").toObject(), error)
        && validateAppearance(profile.value("appearance").toObject(), error)
        && validateScreens(profile.value("screens").toObject(), error)
        && validateCapture(profile.value("capture").toObject(), policy, trustedCapture, error)
        && validateMacros(profile.value("quickDeckMacros").toArray(), error);
}

bool checkApprovals(const QJsonObject &capture, const QJsonObject &trusted,
                    const QJsonObject &approved, QString *error)
{
    for (const auto &entry : captureActions) {
        const auto value = capture.value(entry.name);
        if (value.toObject().value("executable").toString().isEmpty())
            continue;
        if (trusted.contains(entry.name) && trusted.value(entry.name) == value)
            continue;
        if (!approved.contains(entry.name) || approved.value(entry.name) != value)
            return fail(error, text("捕获命令 %1 需要在本机批准其具体可执行文件和参数。").arg(QLatin1String(entry.name)));
    }
    return true;
}

} // namespace ProfileValidation
