#include "appdock.h"
#include "appdock_kwin_p.h"
#include "appdock_security_p.h"
#include "appdock_kwin_script_p.h"

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusServiceWatcher>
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
    return AppDockInternal::validatedKWinId(raw);
}

bool runOneShotKWinScript(const QString &jsBody)
{
    return ScriptRegistration::start(compositorOwner(), jsBody, QCoreApplication::instance(), true) != nullptr;
}

} // namespace AppDockKWin

class KWinBridgeReceiver final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "dev.floatingball.KWinBridge")
public:
    explicit KWinBridgeReceiver(std::function<void(const QString &)> cb,
                                std::function<QString()> summaryCb,
                                QObject *parent = nullptr)
        : QObject(parent), m_cb(std::move(cb)), m_summaryCb(std::move(summaryCb))
    {
    }
    void watchCompositor(const QString &body)
    {
        auto *watcher = new QDBusServiceWatcher(QStringLiteral("org.kde.KWin"),
            QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange, this);
        const auto bind = [this, body](const QString &peer) {
            if (m_owner == peer) return;
            delete m_script.data();
            m_owner = peer;
            m_script = AppDockKWin::ScriptRegistration::start(peer, body, this, false);
            if (peer.isEmpty() && m_cb) m_cb(QStringLiteral("[]"));
        };
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [bind](const QString &, const QString &, const QString &peer) { bind(peer); });
        bind(AppDockKWin::compositorOwner());
    }
public slots:
    Q_SCRIPTABLE void publishWindows(const QString &json)
    {
        if (!calledFromDBus() || !AppDockKWin::authenticatedPublisher(m_owner, message().service())) return;
        if (m_cb) m_cb(json);
    }
    Q_SCRIPTABLE QString liveWindowSummary() const
    {
        // Window titles belong to the compositor session. Export them only when
        // the user explicitly enables this diagnostic for a support session.
        if (qgetenv("FLOATINGBALL_KWIN_DIAGNOSTICS") != "1") return {};
        return m_summaryCb ? m_summaryCb() : QString();
    }
private:
    QString m_owner;
    QPointer<AppDockKWin::ScriptRegistration> m_script;
    std::function<void(const QString &)> m_cb;
    std::function<QString()> m_summaryCb;
};

void AppDockModel::initKWinBridge()
{
    if (m_kwinAdaptor) return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    QPointer<AppDockModel> self(this);
    auto *receiver = new KWinBridgeReceiver([self](const QString &json) {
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

    m_kwinAdaptor = receiver;
    if (!bus.registerService(QStringLiteral("dev.floatingball.KWinBridge"))) {
        delete m_kwinAdaptor;
        m_kwinAdaptor = nullptr;
        return;
    }
    if (!bus.registerObject(QStringLiteral("/Windows"), QStringLiteral("dev.floatingball.KWinBridge"),
                       m_kwinAdaptor, QDBusConnection::ExportScriptableSlots)) {
        bus.unregisterService(QStringLiteral("dev.floatingball.KWinBridge"));
        delete m_kwinAdaptor;
        m_kwinAdaptor = nullptr;
        return;
    }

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
    for (var i = 0; i < wins.length && out.length < 256; ++i) {
        var w = wins[i];
        if (!w || !w.normalWindow || w.skipTaskbar || w.specialWindow) continue;
        fbHookWindow(w);
        var cls = String(w.resourceClass || "").slice(0, 1024);
        if (cls.toLowerCase().indexOf("floatingball") !== -1) continue;
        out.push({
            id: String(w.internalId),
            pid: Number(w.pid || 0),
            iconRev: Number(w.__fbIconRev || 0),
            desktopFile: String(w.desktopFileName || "").slice(0, 1024),
            resourceClass: cls,
            caption: String(w.caption || "").slice(0, 1024),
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

    receiver->watchCompositor(QString::fromUtf8(kBridgeScript));
}

void AppDockModel::teardownKWinBridge()
{
    if (!m_kwinAdaptor) return;
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.unregisterObject(QStringLiteral("/Windows"));
        bus.unregisterService(QStringLiteral("dev.floatingball.KWinBridge"));
    }
    delete m_kwinAdaptor;
    m_kwinAdaptor = nullptr;
}

#include "appdock_kwin.moc"
#endif
