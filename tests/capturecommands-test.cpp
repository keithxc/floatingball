#include "capturecommands.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>

using namespace CaptureCommands;
namespace {
int failures = 0;
void check(bool ok, const char *message)
{
    if (!ok) { QTextStream(stderr) << "FAIL: " << message << '\n'; ++failures; }
}
QString executableFixture(const QString &directory)
{
    const QString path = directory + QStringLiteral("/private capture fixture.exe");
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "create private executable metadata fixture");
    file.write("fixture only; never executed\n");
    file.close();
    check(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner),
          "mark private fixture executable");
    return path;
}
void commandTests(QSettings &settings, const QString &directory)
{
    QStringList arguments;
    const QStringList literals{QString(), QStringLiteral("two words"), QStringLiteral("$HOME"),
        QStringLiteral("${HOME}"), QStringLiteral("$(literal)"),
        QStringLiteral("; literal | value > file &"), QStringLiteral("'quote'\""),
        QStringLiteral("\\backslash"), QStringLiteral("line\nbreak"), QStringLiteral("繁體中文 日本語")};
    check(parseArguments(formatArguments(literals), &arguments) && arguments == literals,
          "JSON roundtrip retains each literal argument, including empty and newline");
    for (const QString &invalid : {QString(), QStringLiteral("{}"), QStringLiteral("[1]"),
             QStringLiteral("[null]"), QStringLiteral("[true]"), QStringLiteral("[\"a\",]"),
             QStringLiteral("[\"\\u0000\"]"), QStringLiteral("[[]]"),
             QStringLiteral("[\"valid prefix\",false]"), QStringLiteral("[] trailing")}) {
        arguments = {QStringLiteral("unchanged")};
        check(!parseArguments(invalid, &arguments), "reject invalid argument arrays");
        check(arguments == QStringList{QStringLiteral("unchanged")}, "failed parse leaves caller argv intact");
        check(!parseArguments(invalid, nullptr), "validation without output rejects malformed argv");
    }
    check(parseArguments(QStringLiteral("[]"), &arguments) && arguments.isEmpty(), "empty argv valid");
    const QString self = executableFixture(directory);
    check(validate({self, literals}).isEmpty(), "absolute executable accepted");
    const QString spaced = directory + QStringLiteral("/capture tool")
#ifdef Q_OS_WIN
        + QStringLiteral(".exe")
#endif
        ;
    check(QFile::copy(self, spaced), "create executable fixture with spaces in path");
    check(validate({spaced, literals}).isEmpty(), "absolute executable path containing spaces accepted");
    check(!validate({QStringLiteral("echo"), {}}).isEmpty(), "relative executable rejected");
    check(!validate({QStringLiteral("~/capture-tool"), {}}).isEmpty(), "home expansion is not implicit");
    check(!validate({directory, {}}).isEmpty(), "directory rejected");
    check(!validate({self + QStringLiteral(".missing"), {}}).isEmpty(), "missing executable rejected");
    check(!validate({self + QChar::Null, {}}).isEmpty(), "NUL in executable rejected");
    check(!validate({self, {QString(QChar::Null)}}).isEmpty(), "NUL in argument rejected");
    const QString plain = directory + QStringLiteral("/plain file");
    QFile file(plain);
    check(file.open(QIODevice::WriteOnly), "create non executable fixture");
    file.write("fixture");
    file.close();
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    check(!validate({plain, {}}).isEmpty(), "non executable file rejected");
    save(settings, Action::Screenshot, {self, literals});
    save(settings, Action::Recording, {self, {QStringLiteral("--record")}});
    settings.sync();
    QSettings reloaded(settings.fileName(), QSettings::IniFormat);
    check(load(reloaded, Action::Screenshot).arguments == literals, "literal argv persisted across reload");
    check(load(reloaded, Action::Screenshot).executable == self, "executable persisted across reload");
    save(settings, Action::Screenshot, {});
    check(load(settings, Action::Screenshot).executable.isEmpty(), "screenshot reset restores native");
    check(load(settings, Action::Screenshot).arguments.isEmpty(), "reset clears stale argv");
    check(load(settings, Action::Recording).arguments == QStringList{QStringLiteral("--record")},
          "screenshot reset preserves recording");
    save(settings, Action::Screenshot, {self, literals});
    save(settings, Action::Recording, {});
    check(load(settings, Action::Screenshot).arguments == literals, "recording reset preserves screenshot");

    int launches = 0, natives = 0;
    auto launch = [&](const QString &path, const QStringList &args) {
        ++launches;
        check(path == self && args == literals, "launch receives exact path and literal argv");
        return true;
    };
    auto native = [&]() -> DesktopActions::Outcome { ++natives; return {true, {}}; };
    check(run(Action::Screenshot, settings, launch, native).ok && launches == 1 && natives == 0,
          "configured command takes precedence without invoking native");
    check(run(Action::Recording, settings, launch, native).ok && launches == 1 && natives == 1,
          "unconfigured recording uses native independently");
    auto fail = [&](const QString &, const QStringList &) { ++launches; return false; };
    auto result = run(Action::Screenshot, settings, fail, native);
    check(result.ok && !result.message.isEmpty() && launches == 2 && natives == 2,
          "failed custom launch falls back once with explanation");
    save(settings, Action::Screenshot, {self + QStringLiteral(".removed"), literals});
    result = run(Action::Screenshot, settings, launch, native);
    check(result.ok && launches == 2 && natives == 3, "removed executable bypasses custom launch");
    check(load(settings, Action::Screenshot).executable.endsWith(QStringLiteral(".removed")),
          "fallback does not destroy saved user choice");
    result = run(Action::Screenshot, settings, launch, []() -> DesktopActions::Outcome {
        return {false, QStringLiteral("native failure")};
    });
    check(!result.ok && result.message.contains(QStringLiteral("native failure")),
          "total failure preserves native diagnostic");
    save(settings, Action::Screenshot, {self, {}});
    for (const QVariant &invalid : {QVariant(42), QVariant(QStringLiteral("{broken")),
             QVariant(QVariantList{1, 2}), QVariant(QStringLiteral("[null]"))}) {
        settings.setValue(QStringLiteral("capture/screenshot/arguments"), invalid);
        const int before = natives;
        check(run(Action::Screenshot, settings, launch, native).ok && natives == before + 1 && launches == 2,
              "malformed stored argv falls back without starting a custom process");
    }
    settings.remove(QStringLiteral("capture/screenshot/arguments"));
    const int before = natives;
    check(run(Action::Screenshot, settings, launch, native).ok && natives == before + 1 && launches == 2,
          "incomplete stored command cannot start with substituted arguments");
}
void literalRoundTrips(QSettings &settings, const QString &executable)
{
    const QStringList atoms{QString(), QStringLiteral(" "), QStringLiteral("\t\r\n"),
        QStringLiteral("two words"), QStringLiteral("\"quoted\""), QStringLiteral("'single'"),
        QStringLiteral("\\"), QStringLiteral("C:\\folder with spaces\\"),
        QStringLiteral("tail\\\""), QStringLiteral("$HOME ${literal} $(literal)"),
        QStringLiteral("; | & < > * ? [a] ~ %PATH%"), QStringLiteral("--record=path with spaces"),
        QStringLiteral("繁體中文 日本語 😀"), QStringLiteral("e\u0301")};
    // Fixed arithmetic enumeration covers empty argv, empty elements and repeated literals.
    for (Action action : {Action::Screenshot, Action::Recording}) {
        for (int sample = 0; sample < 100; ++sample) {
            QStringList expected;
            for (int i = 0; i < sample % 9; ++i)
                expected << atoms.at((sample * 7 + i * 11) % atoms.size());
            if (action == Action::Recording && sample % 2)
                expected << QStringLiteral("--output") << QFileInfo(executable).dir().filePath(
                    QStringLiteral("record path 'quote' $literal 日本語.mp4"));
            QStringList decoded{QStringLiteral("old")};
            check(parseArguments(formatArguments(expected), &decoded) && decoded == expected,
                  "deterministic literal argv JSON roundtrip");
            check(parseArguments(formatArguments(expected), nullptr), "valid argv supports validation only");
            save(settings, action, {executable, expected});
            settings.sync();
            QSettings reloaded(settings.fileName(), QSettings::IniFormat);
            bool valid = false;
            const Command loaded = load(reloaded, action, &valid);
            check(valid && loaded.executable == executable && loaded.arguments == expected,
                  "both capture paths retain literal argv through INI reload");
            int launches = 0, natives = 0;
            const auto result = run(action, reloaded,
                [&](const QString &path, const QStringList &argv) {
                    ++launches;
                    check(path == executable && argv == expected, "launch boundary preserves exact argv");
                    return true;
                }, [&]() -> DesktopActions::Outcome { ++natives; return {false, {}}; });
            check(result.ok && launches == 1 && natives == 0, "both capture paths use only fake launcher");
        }
    }
}
void processRoundTrips(QSettings &settings, const QString &directory)
{
    QTemporaryDir cwd(directory + QStringLiteral("/private argv cwd-XXXXXX"));
    check(cwd.isValid(), "private process working directory available");
    if (!cwd.isValid()) return;
    const QString executable = QCoreApplication::applicationFilePath();
    const QStringList literals{QString(), QStringLiteral("two words"), QStringLiteral("\t\r\n"),
        QStringLiteral("\"quoted\" 'single'"), QStringLiteral("\\"),
        QStringLiteral("C:\\folder with spaces\\"), QStringLiteral("trailing slash/"),
        QStringLiteral("tail\\\""),
        QStringLiteral("繁體中文 日本語 😀"), QStringLiteral("$HOME ${literal} $(literal); | & < > * ? %PATH%")};
    int sample = 0;
    for (Action action : {Action::Screenshot, Action::Recording}) {
        for (const QStringList &expected : {QStringList{}, literals}) {
            const QString output = cwd.filePath(QStringLiteral("observed-%1.json").arg(sample++));
            save(settings, action, {executable, expected});
            settings.sync();
            QSettings reloaded(settings.fileName(), QSettings::IniFormat);
            int launches = 0, natives = 0;
            const auto result = run(action, reloaded,
                [&](const QString &program, const QStringList &argv) {
                    ++launches;
                    QProcess child;
                    auto environment = QProcessEnvironment::systemEnvironment();
                    environment.insert(QStringLiteral("FLOATINGBALL_CAPTURE_ARGV_PROBE_OUTPUT"), output);
                    child.setProcessEnvironment(environment);
                    child.setWorkingDirectory(cwd.path());
                    child.start(program, argv);
                    if (!child.waitForStarted(5000)) return false;
                    if (!child.waitForFinished(10000)) {
                        child.kill();
                        child.waitForFinished(5000);
                        return false;
                    }
                    return child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0;
                }, [&]() -> DesktopActions::Outcome { ++natives; return {false, {}}; });
            check(result.ok && launches == 1 && natives == 0,
                  "both capture actions launch only the real argv probe through saved config");
            QFile observed(output);
            check(observed.open(QIODevice::ReadOnly), "real argv probe writes its unique JSON file");
            if (!observed.isOpen()) continue;
            const QJsonDocument expectedJson(QJsonObject{
                {QStringLiteral("argv"), QJsonArray::fromStringList(expected)},
                {QStringLiteral("cwd"), QFileInfo(cwd.path()).canonicalFilePath()}});
            check(QJsonDocument::fromJson(observed.readAll()) == expectedJson,
                  "child QCoreApplication sees exact literal argv and private cwd, including empty argv");
        }
    }
}
void badConfigTests(QSettings &settings, const QString &executable)
{
    for (Action action : {Action::Screenshot, Action::Recording}) {
        const QString prefix = action == Action::Screenshot ? QStringLiteral("capture/screenshot/")
                                                            : QStringLiteral("capture/recording/");
        const QString pathKey = prefix + QStringLiteral("executable");
        const QString argsKey = prefix + QStringLiteral("arguments");
        auto rejected = [&] {
            const QVariant pathBefore = settings.value(pathKey), argsBefore = settings.value(argsKey);
            bool valid = true;
            const auto loaded = load(settings, action, &valid);
            check(!valid && loaded.arguments.isEmpty(), "bad config does not expose partial argv");
            int launches = 0, natives = 0;
            const auto result = run(action, settings,
                [&](const QString &, const QStringList &) { ++launches; return true; },
                [&]() -> DesktopActions::Outcome { ++natives; return {true, {}}; });
            check(result.ok && !result.message.isEmpty() && launches == 0 && natives == 1,
                  "bad config fails closed at custom launch and reports native fallback");
            const auto failed = run(action, settings, {}, []() -> DesktopActions::Outcome {
                return {false, QStringLiteral("private native diagnostic")};
            });
            check(!failed.ok && failed.message.contains(QStringLiteral("private native diagnostic")),
                  "bad config retains failed native diagnostic");
            check(settings.value(pathKey) == pathBefore && settings.value(argsKey) == argsBefore,
                  "fallback preserves malformed user configuration");
        };
        for (const QVariant &bad : {QVariant(42), QVariant(true), QVariant(QByteArray("fixture")),
                                   QVariant(QStringList{executable})}) {
            save(settings, action, {executable, {QStringLiteral("literal")}});
            settings.setValue(pathKey, bad);
            rejected();
        }
        for (const QVariant &bad : {QVariant(42), QVariant(QStringList{QStringLiteral("literal")}),
                 QVariant(QStringLiteral("[\"prefix\",null]")), QVariant(QStringLiteral("{}")),
                 QVariant(QStringLiteral("[\"\\u0000\"]")), QVariant(QStringLiteral("not JSON"))}) {
            save(settings, action, {executable, {}});
            settings.setValue(argsKey, bad);
            rejected();
        }
        save(settings, action, {executable, {}});
        settings.remove(argsKey);
        rejected();
        settings.setValue(argsKey, QStringLiteral("[]"));
        settings.remove(pathKey);
        rejected();
        settings.setValue(pathKey, QString());
        settings.setValue(argsKey, QStringLiteral("[\"orphan\"]"));
        rejected();
        for (const QString &badPath : {QStringLiteral("relative fixture.exe"),
                 executable + QStringLiteral(".missing"), executable + QChar::Null,
                 QFileInfo(executable).absolutePath()}) {
            save(settings, action, {badPath, {QStringLiteral("literal")}});
            int launches = 0, natives = 0;
            const auto result = run(action, settings,
                [&](const QString &, const QStringList &) { ++launches; return true; },
                [&]() -> DesktopActions::Outcome { ++natives; return {true, {}}; });
            check(result.ok && !result.message.isEmpty() && launches == 0 && natives == 1,
                  "invalid executable paths never reach custom launcher for either action");
        }
        save(settings, action, {executable, {}});
        check(!run(action, settings, {}, {}).ok, "missing callbacks fail without throwing");
        save(settings, action, {});
        bool valid = false;
        check(load(settings, action, &valid).executable.isEmpty() && valid, "absent row means native defaults");
        check(!run(action, settings, {}, {}).ok, "missing native callback returns failure");
    }
    const QString brokenFile = QFileInfo(executable).dir().filePath(QStringLiteral("broken.ini"));
    QFile file(brokenFile);
    check(file.open(QIODevice::WriteOnly), "create private malformed INI fixture");
    file.write("[unterminated\n");
    file.close();
    QSettings broken(brokenFile, QSettings::IniFormat);
    for (Action action : {Action::Screenshot, Action::Recording}) {
        bool valid = true;
        load(broken, action, &valid);
        check(broken.status() == QSettings::FormatError && !valid, "malformed INI is not native defaults");
        int launches = 0, natives = 0;
        const auto result = run(action, broken,
            [&](const QString &, const QStringList &) { ++launches; return true; },
            [&]() -> DesktopActions::Outcome { ++natives; return {false, QStringLiteral("native failure")}; });
        check(!result.ok && launches == 0 && natives == 1
              && result.message.contains(QStringLiteral("native failure")),
              "settings parse failure blocks custom launch with fallback diagnostic");
    }
}
void bridgeTests()
{
    NativeBridge bridge;
    QStringList calls;
    bridge.findExecutable = [&](const QString &name) { calls << name; return QStringLiteral("/mock/") + name; };
    bridge.launch = [&](const QString &path, const QStringList &args) {
        calls << path << formatArguments(args);
        return false;
    };
    bridge.platform = Platform::Linux;
    check(!runNative(Action::Screenshot, bridge).ok, "Linux failure reported");
    check(calls == QStringList{QStringLiteral("spectacle"), QStringLiteral("/mock/spectacle"), QStringLiteral("[]"),
          QStringLiteral("flameshot"), QStringLiteral("/mock/flameshot"), QStringLiteral("[\"gui\"]"),
          QStringLiteral("gnome-screenshot"), QStringLiteral("/mock/gnome-screenshot"), QStringLiteral("[\"-a\"]")},
          "Linux screenshot fallback order and argv match native defaults");
    calls.clear();
    check(!runNative(Action::Recording, bridge).ok, "Linux recording failure reported");
    check(calls == QStringList{QStringLiteral("spectacle"), QStringLiteral("/mock/spectacle"), QStringLiteral("[]"),
          QStringLiteral("obs"), QStringLiteral("/mock/obs"), QStringLiteral("[]")}, "Linux recording falls back to OBS");
    calls.clear();
    bridge.launch = [&](const QString &path, const QStringList &) { calls << path; return true; };
    check(runNative(Action::Screenshot, bridge).ok && calls.size() == 2,
          "Spectacle success stops fallback chain");
    calls.clear();
    bridge.findExecutable = [&](const QString &name) {
        calls << name;
        return name == QStringLiteral("spectacle") ? QString() : QStringLiteral("/mock/") + name;
    };
    check(runNative(Action::Screenshot, bridge).ok && calls.last() == QStringLiteral("/mock/flameshot"),
          "missing Spectacle uses Flameshot");
    bridge.platform = Platform::MacOS;
    int nativeCalls = 0;
    QStringList urls;
    bool urlWorks = true;
    bridge.openUrl = [&](const QString &url) { urls << url; return urlWorks; };
    bridge.openScreenshotApp = [&] { ++nativeCalls; return true; };
    check(runNative(Action::Screenshot, bridge).ok && nativeCalls == 1 && urls.isEmpty(),
          "absent Macshot uses Screenshot.app");
    bridge.macshotAvailable = true;
    check(runNative(Action::Recording, bridge).ok && nativeCalls == 2 && urls.isEmpty(),
          "disabled Macshot scheme uses Screenshot.app");
    bridge.macshotSchemeEnabled = true;
    check(runNative(Action::Screenshot, bridge).ok && urls.last() == QStringLiteral("macshot://capture")
          && nativeCalls == 2, "enabled Macshot screenshot selected");
    check(runNative(Action::Recording, bridge).ok && urls.last() == QStringLiteral("macshot://record")
          && nativeCalls == 2, "enabled Macshot recording selected");
    urlWorks = false;
    check(runNative(Action::Recording, bridge).ok && nativeCalls == 3, "failed Macshot submission uses Screenshot.app");
    bridge.openScreenshotApp = [] { return false; };
    check(!runNative(Action::Screenshot, bridge).ok, "macOS total failure reported");
    bridge.platform = Platform::Windows;
    urlWorks = true;
    check(runNative(Action::Screenshot, bridge).ok && urls.last() == QStringLiteral("ms-screenclip:"),
          "Windows screenshot uses native screenclip");
    const int count = urls.size();
    check(!runNative(Action::Recording, bridge).ok && urls.size() == count,
          "Windows recording does not launch screenshot tool");
    bridge.platform = Platform::Other;
    check(!runNative(Action::Screenshot, bridge).ok, "unsupported platform reported");
}
void localeTests()
{
    const QStringList names{QStringLiteral("en"), QStringLiteral("zh_TW"), QStringLiteral("de"),
                           QStringLiteral("ja"), QStringLiteral("ko"), QStringLiteral("zh_CN")};
    QStringList titles;
    for (const QString &name : names) {
        QLocale::setDefault(QLocale(name));
        titles << text("title");
        for (const char *key : {"title", "screenshot", "recording", "executable", "native", "browse",
                 "arguments", "hint", "reset", "invalidPath", "invalidArgs", "fallback",
                 "fallbackFailed", "shotUnavailable", "recordUnavailable"})
            check(!text(key).isEmpty() && text(key) != QString::fromLatin1(key), "all six locales cover UI and errors");
    }
    titles.removeDuplicates();
    check(titles.size() == 6, "six distinct locale titles");
}
}
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    // Environment selects probe mode so even a genuinely empty argv can be tested.
    const QString probeOutput = qEnvironmentVariable("FLOATINGBALL_CAPTURE_ARGV_PROBE_OUTPUT");
    if (!probeOutput.isEmpty()) {
        const QJsonDocument observed(QJsonObject{
            {QStringLiteral("argv"), QJsonArray::fromStringList(QCoreApplication::arguments().mid(1))},
            {QStringLiteral("cwd"), QFileInfo(QDir::currentPath()).canonicalFilePath()}});
        // QFile writes raw UTF-8 bytes, avoiding Windows stdout text-mode translation.
        QFile output(probeOutput);
        if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 2;
        const QByteArray json = observed.toJson(QJsonDocument::Compact);
        return output.write(json) == json.size() && output.flush() ? 0 : 3;
    }
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary settings directory available");
    QSettings settings(temporary.filePath(QStringLiteral("capture.ini")), QSettings::IniFormat);
    commandTests(settings, temporary.path());
    const QString fixture = temporary.filePath(QStringLiteral("private capture fixture.exe"));
    literalRoundTrips(settings, fixture);
    processRoundTrips(settings, temporary.path());
    badConfigTests(settings, fixture);
    bridgeTests();
    localeTests();
    return failures ? 1 : 0;
}
