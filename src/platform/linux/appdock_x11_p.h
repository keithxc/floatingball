#pragma once

#include <QIcon>

#if defined(Q_OS_LINUX) && defined(FLOATINGBALL_XCB)
#include <QList>
#include <QString>
#include <xcb/xcb.h>

namespace AppDockX11 {
// One lazily loaded X11 snapshot per KWin payload; owns its XCB connection.
class WindowIconSession {
public:
    WindowIconSession();
    ~WindowIconSession();
    WindowIconSession(const WindowIconSession &) = delete;
    WindowIconSession &operator=(const WindowIconSession &) = delete;
    QIcon lookupIcon(quint32 pid, const QString &desktopFile,
                     const QString &resClass, const QString &caption);

private:
    struct WindowMeta {
        xcb_window_t xid = XCB_WINDOW_NONE;
        quint32 pid = 0;
        QString wmInstance;
        QString wmClass;
        QString gtkAppId;
        QString title;
    };

    void ensureLoaded();

    xcb_connection_t *m_conn = nullptr;
    xcb_atom_t m_atomNetWmIcon = XCB_ATOM_NONE;
    QList<WindowMeta> m_windows;
    bool m_loaded = false;
};
}
#endif
