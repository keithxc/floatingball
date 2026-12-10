#pragma once

#include <QtGlobal>

#ifdef Q_OS_LINUX
#include <QProcess>
#include <csignal>
#include <sys/prctl.h>

namespace SystemStatusInternal {

class SafeStatusProcess final : public QProcess {
public:
    explicit SafeStatusProcess(QObject *parent = nullptr) : QProcess(parent)
    {
        setChildProcessModifier([] {
            ::prctl(PR_SET_PDEATHSIG, SIGTERM);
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
