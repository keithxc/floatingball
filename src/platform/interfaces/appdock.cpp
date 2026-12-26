#include "appcatalog_backend.h"
#include "appdock.h"
#include "appdock_desktop_p.h"
#include "appdock_icons_p.h"
#include "appdock_mac_p.h"
#include "appdock_targets_p.h"
#include "systemstatus.h"

#include <QCollator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#ifdef Q_OS_WIN
#include "appdock_win_p.h"
#include "windowsnative.h"
#include <QAtomicInt>
#include <QFileSystemWatcher>
#include <memory>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace AppDockInternal {
QString normalizeTarget(const QString &target)
{
    QString clean = target.trimmed();
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
        clean.chop(1);
    return clean;
}
} // namespace AppDockInternal

using AppDockInternal::normalizeTarget;
#ifndef Q_OS_MACOS
using AppDockDesktop::defaultLinuxPinnedDesktops;
using AppDockIcons::ensureLinuxIconThemeConfigured;
#endif

#ifdef Q_OS_WIN
struct AppDockModel::WindowsFullscreenPoll {
    QAtomicInt complete{0};
    bool fullscreen = false; // Published by complete.storeRelease().
    quint64 generation = 0;

    static void CALLBACK query(PTP_CALLBACK_INSTANCE, void *context)
    {
        // Own the callback context independently of the model and Qt's event
        // loop, even if the native query outlives the model or application.
        const std::unique_ptr<QSharedPointer<WindowsFullscreenPoll>> result(
            static_cast<QSharedPointer<WindowsFullscreenPoll> *>(context));
        (*result)->fullscreen = WindowsNative::foregroundFullscreen(
            WindowsNative::queryForegroundFullscreen());
        (*result)->complete.storeRelease(1);
    }
};
#endif

AppDockModel::AppDockModel(QObject *parent) : QObject(parent)
{
    loadPinned();
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        m_macObservers = AppDockMac::installWorkspaceObservers(this);
    }
#elif defined(Q_OS_WIN)
    if (QGuiApplication::platformName() == QStringLiteral("windows")) {
        auto *timer = new QTimer(this);
        timer->setInterval(650);
        connect(timer, &QTimer::timeout, this, [this] {
            pollWindowsFullscreen();
            pollWindowsOpenList();
        });
        timer->start();
        QTimer::singleShot(180, this, [this] { pollWindowsOpenList(); });

        const QStringList watchDirs = AppDockWin::startMenuWatchDirs();
        if (!watchDirs.isEmpty()) {
            m_winStartMenuWatcher = new QFileSystemWatcher(watchDirs, this);
            connect(m_winStartMenuWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
                refreshInstalledCatalog(true);
            });
        }
    }
#elif defined(Q_OS_LINUX)
    if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
        ensureLinuxIconThemeConfigured();
        initDesktopWatcher();
        QPointer<AppDockModel> self(this);
        QTimer::singleShot(180, this, [self] {
            if (self) self->initKWinBridge();
        });
    }
#endif
}

AppDockModel::~AppDockModel()
{
#ifdef Q_OS_MACOS
    if (m_macObservers) {
        AppDockMac::removeWorkspaceObservers(m_macObservers);
        m_macObservers = nullptr;
    }
#elif defined(Q_OS_LINUX)
    teardownKWinBridge();
#endif
}

