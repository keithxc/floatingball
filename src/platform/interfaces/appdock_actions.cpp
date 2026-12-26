#include "appdock.h"
#include "appdock_desktop_p.h"
#include "appdock_kwin_p.h"
#include "appdock_mac_p.h"
#ifdef Q_OS_WIN
#include "appdock_win_p.h"
#endif
#include "systemstatus.h"

#include <QProcess>
#include <QStandardPaths>

#ifndef Q_OS_MACOS
using namespace AppDockDesktop;
#endif
#ifdef Q_OS_LINUX
using namespace AppDockKWin;
#endif

DesktopActions::Outcome AppDockModel::launchFresh(const DockAppEntry &entry) const
{
    DockAppEntry fresh = entry;
    fresh.running = false;
    fresh.windowId.clear();
    return activateOrLaunch(fresh);
}

#ifdef Q_OS_LINUX
QString AppDockModel::buildKWinWindowSwitchScript(const QString &windowId, bool allowMinimizeIfTopmost)
{
    const QString safeId = sanitizeKWinId(windowId);
    if (safeId.isEmpty()) return {};
    return QStringLiteral(
        "(function(){"
        "function curDesk(w){"
        "  if(typeof workspace.currentDesktopForScreen==='function'&&w.output){return workspace.currentDesktopForScreen(w.output);}"
        "  return workspace.currentDesktop;"
        "}"
        "function onDesk(w,d){"
        "  if(w.onAllDesktops) return true;"
        "  if(!d||!w.desktops||w.desktops.length===0) return false;"
        "  var did=String(d.id);"
        "  for(var j=0;j<w.desktops.length;++j){if(String(w.desktops[j].id)===did) return true;}"
        "  return false;"
        "}"
        "function isObscured(w,d){"
        "  var stack=workspace.stackingOrder||[];"
        "  var seen=false;"
        "  for(var k=0;k<stack.length;++k){"
        "    var o=stack[k];"
        "    if(o===w){seen=true;continue;}"
        "    if(!seen||!o||o.deleted||o.minimized||o.hidden) continue;"
        "    if(!o.normalWindow||o.skipTaskbar||o.specialWindow) continue;"
        "    if(w.output&&o.output&&o.output!==w.output) continue;"
        "    if(!onDesk(o,d)) continue;"
        "    return true;"
        "  }"
        "  return false;"
        "}"
        "function hasNormalLayerPeer(w,d){"
        "  var all=workspace.windowList();"
        "  for(var k=0;k<all.length;++k){"
        "    var o=all[k];"
        "    if(!o||o===w||o.deleted||o.minimized||o.hidden) continue;"
        "    if(!o.normalWindow||o.skipTaskbar||o.specialWindow) continue;"
        "    if(w.output&&o.output&&o.output!==w.output) continue;"
        "    if(!onDesk(o,d)) continue;"
        "    if(!o.keepBelow&&!o.keepAbove) return true;"
        "  }"
        "  return false;"
        "}"
        "var wins=workspace.windowList();"
        "for(var i=0;i<wins.length;++i){"
        "  var w=wins[i];"
        "  if(w&&String(w.internalId)==='%1'){"
        "    var curD=curDesk(w);"
        "    var onCurD=onDesk(w,curD);"
        "    var obscured=onCurD&&!w.minimized&&isObscured(w,curD);"
        "    if(%2&&w===workspace.activeWindow&&!w.minimized&&onCurD&&!obscured){"
        "      w.minimized=true;"
        "    }else{"
        "      if(!onCurD&&w.desktops&&w.desktops.length>0&&!w.onAllDesktops){"
        "        if(typeof workspace.setCurrentDesktopForScreen==='function'&&w.output){"
        "          workspace.setCurrentDesktopForScreen(w.desktops[0],w.output);"
        "        }else{"
        "          workspace.currentDesktop=w.desktops[0];"
        "        }"
        "      }"
        "      if(w.minimized) w.minimized=false;"
        "      var targetD=curDesk(w);"
        "      if(w.keepBelow&&(isObscured(w,targetD)||hasNormalLayerPeer(w,targetD))){"
        "        w.keepBelow=false;"
        "      }"
        "      if(typeof workspace.raiseWindow==='function'){workspace.raiseWindow(w);}"
        "      workspace.activeWindow=w;"
        "    }"
        "    break;"
        "  }"
        "}"
        "})();")
        .arg(safeId, allowMinimizeIfTopmost ? QStringLiteral("true") : QStringLiteral("false"));
}
#endif

DesktopActions::Outcome AppDockModel::toggleOrActivate(const DockAppEntry &entry) const
{
#ifdef Q_OS_MACOS
    if (entry.running && entry.active && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockMac::minimizeWindow(entry, &out)) return out;
    }
    return AppDockMac::toggleOrActivate(entry);
