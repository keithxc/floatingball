#include "profile_json_p.h"
#include "profile.h"
#include <QCoreApplication>
#include <QJsonParseError>
#include <QList>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

namespace {
int failures = 0;

void check(bool ok, const char *description)
{
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << description << '\n';
        ++failures;
    }
}

QByteArray bytes(const QJsonObject &profile)
{
    return QJsonDocument(profile).toJson(QJsonDocument::Compact);
}

QVariantMap snapshot(QSettings &settings)
{
    QVariantMap result;
    for (const auto &key : settings.allKeys())
        result.insert(key, settings.value(key));
    return result;
}

void checkUpdatePreferences()
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "isolated update preference fixtures");
    if (!temporary.isValid()) return;
    QSettings settings(temporary.filePath("updates.ini"), QSettings::IniFormat);
    settings.setFallbacksEnabled(false);
    settings.setValue("updates/etag", "keep-cache");
    settings.setValue("updates/ignoredTag", "v99.0.0");
    settings.setValue("unrelated/keep", "sentinel");
    QString error;
    QJsonObject baseline;
    check(Profile::read(settings, &baseline, &error), "read profile with absent update setting");
    check(baseline.value("updates").toObject() == QJsonObject{{"autoCheckUpdates", true}},
          "absent QSettings preference exports default true");
    check(!settings.contains("updates/autoCheckUpdates"), "reading the default never persists it");
    for (bool enabled : {false, true}) {
        auto profile = baseline;
        profile.insert("updates", QJsonObject{{"autoCheckUpdates", enabled}});
        QJsonObject decoded;
        check(Profile::decode(bytes(profile), &decoded, &error) && decoded == profile,
              "both boolean preferences round trip through JSON v1");
        check(Profile::apply(settings, decoded, &error), "apply explicit update preference");
        settings.sync();
        QSettings reloaded(settings.fileName(), QSettings::IniFormat);
        reloaded.setFallbacksEnabled(false);
        QJsonObject roundtrip;
        check(Profile::read(reloaded, &roundtrip, &error) && roundtrip == profile &&
              reloaded.contains("updates/autoCheckUpdates") &&
              reloaded.value("updates/autoCheckUpdates").toBool() == enabled,
              "false and true persist and export unchanged after reopening settings");
        profile.insert("updates", QJsonObject{{"autoCheckUpdates", !enabled}});
        check(Profile::applyLocalEdit(settings, profile, &error) &&
              settings.value("updates/autoCheckUpdates").toBool() == !enabled,
              "local Settings transaction persists either preference");
    }
    for (bool omitSection : {true, false}) {
        auto legacy = baseline;
        if (omitSection) legacy.remove("updates");
        else legacy.insert("updates", QJsonObject{});
        settings.setValue("updates/autoCheckUpdates", false);
        const auto before = snapshot(settings);
        QJsonObject decoded;
        check(Profile::decode(bytes(legacy), &decoded, &error) && decoded == legacy &&
              snapshot(settings) == before, "legacy decode preserves JSON shape and stored preference");
        check(Profile::apply(settings, decoded, &error) &&
              settings.value("updates/autoCheckUpdates").toBool(),
              "missing legacy section or field restores documented true default");
        settings.setValue("updates/autoCheckUpdates", false);
        check(Profile::validateLocalEdit(legacy, &error) &&
              Profile::applyLocalEdit(settings, legacy, &error) &&
              settings.value("updates/autoCheckUpdates").toBool(),
              "local legacy profile uses the same default and validation");
    }
    QList<QJsonObject> invalidProfiles;
    for (const QJsonValue &wrong : {QJsonValue(QJsonValue::Null), QJsonValue(0), QJsonValue(1),
                                   QJsonValue("false"), QJsonValue(QJsonArray{}), QJsonValue(QJsonObject{})}) {
        auto invalid = baseline;
        invalid.insert("updates", QJsonObject{{"autoCheckUpdates", wrong}});
        invalidProfiles.append(invalid);
    }
    for (const QJsonValue &wrong : {QJsonValue(QJsonValue::Null), QJsonValue(false),
                                   QJsonValue(1), QJsonValue("true"), QJsonValue(QJsonArray{})}) {
        auto invalid = baseline;
        invalid.insert("updates", wrong);
        invalidProfiles.append(invalid);
    }
    auto unknown = baseline;
    unknown.insert("updates", QJsonObject{{"autoCheckUpdates", true}, {"etag", "untrusted"}});
    invalidProfiles.append(unknown);
    unknown.insert("updates", QJsonObject{{"unknown", true}});
    invalidProfiles.append(unknown);
    auto invalidOtherField = baseline;
    invalidOtherField.insert("motion", "invalid");
    invalidProfiles.append(invalidOtherField);
    for (int storedPreference : {-1, 0, 1}) {
        if (storedPreference < 0) settings.remove("updates/autoCheckUpdates");
        else settings.setValue("updates/autoCheckUpdates", storedPreference != 0);
        const auto before = snapshot(settings);
        for (const auto &invalid : invalidProfiles) {
            const QJsonObject sentinel{{"sentinel", true}};
            QJsonObject decoded = sentinel;
            check(!Profile::decode(bytes(invalid), &decoded, &error) && decoded == sentinel,
                  "wrong preference type, section, unknown field or invalid restore leaves decode output intact");
            check(!Profile::apply(settings, invalid, &error) && snapshot(settings) == before,
                  "invalid import preserves preference value or absence and all other settings");
            check(!Profile::applyLocalEdit(settings, invalid, &error) && snapshot(settings) == before,
                  "invalid local Save preserves preference value or absence and all other settings");
        }
    }
    check(settings.value("updates/etag").toString() == "keep-cache" &&
          settings.value("updates/ignoredTag").toString() == "v99.0.0" &&
          settings.value("unrelated/keep").toString() == "sentinel",
          "profile persistence preserves updater cache and unrelated preferences");
}

