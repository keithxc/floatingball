#pragma once

#include <QString>

#ifdef Q_OS_LINUX
namespace AppDockKWin {
QString sanitizeKWinId(const QString &raw);
bool runOneShotKWinScript(const QString &jsBody);
}
#endif
