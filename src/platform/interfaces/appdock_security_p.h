#pragma once

#include <QStringList>
#include <cmath>
#include <limits>

namespace AppDockInternal {
inline bool parseMacWindowToken(const QString &token, qint32 *pidOut, quint32 *widOut)
{
    if (token.size() > 64 || !token.startsWith(QLatin1String("mac:"))) return false;
    const QStringList parts = token.split(QLatin1Char(':'));
    if (parts.size() != 3) return false;
    for (int i = 1; i < 3; ++i) {
        if (parts[i].isEmpty()) return false;
        for (QChar c : parts[i]) if (c < QLatin1Char('0') || c > QLatin1Char('9')) return false;
    }
    bool pidOk = false, widOk = false;
    const qlonglong pid = parts[1].toLongLong(&pidOk);
    const quint32 wid = parts[2].toUInt(&widOk);
    if (!pidOk || !widOk || pid <= 0 || pid > std::numeric_limits<qint32>::max() || wid == 0) return false;
    if (pidOut) *pidOut = static_cast<qint32>(pid);
    if (widOut) *widOut = wid;
    return true;
}

inline QString validatedKWinId(const QString &raw)
{
    if (raw.isEmpty() || raw.size() > 128) return {};
    for (QChar ch : raw) {
        const ushort c = ch.unicode();
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '{' || c == '}' || c == '_')) return {};
    }
    return raw;
}

inline quint32 validatedWindowPid(double value)
{
    if (!std::isfinite(value) || value <= 0 || value > std::numeric_limits<qint32>::max() ||
        std::floor(value) != value) return 0;
    return static_cast<quint32>(value);
}
} // namespace AppDockInternal