#ifdef Q_OS_WIN
void AppDockModel::pollWindowsFullscreen()
{
    // All model access stays on its owning thread. Offscreen and synthetic
    // window tests must never query or consume the real desktop's state.
    if (m_hasTestWindows || QGuiApplication::platformName() != QStringLiteral("windows"))
        return;

    if (m_windowsFullscreenPoll) {
        if (!m_windowsFullscreenPoll->complete.loadAcquire()) return;
        const auto completed = m_windowsFullscreenPoll;
        m_windowsFullscreenPoll.clear();
        if (completed->generation == m_windowsFullscreenGeneration &&
            m_activeFullscreen != completed->fullscreen) {
            m_activeFullscreen = completed->fullscreen;
            emit activeFullscreenChanged(m_activeFullscreen);
            return; // A direct signal handler may have deleted this model.
        }
    }

    const auto pending = QSharedPointer<WindowsFullscreenPoll>::create();
    pending->generation = m_windowsFullscreenGeneration;
    m_windowsFullscreenPoll = pending;
    // One outstanding query per model, using the default Windows thread pool.
    // Only a shared result crosses threads; teardown neither waits for a
    // stalled shell call nor involves Qt's global thread pool.
    auto *context = new QSharedPointer<WindowsFullscreenPoll>(pending);
    // On success the callback owns context and may already have deleted it
    // before submission returns. On failure no callback will run.
    if (!TrySubmitThreadpoolCallback(&WindowsFullscreenPoll::query, context, nullptr)) {
        delete context;
        m_windowsFullscreenPoll.clear(); // Retry on the next timer tick.
    }
}

void AppDockModel::pollWindowsOpenList()
{
    if (m_hasTestWindows || QGuiApplication::platformName() != QStringLiteral("windows"))
        return;
    const QList<DockAppEntry> fresh = AppDockWin::queryOpenWindows(m_pinnedTargets);
    bool changed = (fresh.size() != m_winRunningApps.size());
    if (!changed) {
        for (int i = 0; i < fresh.size(); ++i) {
            if (fresh[i].windowId != m_winRunningApps[i].windowId ||
                fresh[i].active != m_winRunningApps[i].active ||
                fresh[i].minimized != m_winRunningApps[i].minimized ||
                fresh[i].caption != m_winRunningApps[i].caption) {
                changed = true;
                break;
            }
        }
    }
    if (changed) {
        m_winRunningApps = fresh;
        emit appsChanged();
    }
}
#endif

void AppDockModel::loadPinned()
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    const bool initialized = s.value("dock/initialized", false).toBool();
    if (initialized) {
        const QStringList raw = s.value("dock/pinnedTargets").toStringList();
        m_pinnedTargets.clear();
        for (const QString &t : raw) {
            const QString norm = normalizeTarget(t);
            if (!norm.isEmpty() && !m_pinnedTargets.contains(norm))
                m_pinnedTargets.append(norm);
        }
        return;
    }
    importFromSystemDock();
}

void AppDockModel::savePinned() const
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue("dock/initialized", true);
    s.setValue("dock/pinnedTargets", m_pinnedTargets);
}

void AppDockModel::setPinnedTargets(const QStringList &targets)
{
    QStringList clean;
    for (const QString &t : targets) {
        const QString norm = normalizeTarget(t);
        if (!norm.isEmpty() && !clean.contains(norm))
            clean.append(norm);
    }
    m_pinnedTargets = clean;
    savePinned();
    emit appsChanged();
}

bool AppDockModel::isPinned(const QString &launchTarget) const
{
    const QString norm = normalizeTarget(launchTarget);
    if (norm.isEmpty()) return false;
    if (m_pinnedTargets.contains(norm)) return true;
    const QString canon = QFileInfo(norm).canonicalFilePath();
    const QString alias = AppCatalogBackend::targetAliasKey(norm);
    for (const QString &t : m_pinnedTargets) {
        if (!canon.isEmpty() && QFileInfo(t).canonicalFilePath() == canon) return true;
        if (!alias.isEmpty() && AppCatalogBackend::targetAliasKey(t) == alias) return true;
    }
    return false;
}

bool AppDockModel::togglePin(const QString &launchTarget)
{
    const QString norm = normalizeTarget(launchTarget);
    if (norm.isEmpty()) return false;
    bool nowPinned = false;
    if (isPinned(norm)) {
        m_pinnedTargets.removeAll(norm);
        const QString canon = QFileInfo(norm).canonicalFilePath();
        const QString alias = AppCatalogBackend::targetAliasKey(norm);
        m_pinnedTargets.removeIf([&](const QString &t) {
            if (!canon.isEmpty() && QFileInfo(t).canonicalFilePath() == canon) return true;
            if (!alias.isEmpty() && AppCatalogBackend::targetAliasKey(t) == alias) return true;
            return false;
        });
        nowPinned = false;
    } else {
        m_pinnedTargets.append(norm);
        nowPinned = true;
    }
    savePinned();
    emit appsChanged();
    return nowPinned;
}

