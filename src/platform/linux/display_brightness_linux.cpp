#include "display_brightness.h"
#include "display_brightness_linux_p.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QElapsedTimer>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QThreadPool>
#include <QRunnable>
#include <QTimer>
#include <memory>

namespace {
using namespace LinuxBrightness;
using Result = std::function<void(QList<DisplayBrightnessInfo>)>;

class LinuxBackend final : public QObject, public DisplayBrightnessBackend {
public:
    LinuxBackend()
    {
        if (QCoreApplication::instance()) moveToThread(QCoreApplication::instance()->thread());
    }
    void query(Result callback) override
    {
        QMetaObject::invokeMethod(this, [this, callback = std::move(callback)]() mutable {
            if (!callback) return;
            if (!hardwareAllowed()) { callback({}); return; }
            if (!m_busy && m_pending.isEmpty() && m_snapshotTime.isValid()
                && m_snapshotTime.elapsed() < 1500) { callback(snapshot()); return; }
            // Bound subscribers as well as child processes. Excess callers get
            // the last complete snapshot; callbacks are always asynchronous.
            if (m_callbacks.size() >= 32) { callback(snapshot()); return; }
            m_callbacks.append(std::move(callback));
            m_queryWanted = true;
            schedule();
        }, Qt::QueuedConnection);
    }
    void set(const QString &id, int value) override
    {
        QMetaObject::invokeMethod(this, [this, id, value] {
            if (!hardwareAllowed() || id.size() > 256) return;
            const auto it = std::find_if(m_displays.cbegin(), m_displays.cend(),
                [&](const BrightnessDevice &d) { return d.info.id == id && d.info.controllable; });
            if (it == m_displays.cend()) return;
            m_pending[id] = qBound(0, value, 100);
            schedule();
        }, Qt::QueuedConnection);
    }
private:
    QList<BrightnessDevice> m_displays, m_work;
    QList<Result> m_callbacks;
    QMap<QString, int> m_pending;
    QString m_ddc;
    bool m_busy = false, m_scheduled = false, m_queryWanted = false;
    QElapsedTimer m_detectionTime, m_snapshotTime;
    int m_probe = 0, m_writesSinceQuery = 0;
    QHash<int, QString> m_detected;

    static bool hardwareAllowed()
    {
        if (qgetenv("FLOATINGBALL_TEST_NO_HARDWARE") == "1"
            || !qobject_cast<QGuiApplication *>(QCoreApplication::instance())) return false;
        const QString platform = QGuiApplication::platformName();
        return platform != "offscreen" && platform != "minimal";
    }

    template<typename Work, typename Callback> void background(Work work, Callback callback)
    {
        QThreadPool::globalInstance()->start(QRunnable::create(
            [this, work = std::move(work), callback = std::move(callback)]() mutable {
                auto result = work();
                QMetaObject::invokeMethod(this, [callback = std::move(callback), result = std::move(result)]() mutable {
                    callback(std::move(result));
                }, Qt::QueuedConnection);
            }));
    }
    QList<ScreenMetadata> screenMetadata() const
    {
        QList<ScreenMetadata> screens;
        for (QScreen *screen : QGuiApplication::screens()) {
            if (screens.size() >= 64) break;
            screens.append({screen->name(), screen == QGuiApplication::primaryScreen()});
        }
        return screens;
    }
    void scan(std::function<void(QList<BrightnessDevice>)> callback)
    {
        // QScreen belongs to the GUI thread; sysfs (notably EDID) may block.
        const auto screens = screenMetadata();
        background([screens] { return inventory(screens); }, std::move(callback));
    }

