#pragma once

#include "appdock.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace AppCatalogBackend {

// Raw platform-discovered application record consumed by the shared
// AppDockModel catalog pipeline (pinning, deduplication, and pinned-entry merge).
struct RawCatalogEntry {
    DockAppEntry entry;
    QString canonicalTarget;   // Resolved canonical path when target is on disk
    QString dedupKey;          // Primary duplicate collapse key (e.g. bundleId or name+exec)
    QString secondaryDedupKey; // Optional secondary collapse key (e.g. system alias name)
};

// Refresh platform catalog cache if underlying directories/files changed.
// Returns true only when the discovered catalog fingerprint actually changed.
bool refreshCatalog(bool forceCheck);

// Return platform-discovered installed applications (without pinning applied;
// AppDockModel applies pinning, deduplication, and missing-pinned injection uniformly).
QList<RawCatalogEntry> rawInstalledApps(int maxCount);

// Resolve a pinned launch target that may live outside standard scan directories
// (e.g. /System/Library/CoreServices/Finder.app on macOS or custom .desktop paths on Linux).
std::optional<RawCatalogEntry> resolvePinnedTarget(const QString &launchTarget);

// Default pinned targets imported from the native desktop Dock / taskbar.
QStringList systemDefaultPinnedTargets();

// Stable platform alias key for matching equivalent pinned targets across symlinks
// or relocated bundles (e.g. lowercase CFBundleIdentifier on macOS; empty on Linux).
QString targetAliasKey(const QString &launchTarget);

} // namespace AppCatalogBackend