int AppDockModel::importFromSystemDock()
{
    const QStringList imported = AppCatalogBackend::systemDefaultPinnedTargets();
    QStringList clean;
    for (const QString &t : imported) {
        const QString norm = normalizeTarget(t);
        if (!norm.isEmpty() && !clean.contains(norm))
            clean.append(norm);
    }
    m_pinnedTargets = clean;
    savePinned();
    emit appsChanged();
    return m_pinnedTargets.size();
}

QList<DockAppEntry> AppDockModel::openWindows() const
{
    QList<DockAppEntry> raw;
    if (m_hasTestWindows) {
        raw = m_testWindows;
    } else {
#ifdef Q_OS_MACOS
        if (QGuiApplication::platformName() != QStringLiteral("offscreen")) {
            raw = m_macWindowCacheReady ? m_macRunningWindows : AppDockMac::openWindowsFast();
        }
#elif defined(Q_OS_LINUX)
        raw = m_linuxRunningApps;
#elif defined(Q_OS_WIN)
        raw = m_winRunningApps;
#endif
    }

    if (raw.isEmpty()) return raw;

    // Cluster windows by appKey, sort app groups in fixed A->Z / Chinese Pinyin order
    // (preserving per-window creation order inside each app) for cross-restart muscle memory.
    QStringList appOrder;
    QHash<QString, QList<DockAppEntry>> byApp;
    for (const DockAppEntry &src : raw) {
        if (!src.running) continue;
        DockAppEntry e = src;
        if (e.appKey.isEmpty())
            e.appKey = (!e.id.isEmpty() ? e.id : (!e.launchTarget.isEmpty() ? displayNameForTarget(e.launchTarget) : e.name)).toLower();
        if (!e.active && m_notifiedAppKeys.contains(e.appKey)) e.demandsAttention = true;
        if (!byApp.contains(e.appKey)) appOrder.append(e.appKey);
        byApp[e.appKey].append(e);
    }

    QCollator collator(QLocale(QLocale::Chinese, QLocale::China));
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    auto sortNameFor = [&byApp](const QString &key) -> QString {
        const auto it = byApp.constFind(key);
        if (it != byApp.constEnd() && !it->isEmpty()) {
            const QString nm = it->first().name.trimmed();
            if (!nm.isEmpty()) return nm;
        }
        return key;
    };
    std::sort(appOrder.begin(), appOrder.end(), [&](const QString &a, const QString &b) {
        const QString na = sortNameFor(a), nb = sortNameFor(b);
        const int ba = na.isEmpty() ? 2 : (na.at(0).unicode() < 128 ? 0 : 1);
        const int bb = nb.isEmpty() ? 2 : (nb.at(0).unicode() < 128 ? 0 : 1);
        if (ba != bb) return ba < bb;
        const int cmp = collator.compare(na, nb);
        return cmp != 0 ? (cmp < 0) : (a < b);
    });

    QList<DockAppEntry> clustered;
    clustered.reserve(raw.size());
    for (const QString &key : appOrder) clustered.append(byApp.value(key));
    return clustered;
}

