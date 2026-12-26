#pragma once

#ifdef Q_OS_LINUX
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace AppDockKWin {
inline bool authenticatedPublisher(const QString &owner, const QString &sender)
{
    return owner.startsWith(QLatin1Char(':')) && sender == owner;
}

inline QString compositorOwner()
{
    auto *interface = QDBusConnection::sessionBus().interface();
    if (!interface) return {};
    const auto owner = interface->serviceOwner(QStringLiteral("org.kde.KWin"));
    return owner.isValid() ? owner.value() : QString();
}

// All operations for this registration go to the same unique bus peer, even
// if a replacement compositor takes over the well-known name between replies.
class ScriptRegistration final : public QObject {
public:
    static ScriptRegistration *start(const QString &peer, const QString &body, QObject *parent, bool oneShot)
    {
        if (!peer.startsWith(QLatin1Char(':')) || !parent) return nullptr;
        const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        struct stat st{};
        if (runtime.isEmpty() || ::lstat(QFile::encodeName(runtime).constData(), &st) != 0 ||
            !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid() || (st.st_mode & 0077) != 0)
            return nullptr;

        auto dir = std::make_unique<QTemporaryDir>(runtime + QStringLiteral("/floatingball-XXXXXX"));
        if (!dir->isValid()) return nullptr;
        QFile script(dir->filePath(QStringLiteral("script.js")));
        const QByteArray bytes = body.toUtf8();
        if (!script.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            script.write(bytes) != bytes.size() || !script.flush()) return nullptr;
        script.close();

        auto *registration = new ScriptRegistration(peer, parent);
        registration->directory = std::move(dir);
        auto msg = registration->method(QStringLiteral("loadScript"));
        msg.setArguments({script.fileName(), registration->name});
        auto *load = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 1500), registration);
        connect(load, &QDBusPendingCallWatcher::finished, registration, [registration, oneShot, load] {
            QDBusPendingReply<int> reply = *load;
            load->deleteLater();
            if (reply.isError() || reply.value() < 0) {
                registration->deleteLater();
                return;
            }
            registration->run(reply.value(), oneShot);
        });
        return registration;
    }

    ~ScriptRegistration() override
    {
        // Messages on this bus connection are ordered. Even if load/run is
        // still outstanding, an unload queued here follows it exactly once.
        auto msg = method(QStringLiteral("unloadScript"));
        msg.setArguments({name});
        QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
    }

private:
    ScriptRegistration(const QString &peer, QObject *parent)
        : QObject(parent), destination(peer), name(QStringLiteral("floatingball_") +
            QUuid::createUuid().toString(QUuid::Id128)) {}

    QDBusMessage method(const QString &member) const
    {
        return QDBusMessage::createMethodCall(destination, QStringLiteral("/Scripting"),
            QStringLiteral("org.kde.kwin.Scripting"), member);
    }

    void run(int id, bool oneShot)
    {
        const auto msg = QDBusMessage::createMethodCall(destination,
            QStringLiteral("/Scripting/Script%1").arg(id),
            QStringLiteral("org.kde.kwin.Script"), QStringLiteral("run"));
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 2000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, oneShot] {
            QDBusPendingReply<> result = *watcher;
            watcher->deleteLater();
            if (result.isError()) { deleteLater(); return; }
            // KWin has finished evaluating the file. The long-lived bridge
            // retains only its registration and signal handlers from now on.
            directory.reset();
            if (oneShot) deleteLater();
        });
    }

    QString destination;
    QString name;
    std::unique_ptr<QTemporaryDir> directory;
};
} // namespace AppDockKWin
#endif
