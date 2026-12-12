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
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#endif

namespace {

const QList<QByteArray> keyboardCommands = {
    "keyboard-panel-deck", "keyboard-panel-clipboard", "keyboard-panel-control-center",
    "keyboard-panel-launcher", "keyboard-panel-settings"
};
const QList<QByteArray> invalidKeyboardCommands = {
    "keyboard-panel", "keyboard-panel-", "keyboard-panel-*", "keyboard-panel-unknown",
    "keyboard-panel-control", "keyboard-panel-control-center-extra", "keyboard-panel-Deck",
    "keyboard-panel-settings ", " keyboard-panel-settings", "keyboard-panel-settings\r",
    "keyboard-panel-deck clipboard", "keyboard-panel=deck", "--keyboard-panel deck",
    QByteArray("keyboard-panel-deck\0", 20)
};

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
// Every peer uses this test's private directory, never the application endpoint.
bool rejectedFrame(const QString &endpoint, const QByteArray &frame,
                   const QStringList &commands)
{
    const int before = commands.size();
    QLocalSocket peer;
    peer.connectToServer(endpoint);
    if (!check(peer.waitForConnected(500), "connect negative-case peer")) return false;
    if (peer.write(frame) != frame.size()) return false;
    peer.flush();
    return check(until([&] { return peer.state() == QLocalSocket::UnconnectedState; }, 1500)
                 && peer.readAll().isEmpty() && commands.size() == before,
                 "invalid frame closes without dispatch or ACK");
}

bool acceptedFrame(const QString &endpoint, const QByteArray &command, int split,
                   const QStringList &commands)
{
    const int before = commands.size();
    const QByteArray frame = command + '\n';
    QLocalSocket peer;
    peer.connectToServer(endpoint);
    if (!peer.waitForConnected(500)) return false;
    if (split > 0) {
        if (peer.write(frame.left(split)) != split) return false;
        peer.flush();
        // Let the real receiver observe the incomplete frame before its suffix.
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (!check(commands.size() == before, "no dispatch before newline")) return false;
    }
    const QByteArray suffix = frame.mid(split);
    if (peer.write(suffix) != suffix.size()) return false;
    peer.flush();
    return check(until([&] { return peer.state() == QLocalSocket::UnconnectedState; }, 1500)
                 && peer.readAll() == "ok\n" && commands.size() == before + 1
                 && commands.last() == QString::fromLatin1(command),
                 "every command split dispatches exactly once with legacy ACK");
}

bool framingProperties(const QString &endpoint, const QStringList &commands)
{
    const QList<QByteArray> valid = QList<QByteArray>{"record", "capture", "show-clipboard", "show-deck", "show"}
        + keyboardCommands;
    // Exhaust all two-part boundaries (including an unsplit frame) of every command.
    for (const auto &command : valid) {
        for (int split = 0; split <= command.size(); ++split)
            if (!acceptedFrame(endpoint, command, split, commands)) return false;
        for (const auto &second : valid)
            if (!rejectedFrame(endpoint, command + '\n' + second + '\n', commands)) return false;
    }
    const QList<QByteArray> invalid = {
        "\n", "unknown\n", "Show\n", " show\n", "show \n", "show\r\n",
        "show\n\n", "show\nx", "{}\n", "[]\n", "null\n", "true\n", "42\n",
        "\"show\"\n", "{\"command\":\"show\"}\n", "{bad json}\n",
        QByteArray("show\0\n", 6), QByteArray("show\n\0", 6), QByteArray("\xff\xfe\n", 3),
        QByteArray(31, 'x') + '\n', QByteArray(32, 'x'),
        QByteArray(32, 'x') + '\n', QByteArray(4096, 'x') + '\n'
    };
    for (const auto &frame : invalid)
        if (!rejectedFrame(endpoint, frame, commands)) return false;
    for (const auto &command : invalidKeyboardCommands)
        if (!rejectedFrame(endpoint, command + '\n', commands)) return false;
    for (const auto &command : keyboardCommands) {
        for (const auto &nearMiss : {command + 'x', command.left(command.size() - 1),
                                     command.toUpper(), command + '\0'})
            if (!rejectedFrame(endpoint, nearMiss + '\n', commands)) return false;
    }

    // Fixed-seed byte corpus: bounded count/length, reproducible on every host.
    quint32 state = 0x51a7c0de;
    auto next = [&] { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; };
    for (int sample = 0; sample < 64; ++sample) {
        QByteArray frame;
        const int length = int(next() % 80);
        for (int i = 0; i < length; ++i) frame.append(char(next() & 0xff));
        // A leading NUL ensures this corpus cannot accidentally become a command.
        frame.prepend('\0');
        frame.append('\n');
        if (!rejectedFrame(endpoint, frame, commands)) return false;
    }
    // EOF cannot complete any proper prefix, even when it is a whole command.
    const QByteArray longest = "keyboard-panel-control-center";
    for (int length = 0; length <= longest.size(); ++length) {
        const int before = commands.size();
        QLocalSocket peer;
        peer.connectToServer(endpoint);
        if (!peer.waitForConnected(500)) return false;
        const QByteArray prefix = longest.left(length);
        peer.write(prefix);
        peer.flush();
        peer.disconnectFromServer();
        if (!until([&] { return peer.state() == QLocalSocket::UnconnectedState; }, 500)) return false;
        // A following valid transaction is an event-loop barrier and checks that
        // partial state never leaks between connections.
        if (!acceptedFrame(endpoint, "show", 0, commands)
            || !check(commands.size() == before + 1, "truncated peer never dispatches")) return false;
    }
    return acceptedFrame(endpoint, "record", 3, commands);
}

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

