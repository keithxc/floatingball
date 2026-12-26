#include "systemstatus.h"
#include "systemstatus_process.h"
#include "desktopactions.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusVariant>
#elif defined(Q_OS_WIN)
#include "systemstatus_win_p.h"
#endif

bool SystemStatusMonitor::switchVirtualDesktop(int index, bool *alreadyCurrent, QString *labelOut)
{
    if (alreadyCurrent) *alreadyCurrent = false;
    if (labelOut) labelOut->clear();
#ifdef Q_OS_LINUX
    if (index < 0) return false;
    if (index < m_snapshot.virtualDesktops.size()) {
        const VirtualDesktopInfo &vd = m_snapshot.virtualDesktops[index];
        if (labelOut) *labelOut = vd.name;
        if (vd.current) {
            if (alreadyCurrent) *alreadyCurrent = true;
            return true;
        }
        auto session = QDBusConnection::sessionBus();
        auto msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"),
            QStringLiteral("/VirtualDesktopManager"),
            QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("Set"));
        msg.setArguments({
            QStringLiteral("org.kde.KWin.VirtualDesktopManager"),
            QStringLiteral("current"),
            QVariant::fromValue(QDBusVariant(vd.id))
        });
        session.asyncCall(msg);
        // Optimistically update current highlight immediately for instant visual feedback
        SystemStatusSnapshot next = m_snapshot;
        for (int i = 0; i < next.virtualDesktops.size(); ++i)
            next.virtualDesktops[i].current = (i == index);
        emitIfChanged(next);
        return true;
    }
    // Fallback if desktops list wasn't populated yet: invoke KWin shortcut "Switch to Desktop N"
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"),
        QStringLiteral("/component/kwin"),
        QStringLiteral("org.kde.kglobalaccel.Component"),
        QStringLiteral("invokeShortcut"));
    msg.setArguments({QStringLiteral("Switch to Desktop %1").arg(index + 1)});
    session.asyncCall(msg);
    if (labelOut) *labelOut = QStringLiteral("桌面 %1").arg(index + 1);
    return true;
#else
    Q_UNUSED(index);
    return false;
#endif
}

QString SystemStatusMonitor::toggleBluetooth()
{
#ifdef Q_OS_LINUX
    const QString bt = SystemStatusInternal::statusExecutable(QStringLiteral("bluetoothctl"));
    if (bt.isEmpty()) return QStringLiteral("未找到 bluetoothctl");
    const bool turnOn = !m_snapshot.bluetoothPowered;
    QProcess::startDetached(bt, {QStringLiteral("power"), turnOn ? QStringLiteral("on") : QStringLiteral("off")});
    SystemStatusSnapshot next = m_snapshot;
    next.bluetoothAvailable = true;
    next.bluetoothPowered = turnOn;
    emitIfChanged(next);
    QTimer::singleShot(800, this, [this] { refreshLinuxBluetooth(); });
    return turnOn ? QStringLiteral("✓ 蓝牙已开启") : QStringLiteral("✓ 蓝牙已关闭");
#elif defined(Q_OS_MACOS)
    const QString msg = SystemStatusMac::toggleBluetooth();
    QTimer::singleShot(600, this, [this] { pollSlowMetrics(); });
    return msg;
#elif defined(Q_OS_WIN)
    const QString msg = SystemStatusWin::toggleBluetooth();
    QTimer::singleShot(600, this, [this] { pollSlowMetrics(); });
    return msg;
#else
    return {};
#endif
}

QString SystemStatusMonitor::toggleDoNotDisturb()
{
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"),
        QStringLiteral("/component/plasmashell"),
        QStringLiteral("org.kde.kglobalaccel.Component"),
        QStringLiteral("invokeShortcut"));
    msg.setArguments({QStringLiteral("toggle do not disturb")});
    bus.asyncCall(msg, 400);
    SystemStatusSnapshot next = m_snapshot;
    next.dndEnabled = !next.dndEnabled;
    next.unreadNotifications = 0;
    next.lastNotificationSummary.clear();
    emitIfChanged(next);
    QTimer::singleShot(450, this, [this] { refreshLinuxDnd(); });
    return next.dndEnabled ? QStringLiteral("✓ 已开启勿扰模式") : QStringLiteral("✓ 已关闭勿扰模式");
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::toggleDoNotDisturb();
#elif defined(Q_OS_WIN)
    return SystemStatusWin::toggleDoNotDisturb();
#else
    return {};
#endif
}

QString SystemStatusMonitor::toggleNightLight()
{
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"),
        QStringLiteral("/component/kwin"),
        QStringLiteral("org.kde.kglobalaccel.Component"),
        QStringLiteral("invokeShortcut"));
    msg.setArguments({QStringLiteral("Toggle Night Color")});
    bus.asyncCall(msg, 400);
    SystemStatusSnapshot next = m_snapshot;
    next.nightLightEnabled = !next.nightLightEnabled;
    emitIfChanged(next);
    QTimer::singleShot(450, this, [this] { refreshLinuxNightLight(); });
    return next.nightLightEnabled ? QStringLiteral("✓ 夜间护眼色已切换") : QStringLiteral("✓ 夜间护眼色已切换");
#elif defined(Q_OS_MACOS)
    const QString msg = SystemStatusMac::toggleNightLight();
    QTimer::singleShot(350, this, [this] { pollSlowMetrics(); });
    return msg;
#elif defined(Q_OS_WIN)
    return SystemStatusWin::toggleNightLight();
#else
    return {};
#endif
}

