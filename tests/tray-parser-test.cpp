#include "tray_parser_p.h"
#include "notification_parser_p.h"
#include "systemstatus.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QtEndian>
#include <limits>
#ifdef Q_OS_LINUX
#include <dbus/dbus.h>
#include "systemstatus_process.h"
#include "tray_icon_file_p.h"
#endif

namespace {
int failures = 0;
void check(bool ok, const char *description)
{
    if (!ok) { QTextStream(stderr) << "FAIL: " << description << '\n'; ++failures; }
}
#ifdef Q_OS_LINUX
QByteArray notification(bool transient,
                        const char *summary = "synchronous",
                        const char *app = "Example",
                        const char *icon = "example",
                        const char *desktop = "org.example.Reader",
                        const char *kdeAppName = nullptr)
{
    DBusMessage *msg = dbus_message_new_method_call("org.freedesktop.Notifications",
        "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify");
    DBusMessageIter root, actions, hints, entry, value;
    dbus_message_iter_init_append(msg, &root);
    const char *body = "First line\n   indented continuation with a \"quote\"";
    dbus_uint32_t id = 42;
    dbus_message_iter_append_basic(&root, DBUS_TYPE_STRING, &app);
    dbus_message_iter_append_basic(&root, DBUS_TYPE_UINT32, &id);
    dbus_message_iter_append_basic(&root, DBUS_TYPE_STRING, &icon);
    dbus_message_iter_append_basic(&root, DBUS_TYPE_STRING, &summary);
    dbus_message_iter_append_basic(&root, DBUS_TYPE_STRING, &body);
    dbus_message_iter_open_container(&root, DBUS_TYPE_ARRAY, "s", &actions);
    const char *action = "transient";
    dbus_message_iter_append_basic(&actions, DBUS_TYPE_STRING, &action);
    action = "Open";
    dbus_message_iter_append_basic(&actions, DBUS_TYPE_STRING, &action);
    dbus_message_iter_close_container(&root, &actions);
    dbus_message_iter_open_container(&root, DBUS_TYPE_ARRAY, "{sv}", &hints);
    const char *key = nullptr;
    if (desktop) {
        dbus_message_iter_open_container(&hints, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        key = "desktop-entry";
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &value);
        dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &desktop);
        dbus_message_iter_close_container(&entry, &value);
        dbus_message_iter_close_container(&hints, &entry);
    }
    if (kdeAppName) {
        dbus_message_iter_open_container(&hints, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        key = "x-kde-appname";
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &value);
        dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &kdeAppName);
        dbus_message_iter_close_container(&entry, &value);
        dbus_message_iter_close_container(&hints, &entry);
    }
    dbus_message_iter_open_container(&hints, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    key = "transient";
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "b", &value);
    dbus_bool_t flag = transient;
    dbus_message_iter_append_basic(&value, DBUS_TYPE_BOOLEAN, &flag);
    dbus_message_iter_close_container(&entry, &value);
    dbus_message_iter_close_container(&hints, &entry);
    dbus_message_iter_close_container(&root, &hints);
    dbus_int32_t timeout = -1;
    dbus_message_iter_append_basic(&root, DBUS_TYPE_INT32, &timeout);
    dbus_message_set_serial(msg, 1);
    char *data = nullptr;
    int size = 0;
    const bool ok = dbus_message_marshal(msg, &data, &size);
    QByteArray result = ok ? QByteArray(data, size) : QByteArray();
    dbus_free(data);
    dbus_message_unref(msg);
    return result;
}
#endif
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using namespace TrayParser;
    check(pixmapBytes(1, 1) == 4, "one pixel has four bytes");
    check(pixmapBytes(256, 256) == MaxPixmapBytes, "maximum accepted dimensions");
    check(!pixmapBytes(257, 1) && !pixmapBytes(1, 257), "both axes bounded");
    check(!pixmapBytes(0, 1) && !pixmapBytes(-1, 1), "nonpositive dimensions rejected");
    check(!pixmapBytes(std::numeric_limits<int>::max(), 2), "large dimension rejected before multiplication");
    const QByteArray pixel = QByteArray::fromHex("80102030");
    const QImage image = decodePixmap(1, 1, pixel);
    check(!image.isNull() && image.pixel(0, 0) == qRgba(16, 32, 48, 128), "ARGB channel order preserved");
    check(decodePixmap(1, 1, pixel.left(3)).isNull(), "short pixel data rejected");
    check(decodePixmap(1, 1, pixel + 'x').isNull(), "extra pixel data rejected");
    Budget budget;
    for (int i = 0; i < MaxNodes; ++i) check(budget.take(0), "node budget admits bounded work");
    check(!budget.take(0), "node budget stops further siblings");
    Budget depth;
    check(!depth.take(MaxDepth + 1) && depth.remaining == MaxNodes, "depth rejected before spending node budget");
    check(desktopBasename(QStringLiteral("org.example.Reader.desktop")), "ordinary desktop id accepted");
    check(!desktopBasename(QStringLiteral("folder/reader")) && !desktopBasename(QStringLiteral(".")), "non-basename input rejected");
    check(!desktopBasename(QString(256, QLatin1Char('a'))), "desktop id length bounded");
    NotificationItem unnamed;
    unnamed.desktopEntry = QStringLiteral(".desktop");
    check(!unnamed.displayAppName().isEmpty(), "empty stripped id falls back to system label");
    check(NotificationParser::frameSize(QByteArray(15, '\0')) == 0, "partial binary header awaits data");
    NotificationParser::Fields fields;
    check(!NotificationParser::decode(QByteArray(), &fields), "empty message rejected");
    const QString text = QStringLiteral(
        "method call path=/org/freedesktop/Notifications; interface=org.freedesktop.Notifications; member=Notify\n"
        "   string \"Example\"\n   uint32 0\n   string \"example\"\n   string \"synchronous\"\n"
        "   string \"First line\ncontinuation\"\n   array [\n      string \"default\"\n      string \"Open\"\n   ]\n"
        "   array [\n   ]\n   int32 -1\n");
    check(NotificationParser::decodeText(text, &fields) && !fields.transient && fields.body.contains(QLatin1Char('\n')),
          "legacy reader scopes hints and preserves ordinary multiline text");
