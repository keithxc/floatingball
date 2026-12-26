#include "appdock.h"
#include "appdock_desktop_p.h"
#include "appdock_icons_p.h"
#include "appdock_mac_p.h"
#include "appdock_security_p.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <cstdio>
#include <limits>

// Run with QT_QPA_PLATFORM=offscreen and FLOATINGBALL_TEST_TMPDIR set to the
// coordinator-owned scratch directory. No AX, D-Bus, GUI presentation or launch.
int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("FloatingBallSafetyTests"));
    QCoreApplication::setApplicationName(QStringLiteral("DockSecurity"));
    QStandardPaths::setTestModeEnabled(true);
    int failures = 0;
    auto check = [&](bool ok, const char *label) {
        if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); ++failures; }
    };
    const QString root = qEnvironmentVariable("FLOATINGBALL_TEST_TMPDIR");
    if (root.isEmpty() || !QDir(root).exists()) {
        std::fprintf(stderr, "FLOATINGBALL_TEST_TMPDIR must name an existing owned scratch directory\n");
        return 2;
    }
    QTemporaryDir fixtures(root + QStringLiteral("/dock-safety-XXXXXX"));
    check(fixtures.isValid(), "fixture directory created");
    if (!fixtures.isValid()) return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, fixtures.path());
    qint32 pid = 0;
    quint32 wid = 0;
    using namespace AppDockInternal;
    check(parseMacWindowToken(QStringLiteral("mac:42:7"), &pid, &wid) && pid == 42 && wid == 7,
          "ordinary mac window token retains exact identity");
    check(!parseMacWindowToken(QStringLiteral("mac:2147483648:7"), &pid, &wid), "PID narrowing is rejected");
    check(!parseMacWindowToken(QStringLiteral("mac:0:7"), &pid, &wid), "zero PID is rejected");
    check(!parseMacWindowToken(QStringLiteral("mac:42:0"), &pid, &wid), "zero window ID is rejected");
    check(!parseMacWindowToken(QStringLiteral("mac:42:4294967296"), &pid, &wid), "window ID overflow is rejected");
    check(!parseMacWindowToken(QStringLiteral("mac:42:7:1"), &pid, &wid), "extra token component is rejected");
    check(validatedWindowPid(42.0) == 42 && validatedWindowPid(1.5) == 0 &&
          validatedWindowPid(std::numeric_limits<double>::infinity()) == 0 &&
          validatedWindowPid(2147483648.0) == 0, "numeric helper PID is integral and in range");
    check(validatedKWinId(QStringLiteral("{abc-123}")).size() == 9, "ordinary KWin ID retained");
    check(validatedKWinId(QStringLiteral("abc 123")).isEmpty(), "invalid ID is rejected without rewriting");
    check(validatedKWinId(QString(129, QLatin1Char('a'))).isEmpty(), "ID length is bounded");
    check(AppDockModel::decodeNetWmIcon({1, 1, 0xff336699}).isNull() == false,
          "ordinary bounded icon remains decodable");
    check(AppDockModel::decodeNetWmIcon({2, 2, 0xff336699}).isNull(), "incomplete icon rejected");
    check(AppDockModel::decodeNetWmIcon({0, 1, 0xff336699}).isNull(), "zero icon dimension rejected");

