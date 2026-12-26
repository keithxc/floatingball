#include "systemstatus.h"
#include "uiicons.h"
#ifdef Q_OS_LINUX
#include "tray_dbus_parser_p.h"
#include "tray_icon_file_p.h"
#endif

#ifdef Q_OS_LINUX
#include <QColor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QVector>
#include <memory>

namespace {

QIcon decodeSniPixmapVariant(const QVariant &v)
{
    if (!v.isValid() || !v.canConvert<QDBusArgument>()) return {};
    const QDBusArgument arg = v.value<QDBusArgument>();
    QImage bestImg;
    int bestWidth = 0;
    if (arg.currentSignature() != QLatin1String("a(iiay)")) return {};
    TrayParser::ReadScope array(arg, TrayParser::ReadScope::Array);
    int count = 0;
    int byteBudget = 4 * TrayParser::MaxPixmapBytes;
    while (!arg.atEnd() && count++ < 16) {
        // A structure is a lazy QDBusArgument. Abandon its copy on rejection:
        // never extract an unbounded ay into a QByteArray.
        const QVariant node = arg.asVariant();
        if (!node.canConvert<QDBusArgument>()) continue;
        const QDBusArgument pix = node.value<QDBusArgument>();
        if (pix.currentSignature() != QLatin1String("(iiay)")) continue;
        int w = 0, h = 0;
        TrayParser::ReadScope structure(pix, TrayParser::ReadScope::Structure);
        pix >> w >> h;
        const qint64 required = TrayParser::pixmapBytes(w, h);
        if (!required || w <= bestWidth || required > byteBudget) continue;
        QByteArray bytes;
        bytes.reserve(int(required));
        TrayParser::ReadScope pixels(pix, TrayParser::ReadScope::Array);
        while (!pix.atEnd() && bytes.size() < required) {
            uchar byte = 0;
            pix >> byte;
            bytes.append(char(byte));
        }
        byteBudget -= bytes.size();
        if (!pix.atEnd() || bytes.size() != required) continue;
        const QImage image = TrayParser::decodePixmap(w, h, bytes);
        if (!image.isNull()) { bestImg = image; bestWidth = w; }
    }
    if (bestImg.isNull()) return {};
    return QIcon(QPixmap::fromImage(bestImg));
}

QString parseSniToolTipTitle(const QVariant &v)
{
    if (!v.isValid() || !v.canConvert<QDBusArgument>()) return {};
    const QDBusArgument arg = v.value<QDBusArgument>();
    if (arg.currentSignature() != QLatin1String("(sa(iiay)ss)")) return {};
    QString iconName;
    QString title;
    QString subtitle;
    arg.beginStructure();
    arg >> iconName;
    // Compound array stays lazy; no tooltip pixels are materialized.
    (void)arg.asVariant();
    arg >> title >> subtitle;
    arg.endStructure();
    return title.trimmed();
}

QIcon resolveSniIcon(const QString &iconName, const QString &iconThemePath, const QVariant &pixmapVar)
{
    auto fromFile = [](const QString &path) -> QIcon {
        const QImage image = TrayIconFile::read(path);
        return image.isNull() ? QIcon() : QIcon(QPixmap::fromImage(image));
    };
    auto tryPathFile = [&](const QString &basePath, const QString &name) -> QIcon {
        if (!TrayIconFile::absolutePath(basePath) || !TrayIconFile::leafName(name)) return {};
        static const QStringList exts{QStringLiteral(".svg"), QStringLiteral(".png"), QStringLiteral(".xpm"), QStringLiteral("")};
        for (const QString &ext : exts) {
            const QString cand = basePath + QLatin1Char('/') + name + ext;
            QIcon ico = fromFile(cand);
            if (!ico.isNull()) return ico;
        }
        return {};
    };

    const bool themeName = TrayIconFile::leafName(iconName);
    if (themeName && TrayIconFile::absolutePath(iconThemePath)) {
        QIcon ico = tryPathFile(iconThemePath, iconName);
        if (!ico.isNull()) return ico;
        for (const QString &sub : {QStringLiteral("/hicolor/scalable/apps"), QStringLiteral("/hicolor/48x48/apps"),
                                   QStringLiteral("/hicolor/32x32/apps"), QStringLiteral("/hicolor/24x24/apps"),
                                   QStringLiteral("/hicolor/22x22/apps")}) {
            ico = tryPathFile(iconThemePath + sub, iconName);
            if (!ico.isNull()) return ico;
        }
    }

    if (TrayIconFile::absolutePath(iconName)) {
        QIcon ico = fromFile(iconName);
        if (!ico.isNull()) return ico;
    }
    if (themeName) {
        QIcon themed = QIcon::fromTheme(iconName);
        if (!themed.isNull()) return themed;
        if (iconName.endsWith(QLatin1String("-symbolic"))) {
            const QString stripped = iconName.left(iconName.size() - 9);
            themed = QIcon::fromTheme(stripped);
            if (!themed.isNull()) return themed;
        }
        // Scan NixOS/Breeze/hicolor paths directly for status & app icons
        const QString user = qEnvironmentVariable("USER");
        const QStringList roots{
            QDir::homePath() + QStringLiteral("/.local/share/icons"),
            QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/icons"),
            QStringLiteral("/run/current-system/sw/share/icons"),
            QStringLiteral("/run/current-system/sw/share/pixmaps"),
            QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/pixmaps")
        };
        static const QStringList subpaths{
            QStringLiteral(""),
            QStringLiteral("/hicolor/scalable/apps"),
            QStringLiteral("/hicolor/48x48/apps"),
            QStringLiteral("/hicolor/64x64/apps"),
            QStringLiteral("/hicolor/128x128/apps"),
            QStringLiteral("/hicolor/256x256/apps"),
            QStringLiteral("/hicolor/512x512/apps"),
            QStringLiteral("/breeze-dark/status/22"),
            QStringLiteral("/breeze-dark/status/24"),
            QStringLiteral("/breeze-dark/apps/48"),
            QStringLiteral("/breeze-dark/apps/32"),
            QStringLiteral("/breeze-dark/apps/22"),
            QStringLiteral("/breeze/status/22"),
            QStringLiteral("/breeze/apps/48"),
            QStringLiteral("/breeze/apps/32")
        };
        const QStringList namesToTry = iconName.endsWith(QLatin1String("-symbolic"))
            ? QStringList{iconName, iconName.left(iconName.size() - 9)}
            : QStringList{iconName};
        for (const QString &nm : namesToTry) {
            for (const QString &root : roots) {
                for (const QString &sub : subpaths) {
                    QIcon ico = tryPathFile(root + sub, nm);
                    if (!ico.isNull()) return ico;
                }
            }
        }
    }

    QIcon pixIco = decodeSniPixmapVariant(pixmapVar);
    if (!pixIco.isNull()) return pixIco;
    return FloatingIcons::make(FloatingIcons::TrayHub, QColor("#dce8f8"), 28);
}

} // namespace

