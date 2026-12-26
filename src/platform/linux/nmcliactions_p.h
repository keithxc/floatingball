#ifndef NMCLIACTIONS_P_H
#define NMCLIACTIONS_P_H

#include <QProcess>
#include <QString>

namespace NmcliActions {

// FailedToStart is the one error for which Qt does not emit finished().
template<class Receiver, class Completion>
void onCompletion(QProcess *process, Receiver *receiver, Completion complete)
{
    QObject::connect(process, &QProcess::finished, receiver, complete);
    QObject::connect(process, &QProcess::errorOccurred, receiver,
                     [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            complete(-1, QProcess::CrashExit);
    });
}

#ifdef Q_OS_LINUX
// The caller owns the returned process input through its QProcess. Each nmcli
// invocation (including AP band fallback) reopens /proc/self/fd/0 from offset 0.
bool setPasswordInput(QProcess *process, const QString &password, bool wep = false);
QString keyManagement(const QString &security);
QString wifiConnectScript();
QString hotspotStartScript();
#endif

} // namespace NmcliActions
#endif