void AppDockModel::notifyAppAttention(const QString &appName, const QString &desktopEntry)
{
    auto cleanKey = [](QString s) {
        s = s.trimmed().toLower();
        if (s.endsWith(QLatin1String(".desktop"))) s.chop(8);
        return s;
    };
    const QString canonDe = SystemStatusMonitor::canonicalNotificationDesktopEntry(desktopEntry, appName);
    const QString k1 = cleanKey(canonDe);
    const QString k2 = cleanKey(appName);

    NotificationItem probe;
    probe.appName = appName;
    probe.desktopEntry = canonDe;

    bool matchedAny = false;
    auto tryMatchList = [&](QList<DockAppEntry> &list) {
        for (DockAppEntry &e : list) {
            const QString ek = cleanKey(e.appKey.isEmpty() ? e.id : e.appKey);
            const bool hit = SystemStatusMonitor::notificationMatchesApp(probe, ek, e.name, e.id);
            if (hit && !e.active) {
                e.demandsAttention = true;
                if (!ek.isEmpty()) m_notifiedAppKeys.insert(ek);
                matchedAny = true;
            }
        }
    };

    if (m_hasTestWindows) {
        tryMatchList(m_testWindows);
    }
#ifdef Q_OS_LINUX
    tryMatchList(m_linuxRunningApps);
#elif defined(Q_OS_MACOS)
    tryMatchList(m_macRunningWindows);
#elif defined(Q_OS_WIN)
    tryMatchList(m_winRunningApps);
#endif
    if (!matchedAny) {
        if (!k1.isEmpty()) m_notifiedAppKeys.insert(k1);
        else if (!k2.isEmpty()) m_notifiedAppKeys.insert(k2);
    }
    emit appsChanged();
}

void AppDockModel::clearAttentionForApp(const DockAppEntry &entry)
{
    bool changed = false;
    const QString key = (entry.appKey.isEmpty() ? entry.id : entry.appKey).trimmed().toLower();
    if (!key.isEmpty() && m_notifiedAppKeys.remove(key)) changed = true;

    auto clearInList = [&](QList<DockAppEntry> &list) {
        for (DockAppEntry &e : list) {
            if ((!entry.windowId.isEmpty() && e.windowId == entry.windowId) ||
                (!key.isEmpty() && (e.appKey == key || e.id.toLower() == key))) {
                if (e.demandsAttention) {
                    e.demandsAttention = false;
                    changed = true;
                }
            }
        }
    };
    if (m_hasTestWindows) clearInList(m_testWindows);
#ifdef Q_OS_LINUX
    clearInList(m_linuxRunningApps);
#elif defined(Q_OS_MACOS)
    clearInList(m_macRunningWindows);
#elif defined(Q_OS_WIN)
    clearInList(m_winRunningApps);
#endif
    if (changed) emit appsChanged();
}

void AppDockModel::clearAllAttention()
{
    m_notifiedAppKeys.clear();
    if (m_hasTestWindows) {
        for (DockAppEntry &e : m_testWindows) e.demandsAttention = false;
    }
#ifdef Q_OS_LINUX
    for (DockAppEntry &e : m_linuxRunningApps) e.demandsAttention = false;
#elif defined(Q_OS_MACOS)
    for (DockAppEntry &e : m_macRunningWindows) e.demandsAttention = false;
#elif defined(Q_OS_WIN)
    for (DockAppEntry &e : m_winRunningApps) e.demandsAttention = false;
#endif
    emit appsChanged();
}

void AppDockModel::setOpenWindowsForTest(const QList<DockAppEntry> &windows)
{
#ifdef Q_OS_WIN
    ++m_windowsFullscreenGeneration;
#endif
    m_hasTestWindows = true;
    setProperty("floatingballTestWindowsActive", true);
    m_testWindows = windows;
    for (DockAppEntry &e : m_testWindows) {
        e.running = true;
        if (e.appKey.isEmpty()) e.appKey = (e.id.isEmpty() ? e.name : e.id).toLower();
    }
    emit appsChanged();
}

void AppDockModel::clearOpenWindowsForTest()
{
#ifdef Q_OS_WIN
    ++m_windowsFullscreenGeneration;
#endif
    m_hasTestWindows = false;
    setProperty("floatingballTestWindowsActive", false);
    m_testWindows.clear();
    emit appsChanged();
}

void AppDockModel::setActiveFullscreenForTest(bool fullscreen)
{
    if (m_activeFullscreen == fullscreen) return;
    m_activeFullscreen = fullscreen;
    emit activeFullscreenChanged(fullscreen);
}

QString AppDockModel::displayNameForTarget(const QString &launchTarget)
{
    const QString norm = normalizeTarget(launchTarget);
    QFileInfo fi(norm);
    QString base = fi.completeBaseName();
    if (base.isEmpty()) base = fi.fileName();
    if (base.isEmpty()) base = norm;
    return base;
}
