#include "systemstatus.h"
#include "uiicons.h"
#include "tray_parser_p.h"
#include "notification_parser_p.h"
#include <QDirIterator>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

void SystemStatusMonitor::clearNotifications()
{
    bool listChanged = false;
    for (NotificationItem &n : m_notifications) {
        if (n.unread) {
            n.unread = false;
            listChanged = true;
        }
    }
    if (listChanged) emit notificationsChanged();
    if (m_snapshot.unreadNotifications == 0 && m_snapshot.lastNotificationSummary.isEmpty()) return;
    SystemStatusSnapshot next = m_snapshot;
    next.unreadNotifications = 0;
    next.lastNotificationSummary.clear();
    emitIfChanged(next);
}

void SystemStatusMonitor::clearAllNotifications()
{
    const bool hadItems = !m_notifications.isEmpty();
    m_notifications.clear();
    if (hadItems) emit notificationsChanged();
    if (m_snapshot.unreadNotifications == 0 && m_snapshot.lastNotificationSummary.isEmpty()) return;
    SystemStatusSnapshot next = m_snapshot;
    next.unreadNotifications = 0;
    next.lastNotificationSummary.clear();
    emitIfChanged(next);
}

namespace {
QString cleanNotificationText(QString s)
{
    if (s.isEmpty()) return s;
    static const QRegularExpression kBrRe(QStringLiteral("<\\s*br\\s*/?\\s*>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kTagRe(QStringLiteral("<[^>]+>"));
    s.replace(kBrRe, QStringLiteral(" "));
    s.remove(kTagRe);
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    s.replace(QLatin1Char('\r'), QLatin1Char(' '));
    s.replace(QLatin1Char('\n'), QLatin1Char(' '));
    static const QRegularExpression kWsRe(QStringLiteral("\\s{2,}"));
    s.replace(kWsRe, QStringLiteral(" "));
    return s.trimmed();
}

QStringList extractAppMatchTokens(const QString &raw)
{
    QString s = raw.trimmed().toLower();
    if (s.endsWith(QLatin1String(".desktop"))) s.chop(8);
    if (s.isEmpty()) return {};

    static const QSet<QString> kStopWords{
        QStringLiteral("org"), QStringLiteral("com"), QStringLiteral("net"),
        QStringLiteral("io"), QStringLiteral("dev"), QStringLiteral("kde"),
        QStringLiteral("freedesktop"), QStringLiteral("github"), QStringLiteral("desktop"),
        QStringLiteral("app"), QStringLiteral("application"), QStringLiteral("client"),
        QStringLiteral("window"), QStringLiteral("bin"), QStringLiteral("gui"),
        QStringLiteral("linux"), QStringLiteral("hub")
    };

    QStringList out;
    auto addTok = [&](const QString &t) {
        const QString c = t.trimmed();
        if (c.size() >= 2 && !kStopWords.contains(c) && !out.contains(c))
            out.append(c);
    };

    addTok(s);
    QString compact = s;
    compact.remove(QLatin1Char(' '));
    compact.remove(QLatin1Char('-'));
    compact.remove(QLatin1Char('_'));
    compact.remove(QLatin1Char('.'));
    addTok(compact);

    const QStringList dotParts = s.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (dotParts.size() > 1) {
        // Only the application component is useful; publisher tokens are ambiguous.
        addTok(dotParts.last());
        // Also combine last two meaningful parts (e.g. org.telegram.desktop -> telegram)
        QStringList kept;
        for (const QString &p : dotParts) {
            if (!kStopWords.contains(p)) kept.append(p);
        }
        if (!kept.isEmpty()) addTok(kept.join(QString()));
    }
    const QStringList spaceParts = s.split(QRegularExpression(QStringLiteral("[\\s\\-_]+")), Qt::SkipEmptyParts);
    if (spaceParts.size() > 1) {
        for (const QString &p : spaceParts) {
            if (p.size() >= 3) addTok(p);
        }
    }
    return out;
}

QIcon lookupDesktopIconByIdOrName(const QString &desktopEntry, const QString &appName)
{
#ifdef Q_OS_LINUX
    auto tryIconName = [](const QString &iconName) -> QIcon {
        if (!TrayParser::desktopBasename(iconName)) return {};
        QIcon themed = QIcon::fromTheme(iconName);
        if (!themed.isNull()) return themed;
        const QString user = qEnvironmentVariable("USER");
        const QStringList roots{
            QDir::homePath() + QStringLiteral("/.local/share/icons"),
            QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/icons"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons"),
            QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/icons"),
            QStringLiteral("/run/current-system/sw/share/icons"),
            QStringLiteral("/run/current-system/sw/share/pixmaps"),
            QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/pixmaps")
        };
        static const QStringList subs{
            QStringLiteral(""),
            QStringLiteral("/hicolor/scalable/apps"),
            QStringLiteral("/hicolor/256x256/apps"),
            QStringLiteral("/hicolor/128x128/apps"),
            QStringLiteral("/hicolor/64x64/apps"),
            QStringLiteral("/hicolor/48x48/apps"),
            QStringLiteral("/hicolor/512x512/apps"),
            QStringLiteral("/breeze-dark/apps/64"),
            QStringLiteral("/breeze-dark/apps/48"),
            QStringLiteral("/breeze/apps/64"),
            QStringLiteral("/breeze/apps/48")
        };
        static const QStringList exts{QStringLiteral(".svg"), QStringLiteral(".png"), QStringLiteral(".xpm")};
        for (const QString &r : roots) {
            if (!QDir(r).exists()) continue;
            for (const QString &sub : subs) {
                for (const QString &ext : exts) {
                    const QString p = r + sub + QLatin1Char('/') + iconName + ext;
                    if (QFileInfo::exists(p)) {
                        QIcon ico(p);
                        if (!ico.isNull()) return ico;
                    }
                }
            }
        }
        return {};
    };

    // Try raw desktopEntry first (handles reverse-DNS IDs like "org.telegram.desktop"!),
    // then fall back to stripping a trailing ".desktop" file suffix if present.
    QStringList deCandidates;
    const QString rawDe = desktopEntry.trimmed();
    if (TrayParser::desktopBasename(rawDe)) {
        deCandidates.append(rawDe);
        if (rawDe.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive) && rawDe.size() > 8) {
            deCandidates.append(rawDe.left(rawDe.size() - 8));
        }
    }
    for (const QString &de : deCandidates) {
        QIcon direct = tryIconName(de);
        if (!direct.isNull()) return direct;
    }

    const QString user = qEnvironmentVariable("USER");
    const QStringList appDirs{
        QDir::homePath() + QStringLiteral("/.local/share/applications"),
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QStringLiteral("/etc/profiles/per-user/") + user + QStringLiteral("/share/applications"),
        QStringLiteral("/run/current-system/sw/share/applications"),
        QStringLiteral("/usr/share/applications")
    };

    auto readIconFromDesktopFile = [&](const QString &filePath) -> QIcon {
        const QString icon = NotificationParser::desktopIconName(filePath);
        return icon.isEmpty() ? QIcon() : tryIconName(icon);
    };

    for (const QString &de : deCandidates) {
        for (const QString &dir : appDirs) {
            const QString cand = dir + QLatin1Char('/') + de + QStringLiteral(".desktop");
            if (QFileInfo::exists(cand)) {
                QIcon ico = readIconFromDesktopFile(cand);
                if (!ico.isNull()) return ico;
            }
        }
    }
    const QString lowerApp = appName.trimmed().toLower();
    if (TrayParser::desktopBasename(lowerApp)) {
        QIcon direct = tryIconName(lowerApp);
        if (!direct.isNull()) return direct;
        for (const QString &dir : appDirs) {
            QDir d(dir);
            if (!d.exists()) continue;
            QDirIterator entries(dir, {QStringLiteral("*.desktop")}, QDir::Files);
            int scanned = 0;
            while (entries.hasNext() && scanned++ < 512) {
                entries.next();
                const QFileInfo fi = entries.fileInfo();
                const QString base = fi.completeBaseName().toLower();
                if (base == lowerApp || base.endsWith(QLatin1Char('.') + lowerApp)) {
                    QIcon ico = readIconFromDesktopFile(fi.absoluteFilePath());
                    if (!ico.isNull()) return ico;
                }
            }
        }
    }
#elif defined(Q_OS_MACOS)
    return SystemStatusMac::lookupAppIcon(desktopEntry, appName);
#else
    Q_UNUSED(desktopEntry); Q_UNUSED(appName);
#endif
    return {};
}
QString normalizeDesktopIdentity(QString id)
{
    id = id.trimmed().toLower();
    if (id.endsWith(QLatin1String(".desktop"))) id.chop(8);
    return id;
}

QString stripAkonadiInstanceSuffix(QString id)
{
    static const QRegularExpression kTrailingInstanceRe(QStringLiteral("_[0-9]+$"));
    if (id.contains(QLatin1String("akonadi_"))) {
        id.remove(kTrailingInstanceRe);
    }
    return id;
}

bool isKMailNewMailNotifierId(const QString &rawId)
{
    QString id = stripAkonadiInstanceSuffix(normalizeDesktopIdentity(rawId));
    if (id.startsWith(QLatin1String("org.kde."))) id = id.mid(8);
    return id == QLatin1String("akonadi_newmailnotifier_agent") ||
           id == QLatin1String("pim.newmailnotifier");
}

bool isKMailCompanionId(const QString &rawId)
{
    QString id = stripAkonadiInstanceSuffix(normalizeDesktopIdentity(rawId));
    if (id.isEmpty()) return false;
    if (id.startsWith(QLatin1String("org.kde."))) id = id.mid(8);
    static const QSet<QString> kKMailAliases{
        QStringLiteral("kmail"),
        QStringLiteral("kmail2"),
        QStringLiteral("kmail_view"),
        QStringLiteral("pim.newmailnotifier"),
        QStringLiteral("akonadi_newmailnotifier_agent"),
        QStringLiteral("akonadi_archivemail_agent"),
        QStringLiteral("akonadi_followupreminder_agent"),
        QStringLiteral("akonadi_sendlater_agent"),
        QStringLiteral("akonadi_mailmerge_agent"),
        QStringLiteral("akonadi_maildispatcher_agent"),
        QStringLiteral("akonadi_mailfilter_agent"),
        QStringLiteral("akonadi_imap_resource"),
        QStringLiteral("akonadi_pop3_resource")
    };
    return kKMailAliases.contains(id);
}

bool isKMailNotifierAliasName(const QString &rawName)
{
    const QString lower = rawName.trimmed().toLower();
    if (lower.isEmpty()) return true;
    if (lower.startsWith(QLatin1String("akonadi_")) ||
        lower.startsWith(QLatin1String("org.kde.akonadi"))) {
        return true;
    }
    return lower == QLatin1String("new email notify") ||
           lower == QLatin1String("new email notifier") ||
           lower == QStringLiteral("新邮件提醒") ||
           lower == QStringLiteral("新郵件通知") ||
           lower == QLatin1String("kde mail");
}

void canonicalizeNotificationItem(NotificationItem *item, const QString &kdeAppName = QString())
{
    if (!item) return;
    const QString origDe = item->desktopEntry.trimmed();
    const QString canonDe = SystemStatusMonitor::canonicalNotificationDesktopEntry(
        origDe, item->appName, item->appIconName, kdeAppName);
    if (canonDe != QLatin1String("org.kde.kmail2")) return;

    const bool fromNewMailNotifier = isKMailNewMailNotifierId(origDe) ||
                                     isKMailNewMailNotifierId(kdeAppName) ||
                                     isKMailNotifierAliasName(item->appName);
    item->desktopEntry = canonDe;
    if (fromNewMailNotifier) {
        item->appName = QStringLiteral("KMail");
    }
    if (item->appIconName.trimmed().isEmpty() ||
        item->appIconName.trimmed().compare(QLatin1String("akonadi"), Qt::CaseInsensitive) == 0) {
        item->appIconName = QStringLiteral("kmail");
    }
}
} // namespace

