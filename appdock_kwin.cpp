#include "appdock.h"
#include "appdock_kwin_p.h"

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <utility>

namespace AppDockKWin {
QString sanitizeKWinId(const QString &raw)
{
    QString out;
    for (QChar ch : raw) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('{') ||
            ch == QLatin1Char('}') || ch == QLatin1Char('_'))
            out.append(ch);
    }
    return out;
}

void runOneShotKWinScript(const QString &pluginName, const QString &jsBody)
{
    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString base = runtimeDir.isEmpty() ? QDir::tempPath() : runtimeDir;
    const QString scriptPath = base + QLatin1Char('/') + pluginName + QStringLiteral(".js");
    QFile f(scriptPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    f.write(jsBody.toUtf8());
    f.close();

    auto bus = QDBusConnection::sessionBus();
    auto unload = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
        QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
    unload.setArguments({pluginName});
    auto *uw = new QDBusPendingCallWatcher(bus.asyncCall(unload, 400));
    QObject::connect(uw, &QDBusPendingCallWatcher::finished, uw, [uw, scriptPath, pluginName] {
        uw->deleteLater();
        auto b = QDBusConnection::sessionBus();
        auto load = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
            QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("loadScript"));
        load.setArguments({scriptPath, pluginName});
        auto *w = new QDBusPendingCallWatcher(b.asyncCall(load, 500));
        QObject::connect(w, &QDBusPendingCallWatcher::finished, w, [w, pluginName] {
            w->deleteLater();
            auto b2 = QDBusConnection::sessionBus();
            auto startMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("start"));
            b2.asyncCall(startMsg, 400);
            QTimer::singleShot(350, [pluginName] {
                auto ul = QDBusMessage::createMethodCall(
                    QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                    QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
                ul.setArguments({pluginName});
                QDBusConnection::sessionBus().asyncCall(ul, 400);
            });
        });
    });
}
} // namespace AppDockKWin

class KWinBridgeReceiver final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "dev.floatingball.KWinBridge")
public:
    explicit KWinBridgeReceiver(std::function<void(const QString &)> cb,
                                std::function<QString()> summaryCb,
                                QObject *parent = nullptr)
        : QObject(parent), m_cb(std::move(cb)), m_summaryCb(std::move(summaryCb))
    {
    }
public slots:
    Q_SCRIPTABLE void publishWindows(const QString &json)
    {
        if (m_cb) m_cb(json);
    }
    Q_SCRIPTABLE QString liveWindowSummary() const
    {
        return m_summaryCb ? m_summaryCb() : QString();
    }
private:
    std::function<void(const QString &)> m_cb;
    std::function<QString()> m_summaryCb;
};

