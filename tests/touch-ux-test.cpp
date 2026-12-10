#include "touch-ux-test-support.h"
#include "floatingball.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QMimeData>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>

using TouchUxTest::check;
using TouchUxTest::waitMs;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    check(argc == 2 && QDir::isAbsolutePath(QString::fromLocal8Bit(argv[1])),
          "explicit external touch-ux test directory supplied");
    QDir().mkpath(QString::fromLocal8Bit(argv[1]));
    QTemporaryDir temp(QString::fromLocal8Bit(argv[1]) + "/touch-ux-XXXXXX");
    check(temp.isValid(), "owned temporary touch-ux workspace");

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path() + "/settings");

    // Save & restore clipboard cleanly
    QMimeData *savedClip = nullptr;
    if (const QMimeData *orig = app.clipboard()->mimeData()) {
        savedClip = new QMimeData();
        for (const QString &fmt : orig->formats()) savedClip->setData(fmt, orig->data(fmt));
        if (orig->hasImage()) savedClip->setImageData(orig->imageData());
    }

    FloatingBall ball;
    ball.show();
    app.processEvents();
    waitMs(40);

    QScreen *screen = ball.screen();
    const QRect bounds = screen->availableGeometry();
    check(ball.orbitActions() == FloatingBall::defaultOrbitActions() && ball.orbitActions().size() == 5,
          "default inner ring provides the 5 fixed system control actions");
    check(!ball.autoHideEnabled() && ball.statusOrbMode() && ball.autoTuckFullscreen(),
          "default keeps primary circular 24H clock ball always visible and enables fullscreen capsule morph");

    // Isolate deterministic test window list (start with 0 open windows)
    ball.dockModel()->setOpenWindowsForTest({});
    app.processEvents();

    // Configure explicit 5-slot layout for predictable flick-selection assertions across Linux & macOS
    check(ball.setOrbitActions({"back", "overview", "crosshair", "clipboard", "deck"}),
          "explicit 5-slot action set applied for flick workflow check");

    // Keep the original sequence: later suites depend on earlier ball/model state.
    TouchUxTest::runGestureSuite(app, ball, bounds, argv);
    TouchUxTest::runPanelSuite(app, ball, bounds);
    TouchUxTest::runWindowRingSuite(app, ball, bounds, argv);
    TouchUxTest::runStatusReplicaSuite(app, ball, screen, bounds, argv);
    TouchUxTest::runDrillDownSuite(app, ball, bounds, temp, argv);
    TouchUxTest::runNotificationSuite(app, ball, argv);
#ifdef Q_OS_LINUX
    TouchUxTest::runLinuxIntegrationSuite(ball, temp);
#endif

    // Restore original clipboard
    if (savedClip) app.clipboard()->setMimeData(savedClip);
    else app.clipboard()->clear();

    return 0;
}
