#pragma once

#include <QString>

#ifdef Q_OS_LINUX
namespace AppDockKWin {
QString sanitizeKWinId(const QString &raw);
void runOneShotKWinScript(const QString &pluginName, const QString &jsBody);
}
#endif
