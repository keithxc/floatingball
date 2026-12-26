#pragma once

#include "tailscale_logic.h"
#include <QObject>

namespace Tailscale {

class Service : public QObject {
public:
    explicit Service(QObject *parent = nullptr);
    void setRunnerForTest(Runner runner);
    void setCommandTimeoutForTest(int milliseconds);
    // Async, at most once; destruction cancels callbacks. Only Running reads
    // prefs; unavailable prefs leave individual preference fields unknown.
    void refreshStatus(std::function<void(Status)> completion);
    void selectExitNode(const QString &target, bool allowLan,
                        std::function<void(bool, QString)> completion);
    // Pass Status::allowLan here to preserve unknown preferences.
    void selectExitNode(const QString &target, std::optional<bool> allowLan,
                        std::function<void(bool, QString)> completion);
    void selectExitNode(const QString &target, std::optional<bool> allowLan,
                        bool disableAdvertiseExitNode,
                        std::function<void(bool, QString)> completion);
    void setRunning(bool up, std::function<void(bool, QString)> completion);
    void setAdvertiseExitNode(bool advertise, bool clearExitNode,
                              std::function<void(bool, QString)> completion);
    void setBoolPref(BoolPref pref, bool enabled,
                     std::function<void(bool, QString)> completion);

private:
    void run(const QStringList &arguments, Completion completion);
    Runner m_runner;
    int m_timeoutMs = 5000;
};

} // namespace Tailscale
