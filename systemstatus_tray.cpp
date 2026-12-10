#include "systemstatus.h"
#include "floatingwindow.h"

#include <QPointer>
#include <QWidget>
#include <utility>

#ifdef Q_OS_LINUX
#include <QAction>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QGuiApplication>
#include <QMenu>
#include <QWindow>
#include <cstring>
#ifdef FLOATINGBALL_WAYLAND_CLIENT
#include <wayland-client.h>
#ifdef FLOATINGBALL_QT_GUI_PRIVATE
#include <qpa/qplatformnativeinterface.h>
#endif
#endif

namespace {

void sendDBusMenuEvent(const QString &service, const QString &menuPath, int itemId)
{
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        service, menuPath, QStringLiteral("com.canonical.dbusmenu"), QStringLiteral("Event"));
    msg.setArguments({itemId, QStringLiteral("clicked"),
                      QVariant::fromValue(QDBusVariant(0)),
                      static_cast<uint>(QDateTime::currentSecsSinceEpoch())});
    bus.asyncCall(msg, 400);
}

void parseDBusMenuNode(const QDBusArgument &arg, QMenu *parentMenu,
                       const QString &service, const QString &menuPath, bool isRoot)
{
    int id = 0;
    QVariantMap props;
    QList<QDBusVariant> children;
    arg.beginStructure();
    arg >> id >> props;
    arg.beginArray();
    while (!arg.atEnd()) {
        QDBusVariant childVar;
        arg >> childVar;
        children.append(childVar);
    }
    arg.endArray();
    arg.endStructure();

    const bool visible = props.value(QStringLiteral("visible"), true).toBool();
    if (!isRoot && !visible) return;

    if (!isRoot) {
        const QString type = props.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("separator")) {
            parentMenu->addSeparator();
            return;
        }
        QString label = props.value(QStringLiteral("label")).toString();
        // Clean GTK/DBusMenu mnemonic underscores ("_Quit" -> "Quit", "__" -> "_")
        label.replace(QStringLiteral("__"), QStringLiteral("\x01"));
        label.remove(QLatin1Char('_'));
        label.replace(QStringLiteral("\x01"), QStringLiteral("_"));
        if (label.isEmpty() && children.isEmpty()) return;

        const bool enabled = props.value(QStringLiteral("enabled"), true).toBool();
        const QString iconName = props.value(QStringLiteral("icon-name")).toString();
        const QIcon itemIcon = iconName.isEmpty() ? QIcon() : QIcon::fromTheme(iconName);

        if (!children.isEmpty() || props.value(QStringLiteral("children-display")).toString() == QLatin1String("submenu")) {
            QMenu *sub = parentMenu->addMenu(itemIcon, label);
            sub->setEnabled(enabled);
            for (const QDBusVariant &cv : children) {
                if (cv.variant().canConvert<QDBusArgument>())
                    parseDBusMenuNode(cv.variant().value<QDBusArgument>(), sub, service, menuPath, false);
            }
        } else {
            QAction *act = parentMenu->addAction(itemIcon, label);
            act->setEnabled(enabled);
            const QString toggleType = props.value(QStringLiteral("toggle-type")).toString();
            if (toggleType == QLatin1String("checkmark") || toggleType == QLatin1String("radio")) {
                act->setCheckable(true);
                act->setChecked(props.value(QStringLiteral("toggle-state")).toInt() == 1);
            }
            QObject::connect(act, &QAction::triggered, parentMenu, [service, menuPath, id] {
                sendDBusMenuEvent(service, menuPath, id);
            });
        }
        return;
    }

    for (const QDBusVariant &cv : children) {
        if (cv.variant().canConvert<QDBusArgument>())
            parseDBusMenuNode(cv.variant().value<QDBusArgument>(), parentMenu, service, menuPath, false);
    }
}

