#include "systemstatus.h"
#include "systemstatus_process.h"

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

void SystemStatusMonitor::initLinuxDBus()
{
    if (m_dbusConnected) return;
    m_dbusConnected = true;

    auto session = QDBusConnection::sessionBus();
    auto system = QDBusConnection::systemBus();

    // 1. KDE Solid BrightnessControl signal
    session.connect(
        QStringLiteral("org.kde.Solid.PowerManagement"),
        QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
        QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
        QStringLiteral("brightnessChanged"),
        this, SLOT(refreshLinuxBrightness()));

    // 2. mynix CameraStatus signal
    session.connect(
        QStringLiteral("org.mynix.CameraStatus"),
        QStringLiteral("/org/mynix/CameraStatus"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"),
        this, SLOT(refreshLinuxCamera()));

    // 3. KWin VirtualDesktopManager + NightLight signals
    session.connect(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/VirtualDesktopManager"),
        QStringLiteral("org.kde.KWin.VirtualDesktopManager"),
        QStringLiteral("currentChanged"),
        this, SLOT(refreshLinuxVirtualDesktops()));
    session.connect(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/VirtualDesktopManager"),
        QStringLiteral("org.kde.KWin.VirtualDesktopManager"),
        QStringLiteral("desktopDataChanged"),
        this, SLOT(refreshLinuxVirtualDesktops()));
    session.connect(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/kde/KWin/NightLight"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"),
        this, SLOT(refreshLinuxNightLight()));

    // 3b. StatusNotifierWatcher register/unregister signals (live tray sync!)
    session.connect(
        QStringLiteral("org.kde.StatusNotifierWatcher"),
        QStringLiteral("/StatusNotifierWatcher"),
        QStringLiteral("org.kde.StatusNotifierWatcher"),
        QStringLiteral("StatusNotifierItemRegistered"),
        this, SLOT(refreshLinuxSniTray()));
    session.connect(
        QStringLiteral("org.kde.StatusNotifierWatcher"),
        QStringLiteral("/StatusNotifierWatcher"),
        QStringLiteral("org.kde.StatusNotifierWatcher"),
        QStringLiteral("StatusNotifierItemUnregistered"),
        this, SLOT(refreshLinuxSniTray()));

    // 3c. PowerProfiles signal
    system.connect(
        QStringLiteral("org.freedesktop.UPower.PowerProfiles"),
        QStringLiteral("/org/freedesktop/UPower/PowerProfiles"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"),
        this, SLOT(refreshLinuxPowerProfile()));

    // 4. UPower battery signal
    system.connect(
        QStringLiteral("org.freedesktop.UPower"),
        QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"),
        this, SLOT(refreshLinuxBattery()));

    // 5. NetworkManager state/active-connection change
    system.connect(
        QStringLiteral("org.freedesktop.NetworkManager"),
        QStringLiteral("/org/freedesktop/NetworkManager"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"),
        this, SLOT(refreshLinuxNetwork()));
}

void SystemStatusMonitor::refreshLinuxNightLight()
{
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/kde/KWin/NightLight"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("GetAll"));
    msg.setArguments({QStringLiteral("org.kde.KWin.NightLight")});
    auto *w = new QDBusPendingCallWatcher(session.asyncCall(msg, 400), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusPendingReply<QVariantMap> r(*w);
        w->deleteLater();
        if (!self || r.isError()) return;
        const QVariantMap props = r.value();
        SystemStatusSnapshot next = self->m_snapshot;
        next.nightLightEnabled = props.value(QStringLiteral("enabled")).toBool() ||
                                 props.value(QStringLiteral("running")).toBool();
        self->emitIfChanged(next);
    });
}

void SystemStatusMonitor::refreshLinuxDnd()
{
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    msg.setArguments({QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Inhibited")});
    auto *w = new QDBusPendingCallWatcher(session.asyncCall(msg, 400), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;
        const QDBusVariant dv = reply.arguments().first().value<QDBusVariant>();
        SystemStatusSnapshot next = self->m_snapshot;
        next.dndEnabled = dv.variant().toBool();
        self->emitIfChanged(next);
    });
}

void SystemStatusMonitor::refreshLinuxPowerProfile()
{
    auto system = QDBusConnection::systemBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.UPower.PowerProfiles"),
        QStringLiteral("/org/freedesktop/UPower/PowerProfiles"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    msg.setArguments({QStringLiteral("org.freedesktop.UPower.PowerProfiles"), QStringLiteral("ActiveProfile")});
    auto *w = new QDBusPendingCallWatcher(system.asyncCall(msg, 400), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self) return;
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusVariant dv = reply.arguments().first().value<QDBusVariant>();
            SystemStatusSnapshot next = self->m_snapshot;
            next.powerProfile = dv.variant().toString();
            self->emitIfChanged(next);
            return;
        }
        const QString pp = QStandardPaths::findExecutable(QStringLiteral("powerprofilesctl"));
        if (pp.isEmpty()) return;
        auto *proc = new SystemStatusInternal::SafeStatusProcess(self);
        connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), self,
                [self, proc](int code, QProcess::ExitStatus st) {
            const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
            proc->deleteLater();
            if (!self || st != QProcess::NormalExit || code != 0 || out.isEmpty()) return;
            SystemStatusSnapshot next = self->m_snapshot;
            next.powerProfile = out;
            self->emitIfChanged(next);
        });
        proc->start(pp, {QStringLiteral("get")});
    });
}

