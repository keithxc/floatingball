#pragma once
#include <QImage>
#include <QString>

namespace TrayParser {
constexpr int MaxDimension = 256;
constexpr int MaxPixmapBytes = MaxDimension * MaxDimension * 4;
constexpr int MaxNodes = 128;
constexpr int MaxDepth = 4;
struct Budget {
    int remaining = MaxNodes;
    bool take(int depth) { return depth <= MaxDepth && remaining > 0 && --remaining >= 0; }
};
inline qint64 pixmapBytes(int width, int height)
{
    if (width <= 0 || height <= 0 || width > MaxDimension || height > MaxDimension) return 0;
    return qint64(width) * height * 4;
}
inline QImage decodePixmap(int width, int height, const QByteArray &bytes)
{
    const qint64 required = pixmapBytes(width, height);
    if (!required || bytes.size() != required) return {};
    QImage image(width, height, QImage::Format_ARGB32);
    if (image.isNull()) return {};
    const auto *src = reinterpret_cast<const uchar *>(bytes.constData());
    for (int y = 0; y < height; ++y) {
        auto *dst = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int offset = (y * width + x) * 4;
            dst[x] = qRgba(src[offset + 1], src[offset + 2], src[offset + 3], src[offset]);
        }
    }
    return image;
}
inline bool desktopBasename(const QString &id)
{
    if (id.isEmpty() || id.size() > 255 || id == QLatin1String(".") || id == QLatin1String("..")) return false;
    for (QChar c : id) {
        if (!(c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('-') || c == QLatin1Char('_'))) return false;
    }
    return true;
}
}
