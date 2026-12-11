#include "systemstatus.h"
#include "systemstatus_process.h"

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <memory>

namespace {

QString mapFcitxToLabel(const QString &im)
{
    if (im.isEmpty()) return {};
    if (im.startsWith(QLatin1String("keyboard-"), Qt::CaseInsensitive) ||
        im.compare(QStringLiteral("us"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("EN");
    return QStringLiteral("双");
}

QList<VirtualDesktopInfo> parseKWinDesktopsVariant(const QVariant &v, const QString &currentId)
{
    QList<VirtualDesktopInfo> result;
    if (!v.canConvert<QDBusArgument>()) return result;
    const QDBusArgument arg = v.value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        arg.beginStructure();
        uint pos = 0;
        QString id;
        QString name;
        arg >> pos >> id >> name;
        arg.endStructure();
        VirtualDesktopInfo info;
        info.id = id;
        info.name = name.isEmpty() ? QString::number(pos + 1) : name;
        info.current = (!currentId.isEmpty() && id == currentId);
        result.append(info);
    }
    arg.endArray();
    return result;
}

} // namespace

void SystemStatusMonitor::refreshLinuxBrightness()
{
    auto session = QDBusConnection::sessionBus();
    auto maxMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.Solid.PowerManagement"),
        QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
        QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
        QStringLiteral("brightnessMax"));
    auto *wMax = new QDBusPendingCallWatcher(session.asyncCall(maxMsg, 600), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(wMax, &QDBusPendingCallWatcher::finished, this, [self, wMax] {
        const QDBusMessage maxReply = wMax->reply();
        wMax->deleteLater();
        if (!self) return;
        if (maxReply.type() == QDBusMessage::ReplyMessage && !maxReply.arguments().isEmpty()) {
            const int maxVal = maxReply.arguments().first().toInt();
            if (maxVal > 0) {
                self->m_brightnessMax = maxVal;
                auto curMsg = QDBusMessage::createMethodCall(
                    QStringLiteral("org.kde.Solid.PowerManagement"),
                    QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
                    QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
                    QStringLiteral("brightness"));
                auto *wCur = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(curMsg, 600), self);
                connect(wCur, &QDBusPendingCallWatcher::finished, self, [self, wCur, maxVal] {
                    const QDBusMessage curReply = wCur->reply();
                    wCur->deleteLater();
                    if (!self) return;
                    if (curReply.type() == QDBusMessage::ReplyMessage && !curReply.arguments().isEmpty()) {
                        const int cur = curReply.arguments().first().toInt();
                        self->updateBrightness(qBound(0, qRound(cur * 100.0 / maxVal), 100), true);
                    }
                });
                return;
            }
        }
        // Fallback: /sys/class/backlight/*
        QDir bl(QStringLiteral("/sys/class/backlight"));
        for (const QString &dev : bl.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QFile fCur(bl.filePath(dev + QStringLiteral("/brightness")));
            QFile fMax(bl.filePath(dev + QStringLiteral("/max_brightness")));
            if (fCur.open(QIODevice::ReadOnly) && fMax.open(QIODevice::ReadOnly)) {
                const int cur = fCur.readAll().trimmed().toInt();
                const int mx = fMax.readAll().trimmed().toInt();
                if (mx > 0) {
                    self->updateBrightness(qBound(0, qRound(cur * 100.0 / mx), 100), true);
                    return;
                }
            }
        }
        self->updateBrightness(0, false);
    });
}

void SystemStatusMonitor::refreshLinuxBattery()
{
    auto system = QDBusConnection::systemBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.UPower"),
        QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("GetAll"));
    msg.setArguments({QStringLiteral("org.freedesktop.UPower.Device")});
    auto *w = new QDBusPendingCallWatcher(system.asyncCall(msg, 600), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusPendingReply<QVariantMap> reply(*w);
        w->deleteLater();
        if (!self || reply.isError()) return;
        const QVariantMap props = reply.value();
        SystemStatusSnapshot next = self->m_snapshot;
        next.batteryPresent = props.value(QStringLiteral("IsPresent")).toBool();
        next.batteryPercent = qBound(0, qRound(props.value(QStringLiteral("Percentage")).toDouble()), 100);
        const uint state = props.value(QStringLiteral("State")).toUInt();
        next.batteryPluggedIn = (state == 1 || state == 4 || state == 5);
        self->emitIfChanged(next);
    });
}