void SystemStatusMonitor::refreshLinuxBluetooth()
{
    const QString bt = QStandardPaths::findExecutable(QStringLiteral("bluetoothctl"));
    if (bt.isEmpty()) return;
    auto *proc = new SystemStatusInternal::SafeStatusProcess(this);
    QPointer<SystemStatusMonitor> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc](int code, QProcess::ExitStatus st) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        if (!self || st != QProcess::NormalExit || code != 0) return;
        SystemStatusSnapshot next = self->m_snapshot;
        next.bluetoothAvailable = out.contains(QStringLiteral("Powered:"));
        next.bluetoothPowered = out.contains(QStringLiteral("Powered: yes"));
        self->emitIfChanged(next);
    });
    proc->start(bt, {QStringLiteral("show")});
}

void SystemStatusMonitor::startNotificationMonitor()
{
    if (m_notifMonitor) return;
    const QString dbusMonitor = QStandardPaths::findExecutable(QStringLiteral("dbus-monitor"));
    if (dbusMonitor.isEmpty()) return;

    if (!m_notifFlushTimer) {
        m_notifFlushTimer = new QTimer(this);
        m_notifFlushTimer->setSingleShot(true);
        m_notifFlushTimer->setInterval(45);
        connect(m_notifFlushTimer, &QTimer::timeout, this, [this] {
            if (!m_notifBuffer.isEmpty()) {
                const QString pending = m_notifBuffer;
                m_notifBuffer.clear();
                processDbusNotifyBlock(pending);
            }
        });
    }

    m_notifBuffer.clear();
    m_notifMonitor = new SystemStatusInternal::SafeStatusProcess(this);
    connect(m_notifMonitor, &QProcess::readyReadStandardOutput, this, [this] {
        m_notifBuffer.append(QString::fromUtf8(m_notifMonitor->readAllStandardOutput()));

        // Split complete D-Bus message blocks whenever a new top-level message header arrives
        static const QRegularExpression kMsgStartRe(
            QStringLiteral("(?m)^(method call|method return|signal|error) "));
        int firstIdx = -1;
        auto it = kMsgStartRe.globalMatch(m_notifBuffer);
        QList<int> starts;
        while (it.hasNext()) starts.append(it.next().capturedStart());
        if (starts.size() >= 2) {
            for (int i = 0; i + 1 < starts.size(); ++i) {
                const QString block = m_notifBuffer.mid(starts[i], starts[i + 1] - starts[i]);
                processDbusNotifyBlock(block);
            }
            m_notifBuffer = m_notifBuffer.mid(starts.last());
        } else if (starts.size() == 1 && starts.first() > 0) {
            m_notifBuffer = m_notifBuffer.mid(starts.first());
        }
        Q_UNUSED(firstIdx);

        // Guard against unbounded buffer if malformed output ever appears
        if (m_notifBuffer.size() > 65536) {
            const QString pending = m_notifBuffer;
            m_notifBuffer.clear();
            processDbusNotifyBlock(pending);
        } else if (!m_notifBuffer.isEmpty()) {
            m_notifFlushTimer->start();
        }
    });
    m_notifMonitor->start(
        dbusMonitor,
        {QStringLiteral("--session"),
         QStringLiteral("type='method_call',interface='org.freedesktop.Notifications',member='Notify'")});
}

void SystemStatusMonitor::stopNotificationMonitor()
{
    if (m_notifFlushTimer) m_notifFlushTimer->stop();
    m_notifBuffer.clear();
    if (!m_notifMonitor) return;
    m_notifMonitor->kill();
    m_notifMonitor->waitForFinished(200);
    m_notifMonitor->deleteLater();
    m_notifMonitor = nullptr;
}

#endif // Q_OS_LINUX
