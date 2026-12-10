#pragma once

#include <QIcon>
#include <cstddef>
#include <cstdint>

namespace AppDockIcons {
QIcon decodeNetWmIconData(const uint32_t *data, size_t count);
#ifndef Q_OS_MACOS
void ensureLinuxIconThemeConfigured(bool forceRefresh = false);
void clearLinuxIconCache();
QIcon resolveLinuxIconOrNull(const QString &iconName);
QIcon resolveLinuxIcon(const QString &iconName);
#endif
}
