#include "capturecommands.h"
#include <QCoreApplication>
#include <QFile>
#include <QLocale>
#include <QTemporaryDir>
#include <QTextStream>

using namespace CaptureCommands;
namespace {
int failures = 0;
void check(bool ok, const char *message)
{
    if (!ok) { QTextStream(stderr) << "FAIL: " << message << '\n'; ++failures; }
}
void commandTests(QSettings &settings, const QString &directory)
{
    QStringList arguments;
    const QStringList literals{QString(), QStringLiteral("two words"), QStringLiteral("$HOME"),
        QStringLiteral("${HOME}"), QStringLiteral("$(touch /tmp/should-not-exist)"),
        QStringLiteral("; echo hello | cat > file &"), QStringLiteral("'quote'\""),
        QStringLiteral("\\backslash"), QStringLiteral("line\nbreak"), QStringLiteral("繁體中文 日本語")};
    check(parseArguments(formatArguments(literals), &arguments) && arguments == literals,
          "JSON roundtrip retains each literal argument, including empty and newline");
    for (const QString &invalid : {QString(), QStringLiteral("{}"), QStringLiteral("[1]"),
             QStringLiteral("[null]"), QStringLiteral("[true]"), QStringLiteral("[\"a\",]"),
             QStringLiteral("[\"\\u0000\"]"), QStringLiteral("[[]]")})
        check(!parseArguments(invalid, &arguments), "reject invalid argument arrays");
    check(parseArguments(QStringLiteral("[]"), &arguments) && arguments.isEmpty(), "empty argv valid");
    const QString self = QCoreApplication::applicationFilePath();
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
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary settings directory available");
    QSettings settings(temporary.filePath(QStringLiteral("capture.ini")), QSettings::IniFormat);
    commandTests(settings, temporary.path());
    bridgeTests();
    localeTests();
    return failures ? 1 : 0;
}
