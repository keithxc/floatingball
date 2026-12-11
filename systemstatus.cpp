#include "systemstatus.h"
#include "desktopactions.h"

#include <QGuiApplication>
#include <QPointer>
#include <QTimer>

namespace {

bool snapshotsEqual(const SystemStatusSnapshot &a, const SystemStatusSnapshot &b)
{
    return a.brightnessAvailable == b.brightnessAvailable && a.brightnessPercent == b.brightnessPercent &&
           a.volumeAvailable == b.volumeAvailable && a.volumePercent == b.volumePercent && a.volumeMuted == b.volumeMuted &&
           a.batteryPresent == b.batteryPresent && a.batteryPercent == b.batteryPercent && a.batteryPluggedIn == b.batteryPluggedIn &&
           a.cpuAvailable == b.cpuAvailable && a.cpuPercent == b.cpuPercent &&
           a.memoryAvailable == b.memoryAvailable && a.memoryPercent == b.memoryPercent &&
           qRound(a.memoryUsedGiB * 10.0) == qRound(b.memoryUsedGiB * 10.0) &&
           a.diskAvailable == b.diskAvailable && a.diskPercent == b.diskPercent &&
           a.networkConnected == b.networkConnected && a.signalQuality == b.signalQuality && a.networkText == b.networkText &&
           a.inputPresent == b.inputPresent && a.inputLabel == b.inputLabel &&
           a.micActive == b.micActive && a.micUsers == b.micUsers &&
           a.cameraActive == b.cameraActive && a.cameraUsers == b.cameraUsers &&
           a.unreadNotifications == b.unreadNotifications && a.trayNeedsAttention == b.trayNeedsAttention &&
           a.lastNotificationSummary == b.lastNotificationSummary && a.virtualDesktops == b.virtualDesktops &&
           a.bluetoothAvailable == b.bluetoothAvailable && a.bluetoothPowered == b.bluetoothPowered &&
           a.dndEnabled == b.dndEnabled && a.nightLightEnabled == b.nightLightEnabled &&
           a.powerProfile == b.powerProfile;
}

} // namespace

SystemStatusMonitor::SystemStatusMonitor(QObject *parent) : QObject(parent)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(5000);
    connect(m_pollTimer, &QTimer::timeout, this, &SystemStatusMonitor::pollSlowMetrics);
    m_telemetryTimer = new QTimer(this);
    m_telemetryTimer->setInterval(2500);
    connect(m_telemetryTimer, &QTimer::timeout, this, &SystemStatusMonitor::refreshTelemetry);
#ifdef Q_OS_LINUX
    m_imeFastTimer = new QTimer(this);
    m_imeFastTimer->setInterval(550);
    connect(m_imeFastTimer, &QTimer::timeout, this, &SystemStatusMonitor::refreshLinuxInputMethod);
    m_imeKeySyncTimer = new QTimer(this);
    m_imeKeySyncTimer->setSingleShot(true);
    connect(m_imeKeySyncTimer, &QTimer::timeout, this, &SystemStatusMonitor::refreshLinuxInputMethod);
    m_kbdRescanTimer = new QTimer(this);
    m_kbdRescanTimer->setSingleShot(true);
    connect(m_kbdRescanTimer, &QTimer::timeout, this, &SystemStatusMonitor::scanLinuxKeyboardDevices);
#endif
}

SystemStatusMonitor::~SystemStatusMonitor()
{
    stopPlatformWatchers();
}

void SystemStatusMonitor::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    if (m_enabled) {
        startPlatformWatchers();
        QPointer<SystemStatusMonitor> self(this);
        QTimer::singleShot(80, this, [self] {
            if (self && self->m_enabled) self->refreshNow();
        });
    } else {
        stopPlatformWatchers();
    }
}

void SystemStatusMonitor::startPlatformWatchers()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
#ifdef Q_OS_LINUX
    initLinuxDBus();
    startNotificationMonitor();
    startLinuxKeyboardMonitor();
    if (m_imeFastTimer) m_imeFastTimer->start();
