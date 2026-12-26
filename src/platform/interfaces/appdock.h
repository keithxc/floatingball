#pragma once

#include "desktopactions.h"
#include <QHash>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>
#ifdef Q_OS_WIN
#include <QSharedPointer>
#endif

class QFileSystemWatcher;
class QTimer;

struct DockAppEntry {
    QString id;
    QString appKey;       // Normalized app identifier for stable same-app window clustering
    QString name;
    QString caption;      // Live window title (e.g. "nvim floatingball.cpp")
    QString genericName;
    QString keywords;
    QStringList categories;
    QString launchTarget; // macOS .app path or Linux .desktop path / command
    QString windowId;     // Linux KWin internalId for live window switching/closing
    QIcon icon;
    bool running = false;
    bool active = false;
    bool minimized = false;
    bool demandsAttention = false;
    bool pinned = false;
};

// Native Dock & Live Window provider for FloatingBall's multi-ring outer orbits.
class AppDockModel : public QObject {
    Q_OBJECT
public:
    explicit AppDockModel(QObject *parent = nullptr);
    ~AppDockModel() override;

    // Pure currently open windows, stably clustered by application so spatial
    // bearing angles remain predictable across focus changes.
    QList<DockAppEntry> openWindows() const;
    bool activeWindowFullscreen() const { return m_activeFullscreen; }

    // Merged Dock list: when runningFirst is true, currently open/running apps
    // come first (active app at the front), followed by pinned apps not yet
    // running, and optionally installed apps for extra outer rings.
    QList<DockAppEntry> dockApps(int maxCount = 80, bool includeInstalledOverflow = true,
                                 bool runningFirst = true) const;
    QList<DockAppEntry> installedApps(int maxCount = 120) const;
    bool refreshInstalledCatalog(bool force = true);

    QStringList pinnedTargets() const { return m_pinnedTargets; }
    void setPinnedTargets(const QStringList &targets);
    bool isPinned(const QString &launchTarget) const;
    bool togglePin(const QString &launchTarget);
    int importFromSystemDock();

    void notifyAppAttention(const QString &appName, const QString &desktopEntry = QString());
    void clearAttentionForApp(const DockAppEntry &entry);
    void clearAllAttention();

    // Test hooks for deterministic automated verification (0..100 windows, attention, fullscreen)
    void setOpenWindowsForTest(const QList<DockAppEntry> &windows);
    void clearOpenWindowsForTest();
    void setActiveFullscreenForTest(bool fullscreen);
    void setDesktopSearchDirsForTest(const QStringList &dirs);
    void clearDesktopSearchDirsForTest();
    static QIcon decodeNetWmIcon(const QList<quint32> &cardinals);
#ifdef Q_OS_LINUX
    using X11WindowIconProvider = std::function<QIcon(quint32 pid,
                                                      const QString &desktopFile,
                                                      const QString &resourceClass,
                                                      const QString &caption)>;
    void applyKWinWindowPayloadForTest(const QString &json);
    void setX11WindowIconProviderForTest(X11WindowIconProvider provider);
    void clearX11WindowIconProviderForTest();
    static QString buildKWinWindowSwitchScript(const QString &windowId, bool allowMinimizeIfTopmost);
#endif

#ifdef Q_OS_MACOS
    void applyMacWindowSnapshot(const QList<DockAppEntry> &windows, bool activeFullscreen);
    void handleMacAppActivated(const QString &appKey, const QString &appName, const QString &bundleId);
#endif

    DesktopActions::Outcome activateOrLaunch(const DockAppEntry &entry) const;
    DesktopActions::Outcome toggleOrActivate(const DockAppEntry &entry) const;
    bool activateOrLaunchByHint(const QString &appName,
                                const QString &desktopEntry,
                                DesktopActions::Outcome *out = nullptr) const;
#ifndef Q_OS_MACOS
    QString resolveDesktopIdForHint(const QString &appName,
                                    const QString &desktopEntry) const;
#endif
    DesktopActions::Outcome minimizeAllWindows() const;
    DesktopActions::Outcome launchFresh(const DockAppEntry &entry) const;
    DesktopActions::Outcome quitApp(const DockAppEntry &entry);

    static QString displayNameForTarget(const QString &launchTarget);

signals:
    void appsChanged();
    void catalogChanged();
    void activeFullscreenChanged(bool fullscreen);
    void windowActivated(const QString &appKey, const QString &appName, const QString &desktopEntry);

private:
    void loadPinned();
    void savePinned() const;

    QStringList m_pinnedTargets;
    QSet<QString> m_notifiedAppKeys;
    bool m_activeFullscreen = false;
    bool m_hasTestWindows = false;
    QList<DockAppEntry> m_testWindows;
#ifdef Q_OS_MACOS
    void *m_macObservers = nullptr;
    QList<DockAppEntry> m_macRunningWindows;
    bool m_macWindowCacheReady = false;
    QString m_macLastActivatedKey;
#elif defined(Q_OS_WIN)
    struct WindowsFullscreenPoll;
    void pollWindowsFullscreen();
    void pollWindowsOpenList();
    QSharedPointer<WindowsFullscreenPoll> m_windowsFullscreenPoll;
    quint64 m_windowsFullscreenGeneration = 0;
    QList<DockAppEntry> m_winRunningApps;
    QFileSystemWatcher *m_winStartMenuWatcher = nullptr;
#elif defined(Q_OS_LINUX)
    struct CachedX11WindowIcon {
        int iconRev = -1;
        QString caption;
        QIcon icon;
        bool attempted = false;
    };
    void initKWinBridge();
    void teardownKWinBridge();
    void processKWinWindowPayload(const QString &json);
    void initDesktopWatcher();
    void syncDesktopWatcherPaths();
    QList<DockAppEntry> m_linuxRunningApps;
    QHash<QString, QString> m_linuxWindowIconSources;
    QHash<QString, CachedX11WindowIcon> m_x11WindowIconCache;
    X11WindowIconProvider m_testX11IconProvider;
    QObject *m_kwinAdaptor = nullptr;
    QFileSystemWatcher *m_desktopWatcher = nullptr;
    QTimer *m_desktopWatchDebounce = nullptr;
#endif
};