void collectDBusMenuEntries(const QDBusArgument &arg, QList<TrayMenuEntry> *out, bool isRoot)
{
    int id = 0;
    QVariantMap props;
    QList<QDBusVariant> children;
    arg.beginStructure();
    arg >> id >> props;
    arg.beginArray();
    while (!arg.atEnd()) {
        QDBusVariant childVar;
        arg >> childVar;
        children.append(childVar);
    }
    arg.endArray();
    arg.endStructure();

    const bool visible = props.value(QStringLiteral("visible"), true).toBool();
    if (!isRoot && !visible) return;

    if (!isRoot) {
        const QString type = props.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("separator")) return;
        QString label = props.value(QStringLiteral("label")).toString();
        label.replace(QStringLiteral("__"), QStringLiteral("\x01"));
        label.remove(QLatin1Char('_'));
        label.replace(QStringLiteral("\x01"), QStringLiteral("_"));
        label = label.trimmed();
        const bool enabled = props.value(QStringLiteral("enabled"), true).toBool();
        if (!label.isEmpty() && enabled && out->size() < 10) {
            TrayMenuEntry e;
            e.id = id;
            e.label = label;
            e.enabled = enabled;
            const QString iconName = props.value(QStringLiteral("icon-name")).toString();
            if (!iconName.isEmpty()) e.icon = QIcon::fromTheme(iconName);
            const QString toggleType = props.value(QStringLiteral("toggle-type")).toString();
            if (toggleType == QLatin1String("checkmark") || toggleType == QLatin1String("radio")) {
                e.checkable = true;
                e.checked = (props.value(QStringLiteral("toggle-state")).toInt() == 1);
            }
            out->append(e);
        }
        return;
    }

    for (const QDBusVariant &cv : children) {
        if (cv.variant().canConvert<QDBusArgument>())
            collectDBusMenuEntries(cv.variant().value<QDBusArgument>(), out, false);
    }
}
} // namespace
#endif // Q_OS_LINUX

#ifdef Q_OS_LINUX
namespace {

QString requestWaylandActivationToken(QWidget *sourceWidget)
{
#if defined(FLOATINGBALL_WAYLAND_CLIENT) && QT_CONFIG(wayland)
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        return {};
    auto *wlApp = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    if (!wlApp) return {};
    wl_display *display = wlApp->display();
    if (!display) return {};
    wl_seat *seat = wlApp->lastInputSeat();
    if (!seat) seat = wlApp->seat();
    const uint32_t serial = wlApp->lastInputSerial();

    wl_surface *surface = nullptr;
#ifdef FLOATINGBALL_QT_GUI_PRIVATE
    if (sourceWidget && sourceWidget->windowHandle() && QGuiApplication::platformNativeInterface()) {
        surface = static_cast<wl_surface *>(
            QGuiApplication::platformNativeInterface()->nativeResourceForWindow(
                QByteArrayLiteral("surface"), sourceWidget->windowHandle()));
    }
#else
    Q_UNUSED(sourceWidget);
#endif

    static const wl_interface *kEmptyTypes[] = {nullptr};
    static const wl_interface *kSetSerialTypes[] = {nullptr, &wl_seat_interface};
    static const wl_interface *kSetSurfaceTypes[] = {&wl_surface_interface};
    static const wl_message kTokenRequests[] = {
        {"set_serial", "uo", kSetSerialTypes},
        {"set_app_id", "s", kEmptyTypes},
        {"set_surface", "o", kSetSurfaceTypes},
        {"commit", "", kEmptyTypes},
        {"destroy", "", kEmptyTypes},
    };
    static const wl_message kTokenEvents[] = {
        {"done", "s", kEmptyTypes},
    };
    static const wl_interface kXdgActivationTokenV1Interface = {
        "xdg_activation_token_v1", 1, 5, kTokenRequests, 1, kTokenEvents
    };
    static const wl_interface *kGetTokenTypes[] = {&kXdgActivationTokenV1Interface};
    static const wl_interface *kActivateTypes[] = {nullptr, &wl_surface_interface};
    static const wl_message kActivationRequests[] = {
        {"destroy", "", kEmptyTypes},
        {"get_activation_token", "n", kGetTokenTypes},
        {"activate", "so", kActivateTypes},
    };
    static const wl_interface kXdgActivationV1Interface = {
        "xdg_activation_v1", 1, 3, kActivationRequests, 0, nullptr
    };

    struct BindState {
        wl_proxy *activation = nullptr;
        QString token;
    } state;

    static const wl_registry_listener kRegListener = {
        [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
            auto *st = static_cast<BindState *>(data);
            if (!st->activation && std::strcmp(iface, "xdg_activation_v1") == 0) {
                st->activation = static_cast<wl_proxy *>(
                    wl_registry_bind(reg, name, &kXdgActivationV1Interface, ver >= 1 ? 1 : ver));
            }
        },
        [](void *, wl_registry *, uint32_t) {}
    };

    struct TokenListener {
        void (*done)(void *data, wl_proxy *token, const char *tokenStr);
    };
    static const TokenListener kTokenListener = {
        [](void *data, wl_proxy *, const char *tokenStr) {
            if (tokenStr && *tokenStr)
                static_cast<BindState *>(data)->token = QString::fromUtf8(tokenStr);
        }
    };

    wl_event_queue *queue = wl_display_create_queue(display);
    if (!queue) return {};
    auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    if (!wrapper) {
        wl_event_queue_destroy(queue);
        return {};
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wl_registry *registry = wl_display_get_registry(wrapper);
    wl_registry_add_listener(registry, &kRegListener, &state);
    wl_display_roundtrip_queue(display, queue);

    if (state.activation) {
        wl_proxy *tok = wl_proxy_marshal_flags(
            state.activation, 1 /*get_activation_token*/,
            &kXdgActivationTokenV1Interface, 1, 0, nullptr);
        if (tok) {
            wl_proxy_add_listener(tok, reinterpret_cast<void (**)(void)>(const_cast<TokenListener *>(&kTokenListener)), &state);
            if (seat && serial != 0) {
                wl_proxy_marshal_flags(tok, 0 /*set_serial*/, nullptr, 1, 0, serial, seat);
            }
            if (surface) {
                wl_proxy_marshal_flags(tok, 2 /*set_surface*/, nullptr, 1, 0, surface);
            }
            wl_proxy_marshal_flags(tok, 3 /*commit*/, nullptr, 1, 0);
            wl_display_roundtrip_queue(display, queue);
            wl_proxy_marshal_flags(tok, 4 /*destroy*/, nullptr, 1, WL_MARSHAL_FLAG_DESTROY);
        }
        wl_proxy_marshal_flags(state.activation, 0 /*destroy*/, nullptr, 1, WL_MARSHAL_FLAG_DESTROY);
    }

    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapper);
    wl_event_queue_destroy(queue);
    return state.token;
#else
    Q_UNUSED(sourceWidget);
    return {};
#endif
}

} // namespace
#endif // Q_OS_LINUX

