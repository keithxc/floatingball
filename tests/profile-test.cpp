#include "profile.h"
#include "uilanguage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

namespace {
int failures = 0;

void check(bool ok, const char *message)
{
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << message << '\n';
        ++failures;
    }
}

QByteArray bytes(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QMap<QString, QVariant> snapshot(QSettings &settings)
{
    // These are synthetic test settings, with deliberately foreign fixture keys.
    QMap<QString, QVariant> result;
    for (const auto &key : settings.allKeys())
        result.insert(key, settings.value(key));
    return result;
}

QJsonObject command(const QString &executable, const QJsonArray &arguments = {})
{
    return {{"executable", executable}, {"arguments", arguments}};
}

QJsonObject withCommand(QJsonObject profile, const char *action, const QJsonObject &value)
{
    auto capture = profile.value("capture").toObject();
    capture[action] = value;
    profile["capture"] = capture;
    return profile;
}

QJsonObject approvalFor(const QJsonObject &profile, const char *action = "screenshot")
{
    return {{QLatin1String(action), profile.value("capture").toObject().value(action)}};
}

bool makeExecutable(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write("not executed") < 0)
        return false;
    file.close();
    return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

bool readBaseline(QIODevice &, QSettings::SettingsMap &map)
{
    map.insert("unrelated/keep", "baseline");
    map.insert("screens/old/hidden", true);
    return true;
}

bool rejectWrite(QIODevice &, const QSettings::SettingsMap &)
{
    return false;
}

void checkWriteFailures(const QString &directory, const QJsonObject &profile)
{
    QString error;
    const auto approved = approvalFor(profile);
    const auto format = QSettings::registerFormat("profile-failing", readBaseline, rejectWrite);
    const QString path = directory + QStringLiteral("/broken.profile-failing");
    QFile seed(path);
    check(seed.open(QIODevice::WriteOnly), "create custom-format failure fixture");
    seed.write("baseline");
    seed.close();
    QSettings broken(path, format);
    const auto before = snapshot(broken);
    check(!Profile::apply(broken, profile, &error, approved), "report custom-format sync failure");
    check(error == UiLanguage::text("无法保存设置。先前的配置值已在内存中恢复；已尝试回滚磁盘上的更改。"), "sync failure identifies rollback attempt");
    check(snapshot(broken) == before, "restore previous values and absence after failed sync");
    QFile unchanged(path);
    check(unchanged.open(QIODevice::ReadOnly) && unchanged.readAll() == "baseline",
          "custom-format failure preserves original file");

    // Begin with a real readable store, then replace its parent directory with a
    // regular file. No root, chmod assumptions, fake callbacks or test hooks.
    const QString parent = directory + QStringLiteral("/real-settings");
    const QString backup = directory + QStringLiteral("/real-settings-backup");
    check(QDir().mkdir(parent), "create real failure fixture directory");
    QSettings real(parent + QStringLiteral("/preferences.ini"), QSettings::IniFormat);
    real.setValue("unrelated/secret", "do not touch");
    real.setValue("screens/old/hidden", true);
    real.sync();
    check(real.status() == QSettings::NoError, "seed real settings before storage failure");
    const auto realBefore = snapshot(real);
    QFile original(real.fileName());
    check(original.open(QIODevice::ReadOnly), "read original real settings file");
    const auto originalBytes = original.readAll();
    original.close();
    check(QDir().rename(parent, backup), "move existing store out of the way");
    QFile blocker(parent);
    check(blocker.open(QIODevice::WriteOnly), "replace settings directory with regular file");
    blocker.write("blocker");
    blocker.close();
    check(real.status() == QSettings::NoError, "real write failure starts from healthy QSettings status");
    check(!Profile::apply(real, profile, &error, approved), "real filesystem write failure is reported");
    check(error == UiLanguage::text("无法保存设置。先前的配置值已在内存中恢复；已尝试回滚磁盘上的更改。"), "real filesystem failure reached sync and rollback");
    check(snapshot(real) == realBefore, "real filesystem failure restores owned in-memory values only");
    QFile retained(backup + QStringLiteral("/preferences.ini"));
    check(retained.open(QIODevice::ReadOnly) && retained.readAll() == originalBytes,
          "real filesystem failure leaves original store unchanged");
    // Keep the blocker until real is destroyed: its destructor must not flush
    // into a newly writable location after the failed transaction.
}

void checkCommandApprovals(const QString &directory, const QJsonObject &profile, const QString &tool)
{
    QString error;
    QSettings settings(directory + QStringLiteral("/approval.ini"), QSettings::IniFormat);
    settings.setValue("foreign/token", "keep");
    settings.sync();
    const auto before = snapshot(settings);
    check(!Profile::apply(settings, profile, &error), "direct API denies a novel command by default");
    check(snapshot(settings) == before, "missing approval writes nothing");
    const auto capture = profile.value("capture").toObject();
    check(!Profile::apply(settings, profile, &error,
                          QJsonObject{{"recording", capture.value("screenshot")}}),
          "approval for the other action cannot authorize screenshot");
    check(snapshot(settings) == before, "wrong-action approval writes nothing");
    auto wrong = capture.value("screenshot").toObject();
    wrong["arguments"] = QJsonArray{"different"};
    check(!Profile::apply(settings, profile, &error, QJsonObject{{"screenshot", wrong}}),
          "argument mismatch rejects approval");
    wrong = capture.value("screenshot").toObject();
    wrong["executable"] = tool + QStringLiteral(".different");
    check(!Profile::apply(settings, profile, &error, QJsonObject{{"screenshot", wrong}}),
          "path mismatch rejects approval");
    check(snapshot(settings) == before, "mismatched approvals preserve unrelated values");
    check(Profile::apply(settings, profile, &error, approvalFor(profile)), "exact per-action approval permits import");
    check(Profile::apply(settings, profile, &error), "same valid currently configured command needs no new approval");

    auto crossAction = withCommand(profile, "recording", capture.value("screenshot").toObject());
    const auto configured = snapshot(settings);
    check(!Profile::apply(settings, crossAction, &error), "trusted screenshot cannot authorize recording");
    check(snapshot(settings) == configured, "cross-action rejection writes nothing");
    check(Profile::apply(settings, crossAction, &error, approvalFor(crossAction, "recording")),
          "recording requires its own exact approval");
    check(Profile::apply(settings, profile, &error), "clearing recording needs no approval");

    auto native = withCommand(profile, "screenshot", command(QString()));
    settings.setValue("capture/screenshot/foreign", "keep command metadata");
    check(Profile::apply(settings, native, &error), "reset custom screenshot command to native");
    check(settings.value("capture/screenshot/foreign").toString() == "keep command metadata",
          "native reset does not remove capture subgroup metadata");
    check(!settings.contains("capture/screenshot/executable") && !settings.contains("capture/screenshot/arguments"),
          "native reset removes only executable and argv");
    const auto reset = snapshot(settings);
    check(!Profile::apply(settings, profile, &error), "restoring an earlier command requires fresh approval");
    check(snapshot(settings) == reset, "unapproved restore leaves native configuration unchanged");
    check(Profile::apply(settings, profile, &error, approvalFor(profile)), "fresh exact approval restores command");

    // A strict-safe command still cannot be trusted if local argv storage is invalid.
    settings.setValue("capture/screenshot/arguments", "not JSON");
    check(!Profile::apply(settings, profile, &error), "malformed configured arguments are not trusted");

    auto legacy = withCommand(profile, "screenshot", command(tool, QJsonArray{QStringLiteral("line one\nline two")}));
#ifndef Q_OS_WIN
    if (QFile::exists("/bin/sh"))
        legacy = withCommand(legacy, "screenshot", command(QStringLiteral("/bin/sh"), QJsonArray{"-c", "printf 'local only'\n"}));
#endif
    QSettings local(directory + QStringLiteral("/local-edit.ini"), QSettings::IniFormat);
    check(Profile::validateLocalEdit(legacy, &error), "Settings authoring accepts locally valid literal argv");
    check(!Profile::apply(local, legacy, &error, approvalFor(legacy)), "approval cannot relax strict imported-command validation");
    check(Profile::applyLocalEdit(local, legacy, &error), "explicit local-edit API saves legacy-valid command");
    QJsonObject localRead;
    check(Profile::read(local, &localRead, &error) && localRead == legacy, "read preserves legacy local interpreter and newline arguments");
    check(Profile::apply(local, localRead, &error), "strict apply preserves exact trusted command for same action");
    QJsonObject decoded;
    check(!Profile::decode(bytes(localRead), &decoded, &error), "decode never applies local-command compatibility");
    auto modified = legacy;
    auto legacyCommand = modified.value("capture").toObject().value("screenshot").toObject();
    auto arguments = legacyCommand.value("arguments").toArray();
    arguments.append("new argument");
    legacyCommand["arguments"] = arguments;
    modified = withCommand(modified, "screenshot", legacyCommand);
    const auto localBefore = snapshot(local);
    check(!Profile::apply(local, modified, &error, approvalFor(modified)), "trusted local compatibility requires exact argv");
    check(snapshot(local) == localBefore, "invalid legacy change preserves stored command");
    const auto originalLegacyCommand = legacy.value("capture").toObject().value("screenshot").toObject();
    check(!Profile::apply(local, withCommand(legacy, "recording", originalLegacyCommand), &error),
          "legacy command compatibility is action-specific");
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    check(directory.isValid(), "temporary directory");
    QSettings settings(directory.filePath("preferences.ini"), QSettings::IniFormat);
    settings.setValue("unrelated/keep", "original");
    settings.setValue("appearance/fontFamily", "Chosen User Font");
    settings.setValue("screens/old/hidden", true);
    settings.setValue("screens/old/unrelated", "keep");
    settings.setValue("screens/foreign/metadata", "ignore this group");
    settings.setValue("screens/__proto__/foreign", "ignore reserved foreign group too");
    settings.sync();

    QString error;
    QJsonObject initial;
    const auto original = snapshot(settings);
    check(Profile::read(settings, &initial, &error), "read defaults and sparse screen");
    check(snapshot(settings) == original, "sparse migration only reads settings");
    const auto sparse = initial.value("screens").toObject().value("old").toObject();
    check(sparse.size() == 4 && sparse.value("hidden").toBool(), "sparse screen fills only missing owned fields");
    check(initial.value("screens").toObject().size() == 1, "read ignores groups without owned screen fields");
    check(initial.value("appearance").toObject() == QJsonObject{
              {"panelTintOpacity", Profile::defaultPanelTintOpacity}, {"panelBlurEnabled", Profile::defaultPanelBlurEnabled}},
          "appearance defaults match floating window");

    QJsonObject profile = initial;
    auto ball = profile.value("ball").toObject();
    ball["ringCount"] = 5;
    ball["verticalFraction"] = 0;
    profile["ball"] = ball;
    profile["screens"] = QJsonObject{{"display_1", QJsonObject{
        {"dockSide", -2}, {"verticalFraction", 1.0}, {"diameter", 72.0}, {"hidden", false}}}};
    profile["appearance"] = QJsonObject{{"panelTintOpacity", 0.33}, {"panelBlurEnabled", false}};
    profile["motion"] = "reduced";
    profile["quickDeckMacros"] = QJsonArray{QJsonObject{
        {"name", "Navigate"}, {"actions", QJsonArray{"back", "forward", "nextTab", "copy"}}}};
    const QString tool = directory.filePath("capture tool.exe");
    check(makeExecutable(tool), "create executable fixture without launching it");
    const QString emoji = QString::fromUtf8("📷😀");
    profile = withCommand(profile, "screenshot", command(tool, QJsonArray{
        "", "two words", "$(literal); | &", "繁體中文", emoji}));
    QJsonObject decoded;
    check(Profile::decode(bytes(profile), &decoded, &error) && decoded == profile,
          "strict decode preserves safe literal arguments and non-BMP emoji");
    check(Profile::apply(settings, profile, &error, approvalFor(profile)), "apply approved profile");
    check(settings.value("unrelated/keep").toString() == "original"
              && settings.value("screens/old/unrelated").toString() == "keep"
              && !settings.contains("screens/old/hidden")
              && settings.value("screens/foreign/metadata").toString() == "ignore this group",
          "replace owned screen keys and preserve unrelated settings");
    check(settings.value("appearance/fontFamily").toString() == "Chosen User Font", "preserve chosen font");
    check(settings.value("appearance/panelTintOpacity").toDouble() == 0.33
              && !settings.value("appearance/panelBlurEnabled").toBool(), "persist appearance values");
    check(settings.value("ball/ringLayoutVersion").toInt() == 4
              && settings.value("ball/autoHideV4Migrated").toBool(), "prevent old ball migration overwriting import");
    QSettings reloaded(settings.fileName(), QSettings::IniFormat);
    QJsonObject roundtrip;
    check(Profile::read(reloaded, &roundtrip, &error) && roundtrip == profile,
          "INI reload preserves full profile, appearance and argv");

    const auto reject = [&](const QJsonObject &invalid, const char *message) {
        const auto before = snapshot(settings);
        QJsonObject output{{"sentinel", true}};
        check(!Profile::decode(bytes(invalid), &output, &error) && output == QJsonObject{{"sentinel", true}}, message);
        check(!Profile::apply(settings, invalid, &error) && snapshot(settings) == before, "invalid import/apply writes nothing");
        check(!error.isEmpty(), "invalid schema supplies a targeted error");
    };
    auto invalid = profile;
    invalid.remove("motion");
    reject(invalid, "reject partial profile");
    invalid = profile;
    invalid.remove("appearance");
    reject(invalid, "appearance is required");
    invalid = profile;
    invalid["schemaVersion"] = 2;
    reject(invalid, "reject future schema version");
    invalid = profile;
    invalid["extra"] = true;
    reject(invalid, "reject unknown root field");
    invalid = profile;
    ball = profile.value("ball").toObject();
    ball["unknown"] = true;
    invalid["ball"] = ball;
    reject(invalid, "reject unknown nested field");
    invalid = profile;
    ball = profile.value("ball").toObject();
    ball["ringCount"] = true;
    invalid["ball"] = ball;
    reject(invalid, "reject wrong number type");
    invalid = profile;
    ball = profile.value("ball").toObject();
    ball["verticalFraction"] = 1.01;
    invalid["ball"] = ball;
    reject(invalid, "reject out-of-range placement");
    invalid = profile;
    ball = profile.value("ball").toObject();
    auto fan = ball.value("quickFanActions").toArray();
    fan[1] = fan.at(0);
    ball["quickFanActions"] = fan;
    invalid["ball"] = ball;
    reject(invalid, "reject repeated fan action");
    invalid = profile;
    invalid["quickDeckMacros"] = QJsonArray{QJsonObject{{"name", "bad"}, {"actions", QJsonArray{"delete"}}}};
    reject(invalid, "reject unsafe macro action");
    for (const double opacity : {0.09, 0.89}) {
        invalid = profile;
        invalid["appearance"] = QJsonObject{{"panelTintOpacity", opacity}, {"panelBlurEnabled", true}};
        reject(invalid, "reject out-of-range panel tint");
    }
    invalid = profile;
    invalid["appearance"] = QJsonObject{{"panelTintOpacity", 0.58}, {"panelBlurEnabled", 1}};
    reject(invalid, "reject non-boolean panel blur");
    for (const double opacity : {Profile::minPanelTintOpacity, Profile::maxPanelTintOpacity}) {
        auto boundary = profile;
        boundary["appearance"] = QJsonObject{{"panelTintOpacity", opacity}, {"panelBlurEnabled", true}};
        check(Profile::decode(bytes(boundary), &decoded, &error), "accept inclusive panel tint boundaries");
    }
    for (const auto &id : {QStringLiteral("__proto__"), QStringLiteral("prototype"), QStringLiteral("constructor"),
                           QStringLiteral("Constructor"), QStringLiteral("invalid/path")}) {
        invalid = profile;
        invalid["screens"] = QJsonObject{{id, profile.value("screens").toObject().value("display_1")}};
        reject(invalid, "reject reserved or invalid screen ID");
    }
    invalid = profile;
    auto colliding = profile.value("screens").toObject();
    colliding["DISPLAY_1"] = colliding.value("display_1");
    invalid["screens"] = colliding;
#ifdef Q_OS_WIN
    reject(invalid, "reject case-fold screen collision in case-insensitive settings");
#else
    check(Profile::decode(bytes(invalid), &decoded, &error), "case-sensitive settings permit distinct screen IDs");
#endif
    reject(withCommand(profile, "screenshot", command("relative")), "reject relative capture executable");
    reject(withCommand(profile, "screenshot", command(tool, QJsonArray{QStringLiteral("bad\nargument")})),
           "reject imported argument controls");
    reject(withCommand(profile, "screenshot", command(tool, QJsonArray{QString(1, QChar(0xd800))})),
           "reject unpaired high surrogate");
    reject(withCommand(profile, "screenshot", command(tool, QJsonArray{QString(1, QChar(0xdc00))})),
           "reject unpaired low surrogate");
    const char32_t supplementaryFormat = 0xe0001;
    const QString formatCharacter = QString::fromUcs4(&supplementaryFormat, 1);
    reject(withCommand(profile, "screenshot", command(tool, QJsonArray{formatCharacter})),
           "reject supplementary Unicode format character");
    reject(withCommand(profile, "screenshot", command(tool, QJsonArray{QString(8193, QLatin1Char('a'))})),
           "reject excessive literal argument length");
    QJsonArray tooMany;
    for (int i = 0; i < 129; ++i)
        tooMany.append("");
    reject(withCommand(profile, "screenshot", command(tool, tooMany)), "reject excessive argument count");
    auto atLimit = withCommand(profile, "screenshot", command(tool, QJsonArray{QString(8192, QLatin1Char('a'))}));
    check(Profile::decode(bytes(atLimit), &decoded, &error), "accept maximum literal argument length");
    tooMany.removeLast();
    atLimit = withCommand(profile, "screenshot", command(tool, tooMany));
    check(Profile::decode(bytes(atLimit), &decoded, &error), "accept maximum argument count");
    reject(withCommand(profile, "screenshot", command(QString(4097, QLatin1Char('a')))),
           "reject excessive literal executable length");
    const QString interpreter = directory.filePath("python3.12.exe");
    check(makeExecutable(interpreter), "create named interpreter fixture");
    reject(withCommand(profile, "screenshot", command(interpreter)), "reject versioned interpreter basename");
#ifndef Q_OS_WIN
    const QString alias = directory.filePath("capture-alias");
    check(QFile::link(interpreter, alias), "create interpreter symlink fixture");
    reject(withCommand(profile, "screenshot", command(alias)), "reject canonical interpreter behind safe basename");
#endif

    const auto rejectRaw = [&](const QByteArray &raw, const char *message) {
        QJsonObject output{{"sentinel", true}};
        check(!Profile::decode(raw, &output, &error) && output == QJsonObject{{"sentinel", true}}, message);
        check(error == UiLanguage::text("配置包含重复的 JSON 字段名。"), "duplicate-key diagnostic survives schema validation");
    };
    auto raw = bytes(profile);
    raw.insert(1, "\"schemaVersion\":1,");
    rejectRaw(raw, "reject raw duplicate root key");
    raw = bytes(profile);
    raw.insert(1, "\"schema\\u0056ersion\":1,");
    rejectRaw(raw, "reject Unicode-escape alias of root key");
    raw = bytes(profile);
    const auto appearanceStart = raw.indexOf("\"appearance\":{");
    check(appearanceStart >= 0, "locate nested appearance fixture");
    raw.insert(appearanceStart + QByteArray("\"appearance\":{").size(), "\"panelBlurEnabled\":false,");
    rejectRaw(raw, "reject raw duplicate nested key");
    raw = bytes(profile);
    raw.insert(appearanceStart + QByteArray("\"appearance\":{").size(), "\"panelBlur\\u0045nabled\":false,");
    rejectRaw(raw, "reject Unicode-escape alias of nested key");
    raw = bytes(profile);
    raw.insert(1, "\"unexpected\":{\"x\":1,\"\\u0078\":2},");
    rejectRaw(raw, "detect duplicate aliases before unknown schema fields");
    QJsonObject sentinel{{"sentinel", true}};
    check(!Profile::decode("{", &sentinel, &error) && sentinel == QJsonObject{{"sentinel", true}},
          "malformed JSON leaves output unchanged");
    check(!Profile::decode(QByteArray(Profile::maxBytes + 1, ' '), &sentinel, &error)
              && sentinel == QJsonObject{{"sentinel", true}}, "oversize JSON leaves output unchanged");

    QSettings crowded(directory.filePath("crowded.ini"), QSettings::IniFormat);
    for (int i = 0; i < 129; ++i)
        crowded.setValue(QStringLiteral("screens/s%1/hidden").arg(i), false);
    check(!Profile::read(crowded, &sentinel, &error) && sentinel == QJsonObject{{"sentinel", true}},
          "bound sparse screen migration and preserve output on failure");
    check(crowded.group().isEmpty(), "failed screen migration restores QSettings group");

    // A nominal owned leaf can itself contain foreign descendants. Qt remove()
    // would erase them; the transaction must refuse before making any changes.
    settings.setValue("screens/old/hidden/foreign", "keep nested metadata");
    settings.setValue("screens/old/hidden", true);
    const auto conflict = snapshot(settings);
    check(!Profile::apply(settings, profile, &error) && snapshot(settings) == conflict,
          "refuse destructive leaf deletion with foreign descendants");

    checkCommandApprovals(directory.path(), profile, tool);
    checkWriteFailures(directory.path(), profile);
    return failures ? 1 : 0;
}
