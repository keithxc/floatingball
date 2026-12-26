#include "systemstatus.h"
#include "appdock.h"
#include "systemstatus_mac_delivery_p.h"
#include "systemstatus_mac_state_p.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QPointer>
#include <QTimer>

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Foundation/Foundation.h>

#include <sqlite3.h>
#include <atomic>
#include <memory>

namespace AppDockMac {
QIcon iconForPath(const QString &path);
}

namespace SystemStatusMac {

namespace {

constexpr qint64 kCoreDataEpochOffset = 978307200LL;

QString qStringFromCF(CFTypeRef ref)
{
    if (!ref || CFGetTypeID(ref) != CFStringGetTypeID()) return {};
    return QString::fromNSString((__bridge NSString *)ref);
}

QString resolveAppPathForHint(const QString &bundleId, const QString &appName)
{
    static QHash<QString, QString> pathCache;
    const QString cacheKey = bundleId.trimmed().toLower() + QLatin1Char('|') + appName.trimmed().toLower();
    if (cacheKey == QLatin1String("|")) return {};
    const auto it = pathCache.constFind(cacheKey);
    if (it != pathCache.constEnd()) return it.value();

    QString found;
    @autoreleasepool {
        const QString bid = bundleId.trimmed();
        if (!bid.isEmpty()) {
            NSURL *url = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:bid.toNSString()];
            if (url && url.path) found = QString::fromNSString(url.path);
            if (found.isEmpty()) {
                for (NSRunningApplication *app in [NSWorkspace sharedWorkspace].runningApplications) {
                    if (app.bundleIdentifier && app.bundleURL && app.bundleURL.path &&
                        QString::fromNSString(app.bundleIdentifier).compare(bid, Qt::CaseInsensitive) == 0) {
                        found = QString::fromNSString(app.bundleURL.path);
                        break;
                    }
                }
            }
        }
        const QString nm = appName.trimmed();
        if (found.isEmpty() && !nm.isEmpty()) {
            for (NSRunningApplication *app in [NSWorkspace sharedWorkspace].runningApplications) {
                if (app.localizedName && app.bundleURL && app.bundleURL.path &&
                    QString::fromNSString(app.localizedName).compare(nm, Qt::CaseInsensitive) == 0) {
                    found = QString::fromNSString(app.bundleURL.path);
                    break;
                }
            }
        }
        if (found.isEmpty() && !nm.isEmpty()) {
            static const QStringList dirs{
                QStringLiteral("/Applications"),
                QStringLiteral("/Applications/Nix Apps"),
                QDir::homePath() + QStringLiteral("/Applications"),
                QDir::homePath() + QStringLiteral("/Applications/Home Manager Apps"),
                QStringLiteral("/System/Applications"),
                QStringLiteral("/System/Applications/Utilities"),
                QStringLiteral("/System/Library/CoreServices")
            };
            for (const QString &d : dirs) {
                const QString cand = d + QLatin1Char('/') + nm + QStringLiteral(".app");
                if (QFileInfo::exists(cand)) { found = cand; break; }
            }
        }
    }
    if (!found.isEmpty()) pathCache.insert(cacheKey, found);
    return found;
}

QString displayNameForBundleId(const QString &bundleId)
{
    const QString path = resolveAppPathForHint(bundleId, QString());
    if (!path.isEmpty()) {
        @autoreleasepool {
            NSString *disp = [[NSFileManager defaultManager] displayNameAtPath:path.toNSString()];
            if (disp && disp.length > 0) {
                QString q = QString::fromNSString(disp);
                if (q.endsWith(QLatin1String(".app"), Qt::CaseInsensitive)) q.chop(4);
                if (!q.isEmpty()) return q;
            }
        }
        return AppDockModel::displayNameForTarget(path);
    }
    const QString trimmed = bundleId.trimmed();
    const int dot = trimmed.lastIndexOf(QLatin1Char('.'));
    return (dot >= 0 && dot + 1 < trimmed.size()) ? trimmed.mid(dot + 1) : trimmed;
}

bool isBundleFrontmost(const QString &bundleId)
{
    if (bundleId.isEmpty()) return false;
    @autoreleasepool {
        NSRunningApplication *front = [NSWorkspace sharedWorkspace].frontmostApplication;
        return front && front.bundleIdentifier &&
               QString::fromNSString(front.bundleIdentifier).compare(bundleId, Qt::CaseInsensitive) == 0;
    }
}

QString usernotedDbPath()
{
    return QDir::homePath() +
        QStringLiteral("/Library/Group Containers/group.com.apple.usernoted/db2/db");
}

struct DockBadgeEntry {
    QString bundleId;
    QString appName;
    QString badge;
};

struct DockBadgeScan { QList<DockBadgeEntry> entries; bool complete = false; };

DockBadgeScan queryDockBadgesBlocking()
{
    DockBadgeScan out;
    bool failed = false, foundList = false;
    if (!AXIsProcessTrusted()) return out;
    @autoreleasepool {
        NSArray<NSRunningApplication *> *docks =
            [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"];
        if (docks.count == 0) return out;
        AXUIElementRef axDock = AXUIElementCreateApplication(docks.firstObject.processIdentifier);
        if (!axDock) return out;
        AXUIElementSetMessagingTimeout(axDock, 0.08f);

        CFTypeRef childrenRef = nullptr;
        if (AXUIElementCopyAttributeValue(axDock, kAXChildrenAttribute, &childrenRef) == kAXErrorSuccess && childrenRef) {
            if (CFGetTypeID(childrenRef) == CFArrayGetTypeID()) {
                for (CFIndex i = 0; i < CFArrayGetCount((CFArrayRef)childrenRef); ++i) {
                    AXUIElementRef child = (AXUIElementRef)CFArrayGetValueAtIndex((CFArrayRef)childrenRef, i);
                    AXUIElementSetMessagingTimeout(child, 0.08f);
                    CFTypeRef roleRef = nullptr;
                    if (AXUIElementCopyAttributeValue(child, kAXRoleAttribute, &roleRef) != kAXErrorSuccess || !roleRef)
                        { failed = true; continue; }
                    const bool isList = (qStringFromCF(roleRef) == QLatin1String("AXList"));
                    CFRelease(roleRef);
                    if (!isList) continue;
                    foundList = true;

                    CFTypeRef itemsRef = nullptr;
                    if (AXUIElementCopyAttributeValue(child, kAXChildrenAttribute, &itemsRef) == kAXErrorSuccess && itemsRef) {
                        if (CFGetTypeID(itemsRef) == CFArrayGetTypeID()) {
                            for (CFIndex j = 0; j < CFArrayGetCount((CFArrayRef)itemsRef); ++j) {
                                AXUIElementRef item = (AXUIElementRef)CFArrayGetValueAtIndex((CFArrayRef)itemsRef, j);
                                AXUIElementSetMessagingTimeout(item, 0.08f);
                                CFTypeRef badgeRef = nullptr;
                                const AXError badgeError = AXUIElementCopyAttributeValue(item, CFSTR("AXStatusLabel"), &badgeRef);
                                if (badgeError != kAXErrorSuccess || !badgeRef) {
                                    if (badgeError != kAXErrorNoValue) failed = true;
                                    if (badgeRef) CFRelease(badgeRef);
                                    continue;
                                }
                                if (CFGetTypeID(badgeRef) != CFStringGetTypeID()) failed = true;
                                const QString badge = qStringFromCF(badgeRef).trimmed();
                                CFRelease(badgeRef);
                                // Keep explicit empty labels: absence from a scan is not evidence of removal.

                                QString title, bid;
                                CFTypeRef tRef = nullptr;
                                if (AXUIElementCopyAttributeValue(item, kAXTitleAttribute, &tRef) == kAXErrorSuccess && tRef) {
                                    title = qStringFromCF(tRef).trimmed();
                                    CFRelease(tRef);
                                }
                                CFTypeRef uRef = nullptr;
                                if (AXUIElementCopyAttributeValue(item, kAXURLAttribute, &uRef) == kAXErrorSuccess && uRef) {
                                    if (CFGetTypeID(uRef) == CFURLGetTypeID()) {
                                        NSURL *u = (__bridge NSURL *)uRef;
                                        if (u.path) {
                                            if (NSBundle *b = [NSBundle bundleWithPath:u.path])
                                                if (b.bundleIdentifier) bid = QString::fromNSString(b.bundleIdentifier);
                                        }
                                    }
                                    CFRelease(uRef);
                                }
                                if (!bid.isEmpty() || !title.isEmpty()) out.entries.append({bid, title, badge});
                                else failed = true;
                            }
                        }
                        if (CFGetTypeID(itemsRef) != CFArrayGetTypeID()) failed = true;
                        CFRelease(itemsRef);
                    } else failed = true;
                }
            }
            CFRelease(childrenRef);
        }
        out.complete = foundList && !failed;
        CFRelease(axDock);
    }
    return out;
}

qint64 currentDbStamp()
{
    const QString db = usernotedDbPath();
    QFileInfo fi(db);
    QFileInfo wal(db + QStringLiteral("-wal"));
    if (!fi.exists()) return -1;
    return fi.lastModified().toMSecsSinceEpoch() ^ qint64(quint64(fi.size()) << 4) ^
           (wal.exists() ? (wal.lastModified().toMSecsSinceEpoch() ^ qint64(quint64(wal.size()) << 8)) : 0);
}

struct NotifWatcherPack {
    QPointer<SystemStatusMonitor> monitor;
    QPointer<QTimer> notifTimer;
    QPointer<QTimer> dockTimer;
    qint64 lastRecId = -1;
    qint64 lastDbStamp = -1;
    bool seeded = false;
    bool dockInitialized = false;
    Private::DbIdentity identity;
    std::shared_ptr<Private::Delivery> delivery;
    QHash<QString, QString> lastDockBadges;
    QHash<QString, qint64> lastUsernotedMs;
    std::atomic<bool> alive{true};
    std::atomic<bool> notifBusy{false};
    std::atomic<bool> dockBusy{false};
};

} // namespace

QIcon lookupAppIcon(const QString &desktopEntry, const QString &appName)
{
    const QString path = resolveAppPathForHint(desktopEntry, appName);
    return path.isEmpty() ? QIcon() : AppDockMac::iconForPath(path);
}

bool parseUserNotedPlist(const QByteArray &plistBytes, const QString &bundleId,
                         double deliveredDate, NotificationItem *out)
{
    if (!out || plistBytes.isEmpty() || plistBytes.size() > 262144) return false;
    @autoreleasepool {
        NSData *data = [NSData dataWithBytesNoCopy:const_cast<char *>(plistBytes.constData())
                                            length:static_cast<NSUInteger>(plistBytes.size())
                                      freeWhenDone:NO];
        NSError *err = nil;
        id root = [NSPropertyListSerialization propertyListWithData:data options:0 format:nullptr error:&err];
        if (![root isKindOfClass:[NSDictionary class]]) return false;

        NSDictionary *dict = (NSDictionary *)root;
        NSDictionary *req = [dict[@"req"] isKindOfClass:[NSDictionary class]] ? dict[@"req"] : nil;
        QString appId = bundleId.trimmed();
        if (appId.isEmpty() && [dict[@"app"] isKindOfClass:[NSString class]])
            appId = QString::fromNSString(dict[@"app"]).trimmed();
        if (appId.contains(QLatin1String("floatingball"), Qt::CaseInsensitive)) return false;

        auto strFromReq = [&](NSString *key) -> QString {
            id v = req ? req[key] : nil;
            return [v isKindOfClass:[NSString class]] ? QString::fromNSString((NSString *)v).simplified() : QString();
        };
        const QString title = strFromReq(@"titl");
        const QString subt = strFromReq(@"subt");
        const QString body = strFromReq(@"body");
        if (title.isEmpty() && subt.isEmpty() && body.isEmpty()) return false;

        NotificationItem item;
        item.desktopEntry = appId;
        item.appName = appId; // Resolve GUI-owned application caches only at delivery.
        item.summary = !title.isEmpty() ? title : subt;
        if (!title.isEmpty() && !subt.isEmpty() && subt != title)
            item.body = body.isEmpty() ? subt : (subt + QStringLiteral(" · ") + body);
        else
            item.body = body;
        item.timestamp = Private::validDeliveredDate(deliveredDate)
            ? QDateTime::fromSecsSinceEpoch(static_cast<qint64>(deliveredDate) + kCoreDataEpochOffset)
            : QDateTime::currentDateTime();
        item.unread = true;
        *out = item;
        return true;
    }
}

void *startNotificationWatchers(SystemStatusMonitor *monitor)
{
    if (!monitor) return nullptr;
    auto pack = std::make_shared<NotifWatcherPack>();
    pack->monitor = monitor;
    pack->delivery = std::make_shared<Private::Delivery>(monitor);

    auto *notifTimer = new QTimer(monitor);
    notifTimer->setInterval(1500);
    auto pollNotifDb = [pack]() {
        if (!pack->alive.load() || !pack->monitor) return;
        const qint64 stamp = currentDbStamp();
        if (stamp < 0 || (pack->seeded && stamp == pack->lastDbStamp)) return;
        bool expected = false;
        if (!pack->notifBusy.compare_exchange_strong(expected, true)) return;

        const qint64 afterId = pack->seeded ? pack->lastRecId : -1;
        const auto identity = pack->identity;
        std::shared_ptr<NotifWatcherPack> ref = pack;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            auto page = Private::readDbPage(usernotedDbPath(), afterId, identity);
            QList<NotificationItem> items;
            if (page.ok) {
                const int n = page.records.size();
                for (int i = 0; i < n; ++i) {
                    const auto &r = page.records[page.seed ? n - 1 - i : i];
                    NotificationItem item;
                    if (parseUserNotedPlist(r.plistBytes, r.bundleId, r.deliveredDate, &item)) items.append(item);
                }
            }
            page.records.clear(); // Only bounded parsed items cross back to the GUI thread.
            ref->delivery->post([ref, page, items, stamp](QObject *receiver) {
                ref->notifBusy.store(false);
                if (!ref->alive.load() || !page.ok) return;
                auto *mon = static_cast<SystemStatusMonitor *>(receiver);
                QPointer<SystemStatusMonitor> guard(mon);
                ref->lastDbStamp = page.more ? -1 : stamp;
                ref->lastRecId = page.cursor;
                ref->identity = page.identity;
                ref->seeded = true;
                for (auto item : items) {
                    if (!guard || !ref->alive.load()) return;
                    item.appName = displayNameForBundleId(item.desktopEntry);
                    item.unread = !page.seed && !isBundleFrontmost(item.desktopEntry);
                    if (!page.seed) ref->lastUsernotedMs.insert(item.desktopEntry.toLower(), QDateTime::currentMSecsSinceEpoch());
                    guard->pushNotification(item);
                }
            });
        });
    };
    QObject::connect(notifTimer, &QTimer::timeout, monitor, pollNotifDb);
    notifTimer->start();
    pack->notifTimer = notifTimer;
    QTimer::singleShot(250, monitor, pollNotifDb);

    auto *dockTimer = new QTimer(monitor);
    dockTimer->setInterval(3000);
    auto pollDockBadges = [pack]() {
        if (!pack->alive.load() || !pack->monitor || !AXIsProcessTrusted()) return;
        bool expected = false;
        if (!pack->dockBusy.compare_exchange_strong(expected, true)) return;
        std::shared_ptr<NotifWatcherPack> ref = pack;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            const auto badges = queryDockBadgesBlocking();
            ref->delivery->post([ref, badges](QObject *receiver) {
                ref->dockBusy.store(false);
                if (!ref->alive.load() || !badges.complete) return;
                QPointer<SystemStatusMonitor> mon(static_cast<SystemStatusMonitor *>(receiver));
                const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                QHash<QString, QString> current;
                for (const DockBadgeEntry &b : badges.entries) {
                    if (!mon || !ref->alive.load()) return;
                    const QString key = (!b.bundleId.isEmpty() ? b.bundleId : b.appName).toLower();
                    current.insert(key, b.badge);
                    const QString prev = ref->lastDockBadges.value(key);
                    const bool changedUp = Private::badgeIncreased(prev, b.badge, ref->dockInitialized);
                    if (changedUp && !isBundleFrontmost(b.bundleId) &&
                        (nowMs - ref->lastUsernotedMs.value(key, 0) > 4000)) {
                        NotificationItem item;
                        item.appName = b.appName.isEmpty() ? displayNameForBundleId(b.bundleId) : b.appName;
                        item.desktopEntry = b.bundleId;
                        item.summary = QStringLiteral("未读角标 (%1)").arg(b.badge);
                        item.body = QStringLiteral("来自 macOS 程序坞提醒");
                        item.timestamp = QDateTime::currentDateTime();
                        item.unread = true;
                        mon->pushNotification(item);
                    }
                }
                for (auto it = ref->lastDockBadges.constBegin(); it != ref->lastDockBadges.constEnd(); ++it) {
                    if (!mon || !ref->alive.load()) return;
                    if (Private::badgeRemoved(it.value(), current.value(it.key()), current.contains(it.key())))
                        mon->markNotificationsReadForApp(it.key(), displayNameForBundleId(it.key()), it.key());
                }
                for (auto it = current.constBegin(); it != current.constEnd(); ++it)
                    ref->lastDockBadges.insert(it.key(), it.value());
                ref->dockInitialized = true;
            });
        });
    };
    QObject::connect(dockTimer, &QTimer::timeout, monitor, pollDockBadges);
    dockTimer->start();
    pack->dockTimer = dockTimer;
    QTimer::singleShot(900, monitor, pollDockBadges);

    return new std::shared_ptr<NotifWatcherPack>(std::move(pack));
}

void stopNotificationWatchers(void *raw)
{
    if (!raw) return;
    auto *holder = static_cast<std::shared_ptr<NotifWatcherPack> *>(raw);
    auto pack = *holder;
    pack->alive.store(false);
    if (pack->notifTimer) { pack->notifTimer->stop(); pack->notifTimer->deleteLater(); }
    if (pack->dockTimer) { pack->dockTimer->stop(); pack->dockTimer->deleteLater(); }
    pack->monitor = nullptr;
    delete holder;
}

} // namespace SystemStatusMac
