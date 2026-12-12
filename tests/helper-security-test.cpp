#include "desktopactions_helpers.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QTextStream>
#include <QTimer>
#include <limits>

using namespace DesktopActions::Detail;

namespace {
int failures = 0;
// Outside the Base64 alphabet and unaffected by Windows CRT newline translation.
constexpr char argvTokenSeparator = ':';
void check(bool condition, const char *message)
{
    if (!condition) { QTextStream(stderr) << "FAIL: " << message << '\n'; ++failures; }
}

// The only successfully executable helper is this test itself. No desktop,
// audio, network, scripts, filesystem writes or system helper is involved.
ProcessResult invoke(const QString &program, const QStringList &args, int deadline = 2000)
{
    struct Observation { ProcessResult result; int completions = 0; };
    auto observation = std::make_shared<Observation>();
    QEventLoop loop;
    QPointer<QEventLoop> guard(&loop);
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);
    runHelper(program, args, [observation, guard](ProcessResult value) {
        observation->result = std::move(value);
        ++observation->completions;
        // Keep processing after completion to catch duplicate error/finished paths.
        if (guard) QTimer::singleShot(40, guard.data(), &QEventLoop::quit);
    }, deadline);
    watchdog.start(deadline + 3000);
    loop.exec();
    check(observation->completions == 1, "helper completes exactly once");
    return observation->result;
}

void processTests()
{
    const QString self = QCoreApplication::applicationFilePath();
    const QStringList literals{QStringLiteral("${HOME}"), QStringLiteral("two words"),
                               QStringLiteral("--quiet"), QStringLiteral("quote'word"), QString()};
    QStringList echo{QStringLiteral("--child-echo")};
    echo.append(literals);
    const auto result = invoke(self, echo);
    QByteArray expected;
    for (const auto &literal : literals) expected += literal.toUtf8().toBase64() + argvTokenSeparator;
    check(result.ok && result.output == expected, "helper preserves literal argument boundaries");
    const auto missing = invoke(self + QStringLiteral(".nonexistent-test-helper"), {});
    check(!missing.ok && missing.failedToStart, "failed start completes as failure");
    const auto failed = invoke(self, {QStringLiteral("--child-failure")});
    check(!failed.ok && !failed.failedToStart, "nonzero exit is not confused with failed start");
    const auto timeout = invoke(self, {QStringLiteral("--child-wait")}, 50);
    check(!timeout.ok && !timeout.failedToStart, "deadline kills helper and reports an unknown outcome");
}

void queueTests()
{
    MutationQueue queue;
    QStringList started;
    MutationQueue::Done releaseFirst;
    QEventLoop loop;
    auto task = [&](QString name) -> MutationQueue::Task {
        return [&, name](MutationQueue::Done done) {
            started << name;
            if (name == QLatin1String("first")) {
                releaseFirst = std::move(done);
                loop.quit();
            } else {
                done();
            }
        };
    };
    queue.append(task(QStringLiteral("first")), true);
    QTimer::singleShot(1000, &loop, &QEventLoop::quit);
    loop.exec();
    queue.append(task(QStringLiteral("old-volume")), true);
    queue.append(task(QStringLiteral("latest-volume")), true);
    queue.append(task(QStringLiteral("toggle")));
    queue.append(task(QStringLiteral("after-toggle")), true);
    check(started == QStringList{QStringLiteral("first")}, "no mutation overlaps active operation");
    check(bool(releaseFirst), "active mutation exposes completion");
    if (releaseFirst) releaseFirst();
    QTimer::singleShot(50, &loop, &QEventLoop::quit);
    loop.exec();
    check(started == QStringList{QStringLiteral("first"), QStringLiteral("latest-volume"),
                                 QStringLiteral("toggle"), QStringLiteral("after-toggle")},
          "pending slider values coalesce without crossing a toggle barrier");

    auto owner = new MutationQueue;
    MutationQueue::Done lateDone;
    owner->append([&](MutationQueue::Done done) { lateDone = std::move(done); loop.quit(); });
    QTimer::singleShot(1000, &loop, &QEventLoop::quit);
    loop.exec();
    delete owner;
    if (lateDone) lateDone(); // Must not dereference the destroyed queue.
    check(bool(lateDone), "completion remains safe after queue destruction");
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.value(1) == QLatin1String("--child-echo")) {
        QFile output;
        if (!output.open(stdout, QIODevice::WriteOnly)) return 1;
        for (const auto &arg : args.mid(2)) output.write(arg.toUtf8().toBase64() + argvTokenSeparator);
        return 0;
    }
    if (args.value(1) == QLatin1String("--child-failure")) return 7;
    if (args.value(1) == QLatin1String("--child-wait")) {
        QTimer::singleShot(10000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    int percent = -1;
    check(percentFromScalar(0.25, &percent) && percent == 25, "valid scalar converts to percent");
    check(percentFromScalar(std::numeric_limits<double>::max(), &percent) && percent == 100,
          "scalar clamps before rounding");
    check(!percentFromScalar(std::numeric_limits<double>::infinity(), &percent), "infinite scalar rejected");
    check(!percentFromScalar(std::numeric_limits<double>::quiet_NaN(), &percent), "NaN scalar rejected");
    check(!percentFromScalar(-0.1, &percent), "negative scalar rejected");
    check(needsLiteralExec(QStringLiteral("app"), {QStringLiteral("${HOME}")}), "dollar arguments require literal exec");
    check(!needsLiteralExec(QStringLiteral("app"), {QStringLiteral("two words")}), "ordinary arguments retain isolation path");
    check(definitelyRejectedDbusCall(QStringLiteral("org.freedesktop.DBus.Error.ServiceUnknown")),
          "missing service permits fallback");
    check(!definitelyRejectedDbusCall(QStringLiteral("org.freedesktop.DBus.Error.NoReply")),
          "lost reply never permits a second action");
    check(!definitelyRejectedDbusCall(QStringLiteral("org.freedesktop.DBus.Error.Timeout")),
          "timeout never permits a second action");
    check(!definitelyRejectedDbusCall(QStringLiteral("org.freedesktop.DBus.Error.Disconnected")),
          "disconnect never permits a second action");
    processTests();
    queueTests();
    return failures == 0 ? 0 : 1;
}