void AppDockModel::initKWinBridge()
{
    if (m_kwinAdaptor) return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    QPointer<AppDockModel> self(this);
    m_kwinAdaptor = new KWinBridgeReceiver([self](const QString &json) {
        if (!self) return;
        self->processKWinWindowPayload(json);
    }, [self]() -> QString {
        if (!self) return {};
        QStringList lines;
        for (const DockAppEntry &e : self->m_linuxRunningApps) {
            lines.append(QStringLiteral("%1 | caption=%2 | id=%3 | active=%4 | attn=%5 | icon=%6")
                             .arg(e.name, e.caption, e.id,
                                  e.active ? QStringLiteral("1") : QStringLiteral("0"),
                                  e.demandsAttention ? QStringLiteral("1") : QStringLiteral("0"),
                                  self->m_linuxWindowIconSources.value(e.windowId, QStringLiteral("unknown"))));
        }
        return QStringLiteral("count=%1 fullscreen=%2\n%3")
            .arg(self->m_linuxRunningApps.size())
            .arg(self->m_activeFullscreen ? 1 : 0)
            .arg(lines.join(QLatin1Char('\n')));
    }, this);

    bus.registerService(QStringLiteral("dev.floatingball.KWinBridge"));
    bus.registerObject(QStringLiteral("/Windows"), QStringLiteral("dev.floatingball.KWinBridge"),
                       m_kwinAdaptor, QDBusConnection::ExportScriptableSlots);

    const QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString base = runtimeDir.isEmpty() ? QDir::tempPath() : runtimeDir;
    m_kwinBridgeScriptPath = base + QStringLiteral("/floatingball-kwin-bridge.js");

    static const char *kBridgeScript = R"JS(
function fbHookWindow(w) {
    if (!w || w.__fbHooked) return;
    w.__fbHooked = true;
    if (w.captionChanged) w.captionChanged.connect(fbPublishWindows);
    if (w.minimizedChanged) w.minimizedChanged.connect(fbPublishWindows);
    if (w.demandsAttentionChanged) w.demandsAttentionChanged.connect(fbPublishWindows);
    if (w.fullScreenChanged) w.fullScreenChanged.connect(fbPublishWindows);
    if (w.iconChanged) {
        w.iconChanged.connect(function() {
            w.__fbIconRev = (w.__fbIconRev || 0) + 1;
            fbPublishWindows();
        });
    }
}
function fbPublishWindows() {
    var out = [];
    var wins = workspace.windowList();
    var active = workspace.activeWindow;
    var activeFs = !!(active && active.normalWindow && !active.skipTaskbar && active.fullScreen);
    for (var i = 0; i < wins.length; ++i) {
        var w = wins[i];
        if (!w || !w.normalWindow || w.skipTaskbar || w.specialWindow) continue;
        fbHookWindow(w);
        var cls = String(w.resourceClass || "");
        if (cls.toLowerCase().indexOf("floatingball") !== -1) continue;
        out.push({
            id: String(w.internalId),
            pid: Number(w.pid || 0),
            iconRev: Number(w.__fbIconRev || 0),
            desktopFile: String(w.desktopFileName || ""),
            resourceClass: cls,
            caption: String(w.caption || ""),
            active: (w === active),
            minimized: !!w.minimized,
            demandsAttention: !!w.demandsAttention
        });
    }
    callDBus("dev.floatingball.KWinBridge", "/Windows",
             "dev.floatingball.KWinBridge", "publishWindows",
             JSON.stringify({ activeFullscreen: activeFs, windows: out }));
}
workspace.windowAdded.connect(function(w) {
    if (w && w.normalWindow) fbHookWindow(w);
    fbPublishWindows();
});
workspace.windowRemoved.connect(fbPublishWindows);
workspace.windowActivated.connect(fbPublishWindows);
fbPublishWindows();
)JS";

    QFile f(m_kwinBridgeScriptPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    f.write(kBridgeScript);
    f.close();

    const QString pluginName = QStringLiteral("floatingball_window_bridge");
    auto unload = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
        QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
    unload.setArguments({pluginName});
    auto *uw = new QDBusPendingCallWatcher(bus.asyncCall(unload, 500), this);
    connect(uw, &QDBusPendingCallWatcher::finished, this, [this, uw, pluginName] {
        uw->deleteLater();
        auto b = QDBusConnection::sessionBus();
        auto load = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
            QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("loadScript"));
        load.setArguments({m_kwinBridgeScriptPath, pluginName});
        auto *w = new QDBusPendingCallWatcher(b.asyncCall(load, 600), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [w] {
            w->deleteLater();
            auto startMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("start"));
            QDBusConnection::sessionBus().asyncCall(startMsg, 400);
        });
    });
}

void AppDockModel::teardownKWinBridge()
{
    if (!m_kwinAdaptor) return;
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        auto unload = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
            QStringLiteral("org.kde.kwin.Scripting"), QStringLiteral("unloadScript"));
        unload.setArguments({QStringLiteral("floatingball_window_bridge")});
        bus.asyncCall(unload, 300);
        bus.unregisterObject(QStringLiteral("/Windows"));
        bus.unregisterService(QStringLiteral("dev.floatingball.KWinBridge"));
    }
    m_kwinAdaptor = nullptr;
}

#include "appdock_kwin.moc"
#endif