QString SystemStatusMonitor::canonicalNotificationDesktopEntry(const QString &desktopEntry,
                                                               const QString &appName,
                                                               const QString &appIconName,
                                                               const QString &kdeAppName)
{
    const QString cleanDe = desktopEntry.trimmed();
    if (isKMailCompanionId(cleanDe)) return QStringLiteral("org.kde.kmail2");
    if (cleanDe.isEmpty()) {
        if (isKMailCompanionId(kdeAppName) || isKMailCompanionId(appName)) {
            return QStringLiteral("org.kde.kmail2");
        }
        if (appIconName.trimmed().compare(QLatin1String("kmail"), Qt::CaseInsensitive) == 0) {
            return QStringLiteral("org.kde.kmail2");
        }
    }
    return cleanDe;
}

bool SystemStatusMonitor::notificationMatchesApp(const NotificationItem &item,
                                                 const QString &appKey,
                                                 const QString &appName,
                                                 const QString &desktopEntry)
{
    const QString itemDe = normalizeDesktopIdentity(
        canonicalNotificationDesktopEntry(item.desktopEntry, item.appName, item.appIconName));
    const QString targetDe = normalizeDesktopIdentity(
        canonicalNotificationDesktopEntry(desktopEntry, appName));
    if (!itemDe.isEmpty() && !targetDe.isEmpty())
        return itemDe == targetDe;
    QStringList itemTokens = extractAppMatchTokens(itemDe);
    itemTokens.append(extractAppMatchTokens(item.appName));
    itemTokens.append(extractAppMatchTokens(item.appIconName));
    if (itemTokens.isEmpty()) return false;

    QStringList targetTokens = extractAppMatchTokens(appKey);
    targetTokens.append(extractAppMatchTokens(targetDe));
    targetTokens.append(extractAppMatchTokens(appName));
    if (targetTokens.isEmpty()) return false;

    for (const QString &a : itemTokens) {
        for (const QString &b : targetTokens) {
            if (a == b) return true;
            if (a.size() >= 4 && b.size() >= 4) {
                if (a.startsWith(b) || b.startsWith(a)) return true;
            }
        }
    }
    return false;
}