#elif defined(Q_OS_LINUX)
    if (entry.running) {
        const QString js = buildKWinWindowSwitchScript(entry.windowId, true);
        if (js.isEmpty()) return {false, QStringLiteral("无法识别窗口")};
        if (!runOneShotKWinScript(js)) return {false, QStringLiteral("无法向 KWin 发送请求")};
        return {true, (entry.active ? QStringLiteral("已请求切换 ") : QStringLiteral("已请求切换到 ")) + entry.name};
    }
    return activateOrLaunch(entry);
#elif defined(Q_OS_WIN)
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockWin::activateWindowById(entry.windowId, true, &out)) return out;
    }
    return activateOrLaunch(entry);
#else
    return activateOrLaunch(entry);
#endif
}

DesktopActions::Outcome AppDockModel::minimizeAllWindows() const
{
#ifdef Q_OS_MACOS
    return AppDockMac::minimizeAllWindows();
#elif defined(Q_OS_WIN)
    return AppDockWin::minimizeAllWindows();
#elif defined(Q_OS_LINUX)
    const QString js = QStringLiteral(
        "(function(){"
        "var cur=workspace.currentDesktop;"
        "var wins=workspace.windowList();"
        "for(var i=0;i<wins.length;++i){"
        "  var w=wins[i];"
        "  if(!w||w.desktopWindow||w.dock||w.skipTaskbar||!w.minimizable) continue;"
        "  if(w.onAllDesktops||(w.desktops&&w.desktops.indexOf(cur)>=0)){"
        "    w.minimized=true;"
        "  }"
        "}"
        "})();");
    if (!runOneShotKWinScript(js)) return {false, QStringLiteral("无法向 KWin 发送请求")};
    return {true, QStringLiteral("已请求显示桌面")};
#else
    return DesktopActions::showDesktop();
#endif
}

DesktopActions::Outcome AppDockModel::activateOrLaunch(const DockAppEntry &entry) const
{
#ifdef Q_OS_MACOS
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockMac::activateWindow(entry, &out)) return out;
    }
    return AppDockMac::activateOrLaunch(entry);
#else
#ifdef Q_OS_LINUX
    if (entry.running) {
        const QString js = buildKWinWindowSwitchScript(entry.windowId, false);
        if (js.isEmpty()) return {false, QStringLiteral("无法识别窗口")};
        if (!runOneShotKWinScript(js)) return {false, QStringLiteral("无法向 KWin 发送请求")};
        return {true, QStringLiteral("已请求切换到 ") + entry.name};
    }
#elif defined(Q_OS_WIN)
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockWin::activateWindowById(entry.windowId, false, &out)) return out;
    }
    if (!entry.launchTarget.endsWith(QLatin1String(".desktop"))) {
        return AppDockWin::launchTarget(entry.launchTarget, entry.name);
    }
#endif
    if (entry.launchTarget.endsWith(QLatin1String(".desktop"))) {
        DesktopFileInfo info;
        if (parseDesktopFile(entry.launchTarget, &info)) {
            if (!QStandardPaths::findExecutable(QStringLiteral("gtk-launch")).isEmpty() &&
                DesktopActions::launchDetachedApp(QStringLiteral("gtk-launch"), {info.id}, info.id, info.workingDir)) {
                return {true, QStringLiteral("✓ 已启动 ") + entry.name};
            }
            const QStringList args = !info.execArgs.isEmpty() ? info.execArgs : QProcess::splitCommand(info.execCmd);
            if (!args.isEmpty() &&
                DesktopActions::launchDetachedApp(args.first(), args.mid(1), info.id, info.workingDir)) {
                return {true, QStringLiteral("✓ 已启动 ") + entry.name};
            }
        }
        return {false, QStringLiteral("无法启动 ") + entry.name};
    }
    const QStringList args = QProcess::splitCommand(entry.launchTarget);
    if (!args.isEmpty() && DesktopActions::launchDetachedApp(args.first(), args.mid(1), entry.id))
        return {true, QStringLiteral("✓ 已启动 ") + entry.name};
    return {false, QStringLiteral("无法启动 ") + entry.name};
#endif
}

#ifndef Q_OS_MACOS
namespace {
const DesktopFileInfo *findDesktopInfoForHint(const QString &appName,
                                              const QString &desktopEntry)
{
    const QString canonDe = SystemStatusMonitor::canonicalNotificationDesktopEntry(desktopEntry, appName);
    const bool remappedToKMail = (canonDe == QLatin1String("org.kde.kmail2") &&
        canonDe.compare(desktopEntry.trimmed(), Qt::CaseInsensitive) != 0);
    const QString effectiveAppName = remappedToKMail ? QStringLiteral("KMail") : appName;

    NotificationItem probe;
    probe.appName = effectiveAppName;
    probe.desktopEntry = canonDe;

    bool exactMatch = false;
    const DesktopFileInfo *matched = matchDesktopFile(canonDe, effectiveAppName, &exactMatch);
    if (matched && !canonDe.isEmpty() && !exactMatch) {
        matched = nullptr;
    }
    if (!matched) {
        for (const DesktopFileInfo &info : cachedLinuxDesktopCatalog()) {
            const QString targetDesktop = !info.id.isEmpty() ? info.id : info.wmClass;
            if (SystemStatusMonitor::notificationMatchesApp(probe, info.id, info.name, targetDesktop) ||
                (!info.wmClass.isEmpty() &&
                 SystemStatusMonitor::notificationMatchesApp(probe, info.id, info.name, info.wmClass))) {
                matched = &info;
                break;
            }
        }
    }
    return matched;
}
} // namespace

