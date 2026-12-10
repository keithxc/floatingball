#include "appdock.h"
#include "appdock_desktop_p.h"
#include "appdock_icons_p.h"
#include "appdock_targets_p.h"
#include "appdock_x11_p.h"
#include "uiicons.h"

#ifdef Q_OS_LINUX
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <utility>

using namespace AppDockDesktop;
using AppDockIcons::resolveLinuxIconOrNull;
using AppDockInternal::normalizeTarget;

void AppDockModel::processKWinWindowPayload(const QString &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    QJsonArray arr;
    bool activeFs = false;
    if (doc.isObject()) {
        const QJsonObject root = doc.object();
        arr = root.value(QStringLiteral("windows")).toArray();
        activeFs = root.value(QStringLiteral("activeFullscreen")).toBool();
    } else if (doc.isArray()) {
        arr = doc.array();
    } else {
        return;
    }

    if (m_activeFullscreen != activeFs) {
        m_activeFullscreen = activeFs;
        emit activeFullscreenChanged(activeFs);
    }

    QSet<QString> pinnedSet;
    for (const QString &t : m_pinnedTargets) pinnedSet.insert(normalizeTarget(t));

#ifdef FLOATINGBALL_XCB
    AppDockX11::WindowIconSession x11Session;
#endif
    auto fetchCachedX11Icon = [&](const QString &winId,
                                  quint32 pid,
                                  int iconRev,
                                  const QString &desktopFile,
                                  const QString &resClass,
                                  const QString &caption) -> QIcon {
        auto it = m_x11WindowIconCache.find(winId);
        const bool cacheValid = (it != m_x11WindowIconCache.end() && it->attempted &&
                                 it->iconRev == iconRev &&
                                 (!it->icon.isNull() || it->caption == caption));
        if (cacheValid) return it->icon;

        QIcon icon;
        if (m_testX11IconProvider) {
            icon = m_testX11IconProvider(pid, desktopFile, resClass, caption);
        }
#ifdef FLOATINGBALL_XCB
        else {
            icon = x11Session.lookupIcon(pid, desktopFile, resClass, caption);
        }
#endif
        CachedX11WindowIcon rec;
        rec.iconRev = iconRev;
        rec.caption = caption;
        rec.icon = icon;
        rec.attempted = true;
        m_x11WindowIconCache.insert(winId, rec);
        return icon;
    };

    QList<DockAppEntry> live;
    QHash<QString, QString> iconSources;
    QSet<QString> seenWinIds;
    QString activatedKey;
    QString activatedName;
    QString activatedDesktop;
    for (const QJsonValue &val : arr) {
        const QJsonObject obj = val.toObject();
        const QString winId = obj.value(QStringLiteral("id")).toString();
        const QString desktopFile = obj.value(QStringLiteral("desktopFile")).toString();
        const QString resClass = obj.value(QStringLiteral("resourceClass")).toString();
        const QString caption = obj.value(QStringLiteral("caption")).toString();
        const quint32 pid = static_cast<quint32>(qMax(0.0, obj.value(QStringLiteral("pid")).toDouble()));
        const int iconRev = obj.value(QStringLiteral("iconRev")).toInt(0);
        const bool active = obj.value(QStringLiteral("active")).toBool();
        const bool minimized = obj.value(QStringLiteral("minimized")).toBool();
        const bool kwinAttention = obj.value(QStringLiteral("demandsAttention")).toBool();
        if (winId.isEmpty()) continue;
        seenWinIds.insert(winId);

        bool exactDesktopMatch = false;
        const DesktopFileInfo *matched = matchDesktopFile(desktopFile, resClass, &exactDesktopMatch);
        DockAppEntry entry;
        entry.windowId = winId;
        entry.caption = caption;
        entry.running = true;
        entry.active = active;
        entry.minimized = minimized;

        QIcon resolvedIcon;
        QString iconSource;
        if (matched) {
            entry.id = matched->id;
            entry.appKey = matched->id.toLower();
            entry.name = matched->name;
            entry.launchTarget = matched->desktopPath;
            entry.pinned = pinnedSet.contains(normalizeTarget(matched->desktopPath));
            if (exactDesktopMatch) {
                resolvedIcon = resolveLinuxIconOrNull(matched->iconName);
                if (!resolvedIcon.isNull()) {
                    iconSource = QStringLiteral("desktop");
                } else {
                    resolvedIcon = fetchCachedX11Icon(winId, pid, iconRev, desktopFile, resClass, caption);
                    if (!resolvedIcon.isNull()) iconSource = QStringLiteral("x11");
                }
            } else {
                // Non-exact/helper desktop match (e.g. VirtualBoxVM / VirtualBox Machine):
                // prefer live X11 _NET_WM_ICON (e.g. per-VM Windows/Linux OS icon) before
                // falling back to the parent app's .desktop icon.
                resolvedIcon = fetchCachedX11Icon(winId, pid, iconRev, desktopFile, resClass, caption);
                if (!resolvedIcon.isNull()) {
                    iconSource = QStringLiteral("x11");
                } else {
                    resolvedIcon = resolveLinuxIconOrNull(matched->iconName);
                    if (!resolvedIcon.isNull()) iconSource = QStringLiteral("desktop-fallback");
                }
            }
        } else {
            entry.id = !desktopFile.isEmpty() ? desktopFile : resClass;
            entry.appKey = (!resClass.isEmpty() ? resClass : entry.id).toLower();
            entry.name = !caption.isEmpty() ? caption : (!resClass.isEmpty() ? resClass : QStringLiteral("窗口"));
            if (entry.name.size() > 26) entry.name = entry.name.left(25) + QStringLiteral("…");
            entry.launchTarget = desktopFile;
            resolvedIcon = fetchCachedX11Icon(winId, pid, iconRev, desktopFile, resClass, caption);
            if (!resolvedIcon.isNull()) {
                iconSource = QStringLiteral("x11");
            } else {
                if (!desktopFile.isEmpty()) resolvedIcon = resolveLinuxIconOrNull(desktopFile);
                if (resolvedIcon.isNull() && !resClass.isEmpty())
                    resolvedIcon = resolveLinuxIconOrNull(resClass.toLower());
                if (!resolvedIcon.isNull()) iconSource = QStringLiteral("theme");
            }
        }
        if (resolvedIcon.isNull()) {
            resolvedIcon = FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
            iconSource = QStringLiteral("fallback");
        }
        entry.icon = resolvedIcon;
        iconSources.insert(winId, iconSource);

        if (active && !entry.appKey.isEmpty()) {
            m_notifiedAppKeys.remove(entry.appKey);
            activatedKey = entry.appKey;
            activatedName = entry.name;
            activatedDesktop = desktopFile.isEmpty() ? entry.id : desktopFile;
        }
        entry.demandsAttention = kwinAttention ||
            (!active && !entry.appKey.isEmpty() && m_notifiedAppKeys.contains(entry.appKey));
        // Keep stable creation order so window angles on the radial fan never jump on focus switches!
        live.append(entry);
    }

    for (auto it = m_x11WindowIconCache.begin(); it != m_x11WindowIconCache.end(); ) {
        if (!seenWinIds.contains(it.key())) it = m_x11WindowIconCache.erase(it);
        else ++it;
    }

    m_linuxRunningApps = live;
    m_linuxWindowIconSources = iconSources;
    if (!activatedKey.isEmpty() || !activatedName.isEmpty()) {
        emit windowActivated(activatedKey, activatedName, activatedDesktop);
    }
    emit appsChanged();
}

void AppDockModel::applyKWinWindowPayloadForTest(const QString &json)
{
    m_hasTestWindows = false;
    processKWinWindowPayload(json);
}

void AppDockModel::setX11WindowIconProviderForTest(X11WindowIconProvider provider)
{
    m_testX11IconProvider = std::move(provider);
    m_x11WindowIconCache.clear();
}

void AppDockModel::clearX11WindowIconProviderForTest()
{
    m_testX11IconProvider = nullptr;
    m_x11WindowIconCache.clear();
}
#endif
