#pragma once

#include <QList>
#include <QStringList>

#ifndef Q_OS_MACOS
namespace AppDockDesktop {
struct DesktopFileInfo {
    QString id;
    QString name;
    QString genericName;
    QString keywords;
    QStringList categories;
    QString execCmd;
    QStringList execArgs;
    QString workingDir;
    QString iconName;
    QString wmClass;
    QString desktopPath;
};

bool parseDesktopFile(const QString &path, DesktopFileInfo *out,
                      bool *explicitlyHiddenOut = nullptr);
QStringList linuxDesktopDirs();
bool refreshLinuxDesktopCatalog(bool forceCheck);
const QList<DesktopFileInfo> &cachedLinuxDesktopCatalog(bool forceCheck = false);
const DesktopFileInfo *matchDesktopFile(const QString &desktopFileName,
                                        const QString &resourceClass,
                                        bool *exactMatchOut = nullptr);
QStringList defaultLinuxPinnedDesktops();
void setSearchDirsForTest(const QStringList &dirs);
void clearSearchDirsForTest();
bool hasTestSearchDirs();
}
#endif