QString SystemStatusMonitor::cyclePowerProfile()
{
#ifdef Q_OS_LINUX
    const QString pp = SystemStatusInternal::statusExecutable(QStringLiteral("powerprofilesctl"));
    if (pp.isEmpty()) return QStringLiteral("未找到 powerprofilesctl");
    QString target = QStringLiteral("balanced");
    QString label = QStringLiteral("平衡模式");
    if (m_snapshot.powerProfile == QLatin1String("power-saver")) {
        target = QStringLiteral("balanced");
        label = QStringLiteral("平衡模式");
    } else if (m_snapshot.powerProfile == QLatin1String("balanced")) {
        target = QStringLiteral("performance");
        label = QStringLiteral("性能模式");
    } else {
        target = QStringLiteral("power-saver");
        label = QStringLiteral("节能模式");
    }
    QProcess::startDetached(pp, {QStringLiteral("set"), target});
    SystemStatusSnapshot next = m_snapshot;
    next.powerProfile = target;
    emitIfChanged(next);
    QTimer::singleShot(450, this, [this] { refreshLinuxPowerProfile(); });
    return QStringLiteral("✓ 电源模式：%1").arg(label);
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::cyclePowerProfile();
#elif defined(Q_OS_WIN)
    SystemStatusSnapshot next = m_snapshot;
    const QString msg = SystemStatusWin::cyclePowerProfile(&next);
    emitIfChanged(next);
    QTimer::singleShot(450, this, [this] { pollSlowMetrics(); });
    return msg;
#else
    return {};
#endif
}

QString SystemStatusMonitor::toggleWifi()
{
#ifdef Q_OS_LINUX
    const QString nm = SystemStatusInternal::statusExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return QStringLiteral("未找到 nmcli");
    bool currentlyEnabled = m_snapshot.networkConnected;
    {
        QProcess probe;
        probe.start(nm, {QStringLiteral("radio"), QStringLiteral("wifi")});
        if (probe.waitForFinished(700) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0) {
            const QString state = QString::fromUtf8(probe.readAllStandardOutput()).trimmed();
            currentlyEnabled = (state.compare(QStringLiteral("enabled"), Qt::CaseInsensitive) == 0);
        }
    }
    const bool turnOn = !currentlyEnabled;
    QProcess::startDetached(nm, {QStringLiteral("radio"), QStringLiteral("wifi"),
                                 turnOn ? QStringLiteral("on") : QStringLiteral("off")});
    QTimer::singleShot(1200, this, [this] { refreshLinuxNetwork(); });
    return turnOn ? QStringLiteral("✓ 正在开启 Wi-Fi") : QStringLiteral("✓ 已关闭 Wi-Fi");
#elif defined(Q_OS_MACOS)
    const QString msg = SystemStatusMac::toggleWifi();
    QTimer::singleShot(1000, this, [this] { pollSlowMetrics(); });
    return msg;
#elif defined(Q_OS_WIN)
    const QString msg = SystemStatusWin::toggleWifiRadio();
    QTimer::singleShot(1000, this, [this] { pollSlowMetrics(); });
    return msg;
#else
    return {};
#endif
}

bool SystemStatusMonitor::openKdeModule(const QString &moduleName)
{
#ifdef Q_OS_LINUX
    const QString kcm = SystemStatusInternal::statusExecutable(QStringLiteral("kcmshell6"));
    if (!kcm.isEmpty() && !moduleName.isEmpty())
        return DesktopActions::launchDetachedApp(kcm, {moduleName}, moduleName);
    const QString sys = SystemStatusInternal::statusExecutable(QStringLiteral("systemsettings"));
    if (!sys.isEmpty())
        return DesktopActions::launchDetachedApp(sys, {}, QStringLiteral("systemsettings"));
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::openSystemSettings(moduleName);
#elif defined(Q_OS_WIN)
    return SystemStatusWin::openSettingsModule(moduleName);
#else
    Q_UNUSED(moduleName);
#endif
    return false;
}

bool SystemStatusMonitor::openAppLauncher()
{
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"),
        QStringLiteral("/component/plasmashell"),
        QStringLiteral("org.kde.kglobalaccel.Component"),
        QStringLiteral("invokeShortcut"));
    msg.setArguments({QStringLiteral("activate application launcher")});
    bus.asyncCall(msg, 500);
    return true;
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::openSpotlight();
#elif defined(Q_OS_WIN)
    return SystemStatusWin::openAppLauncher();
#else
    return false;
#endif
}

bool SystemStatusMonitor::openKRunner()
{
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.krunner"),
        QStringLiteral("/App"),
        QStringLiteral("org.kde.krunner.App"),
        QStringLiteral("display"));
    bus.asyncCall(msg, 500);
    return true;
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::openSpotlight();
#elif defined(Q_OS_WIN)
    return SystemStatusWin::openSearch();
#else
    return false;
#endif
}

bool SystemStatusMonitor::lockScreen()
{
#ifdef Q_OS_LINUX
    const QString lc = SystemStatusInternal::statusExecutable(QStringLiteral("loginctl"));
    if (!lc.isEmpty()) return QProcess::startDetached(lc, {QStringLiteral("lock-session")});
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.ScreenSaver"),
        QStringLiteral("/ScreenSaver"),
        QStringLiteral("org.freedesktop.ScreenSaver"),
        QStringLiteral("Lock"));
    bus.asyncCall(msg, 400);
    return true;
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::lockScreen();
#elif defined(Q_OS_WIN)
    return SystemStatusWin::lockScreen();
#else
    return false;
#endif
}

bool SystemStatusMonitor::openPowerMenu()
{
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.LogoutPrompt"),
        QStringLiteral("/LogoutPrompt"),
        QStringLiteral("org.kde.LogoutPrompt"),
        QStringLiteral("promptAll"));
    bus.asyncCall(msg, 500);
    return true;
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::openPowerMenu();
#elif defined(Q_OS_WIN)
    return SystemStatusWin::openPowerMenu();
#else
    return false;
#endif
}