#ifndef Q_OS_MACOS
    const QString path = fixtures.path() + QStringLiteral("/ordinary.desktop");
    auto writeFixture = [&](const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
    };
    const QByteArray ordinary("[Desktop Entry]\nType=Application\nName=Safety fixture\nExec=fixture-app\n");
    AppDockDesktop::DesktopFileInfo info;
    check(writeFixture(ordinary) && AppDockDesktop::parseDesktopFile(path, &info) &&
          info.name == QStringLiteral("Safety fixture"), "ordinary desktop entry parses");
    // Intentionally place less specific translations last to verify precedence.
    check(writeFixture(ordinary + "Name[sr_RS@latin]=Regional Latin\nName[sr_RS]=Regional\n"
                       "Name[sr@latin]=Latin\nName[sr]=Serbian\nName[zh_CN]=Chinese\n"
                       "GenericName=Editor\nGenericName[sr_RS]=Regional editor\nGenericName[sr@latin]=Latin editor\n"
                       "Keywords=default-search;\nKeywords[sr@latin]=latin-search;\n"), "localized fixture written");
    auto checkLocale = [&](const QByteArray &locale, const QString &name, const QString &generic,
                           const QString &keyword) {
        qputenv("LC_ALL", locale);
        check(AppDockDesktop::parseDesktopFile(path, &info) && info.name == name &&
              info.genericName == generic && info.keywords.contains(keyword) &&
              info.keywords.contains(QStringLiteral("default-search")), "desktop locale fallback");
    };
    const QByteArray previousLocale = qgetenv("LC_ALL");
    checkLocale("sr_RS.UTF-8@latin", "Regional Latin", "Regional editor", "latin-search");
    checkLocale("sr_ME.UTF-8@latin", "Latin", "Latin editor", "latin-search");
    checkLocale("zh_CN.UTF-8", "Chinese", "Editor", "default-search");
    checkLocale("fr_FR.UTF-8", "Safety fixture", "Editor", "default-search");
    if (previousLocale.isNull()) qunsetenv("LC_ALL");
    else qputenv("LC_ALL", previousLocale);
    check(!AppDockDesktop::parseDesktopFile(path, nullptr), "null output rejected");
    check(writeFixture(ordinary + "Comment=" + QByteArray(17 * 1024, 'a') + '\n') &&
          !AppDockDesktop::parseDesktopFile(path, &info), "oversized line rejected");
    check(writeFixture(QByteArray(256 * 1024 + 1, '#')) &&
          !AppDockDesktop::parseDesktopFile(path, &info), "oversized entry rejected");
    check(writeFixture(ordinary + "Hidden=true\n"), "hidden fixture written");
    bool hidden = false;
    check(!AppDockDesktop::parseDesktopFile(path, &info, &hidden) && hidden,
          "hidden override still suppresses lower priority entries");
    check(writeFixture(ordinary), "ordinary fixture restored");
    AppDockDesktop::setSearchDirsForTest({fixtures.path()});
    check(AppDockDesktop::cachedLinuxDesktopCatalog(true).size() == 1, "bounded catalog admits ordinary entry");
    AppDockDesktop::clearSearchDirsForTest();

    // Verify %c exec field code expansion and Akonadi/KMail notification target resolution.
    QTemporaryDir kmailFixtures(root + QStringLiteral("/dock-kmail-XXXXXX"));
    check(kmailFixtures.isValid(), "kmail fixture directory created");
    if (kmailFixtures.isValid()) {
        auto writeEntry = [&](const QString &fileName, const QByteArray &data) {
            QFile file(kmailFixtures.path() + QLatin1Char('/') + fileName);
            return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
        };
        const QByteArray kmailDesktop(
            "[Desktop Entry]\nType=Application\nName=KMail\nName[zh_TW]=郵件管理 KMail\n"
            "Exec=kmail -qwindowtitle %c %u\nIcon=kmail\n");
        const QByteArray consoleDesktop(
            "[Desktop Entry]\nType=Application\nName=Akonadi Console\nExec=akonadiconsole\nIcon=akonadiconsole\n");
        const QByteArray wizardDesktop(
            "[Desktop Entry]\nType=Application\nName=KMail Import Wizard\nExec=akonadiimportwizard\nIcon=kontact-import-wizard\n");
        check(writeEntry(QStringLiteral("org.kde.akonadiconsole.desktop"), consoleDesktop) &&
                  writeEntry(QStringLiteral("org.kde.akonadiimportwizard.desktop"), wizardDesktop) &&
                  writeEntry(QStringLiteral("org.kde.kmail2.desktop"), kmailDesktop),
              "kmail and akonadi companion fixtures written");

        const QByteArray savedLcAll = qgetenv("LC_ALL");
        qputenv("LC_ALL", "en_US.UTF-8");
        AppDockDesktop::DesktopFileInfo kmailInfo;
        check(AppDockDesktop::parseDesktopFile(kmailFixtures.path() + QStringLiteral("/org.kde.kmail2.desktop"), &kmailInfo) &&
                  kmailInfo.execArgs == QStringList({QStringLiteral("kmail"), QStringLiteral("-qwindowtitle"), QStringLiteral("KMail")}),
              "desktop Exec expands %c instead of leaving a dangling -qwindowtitle flag");
        qputenv("LC_ALL", "zh_TW.UTF-8");
        check(AppDockDesktop::parseDesktopFile(kmailFixtures.path() + QStringLiteral("/org.kde.kmail2.desktop"), &kmailInfo) &&
                  kmailInfo.execArgs == QStringList({QStringLiteral("kmail"), QStringLiteral("-qwindowtitle"), QStringLiteral("郵件管理 KMail")}),
              "desktop Exec preserves localized %c argument boundaries");
        if (savedLcAll.isNull()) qunsetenv("LC_ALL");
        else qputenv("LC_ALL", savedLcAll);

        AppDockDesktop::setSearchDirsForTest({kmailFixtures.path()});
        AppDockModel dock;
        check(dock.resolveDesktopIdForHint(QStringLiteral("New email notify"),
                                           QStringLiteral("org.kde.akonadi_newmailnotifier_agent")) ==
                  QLatin1String("org.kde.kmail2"),
              "akonadi_newmailnotifier_agent notification resolves to org.kde.kmail2 instead of Akonadi Console");
        check(dock.resolveDesktopIdForHint(QStringLiteral("KMail"), QStringLiteral("org.kde.kmail")) ==
                  QLatin1String("org.kde.kmail2"),
              "org.kde.kmail notification resolves to org.kde.kmail2");
        check(dock.resolveDesktopIdForHint(QStringLiteral("Personal Contacts"),
                                           QStringLiteral("org.kde.akonadi_contacts_resource")).isEmpty(),
              "non-KMail Akonadi agent does not fall through to Akonadi Console");

        check(QFile::remove(kmailFixtures.path() + QStringLiteral("/org.kde.kmail2.desktop")),
              "remove org.kde.kmail2 fixture to test missing-app safety");
        AppDockDesktop::refreshLinuxDesktopCatalog(true);
        check(dock.resolveDesktopIdForHint(QStringLiteral("New email notify"),
                                           QStringLiteral("org.kde.akonadi_newmailnotifier_agent")).isEmpty(),
              "missing org.kde.kmail2 does not falsely launch KMail Import Wizard or Akonadi Console");
        AppDockDesktop::clearSearchDirsForTest();
    }
