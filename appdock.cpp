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

AppDockModel::AppDockModel(QObject *parent) : QObject(parent)
{
    loadPinned();
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        m_macObservers = AppDockMac::installWorkspaceObservers(this);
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
    return m_pinnedTargets.contains(normalizeTarget(launchTarget));
}

bool AppDockModel::togglePin(const QString &launchTarget)
{
    const QString norm = normalizeTarget(launchTarget);
    if (norm.isEmpty()) return false;
    bool nowPinned = false;
    if (m_pinnedTargets.contains(norm)) {
        m_pinnedTargets.removeAll(norm);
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
    QStringList imported;
#ifdef Q_OS_MACOS
    imported = AppDockMac::systemDockPinnedPaths();
#else
    imported = defaultLinuxPinnedDesktops();
#endif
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
    const QString k1 = cleanKey(desktopEntry);
    const QString k2 = cleanKey(appName);

    NotificationItem probe;
    probe.appName = appName;
    probe.desktopEntry = desktopEntry;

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
#endif
    emit appsChanged();
}

void AppDockModel::setOpenWindowsForTest(const QList<DockAppEntry> &windows)
{
    m_hasTestWindows = true;
    m_testWindows = windows;
    for (DockAppEntry &e : m_testWindows) {
        e.running = true;
        if (e.appKey.isEmpty()) e.appKey = (e.id.isEmpty() ? e.name : e.id).toLower();
    }
    emit appsChanged();
}

void AppDockModel::clearOpenWindowsForTest()
{
    m_hasTestWindows = false;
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
