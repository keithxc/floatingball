#include "singleinstance.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cstdio>
#include <memory>
#include <vector>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace {

bool until(const std::function<bool()> &condition, int timeoutMs = 5000)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!condition() && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return condition();
}

bool check(bool ok, const char *description)
{
    if (!ok) std::fprintf(stderr, "FAILED: %s\n", description);
    return ok;
}

#ifdef Q_OS_UNIX
bool socketCases(const QString &endpoint)
{
    SingleInstance server;
    if (!check(server.start(endpoint, "show") == SingleInstance::Result::Primary,
               "primary listens on the private endpoint")) return false;
    QStringList commands;
    server.receive(QCoreApplication::instance(), [&](const QByteArray &cmd) {
        commands.push_back(QString::fromLatin1(cmd));
    });

    QLocalSocket peer;
    peer.connectToServer(endpoint);
    if (!check(peer.waitForConnected(500), "connect to elected primary")) return false;
    peer.write("show-");
    peer.flush();
    QCoreApplication::processEvents();
    if (!check(commands.isEmpty(), "partial command waits for delimiter")) return false;
    peer.write("deck\n");
    peer.flush();
    if (!check(until([&] { return commands.size() == 1 && peer.bytesAvailable() >= 3; })
               && commands.first() == "show-deck" && peer.readAll() == "ok\n",
               "segmented command dispatched once and acknowledged")) return false;

    for (const QByteArray &frame : {QByteArray("unknown\n"), QByteArray(40, 'a'),
                                    QByteArray("show\nrecord\n")}) {
        QLocalSocket invalid;
        invalid.connectToServer(endpoint);
        if (!invalid.waitForConnected(500)) return false;
        invalid.write(frame);
        invalid.flush();
        if (!check(until([&] { return invalid.state() == QLocalSocket::UnconnectedState; })
                   && invalid.bytesAvailable() == 0 && commands.size() == 1,
                   "invalid or excessive frame rejected without dispatch or ACK")) return false;
    }

    std::vector<std::unique_ptr<QLocalSocket>> idle;
    for (int i = 0; i < 16; ++i) {
        auto client = std::make_unique<QLocalSocket>();
        client->connectToServer(endpoint);
        if (!client->waitForConnected(500)) return false;
        idle.push_back(std::move(client));
        QCoreApplication::processEvents();
    }
    QLocalSocket excess;
    excess.connectToServer(endpoint);
    if (!excess.waitForConnected(500)) return false;
    if (!check(until([&] { return excess.state() == QLocalSocket::UnconnectedState; }, 800),
               "excess idle client is closed")) return false;
    return check(until([&] {
        for (const auto &client : idle)
            if (client->state() != QLocalSocket::UnconnectedState) return false;
        return true;
    }), "idle client deadline releases every slot");
}

bool badAck(const QString &endpoint, const QByteArray &reply)
{
    QLocalServer existing;
    if (!existing.listen(endpoint)) return false;
    QObject::connect(&existing, &QLocalServer::newConnection, &existing, [&] {
        auto *client = existing.nextPendingConnection();
        auto send = [client, reply] {
            if (!client->canReadLine()) return;
            client->readLine();
            if (!reply.isEmpty()) client->write(reply);
            client->disconnectFromServer();
        };
        QObject::connect(client, &QLocalSocket::readyRead, client, send);
        send();
    });
    QProcess secondary;
    secondary.start(QCoreApplication::applicationFilePath(), {"--expect-failure", endpoint});
    return check(secondary.waitForStarted()
                 && until([&] { return secondary.state() == QProcess::NotRunning; })
                 && secondary.exitStatus() == QProcess::NormalExit && secondary.exitCode() == 0,
                 "handoff requires valid acknowledgement and leaves existing primary intact");
}
#endif

int candidate(QCoreApplication &app, const QString &endpoint)
{
    SingleInstance instance;
    const auto result = instance.start(endpoint, "show");
    if (result == SingleInstance::Result::Failed) return 3;
    if (result == SingleInstance::Result::Forwarded) return 0;
    int requests = 0;
    instance.receive(&app, [&](const QByteArray &command) {
        if (command == "show" && ++requests == 3) QTimer::singleShot(25, &app, &QCoreApplication::quit);
    });
    QTimer::singleShot(6000, &app, &QCoreApplication::quit);
    app.exec();
    return requests == 3 ? 10 : 4;
}

bool election(const QString &endpoint)
{
    std::vector<std::unique_ptr<QProcess>> children;
    for (int i = 0; i < 4; ++i) {
        auto p = std::make_unique<QProcess>();
        p->start(QCoreApplication::applicationFilePath(), {"--candidate", endpoint});
        children.push_back(std::move(p));
    }
    int primaries = 0;
    for (auto &p : children) {
        if (!p->waitForFinished(8000) || p->exitStatus() != QProcess::NormalExit) return false;
        if (p->exitCode() == 10) ++primaries;
        else if (p->exitCode() != 0) return false;
    }
    return check(primaries == 1, "simultaneous launchers elect one primary and deliver every command");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 3 && args[1] == "--candidate") return candidate(app, args[2]);
    if (args.size() == 3 && args[1] == "--expect-failure") {
        SingleInstance instance;
        return instance.start(args[2], "show") == SingleInstance::Result::Failed ? 0 : 1;
    }

    // sockaddr_un on Darwin only allows 103 pathname bytes. Keep the socket/lock
    // in a short-lived private IPC directory even when the build path is longer.
#ifdef Q_OS_UNIX
    QTemporaryDir dir(QStringLiteral("/tmp/floatingball-ipc-test-XXXXXX"));
#else
    QTemporaryDir dir;
#endif
    if (!check(dir.isValid(), "create isolated IPC directory")) return 1;
    const QString base = QFileInfo(dir.path()).canonicalFilePath();
    const QString endpoint = QDir(base).filePath(QStringLiteral("test.sock"));
#ifdef Q_OS_UNIX
    if (!socketCases(endpoint) || !badAck(endpoint, "no\n") || !badAck(endpoint, {})) return 1;
    {
        SingleInstance instance;
        QFile existing(endpoint);
        if (!existing.open(QIODevice::WriteOnly)) return 1;
        existing.write("preserved");
        existing.close();
        if (!check(instance.start(endpoint, "show") == SingleInstance::Result::Failed
                   && QFileInfo(endpoint).size() == 9, "refuse to replace a non-socket path")) return 1;
        if (!existing.remove()) return 1;
        if (::chmod(QFile::encodeName(base).constData(), 0755) != 0) return 1;
        const bool rejected = instance.start(endpoint, "show") == SingleInstance::Result::Failed;
        if (::chmod(QFile::encodeName(base).constData(), 0700) != 0) return 1;
        if (!check(rejected, "refuse nonprivate endpoint directory")) return 1;
    }
#endif
    return election(endpoint) ? 0 : 1;
}