namespace {
bool notificationFromFields(const NotificationParser::Fields &fields, NotificationItem *out, bool *isTransientOut)
{
    bool isTransient = fields.transient;
    const QString cleanApp = fields.appName.trimmed();
    const QString cleanDe = fields.desktopEntry.trimmed();
    const QString cleanSummary = cleanNotificationText(fields.summary);
    const QString cleanBody = cleanNotificationText(fields.body);

    // Filter pure OSD / non-critical system infrastructure status noise
    // (volume, brightness, floatingball self-notifications, Network Management /
    // plasma-nm connect/disconnect/modem churn, BlueDevil, low/normal PowerDevil).
    const QString lowerApp = cleanApp.toLower();
    const QString lowerDe = cleanDe.toLower();
    const bool isNetworkSystemNotif =
        lowerApp == QLatin1String("network management") ||
        lowerApp == QStringLiteral("网络管理") ||
        lowerApp == QStringLiteral("網路管理") ||
        lowerApp == QLatin1String("networkmanager") ||
        lowerApp == QLatin1String("nm-applet") ||
        lowerDe == QLatin1String("networkmanagement") ||
        lowerDe == QLatin1String("plasma-nm") ||
        lowerDe == QLatin1String("org.kde.plasma.networkmanagement") ||
        lowerDe == QLatin1String("nm-applet") ||
        lowerDe.contains(QLatin1String("networkmanagement"));
    const bool isBluetoothSystemNotif =
        lowerApp == QLatin1String("bluedevil") ||
        lowerDe == QLatin1String("bluedevil") ||
        lowerDe == QLatin1String("org.kde.bluedevil");
    if (lowerApp == QLatin1String("floatingball") || lowerDe == QLatin1String("floatingball") ||
        lowerDe == QLatin1String("org.kde.plasma.volume") ||
        lowerDe == QLatin1String("org.kde.plasma.brightness") ||
        (fields.urgency < 2 && (isNetworkSystemNotif || isBluetoothSystemNotif ||
                         lowerDe.contains(QLatin1String("powerdevil")) ||
                         lowerApp.contains(QLatin1String("powerdevil"))))) {
        isTransient = true;
    }
    if (cleanSummary.isEmpty() && cleanBody.isEmpty()) {
        isTransient = true;
    }

    if (isTransientOut) *isTransientOut = isTransient;

    NotificationItem item;
    item.replacesId = fields.replacesId;
    item.appName = cleanApp;
    item.desktopEntry = cleanDe;
    item.appIconName = !fields.appIcon.trimmed().isEmpty() ? fields.appIcon.trimmed() : fields.imagePath.trimmed();
    item.summary = cleanSummary;
    item.body = cleanBody;
    item.timestamp = QDateTime::currentDateTime();
    item.unread = true;
    canonicalizeNotificationItem(&item, fields.kdeAppName);
    *out = item;
    return true;
}
} // namespace

