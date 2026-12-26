#include "notification_parser_p.h"
#include <QtEndian>
#include <QRegularExpression>
#include <QFile>
#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_LINUX
#include <dbus/dbus.h>
#endif

namespace NotificationParser {
QString desktopIconName(const QString &filePath)
{
#ifdef Q_OS_LINUX
    // O_NONBLOCK prevents FIFO/device opens from blocking. fstat checks the
    // actual opened object, including legitimate Nix/Flatpak symlink targets.
    const QByteArray path = QFile::encodeName(filePath);
    const int fd = ::open(path.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {};
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > 65536) {
        ::close(fd); return {};
    }
    QFile f;
    if (!f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) { ::close(fd); return {}; }
    const QByteArray data = f.read(65537);
    if (data.size() > 65536 || f.error() != QFileDevice::NoError) return {};
    bool inEntry = false;
    for (const QByteArray &rawLine : data.split('\n')) {
        if (rawLine.size() > 4096) return {};
        const QString line = QString::fromUtf8(rawLine).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            if (inEntry) break;
            inEntry = (line == QLatin1String("[Desktop Entry]"));
        } else if (inEntry && line.startsWith(QLatin1String("Icon="))) {
            return line.mid(5).trimmed();
        }
    }
    return {};
#else
    Q_UNUSED(filePath);
#endif
    return {};
}

int frameSize(const QByteArray &bytes)
{
    if (bytes.size() < 16) return 0;
    const auto *p = reinterpret_cast<const uchar *>(bytes.constData());
    if ((p[0] != 'l' && p[0] != 'B') || p[3] != 1) return -1;
    auto u32 = [&](int offset) {
        return p[0] == 'l' ? qFromLittleEndian<quint32>(p + offset) : qFromBigEndian<quint32>(p + offset);
    };
    const quint64 header = (quint64(16) + u32(12) + 7) & ~quint64(7);
    const quint64 total = header + u32(4);
    return total <= MaxMessageBytes ? int(total) : -1;
}

bool decode(const QByteArray &message, Fields *out)
{
#ifdef Q_OS_LINUX
    if (!out || message.size() < 16 || frameSize(message) != message.size()) return false;
    DBusError error;
    dbus_error_init(&error);
    DBusMessage *msg = dbus_message_demarshal(message.constData(), message.size(), &error);
    dbus_error_free(&error);
    if (!msg) return false;
    struct Cleanup { DBusMessage *msg; ~Cleanup() { dbus_message_unref(msg); } } cleanup{msg};
    if (dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL ||
        !dbus_message_has_path(msg, "/org/freedesktop/Notifications") ||
        !dbus_message_is_method_call(msg, "org.freedesktop.Notifications", "Notify") ||
        !dbus_message_has_signature(msg, "susssasa{sv}i")) return false;
    DBusMessageIter it;
    if (!dbus_message_iter_init(msg, &it)) return false;
    auto string = [](DBusMessageIter *iter) {
        const char *value = nullptr;
        dbus_message_iter_get_basic(iter, &value);
        return QString::fromUtf8(value);
    };
    Fields f;
    f.appName = string(&it); dbus_message_iter_next(&it);
    dbus_uint32_t id = 0;
    dbus_message_iter_get_basic(&it, &id); f.replacesId = id;
    dbus_message_iter_next(&it);
    f.appIcon = string(&it); dbus_message_iter_next(&it);
    f.summary = string(&it); dbus_message_iter_next(&it);
    f.body = string(&it); dbus_message_iter_next(&it);
    dbus_message_iter_next(&it); // Actions are never interpreted as hints.
    DBusMessageIter hints;
    dbus_message_iter_recurse(&it, &hints);
    int count = 0;
    while (dbus_message_iter_get_arg_type(&hints) != DBUS_TYPE_INVALID) {
        if (++count > 128) return false;
        DBusMessageIter entry, value;
        dbus_message_iter_recurse(&hints, &entry);
        const QString key = string(&entry);
        dbus_message_iter_next(&entry);
        dbus_message_iter_recurse(&entry, &value);
        const int type = dbus_message_iter_get_arg_type(&value);
        if (type == DBUS_TYPE_STRING) {
            if (key == QLatin1String("desktop-entry")) f.desktopEntry = string(&value);
            else if (key == QLatin1String("x-kde-appname")) f.kdeAppName = string(&value);
            else if (key == QLatin1String("image-path") || key == QLatin1String("image_path")) f.imagePath = string(&value);
            else if (key == QLatin1String("synchronous") || key == QLatin1String("x-canonical-private-synchronous"))
                f.transient = !string(&value).isEmpty();
        } else if (key == QLatin1String("transient") && type == DBUS_TYPE_BOOLEAN) {
            dbus_bool_t b = false; dbus_message_iter_get_basic(&value, &b); f.transient |= bool(b);
        } else if (key == QLatin1String("urgency") && type == DBUS_TYPE_BYTE) {
            unsigned char b = 1; dbus_message_iter_get_basic(&value, &b); f.urgency = b;
        }
        dbus_message_iter_next(&hints);
    }
    *out = f;
    return true;
#else
    Q_UNUSED(message); Q_UNUSED(out);
    return false;
#endif
}