    if (!framingProperties(endpoint, commands)) return false;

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
    if (!check(until([&] {
        for (const auto &client : idle)
            if (client->state() != QLocalSocket::UnconnectedState) return false;
        return true;
    }), "idle client deadline releases every slot")) return false;
    if (!acceptedFrame(endpoint, "capture", 2, commands)) return false;
    const int before = commands.size();
    QLocalSocket truncated;
    truncated.connectToServer(endpoint);
    if (!truncated.waitForConnected(500)) return false;
    truncated.write("show");
    truncated.flush();
    return check(until([&] { return truncated.state() == QLocalSocket::UnconnectedState; })
                 && commands.size() == before && truncated.readAll().isEmpty(),
                 "unterminated valid command expires without dispatch or ACK")
        && acceptedFrame(endpoint, "show", 0, commands);
}

bool ackCase(const QString &endpoint, const QByteArray &reply, bool accepted = false)
{
    QLocalServer existing;
    if (!existing.listen(endpoint)) return false;
    struct stat identity{};
    if (::lstat(QFile::encodeName(endpoint).constData(), &identity) != 0) return false;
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
    secondary.start(QCoreApplication::applicationFilePath(),
                    {accepted ? "--expect-forwarded" : "--expect-failure", endpoint});
    const bool completed = secondary.waitForStarted(1000)
                 && until([&] { return secondary.state() == QProcess::NotRunning; })
                 && secondary.exitStatus() == QProcess::NormalExit && secondary.exitCode() == 0;
    struct stat after{};
    return check(completed && existing.isListening()
                 && ::lstat(QFile::encodeName(endpoint).constData(), &after) == 0
                 && identity.st_dev == after.st_dev && identity.st_ino == after.st_ino,
                 "handoff validates ACK and preserves a live legacy endpoint without a lock");
}

bool invalidStartCases(const QString &endpoint)
{
    QList<QByteArray> invalid = QList<QByteArray>{QByteArray{}, QByteArray("show\n"), QByteArray("SHOW"),
                                    QByteArray("{}"), QByteArray("{\"command\":\"show\"}"),
                                    QByteArray("show\0", 5), QByteArray(4096, 'x')}
        + invalidKeyboardCommands;
    for (const auto &command : keyboardCommands)
        invalid.append({command + '\n', command + 'x', command.toUpper(), command + '\0'});
    for (const QByteArray &command : invalid) {
        SingleInstance instance;
        if (!check(instance.start(endpoint, command) == SingleInstance::Result::Failed
                   && !QFileInfo::exists(endpoint) && !QFileInfo::exists(endpoint + ".lock"),
                   "invalid API command creates neither endpoint nor lock")) return false;
    }
    return true;
}

