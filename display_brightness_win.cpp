#include "display_brightness.h"
#include "display_brightness_win_p.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <QCoreApplication>
#include <QHash>
#include <QMetaObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThread>
#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace {
using DisplayBrightnessWin::normalizedDevicePath;
struct Target {
    QString path;
    QString name;
    bool builtIn = false;
    bool technologyKnown = false;
};
struct Logical {
    HMONITOR handle = nullptr;
    QString device;
    bool primary = false;
    QList<Target> targets;
};
struct PhysicalMonitors {
    std::vector<PHYSICAL_MONITOR> monitors;
    bool complete = false;
    explicit PhysicalMonitors(HMONITOR logical)
    {
        DWORD count = 0;
        if (!GetNumberOfPhysicalMonitorsFromHMONITOR(logical, &count) || !count || count > 128)
            return;
        monitors.resize(count); // Value initialization also covers partial API failure.
        complete = GetPhysicalMonitorsFromHMONITOR(logical, count, monitors.data()) != FALSE;
    }
    PhysicalMonitors(const PhysicalMonitors &) = delete;
    PhysicalMonitors &operator=(const PhysicalMonitors &) = delete;
    ~PhysicalMonitors()
    {
        if (complete) {
            DestroyPhysicalMonitors(DWORD(monitors.size()), monitors.data());
            return;
        }
        for (const auto &monitor : monitors)
            if (monitor.hPhysicalMonitor) DestroyPhysicalMonitor(monitor.hPhysicalMonitor);
    }
};
QString description(const PHYSICAL_MONITOR &monitor)
{
    constexpr int capacity = int(sizeof(monitor.szPhysicalMonitorDescription) / sizeof(WCHAR));
    int size = 0;
    while (size < capacity && monitor.szPhysicalMonitorDescription[size]) ++size;
    return QString::fromWCharArray(monitor.szPhysicalMonitorDescription, size).trimmed();
}
QHash<QString, QList<Target>> displayConfigTargets()
{
    QHash<QString, QList<Target>> result;
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS
            || pathCount > 256 || modeCount > 1024) return result;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(),
                                         &modeCount, modes.data(), nullptr);
        if (status == ERROR_INSUFFICIENT_BUFFER) continue;
        if (status != ERROR_SUCCESS) return result;
        for (UINT32 i = 0; i < pathCount; ++i) {
            const auto &path = paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof(source);
            source.header.adapterId = path.sourceInfo.adapterId;
            source.header.id = path.sourceInfo.id;
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            target.header.size = sizeof(target);
            target.header.adapterId = path.targetInfo.adapterId;
            target.header.id = path.targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS
                || DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) continue;
            QString devicePath = normalizedDevicePath(QString::fromWCharArray(target.monitorDevicePath));
            if (devicePath.isEmpty()) continue;
            const auto technology = path.targetInfo.outputTechnology;
            bool internal = technology == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL
                || technology == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED
                || technology == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED;
            auto &targets = result[QString::fromWCharArray(source.viewGdiDeviceName).toCaseFolded()];
            bool duplicate = false;
            for (const auto &existing : targets) if (existing.path == devicePath) duplicate = true;
            if (!duplicate) targets.append({devicePath,
                QString::fromWCharArray(target.monitorFriendlyDeviceName).trimmed(), internal, true});
        }
        break;
    }
    return result;
}
BOOL CALLBACK collectLogical(HMONITOR monitor, HDC, LPRECT, LPARAM context)
{
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) return FALSE;
    auto &result = *reinterpret_cast<QList<Logical> *>(context);
    result.append({monitor, QString::fromWCharArray(info.szDevice),
                   (info.dwFlags & MONITORINFOF_PRIMARY) != 0, {}});
    return TRUE;
}
QList<Logical> logicalMonitors()
{
    QList<Logical> result;
    if (!EnumDisplayMonitors(nullptr, nullptr, collectLogical,
                             reinterpret_cast<LPARAM>(&result))) return {};
    const auto config = displayConfigTargets();
    for (auto &logical : result) {
        logical.targets = config.value(logical.device.toCaseFolded());
        if (!logical.targets.isEmpty()) continue;
        for (DWORD index = 0; index < 128; ++index) {
            DISPLAY_DEVICEW device{};
            device.cb = sizeof(device);
            if (!EnumDisplayDevicesW(reinterpret_cast<LPCWSTR>(logical.device.utf16()), index,
                                     &device, EDD_GET_DEVICE_INTERFACE_NAME)) break;
            if (!(device.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
            QString path = normalizedDevicePath(QString::fromWCharArray(device.DeviceID));
            if (!path.isEmpty()) logical.targets.append({path,
                QString::fromWCharArray(device.DeviceString).trimmed(), false});
        }
    }
    return result;
}
QString topologyKey(const QList<Logical> &logicals)
{
    QStringList paths;
    for (const auto &logical : logicals) {
        paths.append(logical.device.toCaseFolded());
        for (const auto &target : logical.targets)
            paths.append(logical.device.toCaseFolded() + QLatin1Char('=') + target.path
                + QLatin1Char('\t') + target.name + QLatin1Char('\t')
                + QString::number(target.builtIn) + QString::number(target.technologyKnown));
    }
    std::sort(paths.begin(), paths.end());
    return paths.join(QLatin1Char('\n'));
}
struct DdcRoute {
    QString path, logical, name, topology;
    int index = -1;
    int count = 0;
    DWORD minimum = 0, maximum = 0;
};
struct Snapshot {
    QList<DisplayBrightnessInfo> entries;
    QHash<QString, DdcRoute> ddc;
    QHash<QString, QString> wmi;
    QSet<QString> readOnlyPaths;
    bool hasUnmappedPhysical = false;
};
QString targetId(const QString &path) { return QStringLiteral("win:device:") + path; }
int mappedTarget(int index, const PhysicalMonitors &physical, const QList<Target> &targets)
{
    if (physical.monitors.size() == 1 && targets.size() == 1) return 0;
    // A physical index is not a DisplayConfig target index (clone/MST may reorder).
    // Only an unambiguous description match authorizes an index on these handles.
    QString name = description(physical.monitors[size_t(index)]);
    if (name.isEmpty()) return -1;
    int physicalMatches = 0;
    for (const auto &monitor : physical.monitors)
        if (description(monitor).compare(name, Qt::CaseInsensitive) == 0) ++physicalMatches;
    if (physicalMatches != 1) return -1;
    int found = -1;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        if (targets[i].name.compare(name, Qt::CaseInsensitive) != 0) continue;
        if (found >= 0) return -1;
        found = int(i);
    }
    return found;
}
void setDdcTarget(const DdcRoute &route, int percent)
{
    const auto logicals = logicalMonitors();
    if (topologyKey(logicals) != route.topology) return;
    const Logical *selected = nullptr;
    int pathMatches = 0;
    for (const auto &logical : logicals) {
        if (logical.device.toCaseFolded() == route.logical) {
            if (selected) return;
            selected = &logical;
        }
        for (const auto &target : logical.targets)
            if (target.path == route.path) ++pathMatches;
    }
    if (!selected || pathMatches != 1) return;
    // Open handles only for this logical display; no DDC reads on its siblings.
    PhysicalMonitors physical(selected->handle);
    if (!physical.complete || int(physical.monitors.size()) != route.count
        || route.index < 0 || route.index >= route.count) return;
    const auto &monitor = physical.monitors[size_t(route.index)];
    int targetIndex = mappedTarget(route.index, physical, selected->targets);
    if (!monitor.hPhysicalMonitor || description(monitor) != route.name || targetIndex < 0
        || selected->targets[targetIndex].path != route.path) return;
    DWORD low = 0, current = 0, high = 0, capabilities = 0, temperatures = 0;
    if (!GetMonitorCapabilities(monitor.hPhysicalMonitor, &capabilities, &temperatures)
        || !(capabilities & MC_CAPS_BRIGHTNESS)
        || !GetMonitorBrightness(monitor.hPhysicalMonitor, &low, &current, &high)
        || low > current || current > high || high <= low
        || low != route.minimum || high != route.maximum) return;
    // DDC can be slow. Reject hotplug that occurred while checking the target.
    if (topologyKey(logicalMonitors()) != route.topology) return;
    DWORD value = low + DWORD((quint64(high - low) * percent + 50) / 100);
    SetMonitorBrightness(monitor.hPhysicalMonitor, value);
}
Snapshot scanDdc(const QList<Logical> &logicals)
{
    Snapshot result;
    const QString topology = topologyKey(logicals);
    QHash<QString, int> pathCounts;
    for (const auto &logical : logicals)
        for (const auto &target : logical.targets) ++pathCounts[target.path];
    for (auto it = pathCounts.cbegin(); it != pathCounts.cend(); ++it)
        if (it.value() != 1) result.readOnlyPaths.insert(it.key());
    for (const auto &logical : logicals) {
        QList<DisplayBrightnessInfo> entries;
        for (qsizetype i = 0; i < logical.targets.size(); ++i) {
            const auto &target = logical.targets[i];
            QString id = targetId(target.path);
            if (pathCounts.value(target.path) != 1)
                id += QStringLiteral(":ambiguous:") + logical.device.toCaseFolded()
                    + QLatin1Char(':') + QString::number(i);
            entries.append({id, target.name.isEmpty() ? logical.device : target.name,
                logical.primary, target.builtIn, -1, false, QStringLiteral("windows-ddc")});
        }
        PhysicalMonitors physical(logical.handle);
        if (physical.complete) {
            QList<DisplayBrightnessInfo> physicalEntries;
            QSet<int> mappedTargets;
            for (size_t index = 0; index < physical.monitors.size(); ++index) {
                const auto &monitor = physical.monitors[index];
                int targetIndex = mappedTarget(int(index), physical, logical.targets);
                QString name = description(monitor);
                DWORD low = 0, current = 0, high = 0, capabilities = 0, temperatures = 0;
                bool read = monitor.hPhysicalMonitor
                    && GetMonitorBrightness(monitor.hPhysicalMonitor, &low, &current, &high)
                    && low <= current && current <= high && high > low;
                bool writable = read && GetMonitorCapabilities(monitor.hPhysicalMonitor,
                    &capabilities, &temperatures) && (capabilities & MC_CAPS_BRIGHTNESS);
                int percent = read ? int((quint64(current - low) * 100 + (high - low) / 2)
                                        / (high - low)) : -1;
                if (targetIndex < 0) {
                    // Keep unmapped physical monitors visible, with no write route.
                    result.hasUnmappedPhysical = true;
                    physicalEntries.append({QStringLiteral("win:unmapped:") + logical.device.toCaseFolded()
                        + QLatin1Char(':') + QString::number(index),
                        name.isEmpty() ? logical.device : name, logical.primary, false,
                        percent, false, QStringLiteral("windows-ddc")});
                    continue;
                }
                mappedTargets.insert(targetIndex);
                const auto &target = logical.targets[targetIndex];
                auto entry = entries[targetIndex];
                entry.percent = percent;
                if (entry.name.isEmpty()) entry.name = name;
                entry.controllable = writable && pathCounts.value(target.path) == 1;
                physicalEntries.append(entry);
                if (!entry.controllable) continue;
                DdcRoute route{target.path, logical.device.toCaseFolded(), name, topology,
                               int(index), int(physical.monitors.size()), low, high};
                result.ddc.insert(entry.id, route);
            }
            // The physical array is the actual count. Do not also list unmatched
            // DisplayConfig targets, or revive them as duplicate WMI entries.
            for (qsizetype i = 0; i < logical.targets.size(); ++i)
                if (!mappedTargets.contains(int(i)))
                    result.readOnlyPaths.insert(logical.targets[i].path);
            entries = std::move(physicalEntries);
        }
        if (entries.isEmpty()) entries.append({QStringLiteral("win:logical:")
            + logical.device.toCaseFolded(), logical.device, logical.primary, false, -1,
            false, QStringLiteral("windows-ddc")});
        result.entries.append(entries);
    }
    return result;
}
Snapshot querySnapshot()
{
    const auto logicals = logicalMonitors();
    Snapshot result = scanDdc(logicals);
    // Skip WMI for known external-only topology. Unknown topology still permits
    // the WMI-only fallback (including remote sessions).
    bool needsWmi = logicals.isEmpty();
    for (const auto &logical : logicals) {
        if (logical.targets.isEmpty()) needsWmi = true;
        for (const auto &target : logical.targets)
            if (target.builtIn || !target.technologyKnown) needsWmi = true;
    }
    if (!needsWmi) return result;
    const auto panels = DisplayBrightnessWin::queryWmiPanels();
    QHash<QString, int> pathCounts;
    for (const auto &panel : panels) ++pathCounts[panel.devicePath];
    for (const auto &panel : panels) {
        if (result.readOnlyPaths.contains(panel.devicePath)) continue;
        QList<int> matches;
        for (qsizetype i = 0; i < result.entries.size(); ++i)
            if (result.entries[i].id == targetId(panel.devicePath)) matches.append(int(i));
        // Without a path we cannot exclude that this is an already listed
        // physical monitor. Prefer the physical count and keep that row read-only.
        if (matches.isEmpty() && result.hasUnmappedPhysical) continue;
        if (matches.size() > 1 || pathCounts.value(panel.devicePath) != 1) {
            if (!matches.isEmpty()) continue;
            QString id = QStringLiteral("win:wmi:") + panel.instance.toCaseFolded();
            bool exists = false;
            for (const auto &entry : result.entries) if (entry.id == id) exists = true;
            if (!exists) result.entries.append({id, panel.instance,
                false, true, panel.percent, false, QStringLiteral("windows-wmi")});
            continue;
        }
        if (matches.isEmpty()) {
            result.entries.append({targetId(panel.devicePath), panel.instance,
                false, true, panel.percent, panel.writable, QStringLiteral("windows-wmi")});
            matches.append(int(result.entries.size() - 1));
        }
        auto &entry = result.entries[matches.first()];
        entry.isBuiltIn = true;
        if (entry.controllable && entry.backend == QStringLiteral("windows-ddc")) continue;
        // Preserve a successful DDC read when WMI cannot read this panel.
        if (panel.percent >= 0) entry.percent = panel.percent;
        entry.controllable = panel.writable;
        entry.backend = QStringLiteral("windows-wmi");
        if (panel.writable) result.wmi.insert(entry.id, panel.instance);
    }
    return result;
}
class WindowsBrightnessBackend final : public DisplayBrightnessBackend {
public:
    WindowsBrightnessBackend()
    {
        worker = new QObject;
        worker->moveToThread(&thread);
        QObject::connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
        thread.setObjectName(QStringLiteral("DisplayBrightnessWindows"));
        thread.start();
    }
    ~WindowsBrightnessBackend() override
    {
        // All native calls and all COM object lifetimes belong to this one thread.
        thread.quit();
        thread.wait();
    }
    void query(std::function<void(QList<DisplayBrightnessInfo>)> callback) override
    {
        QMetaObject::invokeMethod(worker, [this, callback = std::move(callback)]() mutable {
            snapshot = querySnapshot();
            auto entries = snapshot.entries;
            if (auto *app = QCoreApplication::instance())
                QMetaObject::invokeMethod(app, [callback = std::move(callback),
                    entries = std::move(entries)]() mutable {
                    if (callback) callback(std::move(entries));
                }, Qt::QueuedConnection);
        }, Qt::QueuedConnection);
    }
    void set(const QString &id, int percent) override
    {
        QMetaObject::invokeMethod(worker, [this, id, percent = std::clamp(percent, 0, 100)] {
            auto ddc = snapshot.ddc.constFind(id);
            if (ddc != snapshot.ddc.cend()) {
                setDdcTarget(ddc.value(), percent);
            } else {
                auto wmi = snapshot.wmi.constFind(id);
                if (wmi != snapshot.wmi.cend())
                    DisplayBrightnessWin::setWmiPanel(wmi.value(), percent);
            }
        }, Qt::QueuedConnection);
    }
private:
    QThread thread;
    QObject *worker = nullptr;
    Snapshot snapshot; // Accessed exclusively by the worker event loop.
};
} // namespace

DisplayBrightnessBackend &platformDisplayBrightnessBackend()
{
    static WindowsBrightnessBackend backend;
    return backend;
}