bool decodeText(const QString &text, Fields *out)
{
    // dbus-monitor's human format is not an unambiguous serialization. Keep a
    // conservative reader for existing callers, never use it on the live bus.
    if (!out || text.size() > MaxMessageBytes) return false;
    const int newline = text.indexOf(QLatin1Char('\n'));
    const QString header = text.left(newline);
    if (newline < 0 || !header.startsWith(QLatin1String("method call ")) ||
        !header.endsWith(QLatin1String("interface=org.freedesktop.Notifications; member=Notify"))) return false;
    qsizetype pos = newline + 1;
    auto literal = [&](const QString &s) {
        if (QStringView(text).mid(pos, s.size()) != s) return false;
        pos += s.size(); return true;
    };
    auto string = [&](QString *value) {
        if (!literal(QStringLiteral("   string \""))) return false;
        const qsizetype end = text.indexOf(QLatin1Char('"'), pos);
        if (end < 0 || text.mid(end, 2) != QLatin1String("\"\n")) return false;
        *value = text.mid(pos, end - pos); pos = end + 2; return true;
    };
    Fields f;
    if (!string(&f.appName) || !literal(QStringLiteral("   uint32 "))) return false;
    const qsizetype end = text.indexOf(QLatin1Char('\n'), pos);
    bool ok = false;
    f.replacesId = text.mid(pos, end - pos).toUInt(&ok);
    if (!ok || end < 0) return false;
    pos = end + 1;
    if (!string(&f.appIcon) || !string(&f.summary) || !string(&f.body)) return false;
    if (!literal(QStringLiteral("   array [\n"))) return false;
    // Actions contain only strings; consume each with its exact indentation.
    while (text.mid(pos, 14) == QLatin1String("      string \"")) {
        pos += 3;
        QString ignored; if (!string(&ignored)) return false;
    }
    if (!literal(QStringLiteral("   ]\n   array [\n"))) return false;
    const qsizetype hintsEnd = text.indexOf(QStringLiteral("   ]\n"), pos);
    if (hintsEnd < 0) return false;
    const QString hints = text.mid(pos, hintsEnd - pos);
    static const QRegularExpression entry(QStringLiteral(
        "      dict entry\\(\\n         string \"([^\"\\n]+)\"\\n         variant +"
        "(string \"([^\"\\n]*)\"|boolean (true|false)|byte ([0-9]+))\\n      \\)\\n"));
    qsizetype used = 0;
    auto entries = entry.globalMatch(hints);
    while (entries.hasNext()) {
        const auto m = entries.next();
        if (m.capturedStart() != used) return false;
        used = m.capturedEnd();
        const QString key = m.captured(1);
        if (key == QLatin1String("desktop-entry") && m.captured(2).startsWith(QLatin1String("string "))) f.desktopEntry = m.captured(3);
        if (key == QLatin1String("x-kde-appname") && m.captured(2).startsWith(QLatin1String("string "))) f.kdeAppName = m.captured(3);
        if (key == QLatin1String("transient") && m.captured(4) == QLatin1String("true")) f.transient = true;
        if ((key == QLatin1String("synchronous") || key == QLatin1String("x-canonical-private-synchronous")) && !m.captured(3).isEmpty()) f.transient = true;
        if (key == QLatin1String("urgency") && !m.captured(5).isEmpty()) f.urgency = m.captured(5).toInt();
    }
    if (used != hints.size()) return false;
    pos = hintsEnd + 5;
    if (!literal(QStringLiteral("   int32 "))) return false;
    text.mid(pos).trimmed().toInt(&ok);
    if (!ok) return false;
    *out = f; return true;
}
}
