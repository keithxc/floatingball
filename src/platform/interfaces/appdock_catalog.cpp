#include "appcatalog_backend.h"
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
    const bool changed = AppCatalogBackend::refreshCatalog(force);
#ifdef Q_OS_LINUX
    if (m_desktopWatcher) syncDesktopWatcherPaths();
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
#elif defined(Q_OS_WIN)
        for (const DockAppEntry &e : m_winRunningApps) {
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
#ifdef Q_OS_WIN
            if (!AppDockDesktop::hasTestSearchDirs()) {
                if (auto resolved = AppCatalogBackend::resolvePinnedTarget(norm)) {
                    DockAppEntry e = std::move(resolved->entry);
                    e.pinned = true;
                    result.append(std::move(e));
                    addedTargets.insert(norm);
                    continue;
                }
            }
#endif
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
#ifdef Q_OS_WIN
        if (!AppDockDesktop::hasTestSearchDirs()) {
            const QList<AppCatalogBackend::RawCatalogEntry> all = AppCatalogBackend::rawInstalledApps(maxCount + 16);
            for (const auto &raw : all) {
                if (result.size() >= maxCount) break;
                const QString norm = normalizeTarget(raw.entry.launchTarget);
                if (!norm.isEmpty() && addedTargets.contains(norm)) continue;
                DockAppEntry e = raw.entry;
                e.pinned = false;
                result.append(std::move(e));
                if (!norm.isEmpty()) addedTargets.insert(norm);
            }
            return result;
        }
#endif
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
    QList<DockAppEntry> list;
    if (maxCount <= 0) return list;

    // Shared cross-platform catalog pipeline (macOS, Linux, Windows):
    // 1) Resolve exact, canonical-path, and platform-alias (e.g. macOS bundleId) pinned sets.
    QSet<QString> pinnedNorms;
    QSet<QString> pinnedCanons;
    QSet<QString> pinnedAliases;
    for (const QString &t : m_pinnedTargets) {
        const QString norm = normalizeTarget(t);
        if (norm.isEmpty()) continue;
        pinnedNorms.insert(norm);
        const QString canon = QFileInfo(norm).canonicalFilePath();
        if (!canon.isEmpty()) pinnedCanons.insert(canon);
        const QString alias = AppCatalogBackend::targetAliasKey(norm);
        if (!alias.isEmpty()) pinnedAliases.insert(alias);
    }

    auto matchesPinned = [&](const QString &target, const QString &canon, const QString &id) {
        const QString norm = normalizeTarget(target);
        if (!norm.isEmpty() && pinnedNorms.contains(norm)) return true;
        if (!canon.isEmpty() && pinnedCanons.contains(canon)) return true;
        const QString alias = !id.isEmpty() ? id.trimmed().toLower() : AppCatalogBackend::targetAliasKey(norm);
        return !alias.isEmpty() && pinnedAliases.contains(alias);
    };

    // 2) Deduplicate discovered entries uniformly while always preserving pinned=true.
    QHash<QString, int> seenTargets;
    QHash<QString, int> seenPrimary;
    QHash<QString, int> seenSecondary;

    auto insertEntry = [&](AppCatalogBackend::RawCatalogEntry raw, bool forcePinned) {
        if (raw.entry.name.isEmpty()) return;
        const QString norm = normalizeTarget(raw.entry.launchTarget);
        const QString canon = raw.canonicalTarget.isEmpty()
            ? (norm.isEmpty() ? QString() : QFileInfo(norm).canonicalFilePath())
            : raw.canonicalTarget;
        raw.entry.pinned = forcePinned || matchesPinned(norm, canon, raw.entry.id);

        int existingIdx = -1;
        if (!norm.isEmpty() && seenTargets.contains(norm)) existingIdx = seenTargets.value(norm);
        else if (!canon.isEmpty() && seenTargets.contains(canon)) existingIdx = seenTargets.value(canon);
        else if (!raw.dedupKey.isEmpty() && seenPrimary.contains(raw.dedupKey)) existingIdx = seenPrimary.value(raw.dedupKey);
        else if (!raw.secondaryDedupKey.isEmpty() && seenSecondary.contains(raw.secondaryDedupKey))
            existingIdx = seenSecondary.value(raw.secondaryDedupKey);

        if (existingIdx >= 0) {
            if (raw.entry.pinned && !list[existingIdx].pinned) list[existingIdx] = raw.entry;
            return;
        }
        if (list.size() >= maxCount && !raw.entry.pinned) return;
        const int idx = int(list.size());
        if (!norm.isEmpty()) seenTargets.insert(norm, idx);
        if (!canon.isEmpty()) seenTargets.insert(canon, idx);
        if (!raw.dedupKey.isEmpty()) seenPrimary.insert(raw.dedupKey, idx);
        if (!raw.secondaryDedupKey.isEmpty()) seenSecondary.insert(raw.secondaryDedupKey, idx);
        list.append(std::move(raw.entry));
    };

    const QList<AppCatalogBackend::RawCatalogEntry> discovered = AppCatalogBackend::rawInstalledApps(maxCount + 64);
    for (const AppCatalogBackend::RawCatalogEntry &raw : discovered) insertEntry(raw, false);

    // 3) Include pinned targets that reside outside standard scan dirs (e.g. Finder.app, custom .desktop).
    for (const QString &t : m_pinnedTargets) {
        const QString norm = normalizeTarget(t);
        if (norm.isEmpty()) continue;
        const QString canon = QFileInfo(norm).canonicalFilePath();
        if (seenTargets.contains(norm) || (!canon.isEmpty() && seenTargets.contains(canon))) continue;
        if (auto extra = AppCatalogBackend::resolvePinnedTarget(norm)) {
            insertEntry(std::move(*extra), true);
        }
    }
    while (list.size() > maxCount) {
        int dropIdx = int(list.size()) - 1;
        while (dropIdx >= 0 && list.at(dropIdx).pinned) --dropIdx;
        list.removeAt(dropIdx >= 0 ? dropIdx : int(list.size()) - 1);
    }
    return list;
}