void SystemStatusMonitor::refreshLinuxNetwork()
{
    auto system = QDBusConnection::systemBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.NetworkManager"),
        QStringLiteral("/org/freedesktop/NetworkManager"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    msg.setArguments({QStringLiteral("org.freedesktop.NetworkManager"), QStringLiteral("ActiveConnections")});
    auto *w = new QDBusPendingCallWatcher(system.asyncCall(msg, 600), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;

        const QDBusVariant dv = reply.arguments().first().value<QDBusVariant>();
        const auto activePaths = qdbus_cast<QList<QDBusObjectPath>>(dv.variant());
        if (activePaths.isEmpty()) {
            SystemStatusSnapshot next = self->m_snapshot;
            next.networkConnected = false;
            next.signalQuality = 0;
            next.networkText = QStringLiteral("未联网");
            self->emitIfChanged(next);
            return;
        }

        struct NetGather {
            int pending = 0;
            int bestPrio = 0;
            int bestQuality = 0;
            QString bestText = QStringLiteral("未联网");
        };
        auto gather = std::make_shared<NetGather>();
        gather->pending = activePaths.size();

        auto finishOne = [self, gather]() {
            if (--gather->pending > 0 || !self) return;
            SystemStatusSnapshot next = self->m_snapshot;
            next.networkConnected = (gather->bestPrio > 0);
            next.signalQuality = gather->bestPrio > 0 ? gather->bestQuality : 0;
            next.networkText = gather->bestText;
            self->emitIfChanged(next);
        };

        auto sysBus = QDBusConnection::systemBus();
        for (const QDBusObjectPath &p : activePaths) {
            auto acMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.freedesktop.NetworkManager"),
                p.path(),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("GetAll"));
            acMsg.setArguments({QStringLiteral("org.freedesktop.NetworkManager.Connection.Active")});
            auto *acW = new QDBusPendingCallWatcher(sysBus.asyncCall(acMsg, 600), self);
            connect(acW, &QDBusPendingCallWatcher::finished, self, [self, acW, gather, finishOne] {
                const QDBusPendingReply<QVariantMap> acReply(*acW);
                acW->deleteLater();
                if (!self || acReply.isError()) { finishOne(); return; }
                const QVariantMap props = acReply.value();
                if (props.value(QStringLiteral("State")).toUInt() != 2) { finishOne(); return; }
                const QString type = props.value(QStringLiteral("Type")).toString();
                const QString id = props.value(QStringLiteral("Id")).toString();
                const bool isDefault = props.value(QStringLiteral("Default")).toBool() ||
                                       props.value(QStringLiteral("Default6")).toBool();
                const int defaultBoost = isDefault ? 10 : 0;
                if (type == QLatin1String("802-3-ethernet")) {
                    const int prio = 3 + defaultBoost;
                    if (prio > gather->bestPrio) {
                        gather->bestPrio = prio;
                        gather->bestQuality = 100;
                        gather->bestText = id.isEmpty() ? QStringLiteral("有线网络") : (QStringLiteral("有线 · ") + id);
                    }
                    finishOne();
                } else if (type == QLatin1String("802-11-wireless")) {
                    const auto apPath = qdbus_cast<QDBusObjectPath>(props.value(QStringLiteral("SpecificObject")));
                    if (!apPath.path().isEmpty() && apPath.path() != QLatin1String("/")) {
                        auto apMsg = QDBusMessage::createMethodCall(
                            QStringLiteral("org.freedesktop.NetworkManager"),
                            apPath.path(),
                            QStringLiteral("org.freedesktop.DBus.Properties"),
                            QStringLiteral("Get"));
                        apMsg.setArguments({QStringLiteral("org.freedesktop.NetworkManager.AccessPoint"),
                                            QStringLiteral("Strength")});
                        auto *apW = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(apMsg, 500), self);
                        connect(apW, &QDBusPendingCallWatcher::finished, self, [apW, gather, id, isDefault, defaultBoost, finishOne] {
                            int strength = 75;
                            const QDBusMessage apReply = apW->reply();
                            apW->deleteLater();
                            if (apReply.type() == QDBusMessage::ReplyMessage && !apReply.arguments().isEmpty()) {
                                const QDBusVariant v = apReply.arguments().first().value<QDBusVariant>();
                                strength = qBound(0, static_cast<int>(v.variant().toUInt()), 100);
                            }
                            // Local AP / Hotspot connections report Strength=0 and are not default-route:
                            // never let a local hotspot override the real 4G/Ethernet upstream signal!
                            if (!isDefault && strength == 0) {
                                finishOne();
                                return;
                            }
                            const int displayStrength = (isDefault && strength == 0) ? 20 : strength;
                            const int prio = 2 + defaultBoost;
                            if (prio > gather->bestPrio || (prio == gather->bestPrio && displayStrength > gather->bestQuality)) {
                                gather->bestPrio = prio;
                                gather->bestQuality = displayStrength;
                                gather->bestText = (id.isEmpty() ? QStringLiteral("Wi-Fi") : id) +
                                                   QStringLiteral(" (%1%)").arg(displayStrength);
                            }
                            finishOne();
                        });
                    } else if (isDefault) {
                        const int prio = 2 + defaultBoost;
                        if (prio > gather->bestPrio) {
                            gather->bestPrio = prio;
                            gather->bestQuality = 75;
                            gather->bestText = id.isEmpty() ? QStringLiteral("Wi-Fi") : id;
                        }
                        finishOne();
                    } else {
                        finishOne();
                    }
                } else if (type == QLatin1String("gsm") || type == QLatin1String("cdma")) {
                    const int prio = 1 + defaultBoost;
                    if (prio > gather->bestPrio) {
                        gather->bestPrio = prio;
                        gather->bestQuality = 80;
                        gather->bestText = id.isEmpty() ? QStringLiteral("4G 移动网络") : id;
                    }
                    finishOne();
                } else {
                    finishOne();
                }
            });
        }
    });
}