void expect(const QByteArray &json, bool unique, const char *description)
{
    constexpr qsizetype MaxFixtureBytes = 2 * 1024 * 1024;
    if (json.size() > MaxFixtureBytes) {
        QTextStream(stderr) << "FAIL: oversized fixture: " << description << '\n';
        ++failures;
        return;
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || document.isNull()) {
        QTextStream(stderr) << "FAIL: invalid fixture: " << description
                            << ": " << error.errorString() << '\n';
        ++failures;
        return;
    }
    if (ProfileJson::uniqueKeys(json) != unique) {
        QTextStream(stderr) << "FAIL: " << description << '\n';
        ++failures;
    }
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    checkUpdatePreferences();
    expect("{}", true, "empty object");
    expect("[]", true, "empty array");
    expect(QByteArray::fromHex("efbbbf") + " {\"a\":1} \r\n", true,
           "Qt-accepted UTF-8 BOM and surrounding whitespace");
    expect(R"({"":0,"a":1,"A":2,"ab":3})", true, "exact case-sensitive names");
    expect(R"({"":0,"":1})", false, "duplicate empty name");
    expect(R"({"a":1,"b":2,"a":3})", false, "nonadjacent root duplicate");
    expect("{\"a\" \t\r\n:1,\"\\u0061\"\n\r\t :2}", false,
           "colon classification ignores all RFC JSON whitespace");
    expect(R"({"a":1,"\u0061":2})", false, "escaped and literal ASCII names match");
    expect(R"({"\u006a":1,"\u006A":2})", false, "hex escape case does not affect names");
    expect(R"({"\\u0061":1,"a":2})", true, "escaped backslash is not a Unicode escape");
    expect(R"({"中":1,"\u4e2d":2})", false, "UTF-8 and escaped BMP names match");
    expect(R"({"😀":1,"\ud83d\ude00":2})", false, "UTF-8 and surrogate pair names match");
    expect(R"({"é":1,"e\u0301":2})", true, "QString names are not Unicode-normalized");
    expect(R"({"\"\\\/\b\f\n\r\t":1,"\u0022\u005c\u002f\u0008\u000c\u000a\u000d\u0009":2})",
           false, "all JSON short escapes match their Unicode forms");
    expect(R"({"a\u0000b":1,"\u0061\u0000b":2})", false,
           "embedded NUL participates in full name comparison");
    expect(R"({"a\u0000b":1,"a":2,"a\u0000c":3})", true,
           "embedded NUL does not truncate names");
    expect(R"({"\"{}[]:":"quote: \" { } [ ] : \\","value":"same","same":0})", true,
           "quoted punctuation and escaped quotes do not affect structure");
    expect(R"(["same","same",":{}[]", "ends in slash\\", {"same":"same"}])", true,
           "array strings and string values are not keys");
    expect(R"({"text":"\"fake\":{\"fake\":0}","a":1,"a":2})", false,
           "duplicate is still found after quoted fake structure");
    expect(R"({"x":{"x":1},"items":[{"x":2},[{"x":3}],{"x":4}],"last":{"x":5}})",
           true, "parent and sibling objects have independent key sets across arrays");
    expect(R"({"x":{"inside":1},"x":2})", false, "parent keys survive a nested object");
    expect(R"({"outer":{"a":1,"a":2}})", false, "nested object duplicate");
    expect(R"([{"ok":0},[{"a":1,"\u0061":2}]])", false,
           "duplicate inside nested root arrays");
    expect(R"({"items":[0,[{"deep":{"a":1,"a":2}}]]})", false,
           "duplicate at mixed object and array depth");
    expect(R"([{"a":1},{"a":2,"a":3}])", false, "duplicate in a later sibling object");

    const QByteArray longValue(1024 * 1024, 'x');
    expect("{\"value\":\"" + longValue + "\",\"\\u0061\":1,\"a\":2}", false,
           "long value is skipped before escaped duplicate keys");
    QByteArray nested("{\"key\":0,\"child\":[");
    for (int i = 0; i < 256; ++i)
        nested += "{\"key\":0,\"child\":[";
    nested += "{\"key\":0}";
    for (int i = 0; i < 256; ++i)
        nested += "]}";
    nested += "]}";
    expect(nested, true, "iterative scan of many mixed container levels");
    nested.replace("{\"key\":0}", "{\"key\":0,\"key\":1}");
    expect(nested, false, "duplicate in the deepest object");
    return failures ? 1 : 0;
}