void SystemStatusMonitor::refreshLinuxSniTray()
{
    auto session = QDBusConnection::sessionBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.StatusNotifierWatcher"),
        QStringLiteral("/StatusNotifierWatcher"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    msg.setArguments({QStringLiteral("org.kde.StatusNotifierWatcher"),
                      QStringLiteral("RegisteredStatusNotifierItems")});
    auto *w = new QDBusPendingCallWatcher(session.asyncCall(msg, 600), this);
    QPointer<SystemStatusMonitor> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;

        const QDBusVariant dv = reply.arguments().first().value<QDBusVariant>();
        const QStringList items = dv.variant().toStringList();
        if (items.isEmpty()) {
            if (!self->m_trayItems.isEmpty()) {
                self->m_trayItems.clear();
                emit self->trayItemsChanged();
            }
            SystemStatusSnapshot next = self->m_snapshot;
            next.trayNeedsAttention = false;
            self->emitIfChanged(next);
            return;
        }

        struct SniGather {
            int pending = 0;
            bool attention = false;
            QVector<TrayItemInfo> collected;
            QVector<bool> valid;
        };
        auto gather = std::make_shared<SniGather>();
        gather->pending = items.size();
        gather->collected.resize(items.size());
        gather->valid.fill(false, items.size());

        auto finishOne = [self, gather]() {
            if (--gather->pending > 0 || !self) return;
            QList<TrayItemInfo> result;
            for (int i = 0; i < gather->collected.size(); ++i) {
                if (gather->valid[i]) result.append(gather->collected[i]);
            }
            self->m_trayItems = result;
            emit self->trayItemsChanged();

            SystemStatusSnapshot next = self->m_snapshot;
            next.trayNeedsAttention = gather->attention;
            self->emitIfChanged(next);
        };

        auto bus = QDBusConnection::sessionBus();
        for (int idx = 0; idx < items.size(); ++idx) {
            const QString &entry = items[idx];
            const int slash = entry.indexOf(QLatin1Char('/'));
            if (slash <= 0) { finishOne(); continue; }
            const QString svc = entry.left(slash);
            const QString path = entry.mid(slash);

            auto sMsg = QDBusMessage::createMethodCall(
                svc, path,
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("GetAll"));
            sMsg.setArguments({QStringLiteral("org.kde.StatusNotifierItem")});
            auto *sw = new QDBusPendingCallWatcher(bus.asyncCall(sMsg, 600), self);
            connect(sw, &QDBusPendingCallWatcher::finished, self, [sw, gather, finishOne, idx, svc, path] {
                const QDBusPendingReply<QVariantMap> r(*sw);
                sw->deleteLater();
                if (!r.isError()) {
                    const QVariantMap props = r.value();
                    const QString id = props.value(QStringLiteral("Id")).toString();
                    const QString rawTitle = props.value(QStringLiteral("Title")).toString();
                    if (id.compare(QStringLiteral("FloatingBall"), Qt::CaseInsensitive) != 0 &&
                        rawTitle.compare(QStringLiteral("FloatingBall"), Qt::CaseInsensitive) != 0) {
                        TrayItemInfo info;
                        info.service = svc;
                        info.objectPath = path;
                        info.id = id;
                        const QString tipTitle = parseSniToolTipTitle(props.value(QStringLiteral("ToolTip")));
                        info.title = !tipTitle.isEmpty() ? tipTitle : (!rawTitle.isEmpty() ? rawTitle : id);
                        if (info.title.isEmpty()) info.title = QStringLiteral("托盘图标");
                        info.status = props.value(QStringLiteral("Status"), QStringLiteral("Active")).toString();
                        info.itemIsMenu = props.value(QStringLiteral("ItemIsMenu")).toBool();
                        if (props.contains(QStringLiteral("Menu"))) {
                            const QVariant mv = props.value(QStringLiteral("Menu"));
                            if (mv.canConvert<QDBusObjectPath>())
                                info.menuPath = mv.value<QDBusObjectPath>().path();
                            else
                                info.menuPath = mv.toString();
                        }
                        const QString iconName = props.value(QStringLiteral("IconName")).toString();
                        const QString themePath = props.value(QStringLiteral("IconThemePath")).toString();
                        info.icon = resolveSniIcon(iconName, themePath, props.value(QStringLiteral("IconPixmap")));
                        if (iconName.contains(QLatin1String("attention"), Qt::CaseInsensitive))
                            info.status = QStringLiteral("NeedsAttention");
                        if (info.status == QLatin1String("NeedsAttention"))
                            gather->attention = true;
                        gather->collected[idx] = info;
                        gather->valid[idx] = true;
                    }
                }
                finishOne();
            });
        }
    });
}

#endif // Q_OS_LINUX
