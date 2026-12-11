#pragma once

// Internal process and mutation primitives; not part of DesktopActions' public API.
#include <QCoreApplication>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <cmath>
#include <deque>
#include <functional>
#include <memory>
#include <utility>

namespace DesktopActions::Detail {
struct ProcessResult {
    bool ok = false;
    bool failedToStart = false;
    QByteArray output;
};

inline void runHelper(const QString &program, const QStringList &args,
                      std::function<void(ProcessResult)> callback,
                      int deadlineMs = 2000)
{
    if (!QCoreApplication::instance()) {
        if (callback) callback({});
        return;
    }
    auto proc = new QProcess(QCoreApplication::instance());
    auto timer = new QTimer(proc);
    timer->setSingleShot(true);
    struct State {
        QByteArray output;
        bool rejected = false;
        bool completed = false;
        std::function<void(ProcessResult)> callback;
    };
    auto state = std::make_shared<State>();
    state->callback = std::move(callback);
    auto drain = [proc, state] {
        if (state->completed) return;
        constexpr qsizetype limit = 64 * 1024;
        const QByteArray chunk = proc->read(limit + 1 - state->output.size());
        state->output += chunk;
        if (state->output.size() > limit || proc->bytesAvailable() > 0) {
            state->rejected = true;
            proc->kill();
        }
    };
    auto complete = [proc, timer, state](bool ok, bool failedToStart) {
        if (std::exchange(state->completed, true)) return;
        timer->stop();
        // Disconnect before invoking foreign code (which can reenter the event loop).
        QObject::disconnect(proc, nullptr, proc, nullptr);
        auto cb = std::move(state->callback);
        const ProcessResult result{ok && !state->rejected, failedToStart,
                                   std::move(state->output)};
        proc->deleteLater();
        if (cb) cb(result);
    };
    QObject::connect(proc, &QProcess::readyReadStandardOutput, proc, drain);
    QObject::connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), proc,
                     [drain, complete](int code, QProcess::ExitStatus status) {
        drain();
        complete(code == 0 && status == QProcess::NormalExit, false);
    });
    QObject::connect(proc, &QProcess::errorOccurred, proc,
                     [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) complete(false, true);
    });
    QObject::connect(timer, &QTimer::timeout, proc, [proc, state] {
        state->rejected = true;
        // Wait for finished before allowing the next mutation to start.
        proc->kill();
    });
    proc->setStandardInputFile(QProcess::nullDevice());
    proc->setStandardErrorFile(QProcess::nullDevice());
    timer->start(qMax(1, deadlineMs));
    proc->start(program, args);
}

// One owner per mutation domain. Adjacent pending slider writes collapse, while
// toggles remain barriers in user order. Completion must be called exactly once.
class MutationQueue : public QObject {
public:
    using Done = std::function<void()>;
    using Task = std::function<void(Done)>;
    using QObject::QObject;
    void append(Task task, bool slider = false)
    {
        if (slider && !m_tasks.empty() && m_tasks.back().slider)
            m_tasks.back().task = std::move(task);
        else
            m_tasks.push_back({std::move(task), slider});
        schedule();
    }
private:
    struct Entry { Task task; bool slider; };
    std::deque<Entry> m_tasks;
    bool m_busy = false;
    void schedule()
    {
        if (m_busy || m_tasks.empty()) return;
        m_busy = true;
        QTimer::singleShot(0, this, [this] {
            auto task = std::move(m_tasks.front().task);
            m_tasks.pop_front();
            QPointer<MutationQueue> guard(this);
            task([guard] {
                if (!guard) return;
                guard->m_busy = false;
                guard->schedule();
            });
        });
    }
};

inline MutationQueue *audioQueue()
{
    static QPointer<MutationQueue> queue;
    if (!queue && QCoreApplication::instance())
        queue = new MutationQueue(QCoreApplication::instance());
    return queue;
}

inline bool percentFromScalar(double value, int *percent)
{
    if (!std::isfinite(value) || value < 0) return false;
    *percent = qRound(qBound(0.0, value, 1.0) * 100.0);
    return true;
}

// Only dispatcher-level rejection proves a method was not delivered. Timeout,
// disconnect, and application errors leave the target action's outcome unknown.
inline bool definitelyRejectedDbusCall(const QString &error)
{
    return error == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") ||
        error == QLatin1String("org.freedesktop.DBus.Error.UnknownObject") ||
        error == QLatin1String("org.freedesktop.DBus.Error.UnknownInterface") ||
        error == QLatin1String("org.freedesktop.DBus.Error.UnknownMethod") ||
        error == QLatin1String("org.freedesktop.DBus.Error.InvalidArgs");
}

// Arguments containing '$' require direct exec on systemd versions without
// --expand-environment=no. Never silently give them different argument semantics.
inline bool needsLiteralExec(const QString &program, const QStringList &arguments)
{
    if (program.contains(QLatin1Char('$'))) return true;
    for (const auto &arg : arguments)
        if (arg.contains(QLatin1Char('$'))) return true;
    return false;
}
} // namespace DesktopActions::Detail
