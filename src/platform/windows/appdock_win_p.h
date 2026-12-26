#pragma once

#include "appcatalog_backend.h"
#include "appdock.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

#ifdef Q_OS_WIN
namespace AppDockWin {

QList<DockAppEntry> queryOpenWindows(const QStringList &pinnedTargets);
bool activateWindowById(const QString &windowId, bool allowMinimizeIfActive, DesktopActions::Outcome *out);
bool closeWindowById(const QString &windowId, DesktopActions::Outcome *out);
DesktopActions::Outcome launchTarget(const QString &launchTarget, const QString &displayName);
DesktopActions::Outcome minimizeAllWindows();

// Native Windows installed application catalog (Start Menu .lnk + shell:AppsFolder UWP/MSIX).
bool refreshCatalog(bool forceCheck);
QList<AppCatalogBackend::RawCatalogEntry> rawInstalledApps(int maxCount);
std::optional<AppCatalogBackend::RawCatalogEntry> resolvePinnedTarget(const QString &launchTarget);
QStringList systemDefaultPinnedTargets();
QStringList startMenuWatchDirs();

} // namespace AppDockWin
#endif