bool staleEndpointCases(const QString &endpoint)
{
    // A bound, closed native socket leaves a real stale endpoint (QLocalServer's
    // destructor normally removes it). No application/shared endpoint is used.
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const QByteArray path = QFile::encodeName(endpoint);
    if (path.size() >= qsizetype(sizeof(address.sun_path))) { ::close(fd); return false; }
    std::memcpy(address.sun_path, path.constData(), size_t(path.size() + 1));
    const bool bound = ::bind(fd, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == 0;
    ::close(fd);
    if (!check(bound, "create isolated stale socket")) return false;
    {
        SingleInstance replacement;
        if (!check(replacement.start(endpoint, "show") == SingleInstance::Result::Primary,
                   "elected primary reclaims an owned stale socket")) return false;
        QStringList commands;
        replacement.receive(QCoreApplication::instance(), [&](const QByteArray &command) {
            commands.append(QString::fromLatin1(command));
        });
        if (!acceptedFrame(endpoint, "show", 1, commands)) return false;
    }
    if (!check(!QFileInfo::exists(endpoint) && !QFileInfo::exists(endpoint + ".lock"),
               "primary destruction removes owned listener and election lock")) return false;

    const QString target = endpoint + ".target";
    QFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write("preserved") != 9) return false;
    file.close();
    if (::symlink(QFile::encodeName(target).constData(), path.constData()) != 0) return false;
    SingleInstance instance;
    const bool refusedLink = instance.start(endpoint, "show") == SingleInstance::Result::Failed;
    if (!check(refusedLink && QFileInfo(endpoint).isSymLink() && QFileInfo(target).size() == 9,
               "cleanup preserves symlink endpoint and its target")) return false;
    if (!QFile::remove(endpoint) || !file.remove() || !QDir().mkdir(endpoint)) return false;
    const bool refusedDirectory = instance.start(endpoint, "show") == SingleInstance::Result::Failed;
    if (!check(refusedDirectory && QFileInfo(endpoint).isDir(),
               "cleanup preserves directory endpoint")) return false;
    return QDir().rmdir(endpoint);
}
#endif

bool keyboardForwarding(const QString &endpoint)
{
    SingleInstance primary;
    if (!check(primary.start(endpoint, "show") == SingleInstance::Result::Primary,
               "keyboard forwarding elects an isolated primary")) return false;
    QStringList commands;
    primary.receive(QCoreApplication::instance(), [&](const QByteArray &command) {
        commands.append(QString::fromLatin1(command));
    });
    for (const auto &command : keyboardCommands) {
        const int before = commands.size();
        QProcess secondary;
        secondary.start(QCoreApplication::applicationFilePath(),
                        {"--forward-command", endpoint, QString::fromLatin1(command)});
        if (!check(secondary.waitForStarted(1000)
                   && until([&] { return secondary.state() == QProcess::NotRunning; })
                   && secondary.exitStatus() == QProcess::NormalExit && secondary.exitCode() == 0
                   && commands.size() == before + 1
                   && commands.last() == QString::fromLatin1(command),
                   "every keyboard panel forwards exactly once to the existing primary")) return false;
    }
    return true;
}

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
    if (args.size() == 4 && args[1] == "--forward-command") {
        SingleInstance instance;
        return instance.start(args[2], args[3].toLatin1()) == SingleInstance::Result::Forwarded ? 0 : 1;
    }
    if (args.size() == 3 && (args[1] == "--expect-failure" || args[1] == "--expect-forwarded")) {
        SingleInstance instance;
        const auto expected = args[1] == "--expect-forwarded"
            ? SingleInstance::Result::Forwarded : SingleInstance::Result::Failed;
        return instance.start(args[2], "show") == expected ? 0 : 1;
    }

    // sockaddr_un on Darwin only allows 103 pathname bytes. Keep the socket/lock
    // in a short-lived private IPC directory even when the build path is longer.
#ifdef Q_OS_UNIX
    const QString ipcRoot = qEnvironmentVariable("FLOATINGBALL_IPC_TEST_ROOT");
    QTemporaryDir dir(QDir(ipcRoot.isEmpty() ? QStringLiteral("/tmp") : ipcRoot)
                          .filePath(QStringLiteral("floatingball-ipc-test-XXXXXX")));
#else
    QTemporaryDir dir;
#endif
    if (!check(dir.isValid(), "create isolated IPC directory")) return 1;
    const QString base = QFileInfo(dir.path()).canonicalFilePath();
    const QString endpoint = QDir(base).filePath(QStringLiteral("test.sock"));
#ifdef Q_OS_UNIX
    if (!invalidStartCases(endpoint) || !socketCases(endpoint) || !staleEndpointCases(endpoint)) return 1;
    for (const QByteArray &reply : {QByteArray("no\n"), QByteArray{}, QByteArray("ok"),
                                    QByteArray("ok\nx"), QByteArray("{\"ok\":true}\n")})
        if (!ackCase(endpoint, reply)) return 1;
    if (!ackCase(endpoint, "ok\n", true)) return 1;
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
    return keyboardForwarding(endpoint) && election(endpoint) ? 0 : 1;
}
