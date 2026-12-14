#pragma once

#include "appdock.h"

#ifdef Q_OS_MACOS
namespace AppDockMac {
QList<DockAppEntry> runningApps();
QList<DockAppEntry> openWindowsFast();
QStringList systemDockPinnedPaths();
QList<DockAppEntry> installedApps(int maxCount);
bool refreshInstalledCatalog(bool force);
QString bundleIdForPath(const QString &appPath);
DockAppEntry entryForPath(const QString &appPath, bool pinned);
DesktopActions::Outcome activateOrLaunch(const DockAppEntry &entry);
DesktopActions::Outcome toggleOrActivate(const DockAppEntry &entry);
DesktopActions::Outcome minimizeAllWindows();
DesktopActions::Outcome quitApp(const DockAppEntry &entry);
bool activateWindow(const DockAppEntry &entry, DesktopActions::Outcome *out);
bool minimizeWindow(const DockAppEntry &entry, DesktopActions::Outcome *out);
bool closeWindow(const DockAppEntry &entry, DesktopActions::Outcome *out);
bool launchByBundleId(const QString &bundleId, DesktopActions::Outcome *out);
void *installWorkspaceObservers(AppDockModel *model);
void removeWorkspaceObservers(void *token);
} // namespace AppDockMac
#endif
