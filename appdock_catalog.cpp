#include "appdock.h"
#include "appdock_desktop_p.h"
#include "appdock_icons_p.h"
#include "appdock_mac_p.h"
#include "appdock_targets_p.h"
#include "uiicons.h"

#include <QFileInfo>
#ifdef Q_OS_LINUX
#include <QFileSystemWatcher>
#include <QTimer>
#endif

using AppDockInternal::normalizeTarget;
#ifndef Q_OS_MACOS
using namespace AppDockDesktop;
using AppDockIcons::resolveLinuxIcon;
#endif

#ifdef Q_OS_LINUX
void AppDockModel::initDesktopWatcher()
{
    if (m_desktopWatcher) return;
    m_desktopWatcher = new QFileSystemWatcher(this);
    m_desktopWatchDebounce = new QTimer(this);
    m_desktopWatchDebounce->setSingleShot(true);
    m_desktopWatchDebounce->setInterval(250);
    connect(m_desktopWatchDebounce, &QTimer::timeout, this, [this] {
        refreshInstalledCatalog(true);
    });
    auto schedule = [this] {
        if (m_desktopWatchDebounce) m_desktopWatchDebounce->start();
    };
    connect(m_desktopWatcher, &QFileSystemWatcher::directoryChanged, this, schedule);
    connect(m_desktopWatcher, &QFileSystemWatcher::fileChanged, this, schedule);
    syncDesktopWatcherPaths();
}

void AppDockModel::syncDesktopWatcherPaths()
{
    if (!m_desktopWatcher) return;
    QStringList want;
    for (const QString &dirPath : linuxDesktopDirs()) {
        QFileInfo di(dirPath);
        if (!di.exists() || !di.isDir()) continue;
        // Watch mutable application directories directly; /nix/store dirs are
        // immutable and detected via canonicalFilePath() fingerprinting.
        if (!di.canonicalFilePath().startsWith(QLatin1String("/nix/store/"))) {
            want.append(dirPath);
        }
    }
    const QStringList existing = m_desktopWatcher->directories();
    QStringList toRemove;
    for (const QString &p : existing) {
        if (!want.contains(p)) toRemove.append(p);
    }
    if (!toRemove.isEmpty()) m_desktopWatcher->removePaths(toRemove);
    QStringList toAdd;
    for (const QString &p : want) {
        if (!existing.contains(p)) toAdd.append(p);
    }
    if (!toAdd.isEmpty()) m_desktopWatcher->addPaths(toAdd);
}
#endif

void AppDockModel::setDesktopSearchDirsForTest(const QStringList &dirs)
{
#ifndef Q_OS_MACOS
    AppDockDesktop::setSearchDirsForTest(dirs);
    refreshInstalledCatalog(true);
#else
    Q_UNUSED(dirs);
#endif
}

void AppDockModel::clearDesktopSearchDirsForTest()
{
#ifndef Q_OS_MACOS
    AppDockDesktop::clearSearchDirsForTest();
#endif
}

bool AppDockModel::refreshInstalledCatalog(bool force)
{
#ifdef Q_OS_MACOS
    const bool changed = AppDockMac::refreshInstalledCatalog(force);
#else
    const bool changed = refreshLinuxDesktopCatalog(force);
#ifdef Q_OS_LINUX
    if (m_desktopWatcher) syncDesktopWatcherPaths();
#endif
#endif
    if (changed) {
        emit catalogChanged();
        emit appsChanged();
    }
    return changed;
}