void SystemStatusMonitor::activateTrayItem(const TrayItemInfo &item, const QPoint &globalPos, QWidget *menuParent)
{
#ifdef Q_OS_LINUX
    if (item.service.isEmpty() || item.objectPath.isEmpty()) return;
    if (item.itemIsMenu && !item.menuPath.isEmpty() && item.menuPath != QLatin1String("/NO_DBUSMENU")) {
        openTrayItemMenu(item, globalPos, menuParent);
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    const QString primaryIface = QStringLiteral("org.kde.StatusNotifierItem");
    const QString fallbackIface = QStringLiteral("org.freedesktop.StatusNotifierItem");
    const QString activationToken = requestWaylandActivationToken(menuParent);

    auto sendToken = [&](const QString &iface) {
        if (activationToken.isEmpty()) return;
        auto tokMsg = QDBusMessage::createMethodCall(
            item.service, item.objectPath, iface, QStringLiteral("ProvideXdgActivationToken"));
        tokMsg.setArguments({activationToken});
        bus.asyncCall(tokMsg, 400);
    };

    sendToken(primaryIface);
    auto msg = QDBusMessage::createMethodCall(item.service, item.objectPath, primaryIface, QStringLiteral("Activate"));
    msg.setArguments({static_cast<qint32>(globalPos.x()), static_cast<qint32>(globalPos.y())});
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(msg, 600), this);
    QPointer<SystemStatusMonitor> self(this);
    QPointer<QWidget> parentPtr(menuParent);
    connect(w, &QDBusPendingCallWatcher::finished, this,
            [self, w, item, globalPos, fallbackIface, activationToken, parentPtr] {
        const QDBusMessage rep = w->reply();
        w->deleteLater();
        if (!self) return;
        if (rep.type() == QDBusMessage::ErrorMessage) {
            auto sessionBus = QDBusConnection::sessionBus();
            if (!activationToken.isEmpty()) {
                auto tokFb = QDBusMessage::createMethodCall(
                    item.service, item.objectPath, fallbackIface, QStringLiteral("ProvideXdgActivationToken"));
                tokFb.setArguments({activationToken});
                sessionBus.asyncCall(tokFb, 400);
            }
            auto fb = QDBusMessage::createMethodCall(
                item.service, item.objectPath, fallbackIface, QStringLiteral("Activate"));
            fb.setArguments({static_cast<qint32>(globalPos.x()), static_cast<qint32>(globalPos.y())});
            auto *fw = new QDBusPendingCallWatcher(sessionBus.asyncCall(fb, 600), self);
            connect(fw, &QDBusPendingCallWatcher::finished, self,
                    [self, fw, item, globalPos, parentPtr] {
                const QDBusMessage fbRep = fw->reply();
                fw->deleteLater();
                if (!self) return;
                if (fbRep.type() == QDBusMessage::ErrorMessage &&
                    !item.menuPath.isEmpty() && item.menuPath != QLatin1String("/NO_DBUSMENU")) {
                    self->openTrayItemMenu(item, globalPos, parentPtr);
                }
            });
        }
    });
#else
    Q_UNUSED(item); Q_UNUSED(globalPos); Q_UNUSED(menuParent);
#endif
}

