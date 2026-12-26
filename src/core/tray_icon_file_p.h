#pragma once

#ifdef Q_OS_LINUX
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QXmlStreamReader>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace TrayIconFile {
// SNI providers may name a custom icon by absolute path, or a leaf name
// under IconThemePath. Decode only a bounded snapshot of a regular file.
constexpr int MaxBytes = 1024 * 1024;
constexpr int MaxDimension = 1024;

inline bool leafName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 255 && name != QLatin1String(".") &&
           name != QLatin1String("..") && !name.contains(QLatin1Char('/')) &&
           !name.contains(QLatin1Char('\\')) && !name.contains(QChar::Null);
}

inline bool absolutePath(const QString &path)
{
    return path.startsWith(QLatin1Char('/')) && path.size() < 4096 && !path.contains(QChar::Null) &&
           !path.split(QLatin1Char('/')).contains(QStringLiteral(".."));
}

inline bool simpleSvg(const QByteArray &bytes)
{
    // Self-contained vector artwork is sufficient for a tray glyph. Refuse
    // external images, document types, stylesheets, filters and repeated
    // referenced subtrees before handing bytes to Qt's SVG image plugin.
    QXmlStreamReader xml(bytes);
    int elements = 0, depth = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference ||
            token == QXmlStreamReader::ProcessingInstruction) return false;
        if (token == QXmlStreamReader::EndElement) { --depth; continue; }
        if (token != QXmlStreamReader::StartElement) continue;
        const auto tag = xml.name();
        if (++elements == 1 && tag != u"svg") return false;
        if (++depth > 32 || elements > 2048) return false;
        if (tag != u"svg" && tag != u"g" && tag != u"path" && tag != u"rect" && tag != u"circle" &&
            tag != u"line" && tag != u"polyline" && tag != u"polygon" && tag != u"ellipse" &&
            tag != u"defs" && tag != u"linearGradient" && tag != u"radialGradient" && tag != u"stop" &&
            tag != u"title" && tag != u"desc") return false;
        for (const auto &attr : xml.attributes()) {
            if (attr.name() == u"href" || attr.name() == u"base") return false;
            const QString value = attr.value().toString().toLower();
            qsizetype from = 0;
            while ((from = value.indexOf(QLatin1String("url("), from)) >= 0) {
                from += 4;
                if (from >= value.size() || value.at(from) != QLatin1Char('#')) return false;
            }
            if (value.contains(QLatin1String("@import"))) return false;
        }
    }
    return !xml.hasError() && elements > 0;
}

inline QImage read(const QString &path)
{
    if (!absolutePath(path)) return {};
    // O_PATH resolves e.g. a Nix profile symlink without opening a device or
    // waiting on a FIFO. Reopen the validated object, never a second path lookup.
    const int handle = ::open(QFile::encodeName(path).constData(), O_PATH | O_CLOEXEC);
    if (handle < 0) return {};
    struct stat st{};
    const bool regular = ::fstat(handle, &st) == 0 && S_ISREG(st.st_mode) &&
                         st.st_size > 0 && st.st_size <= MaxBytes;
    QFile file(QStringLiteral("/proc/self/fd/%1").arg(handle));
    const bool opened = regular && file.open(QIODevice::ReadOnly);
    ::close(handle);
    if (!opened) return {};
    QByteArray bytes = file.read(MaxBytes + 1);
    if (bytes.isEmpty() || bytes.size() > MaxBytes || file.error() != QFileDevice::NoError) return {};

    QBuffer data(&bytes);
    data.open(QIODevice::ReadOnly);
    const QByteArray format = QImageReader::imageFormat(&data);
    // PNG and XPM raster files, and static SVGs up to 1024px per side.
    if (format != "png" && format != "xpm" && (format != "svg" || !simpleSvg(bytes))) return {};
    data.seek(0);
    QImageReader reader(&data, format);
    const QSize size = reader.size();
    if (size.isEmpty() || size.width() > MaxDimension || size.height() > MaxDimension) return {};
    return reader.read();
}
} // namespace TrayIconFile
#endif