#ifdef Q_OS_LINUX
    const QByteArray message = notification(false);
    check(!message.isEmpty() && NotificationParser::frameSize(message) == message.size(), "marshaled Notify framing matches");
    check(NotificationParser::decode(message, &fields) && !fields.transient && fields.replacesId == 42 &&
          fields.summary == QLatin1String("synchronous") && fields.desktopEntry == QLatin1String("org.example.Reader") &&
          fields.body.contains(QStringLiteral("\"quote\"")), "typed arguments preserve text and dictionary boundaries");
    check(NotificationParser::decode(notification(true), &fields) && fields.transient, "typed transient hint honored");
    {
        const QByteArray kmailAgentMsg = notification(
            false, "One new email in INBOX", "New email notify", "kmail",
            "org.kde.akonadi_newmailnotifier_agent", "akonadi_newmailnotifier_agent");
        NotificationParser::Fields agentFields;
        check(NotificationParser::decode(kmailAgentMsg, &agentFields) &&
                  agentFields.kdeAppName == QLatin1String("akonadi_newmailnotifier_agent"),
              "typed x-kde-appname hint extracted");
        NotificationItem agentItem;
        bool agentTransient = true;
        check(SystemStatusMonitor::parseDbusNotifyMessage(kmailAgentMsg, &agentItem, &agentTransient) &&
                  !agentTransient &&
                  agentItem.desktopEntry == QLatin1String("org.kde.kmail2") &&
                  agentItem.appName == QLatin1String("KMail") &&
                  agentItem.appIconName == QLatin1String("kmail"),
              "akonadi_newmailnotifier_agent D-Bus notification canonicalizes to KMail");

        const QByteArray kmailNoDesktopMsg = notification(
            false, "New mail arrived", "新邮件提醒", "kmail",
            nullptr, "akonadi_newmailnotifier_agent");
        NotificationItem noDeItem;
        bool noDeTransient = true;
        check(SystemStatusMonitor::parseDbusNotifyMessage(kmailNoDesktopMsg, &noDeItem, &noDeTransient) &&
                  !noDeTransient &&
                  noDeItem.desktopEntry == QLatin1String("org.kde.kmail2") &&
                  noDeItem.appName == QLatin1String("KMail"),
              "Akonadi new-mail notification without desktop-entry canonicalizes via x-kde-appname");

        check(SystemStatusMonitor::canonicalNotificationDesktopEntry(QStringLiteral("org.kde.kmail")) ==
                  QLatin1String("org.kde.kmail2") &&
              SystemStatusMonitor::canonicalNotificationDesktopEntry(QStringLiteral("org.kde.akonadi_imap_resource_0")) ==
                  QLatin1String("org.kde.kmail2") &&
              SystemStatusMonitor::canonicalNotificationDesktopEntry(QStringLiteral("org.kde.akonadiconsole")) ==
                  QLatin1String("org.kde.akonadiconsole") &&
              SystemStatusMonitor::canonicalNotificationDesktopEntry(QStringLiteral("org.kde.akonadiimportwizard")) ==
                  QLatin1String("org.kde.akonadiimportwizard") &&
              SystemStatusMonitor::canonicalNotificationDesktopEntry(QStringLiteral("org.kde.akonadi_contacts_resource")) ==
                  QLatin1String("org.kde.akonadi_contacts_resource") &&
              SystemStatusMonitor::canonicalNotificationDesktopEntry(QStringLiteral("org.kde.merkuro.mail")) ==
                  QLatin1String("org.kde.merkuro.mail"),
              "KMail companion agents map to org.kde.kmail2 without hijacking unrelated Akonadi/PIM apps");

        NotificationItem rawAgent;
        rawAgent.appName = QStringLiteral("New email notify");
        rawAgent.desktopEntry = QStringLiteral("org.kde.akonadi_newmailnotifier_agent");
        check(SystemStatusMonitor::notificationMatchesApp(
                  rawAgent, QStringLiteral("org.kde.kmail2"), QStringLiteral("KMail"), QStringLiteral("org.kde.kmail2")) &&
              !SystemStatusMonitor::notificationMatchesApp(
                  rawAgent, QStringLiteral("org.kde.akonadiconsole"), QStringLiteral("Akonadi Console"), QStringLiteral("org.kde.akonadiconsole")) &&
              !SystemStatusMonitor::notificationMatchesApp(
                  rawAgent, QStringLiteral("org.kde.akonadiimportwizard"), QStringLiteral("KMail Import Wizard"), QStringLiteral("org.kde.akonadiimportwizard")),
              "akonadi_newmailnotifier_agent matches KMail and rejects Akonadi Console / Import Wizard");
    }
    check(!NotificationParser::decode(message.left(message.size() - 1), &fields), "partial body rejected");
    QByteArray oversized = message.left(16);
    qToLittleEndian<quint32>(NotificationParser::MaxMessageBytes, reinterpret_cast<uchar *>(oversized.data() + 4));
    oversized[0] = 'l';
    check(NotificationParser::frameSize(oversized) == -1, "frame limit applied before demarshalling");
    QTemporaryDir temp;
    check(temp.isValid(), "private temporary fixture directory created");
    check(TrayIconFile::leafName(QStringLiteral("org.example.App-symbolic")) &&
          !TrayIconFile::leafName(QStringLiteral("../app")) && !TrayIconFile::leafName(QStringLiteral("sub/app")),
          "tray theme lookup accepts leaf names only");
    check(!TrayIconFile::absolutePath(QStringLiteral("/icons/../local/app.png")) &&
          !TrayIconFile::absolutePath(QStringLiteral("relative.png")), "icon file paths are absolute and traversal-free");
    QImage small(8, 8, QImage::Format_ARGB32);
    small.fill(Qt::red);
    const auto png = temp.filePath(QStringLiteral("small.png"));
    const auto alias = temp.filePath(QStringLiteral("alias.png"));
    check(small.save(png) && QFile::link(png, alias) &&
          TrayIconFile::read(alias).pixelColor(0, 0) == Qt::red, "bounded regular PNG and theme symlink decode");
    const auto wide = temp.filePath(QStringLiteral("wide.png"));
    QImage large(TrayIconFile::MaxDimension + 1, 2, QImage::Format_RGB32);
    large.fill(Qt::red);
    check(large.save(wide) && TrayIconFile::read(wide).isNull(), "custom image dimensions checked before decoding");
    const auto fifo = temp.filePath(QStringLiteral("pipe.png"));
    check(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0 && TrayIconFile::read(fifo).isNull() &&
          TrayIconFile::read(temp.path()).isNull(), "nonregular custom icon paths are rejected");
    QFile huge(temp.filePath(QStringLiteral("too-large.png")));
    check(huge.open(QIODevice::WriteOnly) && huge.resize(TrayIconFile::MaxBytes + 1) &&
          TrayIconFile::read(huge.fileName()).isNull(), "custom icon byte budget enforced");
    check(TrayIconFile::simpleSvg("<svg><g><path d='M0 0L8 0'/></g></svg>") &&
          !TrayIconFile::simpleSvg("<svg><image href='decoration.png'/></svg>"),
          "custom SVG accepts ordinary paths and rejects external artwork");
    const QString path = temp.filePath(QStringLiteral("reader.desktop"));
    auto write = [&](const QByteArray &data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    check(write("[Desktop Entry]\nName=Reader\nIcon=reader\n") && NotificationParser::desktopIconName(path) == QLatin1String("reader"), "regular desktop icon read");
    check(write(QByteArray(65537, 'x')) && NotificationParser::desktopIconName(path).isEmpty(), "desktop byte limit");
    check(write("[Desktop Entry]\n" + QByteArray(4097, 'x') + "\nIcon=reader\n") && NotificationParser::desktopIconName(path).isEmpty(), "desktop line limit");
    check(NotificationParser::desktopIconName(temp.path()).isEmpty(), "directory rejected by opened-object type check");
    check(SystemStatusInternal::statusExecutable(QStringLiteral("folder/helper")).isEmpty(), "helper names cannot select paths");
#endif
    return failures ? 1 : 0;
}
