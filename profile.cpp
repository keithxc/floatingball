#include "profile.h"
#include "profile_json_p.h"
#include "profile_validation_p.h"
#include "floatingball.h"
#include "statusorbrenderer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMap>
#include <QSettings>

using namespace ProfileValidation;

namespace {
const char *const screenFields[] = {"dockSide", "verticalFraction", "diameter", "hidden"};

QJsonObject readBall(QSettings &settings)
{
    QJsonObject ball;
    const auto putBool = [&](const char *key, bool fallback) {
        ball[key] = settings.value(QStringLiteral("ball/") + QLatin1String(key), fallback).toBool();
    };
    ball["quickFanActions"] = QJsonArray::fromStringList(settings.value(
        "ball/quickFanActions", FloatingBall::defaultOrbitActions()).toStringList());
    ball["ringCount"] = settings.value("ball/ringCount", FloatingBall::kDefaultRingCount).toInt();
    putBool("dockModeEnabled", true);
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    putBool("statusOrbMode", true);
#else
    putBool("statusOrbMode", false);
#endif
    putBool("multiScreenEnabled", true);
    putBool("snapToEdge", true);
    putBool("autoHide", false);
    putBool("autoTuckFullscreen", true);
    putBool("crosshairPull", true);
    ball["diameter"] = settings.value("ball/diameter", ball.value("statusOrbMode").toBool() ? 60.0 : 56.0).toDouble();
    ball["idleOpacity"] = settings.value("ball/idleOpacity", .82).toDouble();
    ball["activeOpacity"] = settings.value("ball/activeOpacity", .94).toDouble();
    ball["dockSide"] = settings.value("ball/dockSide", 1).toInt();
    ball["verticalFraction"] = settings.value("ball/verticalFraction", .58).toDouble();
    return ball;
}

QJsonObject readFace(QSettings &settings)
{
    using namespace StatusOrbRenderer;
    const auto face = loadFaceConfig(settings);
    return {{"topArc", metricSlotId(face.topArc)}, {"leftArc", metricSlotId(face.leftArc)},
            {"rightArc", metricSlotId(face.rightArc)}, {"bottomDots", metricSlotId(face.bottomDots)},
            {"centerMode", centerModeId(face.centerMode)}, {"accentTheme", accentThemeId(face.accentTheme)},
            {"showPrivacyDots", face.showPrivacyDots}, {"showRadarDots", face.showRadarDots}};
}

bool readScreens(QSettings &settings, const QJsonObject &ball, QJsonObject *screens, QString *error)
{
    settings.beginGroup("screens");
    const auto groups = settings.childGroups();
    for (const auto &group : groups) {
        settings.beginGroup(group);
        bool owned = false;
        for (const char *key : screenFields)
            owned = owned || settings.contains(QLatin1String(key));
        if (owned) {
            // Older records may contain only one placement field. Fill only the
            // missing fields, and bound the number of migrated owned records.
            if (screens->size() >= maxScreens) {
                settings.endGroup();
                settings.endGroup();
                return fail(error, text("保存的设置包含超过 128 个屏幕。"));
            }
            screens->insert(group, QJsonObject{
                {"dockSide", settings.value("dockSide", ball.value("dockSide").toInt()).toInt()},
                {"verticalFraction", settings.value("verticalFraction", ball.value("verticalFraction").toDouble()).toDouble()},
                {"diameter", settings.value("diameter", ball.value("diameter").toDouble()).toDouble()},
                {"hidden", settings.value("hidden", false).toBool()}});
        }
        settings.endGroup();
    }
    settings.endGroup();
    return true;
}

QJsonObject storedCapture(QSettings &settings)
{
    QJsonObject stored;
    for (const auto &entry : captureActions) {
        bool loaded = false;
        const auto command = CaptureCommands::load(settings, entry.action, &loaded);
        CaptureCommands::Command checked;
        const auto json = commandJson(command);
        if (loaded && parseCommand(json, &checked))
            stored.insert(QLatin1String(entry.name), json);
    }
    // Candidates are structural only. validateProfile checks the matched command
    // against the filesystem after all imported path/argument policies pass.
    return stored;
}

struct SettingValue {
    bool present = false;
    QVariant value;
};
struct SettingChange {
    QString key;
    SettingValue next;
    SettingValue previous;
};
using Changes = QMap<QString, SettingChange>;

void planValue(Changes *changes, const QString &key, const QVariant &value)
{
    changes->insert(settingsKeyIdentity(key), {key, {true, value}, {}});
}

void planRemoval(Changes *changes, const QString &key)
{
    changes->insert(settingsKeyIdentity(key), {key, {}, {}});
}

void planObject(Changes *changes, const QString &prefix, const QJsonObject &object)
{
    for (auto it = object.begin(); it != object.end(); ++it)
        planValue(changes, prefix + it.key(), it.value().toVariant());
}

Changes prepareChanges(QSettings &settings, const QJsonObject &profile)
{
    Changes changes;
    const auto ball = profile.value("ball").toObject();
    planObject(&changes, QStringLiteral("ball/"), ball);
    QStringList actions;
    for (const auto &action : ball.value("quickFanActions").toArray())
        actions.append(action.toString());
    planValue(&changes, QStringLiteral("ball/quickFanActions"), actions);
    planValue(&changes, QStringLiteral("ball/ringLayoutVersion"), 4);
    planValue(&changes, QStringLiteral("ball/autoHideV4Migrated"), true);
    planObject(&changes, QStringLiteral("orbFace/"), profile.value("orbFace").toObject());
    planObject(&changes, QStringLiteral("appearance/"), profile.value("appearance").toObject());
    planValue(&changes, QStringLiteral("updates/autoCheckUpdates"),
              profile.value("updates").toObject().value("autoCheckUpdates").toBool(Profile::defaultAutoCheckUpdates));

    settings.beginGroup("screens");
    const auto groups = settings.childGroups();
    settings.endGroup();
    for (const auto &group : groups) {
        for (const char *field : screenFields)
            planRemoval(&changes, QStringLiteral("screens/") + group + QLatin1Char('/') + QLatin1String(field));
    }
    const auto screens = profile.value("screens").toObject();
    for (auto it = screens.begin(); it != screens.end(); ++it)
        planObject(&changes, QStringLiteral("screens/") + it.key() + QLatin1Char('/'), it.value().toObject());

    const auto capture = profile.value("capture").toObject();
    for (const auto &entry : captureActions) {
        CaptureCommands::Command command;
        parseCommand(capture.value(entry.name), &command); // Already validated.
        const QString prefix = QStringLiteral("capture/") + QLatin1String(entry.name) + QLatin1Char('/');
        if (command.executable.isEmpty()) {
            planRemoval(&changes, prefix + QStringLiteral("executable"));
            planRemoval(&changes, prefix + QStringLiteral("arguments"));
        } else {
            planValue(&changes, prefix + QStringLiteral("executable"), command.executable);
            planValue(&changes, prefix + QStringLiteral("arguments"), CaptureCommands::formatArguments(command.arguments));
        }
    }
    planValue(&changes, QStringLiteral("accessibility/motion"), profile.value("motion").toString());
    planValue(&changes, QStringLiteral("quickDeck/macros"), QString::fromUtf8(
        QJsonDocument(profile.value("quickDeckMacros").toArray()).toJson(QJsonDocument::Compact)));
    return changes;
}

bool hasDescendants(QSettings &settings, const QString &key)
{
    settings.beginGroup(key);
    const bool descendants = !settings.childKeys().isEmpty() || !settings.childGroups().isEmpty();
    settings.endGroup();
    return descendants;
}

bool snapshotChanges(QSettings &settings, Changes *changes, QString *error)
{
    for (auto it = changes->begin(); it != changes->end();) {
        auto &change = it.value();
        change.previous.present = settings.contains(change.key);
        if (change.previous.present)
            change.previous.value = settings.value(change.key);
        if (change.previous.present == change.next.present
            && (!change.next.present || change.previous.value == change.next.value)) {
            it = changes->erase(it);
            continue;
        }
        // QSettings::remove also removes descendants. Refuse a conflicting key
        // layout before any write, including when rollback would need removal.
        if ((!change.next.present || !change.previous.present) && hasDescendants(settings, change.key))
            return fail(error, text("设置 %1 包含其他设置，无法安全替换。").arg(change.key));
        ++it;
    }
    return settings.status() == QSettings::NoError
        || fail(error, text("无法读取此更改所需的设置。"));
}

void writeValue(QSettings &settings, const QString &key, const SettingValue &value)
{
    if (value.present)
        settings.setValue(key, value.value);
    else
        settings.remove(key);
}

bool persist(QSettings &settings, const QJsonObject &profile, QString *error)
{
    auto changes = prepareChanges(settings, profile);
    if (!snapshotChanges(settings, &changes, error))
        return false;
    for (const auto &change : changes)
        writeValue(settings, change.key, change.next);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        // Only keys owned by this profile were read and only those changed here
        // are restored. Foreign values, including secrets, are never copied.
        for (const auto &change : changes)
            writeValue(settings, change.key, change.previous);
        settings.sync();
        return fail(error, text("无法保存设置。先前的配置值已在内存中恢复；已尝试回滚磁盘上的更改。"));
    }
    clearError(error);
    return true;
}
} // namespace

