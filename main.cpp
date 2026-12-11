#include "floatingball.h"
#include "clipboardbubble.h"
#include "clipboardreader.h"
#include "panelbackdrop.h"
#include "quickdeck.h"
#include "singleinstance.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QLocale>
#include <QLoggingCategory>
#include <QTimer>
#include <QTranslator>

int main(int argc, char *argv[])
{
    if (argc > 1 && qstrcmp(argv[1], "--read-clipboard") == 0)
        return ClipboardRead::runHelper(argc, argv);
    // Silence benign QtSvg parse warnings from third-party system icon themes
    // (e.g. Breeze camera-photo/cups/printer SVGs rendered in AppLauncher).
    QLoggingCategory::setFilterRules(QStringLiteral("qt.svg.warning=false"));

    QApplication a(argc, argv);
    ClipboardRead::registerHelper(QCoreApplication::applicationFilePath());
    a.setQuitOnLastWindowClosed(false);
    PanelBackdrop::configureAccessoryApp();
#ifndef Q_OS_MACOS
    // Cocoa reads the layered bundle icon; a Qt pixmap would flatten its variants.
    QIcon appIcon;
    for (int size : {16, 32, 48, 64, 128, 256, 512})
        appIcon.addFile(QStringLiteral(":/icons/floatingball-%1.png").arg(size), QSize(size, size));
    a.setWindowIcon(appIcon);
#endif
#ifdef Q_OS_LINUX
    QGuiApplication::setDesktopFileName(QStringLiteral("floatingball"));
#endif

    QTranslator translator;
    const QStringList uiLanguages = QLocale::system().uiLanguages();
    for (const QString &locale : uiLanguages) {
        const QString baseName = "FloatingBall_" + QLocale(locale).name();
        if (translator.load(":/i18n/" + baseName)) {
            a.installTranslator(&translator);
            break;
        }
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(
        "Touch-first desktop floating ball (2026 Liquid Glass Control Center, App Launcher & Clipboard)");
    parser.addHelpOption();
    QCommandLineOption clipboardOption("show-clipboard", "Open the touch clipboard bubble on launch.");
    QCommandLineOption deckOption("show-deck", "Open the touch quick deck on launch.");
    QCommandLineOption captureOption("capture", "Trigger native OS screenshot on launch.");
    QCommandLineOption recordOption("record", "Trigger native OS screen recording on launch.");
    QCommandLineOption newInstanceOption("new-instance", "Allow running alongside an existing FloatingBall instance.");
    parser.addOptions({clipboardOption, deckOption, captureOption, recordOption, newInstanceOption});
    parser.process(a);

    QByteArray launchCmd = QByteArrayLiteral("show");
    if (parser.isSet(recordOption)) launchCmd = QByteArrayLiteral("record");
    else if (parser.isSet(captureOption)) launchCmd = QByteArrayLiteral("capture");
    else if (parser.isSet(clipboardOption)) launchCmd = QByteArrayLiteral("show-clipboard");
    else if (parser.isSet(deckOption)) launchCmd = QByteArrayLiteral("show-deck");

    const bool singleInstance = !parser.isSet(newInstanceOption) &&
                                qEnvironmentVariableIsEmpty("FLOATINGBALL_ALLOW_MULTI_INSTANCE");
    SingleInstance instance;
    if (singleInstance) {
        const auto result = instance.start(SingleInstance::defaultEndpoint(), launchCmd);
        if (result == SingleInstance::Result::Forwarded) return 0;
        if (result == SingleInstance::Result::Failed) {
            qCritical("Could not establish a private FloatingBall instance or confirm command delivery.");
            return 1;
        }
    }

    FloatingBall w;
    w.show();

    auto dispatchCommand = [&w](const QByteArray &cmd) {
        if (cmd == "record") {
            w.recordScreen();
        } else if (cmd == "capture") {
            w.captureRegion();
        } else if (cmd == "show-clipboard") {
            w.toggleClipboardBubble();
        } else if (cmd == "show-deck") {
            w.toggleQuickDeck();
        } else {
            w.restoreAllScreenBalls();
            w.expandFromEdge();
            w.show();
            w.raise();
        }
    };

    if (singleInstance) instance.receive(&w, dispatchCommand);

    if (launchCmd != "show") {
        QTimer::singleShot(0, &w, [dispatchCommand, launchCmd] { dispatchCommand(launchCmd); });
    }

    return a.exec();
}
