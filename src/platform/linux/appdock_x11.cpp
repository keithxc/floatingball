#include "appdock_x11_p.h"
#include "appdock_icons_p.h"

#if defined(Q_OS_LINUX) && defined(FLOATINGBALL_XCB)
#include <QByteArray>
#include <QGuiApplication>
#include <cstdlib>
#include <cstring>

namespace AppDockX11 {
using AppDockIcons::decodeNetWmIconData;

WindowIconSession::WindowIconSession() = default;

WindowIconSession::~WindowIconSession()
{
    if (m_conn) xcb_disconnect(m_conn);
}

QIcon WindowIconSession::lookupIcon(quint32 pid,
                                    const QString &desktopFile,
                                    const QString &resClass,
                                    const QString &caption)
{
    ensureLoaded();
    if (!m_conn || m_windows.isEmpty() || m_atomNetWmIcon == XCB_ATOM_NONE) return {};

    xcb_window_t bestWin = XCB_WINDOW_NONE;
    int bestScore = 0;
    for (const WindowMeta &w : m_windows) {
        const bool pidHit = (pid > 0 && w.pid == pid);
        const bool classHit = (!resClass.isEmpty() &&
                               (w.wmClass.compare(resClass, Qt::CaseInsensitive) == 0 ||
                                w.wmInstance.compare(resClass, Qt::CaseInsensitive) == 0));
        const bool gtkHit = (!desktopFile.isEmpty() && !w.gtkAppId.isEmpty() &&
                             w.gtkAppId.compare(desktopFile, Qt::CaseInsensitive) == 0);
        const bool titleExact = (!caption.isEmpty() && !w.title.isEmpty() && w.title == caption);
        const bool titlePartial = (!titleExact && !caption.isEmpty() && !w.title.isEmpty() &&
                                   (caption.contains(w.title, Qt::CaseInsensitive) ||
                                    w.title.contains(caption, Qt::CaseInsensitive)));
        if (!pidHit && !(classHit && (titleExact || titlePartial)) && !(gtkHit && titleExact)) {
            continue;
        }
        const int score = (pidHit ? 100 : 0) +
                          (titleExact ? 50 : (titlePartial ? 20 : 0)) +
                          (classHit ? 30 : 0) +
                          (gtkHit ? 25 : 0);
        if (score > bestScore) {
            bestScore = score;
            bestWin = w.xid;
        }
    }
    if (bestWin == XCB_WINDOW_NONE) return {};

    const xcb_get_property_cookie_t cookie = xcb_get_property(
        m_conn, 0, bestWin, m_atomNetWmIcon, XCB_ATOM_CARDINAL, 0, 524288);
    xcb_get_property_reply_t *reply = xcb_get_property_reply(m_conn, cookie, nullptr);
    if (!reply) return {};

    QIcon icon;
    if (reply->type == XCB_ATOM_CARDINAL && reply->format == 32) {
        const auto *data = static_cast<const uint32_t *>(xcb_get_property_value(reply));
        const size_t count = static_cast<size_t>(xcb_get_property_value_length(reply)) / sizeof(uint32_t);
        icon = decodeNetWmIconData(data, count);
    }
    std::free(reply);
    return icon;
}

void WindowIconSession::ensureLoaded()
{
    if (m_loaded) return;
    m_loaded = true;

    if (qEnvironmentVariableIsEmpty("DISPLAY") ||
        QGuiApplication::platformName() == QLatin1String("offscreen")) {
        return;
    }
    m_conn = xcb_connect(nullptr, nullptr);
    if (!m_conn || xcb_connection_has_error(m_conn)) {
        if (m_conn) {
            xcb_disconnect(m_conn);
            m_conn = nullptr;
        }
        return;
    }

    const xcb_setup_t *setup = xcb_get_setup(m_conn);
    if (!setup) return;
    const xcb_screen_iterator_t it = xcb_setup_roots_iterator(setup);
    if (!it.data) return;
    const xcb_window_t root = it.data->root;

    auto reqAtom = [this](const char *name) {
        return xcb_intern_atom(m_conn, 0, static_cast<uint16_t>(std::strlen(name)), name);
    };
    const xcb_intern_atom_cookie_t cClientList = reqAtom("_NET_CLIENT_LIST");
    const xcb_intern_atom_cookie_t cPid = reqAtom("_NET_WM_PID");
    const xcb_intern_atom_cookie_t cNetWmName = reqAtom("_NET_WM_NAME");
    const xcb_intern_atom_cookie_t cGtkAppId = reqAtom("_GTK_APPLICATION_ID");
    const xcb_intern_atom_cookie_t cNetWmIcon = reqAtom("_NET_WM_ICON");

    auto takeAtom = [this](xcb_intern_atom_cookie_t cookie) -> xcb_atom_t {
        xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(m_conn, cookie, nullptr);
        if (!r) return XCB_ATOM_NONE;
        const xcb_atom_t atom = r->atom;
        std::free(r);
        return atom;
    };
    const xcb_atom_t atomClientList = takeAtom(cClientList);
    const xcb_atom_t atomPid = takeAtom(cPid);
    const xcb_atom_t atomNetWmName = takeAtom(cNetWmName);
    const xcb_atom_t atomGtkAppId = takeAtom(cGtkAppId);
    m_atomNetWmIcon = takeAtom(cNetWmIcon);
    if (atomClientList == XCB_ATOM_NONE || m_atomNetWmIcon == XCB_ATOM_NONE) return;

    const xcb_get_property_cookie_t listCookie = xcb_get_property(
        m_conn, 0, root, atomClientList, XCB_ATOM_WINDOW, 0, 512);
    xcb_get_property_reply_t *listReply = xcb_get_property_reply(m_conn, listCookie, nullptr);
    if (!listReply) return;

    QList<xcb_window_t> xids;
    if (listReply->type == XCB_ATOM_WINDOW && listReply->format == 32) {
        const auto *wins = static_cast<const xcb_window_t *>(xcb_get_property_value(listReply));
        const int count = qMin(512, static_cast<int>(xcb_get_property_value_length(listReply) / sizeof(xcb_window_t)));
        xids.reserve(count);
        for (int i = 0; i < count; ++i) xids.append(wins[i]);
    }
    std::free(listReply);
    if (xids.isEmpty()) return;

    struct PendingCookies {
        xcb_window_t xid = XCB_WINDOW_NONE;
        xcb_get_property_cookie_t pid{};
        xcb_get_property_cookie_t wmClass{};
        xcb_get_property_cookie_t netName{};
        xcb_get_property_cookie_t wmName{};
        xcb_get_property_cookie_t gtkAppId{};
    };
    QList<PendingCookies> pending;
    pending.reserve(xids.size());
    for (xcb_window_t xid : xids) {
        PendingCookies pc;
        pc.xid = xid;
        if (atomPid != XCB_ATOM_NONE)
            pc.pid = xcb_get_property(m_conn, 0, xid, atomPid, XCB_ATOM_CARDINAL, 0, 1);
        pc.wmClass = xcb_get_property(m_conn, 0, xid, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 0, 256);
        if (atomNetWmName != XCB_ATOM_NONE)
            pc.netName = xcb_get_property(m_conn, 0, xid, atomNetWmName, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
        pc.wmName = xcb_get_property(m_conn, 0, xid, XCB_ATOM_WM_NAME, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
        if (atomGtkAppId != XCB_ATOM_NONE)
            pc.gtkAppId = xcb_get_property(m_conn, 0, xid, atomGtkAppId, XCB_GET_PROPERTY_TYPE_ANY, 0, 256);
        pending.append(pc);
    }

    auto takeUtf8 = [this](xcb_get_property_cookie_t cookie) -> QString {
        xcb_get_property_reply_t *r = xcb_get_property_reply(m_conn, cookie, nullptr);
        if (!r) return {};
        QString out;
        const int len = xcb_get_property_value_length(r);
        if (len > 0) {
            out = QString::fromUtf8(static_cast<const char *>(xcb_get_property_value(r)), len);
            const int nul = out.indexOf(QLatin1Char('\0'));
            if (nul >= 0) out.truncate(nul);
        }
        std::free(r);
        return out.trimmed();
    };

    m_windows.reserve(pending.size());
    for (const PendingCookies &pc : pending) {
        WindowMeta meta;
        meta.xid = pc.xid;
        if (atomPid != XCB_ATOM_NONE) {
            if (xcb_get_property_reply_t *r = xcb_get_property_reply(m_conn, pc.pid, nullptr)) {
                if (r->format == 32 && xcb_get_property_value_length(r) >= static_cast<int>(sizeof(uint32_t))) {
                    meta.pid = *static_cast<const uint32_t *>(xcb_get_property_value(r));
                }
                std::free(r);
            }
        }
        if (xcb_get_property_reply_t *r = xcb_get_property_reply(m_conn, pc.wmClass, nullptr)) {
            const int len = xcb_get_property_value_length(r);
            if (len > 0) {
                const QByteArray raw(static_cast<const char *>(xcb_get_property_value(r)), len);
                const QList<QByteArray> parts = raw.split('\0');
                if (!parts.isEmpty()) meta.wmInstance = QString::fromUtf8(parts.at(0)).trimmed();
                if (parts.size() >= 2) meta.wmClass = QString::fromUtf8(parts.at(1)).trimmed();
            }
            std::free(r);
        }
        if (atomNetWmName != XCB_ATOM_NONE) meta.title = takeUtf8(pc.netName);
        const QString fallbackName = takeUtf8(pc.wmName);
        if (meta.title.isEmpty()) meta.title = fallbackName;
        if (atomGtkAppId != XCB_ATOM_NONE) meta.gtkAppId = takeUtf8(pc.gtkAppId);
        m_windows.append(meta);
    }
}


} // namespace AppDockX11
#endif
