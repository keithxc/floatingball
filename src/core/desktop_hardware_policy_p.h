#pragma once

#include <QCoreApplication>
#include <QGuiApplication>

namespace DesktopActions::Detail {
inline bool isHardwareTestMode()
{
    if (qgetenv("FLOATINGBALL_TEST_NO_HARDWARE") == "1") return true;
    // A GUI application's actual platform wins over the environment. Core-only
    // tests have no platform plugin, so use their requested platform instead.
    const auto platform = qobject_cast<QGuiApplication *>(QCoreApplication::instance())
        ? QGuiApplication::platformName().toLower()
        : QString::fromLocal8Bit(qgetenv("QT_QPA_PLATFORM")).toLower();
    return platform == QLatin1String("offscreen") || platform == QLatin1String("minimal");
}
} // namespace DesktopActions::Detail