#endif

#ifdef Q_OS_MACOS
    check(AppDockMac::installedApps(0).isEmpty(), "nonpositive limit does not enumerate applications");
    DockAppEntry target;
    target.windowId = QStringLiteral("mac:0:7");
    DesktopActions::Outcome outcome;
    check(AppDockMac::closeWindow(target, &outcome) && !outcome.ok,
          "invalid targeted close is a handled failure");
    check(AppDockMac::closeWindow(target, nullptr), "null outcome does not change close handling");
    DockAppEntry active;
    active.id = active.appKey = QStringLiteral("test.safety.app");
    active.name = QStringLiteral("Safety fixture");
    active.windowId = QStringLiteral("mac:42:7");
    active.active = active.running = true;
    {
        QPointer<AppDockModel> model = new AppDockModel;
        QObject::connect(model, &AppDockModel::activeFullscreenChanged, model, [model] { delete model.data(); });
        model->applyMacWindowSnapshot({active}, true);
        check(!model, "snapshot tolerates deletion during fullscreen signal");
    }
    {
        QPointer<AppDockModel> model = new AppDockModel;
        QObject::connect(model, &AppDockModel::windowActivated, model, [model] { delete model.data(); });
        model->applyMacWindowSnapshot({active}, false);
        check(!model, "snapshot tolerates deletion during activation signal");
    }
    {
        QPointer<AppDockModel> model = new AppDockModel;
        QObject::connect(model, &AppDockModel::windowActivated, model, [model] { delete model.data(); });
        model->handleMacAppActivated(active.appKey, active.name, active.id);
        check(!model, "workspace activation tolerates deletion during signal");
    }
    {
        AppDockModel model;
        int activations = 0;
        QObject::connect(&model, &AppDockModel::windowActivated, &model, [&] { ++activations; });
        model.applyMacWindowSnapshot({active}, false);
        model.applyMacWindowSnapshot({active}, false);
        model.handleMacAppActivated(active.appKey, active.name, active.id);
        check(activations == 1, "unchanged polls and workspace event do not repeat activation");
    }
#endif
    return failures ? 1 : 0;
}