bool SystemStatusMonitor::parseDbusMonitorNotifyBlock(const QString &block, NotificationItem *out, bool *isTransientOut)
{
    if (isTransientOut) *isTransientOut = false;
    NotificationParser::Fields fields;
    return out && NotificationParser::decodeText(block, &fields) && notificationFromFields(fields, out, isTransientOut);
}

bool SystemStatusMonitor::parseDbusNotifyMessage(const QByteArray &message, NotificationItem *out, bool *isTransientOut)
{
    if (isTransientOut) *isTransientOut = false;
    NotificationParser::Fields fields;
    return out && NotificationParser::decode(message, &fields) && notificationFromFields(fields, out, isTransientOut);
}

QList<NotificationItem> SystemStatusMonitor::unreadNotifications() const
{
    QList<NotificationItem> out;
    for (const NotificationItem &n : m_notifications) {
        if (n.unread) out.append(n);
    }
    return out;
}

QList<NotificationItem> SystemStatusMonitor::unreadNotificationsForApp(const QString &appKey,
                                                                       const QString &appName,
                                                                       const QString &desktopEntry) const
{
    QList<NotificationItem> out;
    for (const NotificationItem &n : m_notifications) {
        if (n.unread && notificationMatchesApp(n, appKey, appName, desktopEntry)) {
            out.append(n);
        }
    }
    return out;
}

