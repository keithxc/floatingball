#include "singleinstance.h"
#include "keyboardpanelcommand.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#ifdef Q_OS_UNIX
#include <cerrno>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace {

constexpr int maxClients = 16;
constexpr int maxFrame = 32;
constexpr int requestTimeoutMs = 2500;

bool validCommand(const QByteArray &command)
{
    return command == "record" || command == "capture" || command == "show-clipboard"
        || command == "show-deck" || command == "show"
        || KeyboardPanelCommand::panelForCommand(command) != KeyboardPanelCommand::Panel::None;
}

#ifdef Q_OS_UNIX
bool trustedParentChain(QString dir)
{
    while (!dir.isEmpty()) {
        struct stat st{};
        if (::lstat(QFile::encodeName(dir).constData(), &st) != 0 || !S_ISDIR(st.st_mode)
            || (st.st_uid != geteuid() && st.st_uid != 0))
            return false;
        // A root-owned sticky directory (such as /tmp) protects an owned child.
        if ((st.st_mode & 0022) && !(st.st_uid == 0 && (st.st_mode & S_ISVTX)))
            return false;
        if (dir == QStringLiteral("/")) return true;
        dir = QFileInfo(dir).absolutePath();
    }
    return false;
}

bool privateDirectory(const QString &dir)
{
    struct stat st{};
    return ::lstat(QFile::encodeName(dir).constData(), &st) == 0
        && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && (st.st_mode & 0077) == 0
        && trustedParentChain(QFileInfo(dir).absolutePath());
}

QString privateChild(const QString &parent, const QString &name)
{
    const QString physical = QFileInfo(parent).canonicalFilePath();
    if (physical.isEmpty() || !trustedParentChain(physical)) return {};
    const QString child = QDir(physical).filePath(name);
    const QByteArray path = QFile::encodeName(child);
    if (::mkdir(path.constData(), 0700) != 0 && errno != EEXIST) return {};
    // Migrate the old application-owned cache directory if its mode came from umask.
    struct stat st{};
    if (::lstat(path.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != geteuid()
        || (st.st_mode & 0022)) return {};
    if ((st.st_mode & 0077) && ::chmod(path.constData(), 0700) != 0) return {};
    return privateDirectory(child) ? child : QString{};
}

bool fitsSocketPath(const QString &path)
{
    return QFile::encodeName(path).size() < qsizetype(sizeof(sockaddr_un::sun_path));
}

enum class SocketFile { Missing, OwnedSocket, Invalid };

struct SocketIdentity {
    dev_t device = 0;
    ino_t inode = 0;
};

SocketFile socketFile(const QString &path, SocketIdentity *identity = nullptr)
{
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
        return errno == ENOENT ? SocketFile::Missing : SocketFile::Invalid;
    if (!S_ISSOCK(st.st_mode) || st.st_uid != geteuid()) return SocketFile::Invalid;
    if (identity) *identity = {st.st_dev, st.st_ino};
    return SocketFile::OwnedSocket;
}
#endif

QString socketName(const QString &endpoint)
{
#ifdef Q_OS_WIN
    // Named pipes share one machine-wide namespace. Include the per-user directory.
    return QStringLiteral("dev.floatingball.") + QString::fromLatin1(
        QCryptographicHash::hash(endpoint.toUtf8(), QCryptographicHash::Sha256).toHex());
#else
    return endpoint;
#endif
}

enum class Handoff { Absent, Delivered, Failed };

Handoff forward(const QString &name, const QByteArray &command, QDeadlineTimer deadline)
{
    if (deadline.hasExpired()) return Handoff::Failed;
    QLocalSocket peer;
    peer.setReadBufferSize(4);
    peer.connectToServer(name);
    if (!peer.waitForConnected(int(qMin<qint64>(250, deadline.remainingTime())))) {
        const auto error = peer.error();
        if (error == QLocalSocket::ServerNotFoundError || error == QLocalSocket::ConnectionRefusedError)
            return Handoff::Absent;
#ifdef Q_OS_WIN
        // Windows named pipes return ERROR_PIPE_BUSY -> SocketTimeoutError when multiple
        // launchers connect concurrently before the primary spins its event loop.
        if (error == QLocalSocket::SocketTimeoutError)
            return Handoff::Absent;
#endif
        return Handoff::Failed;
    }
    const QByteArray frame = command + '\n';
    if (peer.write(frame) != frame.size()) return Handoff::Failed;
    while (peer.bytesToWrite() > 0) {
        if (deadline.hasExpired() || !peer.waitForBytesWritten(int(deadline.remainingTime())))
            return Handoff::Failed;
    }
    QByteArray reply;
    while (reply.size() < 3) {
        if (!peer.bytesAvailable()
            && (deadline.hasExpired() || !peer.waitForReadyRead(int(deadline.remainingTime()))))
            return Handoff::Failed;
        reply += peer.readAll();
    }
    return reply == "ok\n" ? Handoff::Delivered : Handoff::Failed;
}

} // namespace

QString SingleInstance::defaultEndpoint()
{
#ifdef Q_OS_UNIX
    QString dir;
#ifdef Q_OS_MACOS
    dir = privateChild(QDir::homePath() + QStringLiteral("/Library/Caches"),
                       QStringLiteral("dev.floatingball.FloatingBall"));
    const QString leaf = QStringLiteral("instance.sock");
#else
    dir = QFileInfo(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)).canonicalFilePath();
    const QString leaf = QStringLiteral("floatingball.sock");