QString AppDockModel::resolveDesktopIdForHint(const QString &appName,
                                              const QString &desktopEntry) const
{
    const DesktopFileInfo *matched = findDesktopInfoForHint(appName, desktopEntry);
    return matched ? matched->id : QString();
}
#endif

bool AppDockModel::activateOrLaunchByHint(const QString &appName,
                                          const QString &desktopEntry,
                                          DesktopActions::Outcome *out) const
{
    const QString canonDe = SystemStatusMonitor::canonicalNotificationDesktopEntry(desktopEntry, appName);
    const bool remappedToKMail = (canonDe == QLatin1String("org.kde.kmail2") &&
        canonDe.compare(desktopEntry.trimmed(), Qt::CaseInsensitive) != 0);
    const QString effectiveAppName = remappedToKMail ? QStringLiteral("KMail") : appName;

    NotificationItem probe;
    probe.appName = effectiveAppName;
    probe.desktopEntry = canonDe;

    // 1. Prefer activating an already open window matching this notification's app
    const QList<DockAppEntry> open = openWindows();
    for (const DockAppEntry &w : open) {
        if (SystemStatusMonitor::notificationMatchesApp(probe, w.appKey, w.name, w.id)) {
            const auto res = activateOrLaunch(w);
            if (out) *out = res;
            return true;
        }
    }

#ifndef Q_OS_MACOS
    // 2. Otherwise try matching an installed .desktop entry
    if (const DesktopFileInfo *matched = findDesktopInfoForHint(effectiveAppName, canonDe)) {
        DockAppEntry e;
        e.id = matched->id;
        e.name = matched->name;
        e.launchTarget = matched->desktopPath;
        const auto res = activateOrLaunch(e);
        if (out) *out = res;
        return res.ok;
    }
#else
    if (!canonDe.isEmpty() && AppDockMac::launchByBundleId(canonDe, out)) {
        return true;
    }
    const QList<DockAppEntry> inst = installedApps(160);
    for (const DockAppEntry &e : inst) {
        if (SystemStatusMonitor::notificationMatchesApp(probe, e.id, e.name, e.id)) {
            const auto res = activateOrLaunch(e);
            if (out) *out = res;
            return res.ok;
        }
    }
#endif
    return false;
}

DesktopActions::Outcome AppDockModel::quitApp(const DockAppEntry &entry)
{
    if (m_hasTestWindows) {
        for (int i = 0; i < m_testWindows.size(); ++i) {
            if ((!entry.windowId.isEmpty() && m_testWindows[i].windowId == entry.windowId) ||
                (entry.windowId.isEmpty() && m_testWindows[i].id == entry.id)) {
                const QString closedTitle = !m_testWindows[i].caption.isEmpty() ? m_testWindows[i].caption : m_testWindows[i].name;
                m_testWindows.removeAt(i);
                emit appsChanged();
                return {true, QStringLiteral("已请求关闭 ") + closedTitle};
            }
        }
        return {false, entry.name + QStringLiteral(" 当前未运行")};
    }
#ifdef Q_OS_MACOS
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockMac::closeWindow(entry, &out)) return out;
    }
    return AppDockMac::quitApp(entry);
#elif defined(Q_OS_LINUX)
    if (entry.running && !entry.windowId.isEmpty()) {
        const QString safeId = sanitizeKWinId(entry.windowId);
        if (!safeId.isEmpty()) {
            const QString js = QStringLiteral(
                "(function(){"
                "var wins=workspace.windowList();"
                "for(var i=0;i<wins.length;++i){"
                "  var w=wins[i];"
                "  if(w && String(w.internalId)==='%1'){w.closeWindow();break;}"
                "}"
                "})();").arg(safeId);
            if (!runOneShotKWinScript(js)) return {false, QStringLiteral("无法向 KWin 发送请求")};
            return {true, QStringLiteral("已请求关闭 ") + (!entry.caption.isEmpty() ? entry.caption : entry.name)};
        }
    }
    return {false, entry.name + QStringLiteral(" 当前未运行")};
#elif defined(Q_OS_WIN)
    if (entry.running && !entry.windowId.isEmpty()) {
        DesktopActions::Outcome out;
        if (AppDockWin::closeWindowById(entry.windowId, &out)) return out;
    }
    return {false, entry.name + QStringLiteral(" 当前未运行")};
#else
    Q_UNUSED(entry);
    return {false, QStringLiteral("当前平台暂不支持从悬浮环直接退出应用")};
#endif
}