void SystemStatusMonitor::openTrayItemMenu(const TrayItemInfo &item, const QPoint &globalPos, QWidget *menuParent)
{
#ifdef Q_OS_LINUX
    if (item.service.isEmpty() || item.objectPath.isEmpty()) return;
    auto fallbackContextMenu = [item, globalPos]() {
        auto bus = QDBusConnection::sessionBus();
        auto msg = QDBusMessage::createMethodCall(
            item.service, item.objectPath,
            QStringLiteral("org.kde.StatusNotifierItem"),
            QStringLiteral("ContextMenu"));
        msg.setArguments({globalPos.x(), globalPos.y()});
        bus.asyncCall(msg, 500);
    };

    if (item.menuPath.isEmpty() || item.menuPath == QLatin1String("/NO_DBUSMENU")) {
        fallbackContextMenu();
        return;
    }

    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        item.service, item.menuPath,
        QStringLiteral("com.canonical.dbusmenu"),
        QStringLiteral("GetLayout"));
    msg.setArguments({0, 3, QStringList{}});
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(msg, 600), this);
    QPointer<QWidget> parentPtr(menuParent);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, item, globalPos, parentPtr, fallbackContextMenu] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2 ||
            !reply.arguments().at(1).canConvert<QDBusArgument>()) {
            fallbackContextMenu();
            return;
        }
        auto *menu = new QMenu(parentPtr);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        parseDBusMenuNode(reply.arguments().at(1).value<QDBusArgument>(), menu, item.service, item.menuPath, true);
        if (menu->isEmpty()) {
            menu->deleteLater();
            fallbackContextMenu();
            return;
        }
        FloatingWindow::popupMenu(menu, globalPos);
    });
#else
    Q_UNUSED(item); Q_UNUSED(globalPos); Q_UNUSED(menuParent);
#endif
}

void SystemStatusMonitor::fetchTrayMenuEntries(const TrayItemInfo &item,
                                               std::function<void(const QList<TrayMenuEntry> &)> callback)
{
    if (!callback) return;
#ifdef Q_OS_LINUX
    if (item.service.isEmpty() || item.menuPath.isEmpty() || item.menuPath == QLatin1String("/NO_DBUSMENU")) {
        callback({});
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        item.service, item.menuPath,
        QStringLiteral("com.canonical.dbusmenu"),
        QStringLiteral("GetLayout"));
    msg.setArguments({0, 1, QStringList{}});
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(msg, 500), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, callback = std::move(callback)] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        QList<TrayMenuEntry> entries;
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 2 &&
            reply.arguments().at(1).canConvert<QDBusArgument>()) {
            collectDBusMenuEntries(reply.arguments().at(1).value<QDBusArgument>(), &entries, true);
        }
        callback(entries);
    });
#else
    Q_UNUSED(item);
    callback({});
#endif
}

void SystemStatusMonitor::triggerTrayMenuEntry(const TrayItemInfo &item, int menuItemId)
{
#ifdef Q_OS_LINUX
    if (item.service.isEmpty() || item.menuPath.isEmpty()) return;
    sendDBusMenuEvent(item.service, item.menuPath, menuItemId);
#else
    Q_UNUSED(item); Q_UNUSED(menuItemId);
#endif
}