#endif
    if (!dir.isEmpty() && privateDirectory(dir)) {
        const QString path = QDir(dir).filePath(leaf);
        if (fitsSocketPath(path)) return path;
    }
    // A predictable socket directly in shared /tmp cannot establish server identity.
    dir = privateChild(QStringLiteral("/tmp"), QStringLiteral("floatingball-%1").arg(geteuid()));
    return dir.isEmpty() ? QString{} : QDir(dir).filePath(leaf);
#else
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) return {};
    return QDir(dir).filePath(QStringLiteral("instance"));
#endif
}

SingleInstance::Result SingleInstance::start(const QString &endpoint, const QByteArray &command)
{
    if (!QDir::isAbsolutePath(endpoint) || !validCommand(command)) return Result::Failed;
#ifdef Q_OS_UNIX
    if (!fitsSocketPath(endpoint) || !privateDirectory(QFileInfo(endpoint).absolutePath())
        || socketFile(endpoint) == SocketFile::Invalid)
        return Result::Failed;
#endif
    const QString name = socketName(endpoint);
    auto lock = std::make_unique<QLockFile>(endpoint + QStringLiteral(".lock"));
    lock->setStaleLockTime(0);
    QDeadlineTimer deadline(requestTimeoutMs);
    do {
        const bool elected = lock->tryLock(0);
        if (!elected && lock->error() != QLockFile::LockFailedError) return Result::Failed;
#ifdef Q_OS_UNIX
        SocketIdentity probedIdentity;
        const auto probedFile = socketFile(endpoint, &probedIdentity);
        if (probedFile == SocketFile::Invalid) return Result::Failed;
#endif
        // Also probe when elected: older primaries at the private endpoint had no lock.
        const Handoff result = forward(name, command, deadline);
        if (result == Handoff::Delivered) return Result::Forwarded;
        if (result == Handoff::Failed) return Result::Failed;
        if (elected) {
#ifdef Q_OS_UNIX
            SocketIdentity currentIdentity;
            const auto existing = socketFile(endpoint, &currentIdentity);
            if (existing == SocketFile::Invalid) return Result::Failed;
            // Only remove the owned socket that actually refused our probe. A
            // legacy primary has no election lock and may have appeared meanwhile.
            if (existing == SocketFile::OwnedSocket
                && (probedFile != SocketFile::OwnedSocket
                    || currentIdentity.device != probedIdentity.device
                    || currentIdentity.inode != probedIdentity.inode))
                return Result::Failed;
            if (existing == SocketFile::OwnedSocket && !QLocalServer::removeServer(name))
                return Result::Failed;
#endif
#ifndef Q_OS_UNIX
            m_server.setSocketOptions(QLocalServer::UserAccessOption);
#endif
            m_server.setMaxPendingConnections(maxClients);
            if (!m_server.listen(name)) return Result::Failed;
            m_lock = std::move(lock);
            return Result::Primary;
        }
        QThread::msleep(10);
    } while (!deadline.hasExpired());
    return Result::Failed;
}

void SingleInstance::receive(QObject *context, std::function<void(const QByteArray &)> dispatch)
{
    auto accept = [this, context, dispatch = std::move(dispatch)] {
        while (QLocalSocket *client = m_server.nextPendingConnection()) {
            if (m_clients >= maxClients || client->state() != QLocalSocket::ConnectedState) {
                client->abort();
                client->deleteLater();
                continue;
            }
            ++m_clients;
            QObject::connect(client, &QLocalSocket::disconnected, &m_server, [this, client] {
                --m_clients;
                client->deleteLater();
            });
            client->setReadBufferSize(maxFrame + 1);
            auto *timeout = new QTimer(client);
            timeout->setSingleShot(true);
            QObject::connect(timeout, &QTimer::timeout, client, &QLocalSocket::abort);
            timeout->start(requestTimeoutMs);
            auto read = [client, dispatch, timeout] {
                if (!timeout->isActive()) return;
                // The extra byte distinguishes a full frame from an oversized
                // stream without ever buffering an unbounded request. A frame
                // includes its newline; EOF alone is never a delimiter.
                if (client->bytesAvailable() > maxFrame) {
                    client->abort();
                    return;
                }
                if (!client->canReadLine()) {
                    if (client->bytesAvailable() == maxFrame) client->abort();
                    return;
                }
                timeout->stop();
                const QByteArray command = client->readLine(maxFrame).chopped(1);
                // One command per connection. Do not interpret JSON, trim input,
                // or accept an otherwise valid prefix of a coalesced request.
                if (client->bytesAvailable() || !validCommand(command)) {
                    client->abort();
                    return;
                }
                QPointer<QLocalSocket> guard(client);
                dispatch(command);
                if (guard && guard->state() == QLocalSocket::ConnectedState) {
                    guard->write("ok\n");
                    guard->disconnectFromServer();
                }
            };
            QObject::connect(client, &QLocalSocket::readyRead, context, read);
            if (client->bytesAvailable()) read();
        }
    };
    QObject::connect(&m_server, &QLocalServer::newConnection, context, accept);
    accept();
}
