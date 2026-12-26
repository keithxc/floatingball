#pragma once
#include <QByteArray>
#include <QString>
namespace NotificationParser {
constexpr int MaxMessageBytes = 1024 * 1024;
struct Fields {
    QString appName, appIcon, summary, body, desktopEntry, imagePath, kdeAppName;
    quint32 replacesId = 0;
    int urgency = 1;
    bool transient = false;
};
// 0 means incomplete fixed header, -1 invalid/oversized; otherwise total frame size.
QString desktopIconName(const QString &filePath);
int frameSize(const QByteArray &bytes);
bool decode(const QByteArray &message, Fields *out);
bool decodeText(const QString &text, Fields *out); // Legacy test/API compatibility only.
}
