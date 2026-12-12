#pragma once

#include <QtGlobal>

class QApplication;
class QRect;
class QScreen;
class QTemporaryDir;
class FloatingBall;

namespace TouchUxTest {
void check(bool ok, const char *msg);
void waitMs(int ms);

// These suites share the runner's objects and must execute in their original order.
void runGestureSuite(QApplication &app, FloatingBall &ball, const QRect &bounds, char **argv);
void runPanelSuite(QApplication &app, FloatingBall &ball, const QRect &bounds);
void runWindowRingSuite(QApplication &app, FloatingBall &ball, const QRect &bounds, char **argv);
void runStatusReplicaSuite(QApplication &app, FloatingBall &ball, QScreen *screen,
                           const QRect &bounds, char **argv);
void runDrillDownSuite(QApplication &app, FloatingBall &ball, const QRect &bounds,
                      const QTemporaryDir &temp, char **argv);
void runNotificationSuite(QApplication &app, FloatingBall &ball, char **argv);
#ifdef Q_OS_LINUX
void runLinuxIntegrationSuite(FloatingBall &ball, const QTemporaryDir &temp);
#endif
} // namespace TouchUxTest