namespace Profile {
bool decode(const QByteArray &bytes, QJsonObject *profile, QString *error)
{
    if (!profile)
        return fail(error, text("未提供配置输出。"));
    if (bytes.isEmpty() || bytes.size() > maxBytes)
        return fail(error, text("配置为空或超过 256 KiB 大小限制。"));
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(error, text("配置必须是有效的 JSON 对象。"));
    if (!ProfileJson::uniqueKeys(bytes))
        return fail(error, text("配置包含重复的 JSON 字段名。"));
    if (!validateProfile(document.object(), CommandPolicy::Imported, {}, error))
        return false;
    *profile = document.object();
    clearError(error);
    return true;
}

bool read(QSettings &settings, QJsonObject *profile, QString *error)
{
    if (!profile || settings.status() != QSettings::NoError)
        return fail(error, text("无法读取设置。"));
    const auto ball = readBall(settings);
    QJsonObject screens;
    if (!readScreens(settings, ball, &screens, error))
        return false;
    const auto capture = storedCapture(settings);
    if (capture.size() != 2)
        return fail(error, text("保存的捕获命令无效。请在设置中修复。"));

    const auto macroBytes = settings.value("quickDeck/macros", "[]").toString().toUtf8();
    if (macroBytes.size() > maxBytes)
        return fail(error, text("保存的快捷面板宏超过大小限制。"));
    QJsonParseError parseError;
    const auto macroDocument = QJsonDocument::fromJson(macroBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !macroDocument.isArray()
        || !ProfileJson::uniqueKeys(macroBytes))
        return fail(error, text("保存的快捷面板宏包含无效或重复的 JSON 字段。"));

    const QJsonObject appearance{
        {"panelTintOpacity", settings.value("appearance/panelTintOpacity", defaultPanelTintOpacity).toDouble()},
        {"panelBlurEnabled", settings.value("appearance/panelBlurEnabled", defaultPanelBlurEnabled).toBool()}
    };
    const QJsonObject result{
        {"schemaVersion", 1}, {"ball", ball}, {"orbFace", readFace(settings)},
        {"appearance", appearance}, {"screens", screens}, {"capture", capture},
        {"updates", QJsonObject{{"autoCheckUpdates", settings.value(
            "updates/autoCheckUpdates", defaultAutoCheckUpdates).toBool()}}},
        {"motion", settings.value("accessibility/motion", "system").toString()},
        {"quickDeckMacros", macroDocument.array()}
    };
    if (settings.status() != QSettings::NoError)
        return fail(error, text("无法读取设置。"));
    if (!validateProfile(result, CommandPolicy::LocalEdit, {}, error))
        return false;
    *profile = result;
    clearError(error);
    return true;
}

bool apply(QSettings &settings, const QJsonObject &profile, QString *error,
           const QJsonObject &approvedCapture)
{
    if (settings.status() != QSettings::NoError)
        return fail(error, text("无法写入设置。"));
    const auto trusted = storedCapture(settings);
    if (!validateProfile(profile, CommandPolicy::Imported, trusted, error)
        || !checkApprovals(profile.value("capture").toObject(), trusted, approvedCapture, error))
        return false;
    return persist(settings, profile, error);
}

bool validateLocalEdit(const QJsonObject &profile, QString *error)
{
    if (!validateProfile(profile, CommandPolicy::LocalEdit, {}, error))
        return false;
    clearError(error);
    return true;
}

bool applyLocalEdit(QSettings &settings, const QJsonObject &profile, QString *error)
{
    if (settings.status() != QSettings::NoError)
        return fail(error, text("无法写入设置。"));
    if (!validateLocalEdit(profile, error))
        return false;
    return persist(settings, profile, error);
}
} // namespace Profile
