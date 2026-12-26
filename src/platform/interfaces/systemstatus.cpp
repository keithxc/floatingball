#include "systemstatus.h"
#include "desktopactions.h"
#ifdef Q_OS_WIN
#include "systemstatus_win_p.h"
#endif

#include <QGuiApplication>
#include <QPointer>
#include <QTimer>

namespace {

constexpr int kBrightnessPollIntervalMs = 30000;
constexpr int kBrightnessQueryThrottleMs = 1000;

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
    m_brightnessRefreshTimer = new QTimer(this);
    m_brightnessRefreshTimer->setSingleShot(true);
    m_brightnessRefreshTimer->setInterval(kBrightnessDebounceMs);
    connect(m_brightnessRefreshTimer, &QTimer::timeout, this, &SystemStatusMonitor::queryBrightness);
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
    m_brightnessRefreshTimer->stop();
    m_brightnessRefreshPending = false;
    // Invalidate results without releasing the outstanding query's in-flight slot.
    ++m_brightnessQueryGeneration;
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
    // UI edits count even if the value is unchanged. Query results must never
    // advance this version, or a pre-edit reply could overwrite the UI.
    ++m_brightnessEditVersion;
    if (m_brightnessRefreshPending)
        m_brightnessRefreshTimer->start(kBrightnessDebounceMs);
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
    refreshBrightness();
#ifdef Q_OS_LINUX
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
    SystemStatusSnapshot next = m_snapshot;
    SystemStatusWin::populateSnapshot(&next);
    emitIfChanged(next);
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
#endif
}

void SystemStatusMonitor::refreshBrightness()
{
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    // The shared summary may enumerate DDC displays. The five-second status
    // poll (and explicit refreshes) must not repeatedly sweep those displays.
    if (m_brightnessActiveQuery || m_brightnessRefreshPending ||
        m_brightnessRefreshTimer->isActive()) return;
    if (m_brightnessLastQuery.isValid() &&
        m_brightnessLastQuery.elapsed() < kBrightnessPollIntervalMs) return;
    queryBrightness();
#endif
}

void SystemStatusMonitor::queryBrightness()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    if (m_brightnessActiveQuery) {
        // A debounced signal arrived during a query; drain it after completion.
        m_brightnessRefreshPending = true;
        return;
    }
    const qint64 delay = m_brightnessLastQuery.isValid()
        ? kBrightnessQueryThrottleMs - m_brightnessLastQuery.elapsed() : 0;
    if (delay > 0) {
        m_brightnessRefreshPending = true;
        m_brightnessRefreshTimer->start(int(delay));
        return;
    }

    m_brightnessRefreshTimer->stop();
    m_brightnessRefreshPending = false;
    const quint64 generation = ++m_brightnessQueryGeneration;
    const quint64 editVersion = m_brightnessEditVersion;
    m_brightnessActiveQuery = generation;
    m_brightnessLastQuery.start();
    QPointer<SystemStatusMonitor> self(this);
    // DesktopActions owns primary/first-controllable display selection on all
    // platforms; telemetry must use the same summary as the controls.
    DesktopActions::queryBrightness([self, generation, editVersion](int pct, bool ok) {
        if (!self || self->m_brightnessActiveQuery != generation) return;
        self->m_brightnessActiveQuery = 0;
        if (self->m_brightnessRefreshPending && !self->m_brightnessRefreshTimer->isActive())
            self->m_brightnessRefreshTimer->start(kBrightnessDebounceMs);
        if (generation != self->m_brightnessQueryGeneration ||
            editVersion != self->m_brightnessEditVersion) return;
        SystemStatusSnapshot next = self->m_snapshot;
        next.brightnessAvailable = ok;
        next.brightnessPercent = qBound(0, pct, 100);
        self->emitIfChanged(next);
    });
}
