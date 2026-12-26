#include "foregroundaction.h"

#ifndef Q_OS_MACOS
#include "appdock.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#ifdef Q_OS_LINUX
#include "appdock_kwin_p.h"
#endif
#ifdef FLOATINGBALL_XCB
#include <xcb/xcb.h>
#include <cstdlib>
#include <cstring>
#endif

namespace ForegroundAction {

#ifdef FLOATINGBALL_XCB
namespace {
quint32 readProperty(xcb_connection_t *connection, xcb_window_t window, const char *name,
                     xcb_atom_t type)
{
    auto atomRequest = xcb_intern_atom(connection, 1, std::strlen(name), name);
    auto *atom = xcb_intern_atom_reply(connection, atomRequest, nullptr);
    if (!atom) return 0;
    const auto property = atom->atom;
    std::free(atom);
    if (!property) return 0;
    auto request = xcb_get_property(connection, false, window, property, type, 0, 1);
    auto *reply = xcb_get_property_reply(connection, request, nullptr);
    if (!reply) return 0;
    quint32 value = 0;
    if (reply->type == type && reply->format == 32 && xcb_get_property_value_length(reply) == 4)
        std::memcpy(&value, xcb_get_property_value(reply), sizeof(value));
    std::free(reply);
    return value;
}

Target x11Target()
{
    int screen = 0;
    auto *connection = xcb_connect(nullptr, &screen);
    Target result;
    if (connection && !xcb_connection_has_error(connection)) {
        auto screens = xcb_setup_roots_iterator(xcb_get_setup(connection));
        while (screens.rem && screen-- > 0) xcb_screen_next(&screens);
        if (screens.rem) {
            const auto window = readProperty(connection, screens.data->root, "_NET_ACTIVE_WINDOW", XCB_ATOM_WINDOW);
            const auto pid = window ? readProperty(connection, window, "_NET_WM_PID", XCB_ATOM_CARDINAL) : 0;
            if (pid && pid != QCoreApplication::applicationPid()) {
                result.window = window;
                result.pid = pid;
            }
        }
    }
    if (connection) xcb_disconnect(connection);
    return result;
}

// xdotool's explicit --window sends the shortcut to the captured XID.
DesktopActions::Outcome x11Shortcut(const Target &target, const QString &key)
{
    const auto current = x11Target();
    if (!target.canPaste() || current.pid != target.pid || current.window != target.window)
        return {false, QStringLiteral("目标窗口已切换")};
    const auto helper = QStandardPaths::findExecutable(QStringLiteral("xdotool"));
    if (!helper.isEmpty() && QProcess::startDetached(helper,
        {QStringLiteral("key"), QStringLiteral("--window"), QString::number(target.window), key}))
        return {true, QStringLiteral("已向目标窗口发送请求")};
    return {false, QStringLiteral("无法向目标窗口发送快捷键")};
}
} // namespace
#endif

Target capture(AppDockModel *model)
{
#ifdef FLOATINGBALL_XCB
    if (QGuiApplication::platformName() == QStringLiteral("xcb")) return x11Target();
#endif
#ifdef Q_OS_LINUX
    if (model && QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        for (const auto &entry : model->openWindows()) {
            if (!entry.active || !entry.running) continue;
            const QUuid id = QUuid::fromString(entry.windowId);
            if (!id.isNull()) {
                Target result;
                result.kwinId = id.toString(QUuid::WithoutBraces);
                return result;
            }
        }
    }
#else
    Q_UNUSED(model);
#endif
    return {};
}

DesktopActions::Outcome paste(const Target &target)
{
#ifdef FLOATINGBALL_XCB
    if (target.canPaste() && QGuiApplication::platformName() == QStringLiteral("xcb"))
        return x11Shortcut(target, QStringLiteral("ctrl+v"));
#else
    Q_UNUSED(target);
#endif
    return {false, QStringLiteral("请在目标窗口粘贴")};
}

DesktopActions::Outcome close(const Target &target)
{
#ifdef FLOATINGBALL_XCB
    if (target.canPaste() && QGuiApplication::platformName() == QStringLiteral("xcb"))
        return x11Shortcut(target, QStringLiteral("ctrl+w"));
#endif
#ifdef Q_OS_LINUX
    const QUuid id = QUuid::fromString(target.kwinId);
    if (!id.isNull()) {
        // Check identity inside KWin, when the compositor actually executes the request.
        const auto script = QStringLiteral(
            "(function(){var w=workspace.activeWindow;"
            "if(w && String(w.internalId).toLowerCase().replace(/[{}]/g,'')==='%1')"
            "w.closeWindow();})();").arg(id.toString(QUuid::WithoutBraces));
        if (!AppDockKWin::runOneShotKWinScript(script))
            return {false, QStringLiteral("无法向 KWin 发送请求")};
        return {true, QStringLiteral("已请求关闭目标窗口")};
    }
#else
    Q_UNUSED(target);
#endif
    return {false, QStringLiteral("无法确认目标窗口")};
}

} // namespace ForegroundAction
#endif