void SystemStatusMonitor::refreshLinuxInputMethod()
{
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.fcitx.Fcitx5"),
        QStringLiteral("/controller"),
        QStringLiteral("org.fcitx.Fcitx.Controller1"),
        QStringLiteral("CurrentInputMethod"));
    auto *w = new QDBusPendingCallWatcher(session.asyncCall(msg, 400), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self) return;
        const QString prevLabel = self->m_snapshot.inputLabel;
        const bool hadInput = self->m_snapshot.inputPresent;
        SystemStatusSnapshot next = self->m_snapshot;
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QString im = reply.arguments().first().toString();
            next.inputLabel = mapFcitxToLabel(im);
            next.inputPresent = !next.inputLabel.isEmpty();
            next.inputDescription = (next.inputLabel == QStringLiteral("双")) ? QStringLiteral("双拼") : QStringLiteral("English");
        } else {
            next.inputPresent = false;
            next.inputLabel.clear();
        }
        const bool switched = hadInput && next.inputPresent && (next.inputLabel != prevLabel);
        self->emitIfChanged(next);
        if (switched) {
            emit self->inputMethodActivity(next.inputLabel);
        }
    });
}

void SystemStatusMonitor::refreshLinuxCamera()
{
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.mynix.CameraStatus"),
        QStringLiteral("/org/mynix/CameraStatus"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    msg.setArguments({QStringLiteral("org.mynix.CameraStatus"), QStringLiteral("Users")});
    auto *w = new QDBusPendingCallWatcher(session.asyncCall(msg, 400), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self) return;
        SystemStatusSnapshot next = self->m_snapshot;
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusVariant dv = reply.arguments().first().value<QDBusVariant>();
            next.cameraUsers = dv.variant().toStringList();
            next.cameraActive = !next.cameraUsers.isEmpty();
        } else {
            next.cameraUsers.clear();
            next.cameraActive = false;
        }
        self->emitIfChanged(next);
    });
}

void SystemStatusMonitor::refreshLinuxVirtualDesktops()
{
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/VirtualDesktopManager"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("GetAll"));
    msg.setArguments({QStringLiteral("org.kde.KWin.VirtualDesktopManager")});
    auto *w = new QDBusPendingCallWatcher(session.asyncCall(msg, 500), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusPendingReply<QVariantMap> reply(*w);
        w->deleteLater();
        if (!self || reply.isError()) return;
        const QVariantMap props = reply.value();
        const QString currentId = props.value(QStringLiteral("current")).toString();
        const QList<VirtualDesktopInfo> list =
            parseKWinDesktopsVariant(props.value(QStringLiteral("desktops")), currentId);
        if (list.isEmpty()) return;
        SystemStatusSnapshot next = self->m_snapshot;
        next.virtualDesktops = list;
        self->emitIfChanged(next);
    });
}

void SystemStatusMonitor::refreshLinuxMic()
{
    const QString pactl = SystemStatusInternal::statusExecutable(QStringLiteral("pactl"));
    if (pactl.isEmpty()) return;

    auto *proc = new SystemStatusInternal::SafeStatusProcess(this);
    QPointer<SystemStatusMonitor> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc](int code, QProcess::ExitStatus status) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        if (!self || status != QProcess::NormalExit || code != 0) return;

        QStringList users;
        const QStringList blocks = out.split(QStringLiteral("Source Output #"), Qt::SkipEmptyParts);
        for (const QString &blk : blocks) {
            if (blk.contains(QStringLiteral("Corked: yes"), Qt::CaseInsensitive)) continue;
            if (blk.contains(QStringLiteral(".monitor"), Qt::CaseInsensitive)) continue;
            if (blk.contains(QStringLiteral("pavucontrol"), Qt::CaseInsensitive) ||
                blk.contains(QStringLiteral("plasma-pa"), Qt::CaseInsensitive) ||
                blk.contains(QStringLiteral("Peak detect"), Qt::CaseInsensitive))
                continue;
            QRegularExpression nameRe(QStringLiteral("application\\.name = \"([^\"]+)\""));
            const auto m = nameRe.match(blk);
            const QString appName = m.hasMatch() ? m.captured(1) : QStringLiteral("录音应用");
            if (!users.contains(appName)) users.append(appName);
        }

        SystemStatusSnapshot next = self->m_snapshot;
        next.micUsers = users;
        next.micActive = !users.isEmpty();
        self->emitIfChanged(next);
    });
    proc->start(pactl, {QStringLiteral("list"), QStringLiteral("source-outputs")});
}

#endif // Q_OS_LINUX