void SystemStatusMonitor::syncNotificationSnapshot()
{
    int unreadCount = 0;
    QString latestSummary;
    for (const NotificationItem &n : m_notifications) {
        if (!n.unread) continue;
        ++unreadCount;
        if (latestSummary.isEmpty()) {
            const QString app = n.displayAppName();
            const QString prev = n.previewText();
            latestSummary = prev.isEmpty()
                ? QStringLiteral("%1 发来新通知").arg(app)
                : QStringLiteral("%1：%2").arg(app, prev.left(64));
        }
    }
    SystemStatusSnapshot next = m_snapshot;
    next.unreadNotifications = qMin(99, unreadCount);
    next.lastNotificationSummary = latestSummary;
    emitIfChanged(next);
}

void SystemStatusMonitor::pushNotification(NotificationItem item)
{
    canonicalizeNotificationItem(&item);
    if (!item.timestamp.isValid()) item.timestamp = QDateTime::currentDateTime();
    if (item.icon.isNull()) {
        QIcon resolved;
        if (!item.appIconName.isEmpty()) {
#ifdef Q_OS_LINUX
            resolved = lookupDesktopIconByIdOrName(item.appIconName, QString());
#endif
        }
        if (resolved.isNull()) {
            resolved = lookupDesktopIconByIdOrName(item.desktopEntry, item.appName);
        }
        if (resolved.isNull()) {
            // Also check live tray items for a matching icon
            for (const TrayItemInfo &ti : m_trayItems) {
                if (notificationMatchesApp(item, ti.id, ti.title) && !ti.icon.isNull()) {
                    resolved = ti.icon;
                    break;
                }
            }
        }
        if (resolved.isNull()) {
            resolved = FloatingIcons::make(FloatingIcons::Bell, QColor("#fda4af"), 28);
        }
        item.icon = resolved;
    }

    // Deduplicate in-place on replacesId or rapid identical bursts (within 3s)
    int existingIdx = -1;
    for (int i = 0; i < m_notifications.size(); ++i) {
        const NotificationItem &cur = m_notifications[i];
        if (item.replacesId != 0 && cur.replacesId == item.replacesId &&
            cur.displayAppName().compare(item.displayAppName(), Qt::CaseInsensitive) == 0) {
            existingIdx = i;
            break;
        }
        if (cur.displayAppName().compare(item.displayAppName(), Qt::CaseInsensitive) == 0 &&
            cur.summary == item.summary && cur.body == item.body &&
            qAbs(cur.timestamp.secsTo(item.timestamp)) <= 3) {
            existingIdx = i;
            break;
        }
    }

    if (existingIdx >= 0) {
        item.seqId = m_notifications[existingIdx].seqId;
        m_notifications.removeAt(existingIdx);
    } else {
        item.seqId = m_nextNotifSeqId++;
    }
    m_notifications.prepend(item);
    while (m_notifications.size() > 30) {
        m_notifications.removeLast();
    }

    syncNotificationSnapshot();
    emit notificationsChanged();
    if (item.unread) {
        emit notificationReceived(item.displayAppName(), item.desktopEntry, m_snapshot.lastNotificationSummary);
    }
}

void SystemStatusMonitor::markNotificationsReadForApp(const QString &appKey,
                                                      const QString &appName,
                                                      const QString &desktopEntry)
{
    bool changed = false;
    for (NotificationItem &n : m_notifications) {
        if (n.unread && notificationMatchesApp(n, appKey, appName, desktopEntry)) {
            n.unread = false;
            changed = true;
        }
    }
    if (!changed) return;
    syncNotificationSnapshot();
    emit notificationsChanged();
}

void SystemStatusMonitor::markNotificationRead(quint64 seqId)
{
    bool changed = false;
    for (NotificationItem &n : m_notifications) {
        if (n.seqId == seqId && n.unread) {
            n.unread = false;
            changed = true;
            break;
        }
    }
    if (!changed) return;
    syncNotificationSnapshot();
    emit notificationsChanged();
}

void SystemStatusMonitor::dismissNotification(quint64 seqId)
{
    bool removed = false;
    for (int i = 0; i < m_notifications.size(); ++i) {
        if (m_notifications[i].seqId == seqId) {
            m_notifications.removeAt(i);
            removed = true;
            break;
        }
    }
    if (!removed) return;
    syncNotificationSnapshot();
    emit notificationsChanged();
}
