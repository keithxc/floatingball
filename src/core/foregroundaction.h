#pragma once

#include "desktopactions.h"
#include <QString>

class AppDockModel;

namespace ForegroundAction {

struct Target {
    qint64 pid = 0;
    quint32 window = 0;
    QString kwinId;
    bool canPaste() const { return window != 0 && pid > 0; }
    bool canClose() const { return canPaste() || !kwinId.isEmpty(); }
};

Target capture(AppDockModel *model = nullptr);
DesktopActions::Outcome close(const Target &target);
DesktopActions::Outcome paste(const Target &target);

} // namespace ForegroundAction