    QList<DisplayBrightnessInfo> snapshot() const
    {
        QList<DisplayBrightnessInfo> result;
        for (const BrightnessDevice &d : m_displays) result.append(d.info);
        return result;
    }
    void schedule()
    {
        if (m_busy || m_scheduled) return;
        m_scheduled = true;
        QTimer::singleShot(0, this, [this] { m_scheduled = false; pump(); });
    }
    void pump()
    {
        if (m_busy) return;
        if (!m_pending.isEmpty() && (!m_queryWanted || m_writesSinceQuery < 4)) {
            const QString id = m_pending.firstKey();
            const int value = m_pending.take(id);
            const auto it = std::find_if(m_displays.cbegin(), m_displays.cend(),
                [&](const BrightnessDevice &d) { return d.info.id == id && d.info.controllable; });
            if (it == m_displays.cend()) { schedule(); return; }
            m_busy = true;
            m_writesSinceQuery = qMin(4, m_writesSinceQuery + 1);
            write(*it, value);
            return;
        }
        if (!m_queryWanted) return;
        m_queryWanted = false;
        m_writesSinceQuery = 0;
        m_busy = true;
        scan([this](QList<BrightnessDevice> displays) {
            m_work = std::move(displays);
            m_ddc = QStandardPaths::findExecutable("ddcutil");
            m_detected.clear();
            m_probe = 0;
            m_detectionTime.start();
            bool candidate = false;
            for (const BrightnessDevice &d : m_work)
                candidate |= !d.info.isBuiltIn && d.bus >= 0 && !d.identity.isEmpty();
            if (m_ddc.isEmpty() || !candidate) { solidFallback(); return; }
            process({"detect", "--verbose"}, 7000, [this](bool ok, const QByteArray &bytes) {
                if (ok) m_detected = detectedBuses(bytes);
                probeNext();
            });
        });
    }
    // One process at a time, bounded output, deterministic locale and timeout.
    // No shell, detached process, waitFor*, nested event loop or blocking DBus.
    void process(const QStringList &arguments, int timeout,
                 std::function<void(bool, QByteArray)> callback)
    {
        auto *child = new QProcess(this);
        auto *timer = new QTimer(child);
        timer->setSingleShot(true);
        struct State { QByteArray output; bool done = false, failed = false; };
        const auto state = std::make_shared<State>();
        const auto collect = [child, state] {
            if (state->failed) return;
            const qint64 remaining = 131072 - state->output.size();
            if (child->bytesAvailable() > remaining) {
                state->failed = true;
                child->kill();
                return;
            }
            state->output += child->read(remaining);
        };
        const auto complete = [child, timer, state, collect, callback = std::move(callback)](bool ok) {
            if (state->done) return;
            state->done = true;
            timer->stop();
            collect();
            callback(ok && !state->failed, state->output);
            child->deleteLater();
        };
        connect(child, &QProcess::readyReadStandardOutput, this, collect);
        connect(child, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [complete](int code, QProcess::ExitStatus status) { complete(code == 0 && status == QProcess::NormalExit); });
        connect(child, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) complete(false);
        });
        connect(timer, &QTimer::timeout, this, [child, state] { state->failed = true; child->kill(); });
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("LC_ALL", "C");
        child->setProcessEnvironment(environment);
        child->setProgram(m_ddc);
        child->setArguments(arguments);
        child->setStandardInputFile(QProcess::nullDevice());
        child->setStandardErrorFile(QProcess::nullDevice());
        timer->start(timeout);
        child->start();
    }
    void probeNext()
    {
        // At most 32 probes and 25 seconds per inventory. Unprobed displays
        // remain visible as unsupported, including when ddcutil is absent.
        if (m_detectionTime.elapsed() >= 22000) { solidFallback(); return; }
        while (m_probe < m_work.size() && m_probe < 64) {
            const int index = m_probe++;
            const BrightnessDevice d = m_work[index];
            if (index >= 32 || d.info.isBuiltIn || !m_detected.contains(d.bus)
                || (!m_detected.value(d.bus).isEmpty() && m_detected.value(d.bus) != d.connector)) continue;
            background([d] { return sameDdc(d); }, [this, index, d](bool matches) {
                const int timeout = qMin(3000, int(25000 - m_detectionTime.elapsed()));
                if (!matches || timeout <= 0) { probeNext(); return; }
                process({"getvcp", "10", "--terse", "--bus", QString::number(d.bus)}, timeout,
                    [this, index, d](bool ok, const QByteArray &bytes) {
                        background([d, ok, bytes] {
                            BrightnessDevice target = d;
                            int current = 0, maximum = 0;
                            if (ok && vcp(bytes, current, maximum) && sameDdc(d)) {
                                target.control = BrightnessDevice::Ddc;
                                target.minimum = 0; // MCCS continuous luminance has a zero minimum.
                                target.maximum = maximum;
                                target.info.percent = percent(current, 0, maximum);
                                const QFileInfo device("/dev/i2c-" + QString::number(d.bus));
                                target.info.controllable = device.isReadable() && device.isWritable();
                                target.info.backend = target.info.controllable ? "ddcutil" : "ddcutil-read-only";
                            }
                            return target;
                        }, [this, index](BrightnessDevice target) {
                            m_work[index] = std::move(target);
                            probeNext();
                        });
                    });
            });
            return;
        }
        solidFallback();
    }
    void dbus(const QString &method, const QVariantList &arguments,
              std::function<void(bool, QVariant)> callback)
    {
        auto message = QDBusMessage::createMethodCall("org.kde.Solid.PowerManagement",
            "/org/kde/Solid/PowerManagement/Actions/BrightnessControl",
            "org.kde.Solid.PowerManagement.Actions.BrightnessControl", method);
        message.setArguments(arguments);
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 1200), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [watcher, callback = std::move(callback)] {
                const QDBusMessage reply = watcher->reply();
                watcher->deleteLater();
                callback(reply.type() == QDBusMessage::ReplyMessage,
                    reply.arguments().isEmpty() ? QVariant() : reply.arguments().first());
            });
    }
    void solidFallback()
    {
        // Solid's API controls the built-in panel backlight: use it only when
        // there is one unambiguous internal panel eligible for Solid fallback.
        int targetIndex = -1, eligibleCount = 0;
        for (int i = 0; i < m_work.size(); ++i) {
            if (m_work[i].solidEligible) { targetIndex = i; ++eligibleCount; }
        }
        if (eligibleCount != 1 || targetIndex < 0 || m_work[targetIndex].info.controllable) {
            finishQuery(); return;
        }
        dbus("brightnessMax", {}, [this, targetIndex](bool ok, const QVariant &value) {
            bool converted = false;
            const qlonglong maximum = value.toLongLong(&converted);
            if (!ok || !converted || maximum <= 0 || maximum > std::numeric_limits<int>::max()) {
                finishQuery(); return;
            }
            dbus("brightness", {}, [this, targetIndex, maximum](bool success, const QVariant &v) {
                bool valid = false;
                const qlonglong current = v.toLongLong(&valid);
                if (success && valid && current >= 0 && current <= maximum && targetIndex < m_work.size()) {
                    BrightnessDevice &d = m_work[targetIndex];
                    d.control = BrightnessDevice::Solid;
                    d.minimum = 0;
                    d.maximum = int(maximum);
                    d.info.percent = percent(int(current), d.minimum, d.maximum);
                    d.info.controllable = true;
                    d.info.backend = "kde-solid";
                }
                finishQuery();
            });
        });
    }
    void finishQuery()
    {
        // Requests arriving during detection share this complete snapshot.
        m_queryWanted = false;
        m_displays = std::move(m_work);
        m_snapshotTime.start();
        const auto result = snapshot();
        auto callbacks = std::move(m_callbacks);
        m_callbacks.clear();
        m_busy = false;
        for (const auto &callback : callbacks) callback(result);
        schedule();
    }
    void finishWrite(const BrightnessDevice &display, int value, bool ok)
    {
        for (BrightnessDevice &d : m_displays) {
            if (d.info.id != display.info.id) continue;
            if (ok) d.info.percent = percent(raw(value, d.minimum, d.maximum), d.minimum, d.maximum);
            else {
                d.info.controllable = false;
                d.info.backend += "-unavailable";
                m_snapshotTime.invalidate();
            }
        }
        m_busy = false;
        schedule();
    }
    void write(const BrightnessDevice &d, int value)
    {
        if (d.control == BrightnessDevice::Sysfs) {
            const auto screens = screenMetadata();
            background([d, value, screens] {
                if (!sameSysfs(d, screens) || !QFileInfo(d.controlPath + "/brightness").isWritable()) return false;
                QFile file(d.controlPath + "/brightness");
                const QByteArray bytes = QByteArray::number(raw(value, d.minimum, d.maximum)) + '\n';
                return file.open(QIODevice::WriteOnly | QIODevice::Unbuffered)
                    && file.write(bytes) == bytes.size();
            }, [this, d, value](bool ok) { finishWrite(d, value, ok); });
        } else if (d.control == BrightnessDevice::Ddc) {
            if (m_ddc.isEmpty()) { finishWrite(d, value, false); return; }
            // Refresh capability before each write; never reuse another display's
            // range after a hotplug, and serialize/coalesce slider updates.
            background([d] { return sameDdc(d); }, [this, d, value](bool matches) {
                if (!matches) { finishWrite(d, value, false); return; }
                process({"getvcp", "10", "--terse", "--bus", QString::number(d.bus)}, 2500,
                    [this, d, value](bool ok, const QByteArray &bytes) {
                        background([d, ok, bytes] {
                            int current = 0, maximum = 0;
                            return ok && vcp(bytes, current, maximum) && maximum == d.maximum && sameDdc(d);
                        }, [this, d, value](bool valid) {
                            if (!valid) { finishWrite(d, value, false); return; }
                            // A newer slider request supersedes this unsent value.
                            const int latest = m_pending.contains(d.info.id) ? m_pending.take(d.info.id) : value;
                            process({"setvcp", "10", QString::number(raw(latest, 0, d.maximum)),
                                "--bus", QString::number(d.bus)}, 2500,
                                [this, d, latest](bool success, const QByteArray &) { finishWrite(d, latest, success); });
                        });
                    });
            });
        } else if (d.control == BrightnessDevice::Solid) {
            scan([this, d, value](const QList<BrightnessDevice> &current) {
                const BrightnessDevice *matched = nullptr;
                int eligibleCount = 0;
                for (const BrightnessDevice &candidate : current) {
                    if (candidate.solidEligible) { matched = &candidate; ++eligibleCount; }
                }
                if (eligibleCount != 1 || !matched || matched->info.id != d.info.id
                    || matched->info.controllable
                    || matched->connector != d.connector || matched->path != d.path
                    || matched->identity != d.identity || matched->controlPath != d.controlPath) {
                    finishWrite(d, value, false); return;
                }
                dbus("brightnessMax", {}, [this, d, value](bool ok, const QVariant &maximum) {
                    bool valid = false;
                    if (!ok || maximum.toLongLong(&valid) != d.maximum || !valid) {
                        finishWrite(d, value, false); return;
                    }
                    const int latest = m_pending.contains(d.info.id) ? m_pending.take(d.info.id) : value;
                    dbus("setBrightness", {raw(latest, d.minimum, d.maximum)},
                        [this, d, latest](bool success, const QVariant &) { finishWrite(d, latest, success); });
                });
            });
        } else finishWrite(d, value, false);
    }
};
} // namespace

DisplayBrightnessBackend &platformDisplayBrightnessBackend()
{
    // Process lifetime singleton: no shutdown callback can race its destruction.
    static auto *backend = new LinuxBackend;
    return *backend;
}
