#pragma once

#include <QtGlobal>

#ifdef Q_OS_LINUX
#include <QProcess>
#include <QStandardPaths>
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>

namespace SystemStatusInternal {

// Accept fixed tool names and honor the package wrapper's selected helper PATH.
inline QString statusExecutable(const QString &name)
{
    if (name.isEmpty() || name.contains(QLatin1Char('/'))) return {};
    return QStandardPaths::findExecutable(name);
}

class SafeStatusProcess final : public QProcess {
public:
    explicit SafeStatusProcess(QObject *parent = nullptr) : QProcess(parent)
    {
        const pid_t expectedParent = ::getpid();
        setChildProcessModifier([expectedParent] {
            if (::prctl(PR_SET_PDEATHSIG, SIGTERM) != 0 || ::getppid() != expectedParent)
                ::_exit(127);
        });
    }
    ~SafeStatusProcess() override
    {
        if (state() != QProcess::NotRunning) {
            kill();
            waitForFinished(250);
        }
    }
};

} // namespace SystemStatusInternal
#endif // Q_OS_LINUX