#elif defined(Q_OS_MACOS)
    if (!m_macLiveWatchers) m_macLiveWatchers = SystemStatusMac::startLiveWatchers(this);
#endif
    m_pollTimer->start();
    if (m_telemetryTimer) m_telemetryTimer->start();
}

void SystemStatusMonitor::stopPlatformWatchers()
{
    if (m_pollTimer) m_pollTimer->stop();
    if (m_telemetryTimer) m_telemetryTimer->stop();
    if (m_imeFastTimer) m_imeFastTimer->stop();
    if (m_imeKeySyncTimer) m_imeKeySyncTimer->stop();
#ifdef Q_OS_LINUX
    stopLinuxKeyboardMonitor();
    stopNotificationMonitor();
#elif defined(Q_OS_MACOS)
    if (m_macLiveWatchers) {
        SystemStatusMac::stopLiveWatchers(m_macLiveWatchers);
        m_macLiveWatchers = nullptr;
    }
#endif
}

void SystemStatusMonitor::updateAudio(int percent, bool muted, bool available)
{
    SystemStatusSnapshot next = m_snapshot;
    next.volumeAvailable = available;
    next.volumePercent = qBound(0, percent, 100);
    next.volumeMuted = muted;
    emitIfChanged(next);
}

void SystemStatusMonitor::updateBrightness(int percent, bool available)
{
    SystemStatusSnapshot next = m_snapshot;
    next.brightnessAvailable = available;
    next.brightnessPercent = qBound(0, percent, 100);
    emitIfChanged(next);
}

void SystemStatusMonitor::setSnapshotForTest(const SystemStatusSnapshot &snapshot)
{
    emitIfChanged(snapshot);
}

void SystemStatusMonitor::setTrayItemsForTest(const QList<TrayItemInfo> &items)
{
    m_trayItems = items;
    emit trayItemsChanged();
}

void SystemStatusMonitor::emitIfChanged(const SystemStatusSnapshot &next)
{
    if (snapshotsEqual(m_snapshot, next)) return;
    m_snapshot = next;
    emit statusChanged(m_snapshot);
}

void SystemStatusMonitor::refreshNow()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    QPointer<SystemStatusMonitor> self(this);
    DesktopActions::queryVolume([self](int vol, bool muted, bool ok) {
        if (!self) return;
        self->updateAudio(vol, muted, ok);
    });
    pollSlowMetrics();
}

void SystemStatusMonitor::pollSlowMetrics()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    refreshTelemetry();
#ifdef Q_OS_LINUX
    refreshLinuxBrightness();
    refreshLinuxBattery();
    refreshLinuxNetwork();
    refreshLinuxInputMethod();
    refreshLinuxCamera();
    refreshLinuxMic();
    refreshLinuxVirtualDesktops();
    refreshLinuxSniTray();
    refreshLinuxNightLight();
    refreshLinuxDnd();
    refreshLinuxPowerProfile();
    refreshLinuxBluetooth();
#elif defined(Q_OS_WIN)
    // Reopen the current default endpoint on each poll so device switches and
    // disconnects cannot leave stale volume or availability in the control UI.
    QPointer<SystemStatusMonitor> self(this);
    DesktopActions::queryVolume([self](int pct, bool muted, bool ok) {
        if (self) self->updateAudio(pct, muted, ok);
    });
#elif defined(Q_OS_MACOS)
    SystemStatusSnapshot next = m_snapshot;
    SystemStatusMac::populateSnapshot(&next);
    SystemStatusMac::populatePrivacyAndNightShift(&next);
    emitIfChanged(next);
    QPointer<SystemStatusMonitor> self(this);
    DesktopActions::queryVolume([self](int pct, bool muted, bool ok) {
        if (self) self->updateAudio(pct, muted, ok);
    });
    DesktopActions::queryBrightness([self](int pct, bool ok) {
        if (self) self->updateBrightness(pct, ok);
    });
#endif
}