QList<DockAppEntry> AppDockModel::dockApps(int maxCount, bool includeInstalledOverflow,
                                           bool runningFirst) const
{
    QList<DockAppEntry> result;
    if (maxCount <= 0) return result;

#ifdef Q_OS_MACOS
    const QList<DockAppEntry> running = AppDockMac::runningApps();
    QHash<QString, DockAppEntry> runningByPath;
    QHash<QString, DockAppEntry> runningById;
    QSet<QString> pinnedSet;
    for (const QString &t : m_pinnedTargets) pinnedSet.insert(normalizeTarget(t));
    for (const DockAppEntry &r : running) {
        const QString norm = normalizeTarget(r.launchTarget);
        if (!norm.isEmpty()) runningByPath.insert(norm, r);
        if (!r.id.isEmpty()) runningById.insert(r.id, r);
    }

    QSet<QString> addedTargets;
    QSet<QString> addedIds;

    auto appendRunningApps = [&]() {
        QList<DockAppEntry> ordered;
        for (const DockAppEntry &r : running) {
            DockAppEntry e = r;
            const QString norm = normalizeTarget(e.launchTarget);
            e.pinned = !norm.isEmpty() && pinnedSet.contains(norm);
            if (e.active) ordered.prepend(e);
            else ordered.append(e);
        }
        for (const DockAppEntry &e : ordered) {
            if (result.size() >= maxCount) return;
            const QString norm = normalizeTarget(e.launchTarget);
            if ((!norm.isEmpty() && addedTargets.contains(norm)) ||
                (!e.id.isEmpty() && addedIds.contains(e.id)))
                continue;
            result.append(e);
            if (!norm.isEmpty()) addedTargets.insert(norm);
            if (!e.id.isEmpty()) addedIds.insert(e.id);
        }
    };

    auto appendPinnedApps = [&]() {
        for (const QString &target : m_pinnedTargets) {
            if (result.size() >= maxCount) return;
            const QString norm = normalizeTarget(target);
            if (norm.isEmpty() || addedTargets.contains(norm)) continue;
            if (runningByPath.contains(norm)) {
                DockAppEntry entry = runningByPath.value(norm);
                entry.pinned = true;
                if (!entry.id.isEmpty() && addedIds.contains(entry.id)) continue;
                result.append(entry);
                addedTargets.insert(norm);
                if (!entry.id.isEmpty()) addedIds.insert(entry.id);
            } else if (QFileInfo::exists(norm)) {
                DockAppEntry entry = AppDockMac::entryForPath(norm, true);
                if (!entry.name.isEmpty()) {
                    if (!entry.id.isEmpty() && addedIds.contains(entry.id)) continue;
                    if (!entry.id.isEmpty() && runningById.contains(entry.id)) {
                        const DockAppEntry live = runningById.value(entry.id);
                        entry.running = true;
                        entry.active = live.active;
                        if (entry.icon.isNull()) entry.icon = live.icon;
                    }
                    result.append(entry);
                    addedTargets.insert(norm);
                    if (!entry.id.isEmpty()) addedIds.insert(entry.id);
                }
            }
        }
    };

    if (runningFirst) {
        appendRunningApps();
        appendPinnedApps();
    } else {
        appendPinnedApps();
        appendRunningApps();
    }

    if (includeInstalledOverflow && result.size() < maxCount) {
        const QList<DockAppEntry> installed = AppDockMac::installedApps(maxCount + 16);
        for (const DockAppEntry &app : installed) {
            if (result.size() >= maxCount) break;
            const QString norm = normalizeTarget(app.launchTarget);
            if ((!norm.isEmpty() && addedTargets.contains(norm)) ||
                (!app.id.isEmpty() && addedIds.contains(app.id)))
                continue;
            result.append(app);
            if (!norm.isEmpty()) addedTargets.insert(norm);
            if (!app.id.isEmpty()) addedIds.insert(app.id);
        }
    }
#else
    QSet<QString> addedTargets;
    QSet<QString> addedWinIds;

    auto appendLiveWindows = [&]() {
#ifdef Q_OS_LINUX
        for (const DockAppEntry &e : m_linuxRunningApps) {
            if (result.size() >= maxCount) return;
            if (!e.windowId.isEmpty() && addedWinIds.contains(e.windowId)) continue;
            result.append(e);
            if (!e.windowId.isEmpty()) addedWinIds.insert(e.windowId);
            const QString norm = normalizeTarget(e.launchTarget);
            if (!norm.isEmpty()) addedTargets.insert(norm);
        }
#endif
    };

    auto appendPinnedDesktops = [&]() {
        for (const QString &target : m_pinnedTargets) {
            if (result.size() >= maxCount) return;
            const QString norm = normalizeTarget(target);
            if (norm.isEmpty() || addedTargets.contains(norm)) continue;
            if (norm.endsWith(QLatin1String(".desktop")) && !QFileInfo::exists(norm)) continue;
            DesktopFileInfo info;
            if (parseDesktopFile(norm, &info)) {
                DockAppEntry e;
                e.id = info.id;
                e.name = info.name;
                e.launchTarget = info.desktopPath;
                e.icon = resolveLinuxIcon(info.iconName);
                e.pinned = true;
                result.append(e);
                addedTargets.insert(norm);
            } else if (!norm.endsWith(QLatin1String(".desktop"))) {
                DockAppEntry e;
                e.id = norm;
                e.name = displayNameForTarget(norm);
                e.launchTarget = norm;
                e.icon = FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
                e.pinned = true;
                result.append(e);
                addedTargets.insert(norm);
            }
        }
    };

    if (runningFirst) {
        appendLiveWindows();
        appendPinnedDesktops();
    } else {
        appendPinnedDesktops();
        appendLiveWindows();
    }

    if (includeInstalledOverflow && result.size() < maxCount) {
        const QList<DesktopFileInfo> &all = cachedLinuxDesktopCatalog();
        for (const DesktopFileInfo &info : all) {
            if (result.size() >= maxCount) break;
            const QString norm = normalizeTarget(info.desktopPath);
            if (addedTargets.contains(norm)) continue;
            DockAppEntry e;
            e.id = info.id;
            e.name = info.name;
            e.launchTarget = info.desktopPath;
            e.icon = resolveLinuxIcon(info.iconName);
            e.pinned = false;
            result.append(e);
            addedTargets.insert(norm);
        }
    }
#endif

    return result;
}

QList<DockAppEntry> AppDockModel::installedApps(int maxCount) const
{
#ifdef Q_OS_MACOS
    return AppDockMac::installedApps(maxCount);
#else
    QList<DockAppEntry> list;
    QHash<QString, int> seenNameExec;
    const QList<DesktopFileInfo> &all = cachedLinuxDesktopCatalog(true);
    for (const DesktopFileInfo &info : all) {
        DockAppEntry e;
        e.id = info.id;
        e.name = info.name;
        e.genericName = info.genericName;
        e.keywords = info.keywords;
        e.categories = info.categories;
        e.launchTarget = info.desktopPath;
        e.icon = resolveLinuxIcon(info.iconName);
        e.pinned = isPinned(info.desktopPath);

        // Collapse duplicate .desktop aliases pointing at the exact same app & Exec
        // (e.g. md.obsidian.Obsidian.desktop alongside obsidian.desktop), preserving pinned state.
        const QString dupKey = info.name.trimmed().toLower() + QLatin1Char('\0') + info.execCmd.trimmed().toLower();
        const auto existing = seenNameExec.constFind(dupKey);
        if (existing != seenNameExec.cend()) {
            const int idx = existing.value();
            if (e.pinned && !list[idx].pinned) list[idx] = e;
            continue;
        }
        if (list.size() >= maxCount) break;
        seenNameExec.insert(dupKey, list.size());
        list.append(e);
    }
    return list;
#endif
}
