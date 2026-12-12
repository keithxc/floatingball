#include "floatingball.h"
#include "applauncher.h"
#include "clipboardbubble.h"
#include "clipboardreader.h"
#include "keyboardpanelcommand.h"
#include "panelbackdrop.h"
#include "panelkeyboard.h"
#include "quickdeck.h"
#include "release_update_checker.h"
#include "singleinstance.h"
#include "systempopover.h"
#include "uilanguage.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDialog>
#include <QIcon>
#include <QLocale>
#include <QLoggingCategory>
#include <QScopedValueRollback>
#include <QTimer>

namespace {

void revealKeyboardPanel(FloatingBall &ball, KeyboardPanelCommand::Panel requested)
{
    using KeyboardPanelCommand::Panel;
    if (requested == Panel::Settings) {
        ball.showSettings(); // Keep the normal modal settings lifecycle and focus.
        return;
    }
    ball.closeFan(true);
    QWidget *panel = nullptr;
    QWidget *initial = nullptr;
    const QPoint anchor = ball.anchorCenterGlobal().toPoint();
    // Get only the requested surface. The normal FloatingBall entry points
    // prepare hidden panels; non-toggling reveals keep visible panels open.
    switch (requested) {
    case Panel::Deck: {
        auto *deck = ball.quickDeck();
        if (deck->isVisible()) deck->reveal(anchor, false);
        else ball.toggleQuickDeck();
        panel = deck;
        initial = deck->findChild<QWidget *>(QStringLiteral("deckVolumeSlider"));
        break;
    }
    case Panel::Clipboard: {
        auto *clipboard = ball.clipboardBubble();
        if (clipboard->isVisible()) clipboard->reveal(anchor, false);
        else ball.toggleClipboardBubble();
        panel = clipboard;
        initial = clipboard->findChild<QWidget *>(QStringLiteral("clipFilterEdit"));
        break;
    }
    case Panel::ControlCenter: {
        auto *center = ball.systemPopover();
        if (center->isVisible()) center->revealTab(SystemPopover::TabHome, anchor, false);
        else ball.openSystemPopover(SystemPopover::TabHome);
        panel = center;
        break;
    }
    case Panel::Launcher: {
        auto *launcher = ball.appLauncher();
        if (launcher->isVisible()) launcher->reveal(anchor, false);
        else ball.toggleAppLauncher();
        panel = launcher;
        initial = launcher->findChild<QWidget *>(QStringLiteral("searchInput"));
        break;
    }
    default: return;
    }
    PanelKeyboard::begin(panel, initial);
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc > 1 && qstrcmp(argv[1], "--read-clipboard") == 0)
        return ClipboardRead::runHelper(argc, argv);
    // Silence benign QtSvg parse warnings from third-party system icon themes
    // (e.g. Breeze camera-photo/cups/printer SVGs rendered in AppLauncher).
    QLoggingCategory::setFilterRules(QStringLiteral("qt.svg.warning=false"));

    QApplication a(argc, argv);
    // The preferred UI language can differ from the regional/formatting locale.
    // Install before constructing any application controls.
    const QLocale systemLocale = QLocale::system();
    const QStringList uiLanguages = systemLocale.uiLanguages();
    const QLocale uiLocale = uiLanguages.isEmpty() ? systemLocale : QLocale(uiLanguages.first());
    if (!UiLanguage::install(uiLocale))
        qWarning("Could not load the FloatingBall UI translation catalog.");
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

    QCommandLineParser parser;
    parser.setApplicationDescription(
        "Touch-first desktop floating ball (2026 Liquid Glass Control Center, App Launcher & Clipboard)");
    parser.addHelpOption();
    QCommandLineOption clipboardOption("show-clipboard", "Open the touch clipboard bubble on launch.");
    QCommandLineOption deckOption("show-deck", "Open the touch quick deck on launch.");
    QCommandLineOption captureOption("capture", "Trigger native OS screenshot on launch.");
    QCommandLineOption recordOption("record", "Trigger native OS screen recording on launch.");
    QCommandLineOption newInstanceOption("new-instance", "Allow running alongside an existing FloatingBall instance.");
    QCommandLineOption keyboardPanelOption("keyboard-panel",
        "Open and focus a panel for keyboard use: deck, clipboard, control-center, launcher, settings.",
        "panel");
    parser.addOptions({clipboardOption, deckOption, captureOption, recordOption, newInstanceOption,
                       keyboardPanelOption});
    parser.process(a);

    QByteArray launchCmd = QByteArrayLiteral("show");
    if (parser.isSet(keyboardPanelOption)) {
        const auto panels = parser.values(keyboardPanelOption);
        launchCmd = panels.size() == 1 ? KeyboardPanelCommand::commandForName(panels.first()) : QByteArray{};
        if (launchCmd.isEmpty() || !parser.positionalArguments().isEmpty()
            || parser.isSet(recordOption) || parser.isSet(captureOption)
            || parser.isSet(clipboardOption) || parser.isSet(deckOption)) {
            qCritical("Use exactly one --keyboard-panel <deck|clipboard|control-center|launcher|settings> "
                      "without other panel/capture/record commands or positional arguments.");
            return 1;
        }
    } else if (parser.isSet(recordOption)) launchCmd = QByteArrayLiteral("record");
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
    ReleaseUpdateChecker::instance()->startBackgroundChecks();

    // Dispatch keyboard requests after the IPC callback returns, so a modal
    // settings dialog cannot hold up the ACK. While any modal owns focus, keep
    // only the latest requested panel and wait for that modal to finish.
    QByteArray pendingKeyboardCommand;
    bool keyboardDispatching = false;
    QTimer keyboardDispatchTimer;
    keyboardDispatchTimer.setSingleShot(true);
    auto focusExistingSettings = [&w] {
        auto *settings = w.findChild<QDialog *>(QStringLiteral("floatingballSettings"),
                                              Qt::FindDirectChildrenOnly);
        if (!settings || !settings->isVisible()) return false;
        QWidget *target = QApplication::activeModalWidget();
        if (!target) target = settings;
        target->raise();
        target->activateWindow();
        return true;
    };
    QObject::connect(&keyboardDispatchTimer, &QTimer::timeout, &w, [&] {
        using KeyboardPanelCommand::Panel;
        const Panel requested = KeyboardPanelCommand::panelForCommand(pendingKeyboardCommand);
        if (requested == Panel::None) return;
        if (requested == Panel::Settings && focusExistingSettings()) {
            pendingKeyboardCommand.clear();
            return;
        }
        if (keyboardDispatching || QApplication::activeModalWidget()) {
            keyboardDispatchTimer.start(100);
            return;
        }
        // Consume before showSettings() starts its nested event loop. Repeated
        // settings requests focus that dialog instead of opening another later.
        pendingKeyboardCommand.clear();
        const QScopedValueRollback<bool> guard(keyboardDispatching, true);
        revealKeyboardPanel(w, requested);
    });

    auto dispatchCommand = [&](const QByteArray &cmd) {
        if (KeyboardPanelCommand::panelForCommand(cmd) != KeyboardPanelCommand::Panel::None) {
            pendingKeyboardCommand = cmd;
            keyboardDispatchTimer.start(0);
        } else if (cmd == "record") {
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
