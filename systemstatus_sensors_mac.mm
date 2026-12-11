#include "systemstatus.h"

#include <QGuiApplication>
#include <QMetaObject>
#include <QPointer>
#include <QVector>

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreMediaIO/CMIOHardware.h>
#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>

#include <atomic>
#include <dlfcn.h>
#include <memory>

namespace SystemStatusMac {

void *startNotificationWatchers(SystemStatusMonitor *monitor);
void stopNotificationWatchers(void *raw);

namespace {

struct CBTime { int hour; int minute; };
struct CBSchedule { CBTime fromTime; CBTime toTime; };
struct CBBlueLightStatus {
    BOOL active;
    BOOL enabled;
    BOOL sunSchedulePermitted;
    int mode;
    CBSchedule schedule;
    unsigned long long disableFlags;
    BOOL available;
    uint8_t padding[128];
};

id createBlueLightClient()
{
    static Class cls = Nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        if (dlopen("/System/Library/PrivateFrameworks/CoreBrightness.framework/CoreBrightness", RTLD_LAZY)) {
            cls = NSClassFromString(@"CBBlueLightClient");
        }
    });
    return cls ? [[cls alloc] init] : nil;
}

bool readCurrentInputSource(QString *labelOut, QString *descOut)
{
    TISInputSourceRef current = TISCopyCurrentKeyboardInputSource();
    if (!current) return false;
    NSString *srcId = (__bridge NSString *)TISGetInputSourceProperty(current, kTISPropertyInputSourceID);
    NSString *name = (__bridge NSString *)TISGetInputSourceProperty(current, kTISPropertyLocalizedName);
    const QString qId = srcId ? QString::fromNSString(srcId) : QString();
    const QString qName = name ? QString::fromNSString(name) : QString();
    CFRelease(current);
    if (qId.isEmpty()) return false;
    const bool isAscii = qId.contains(QLatin1String("ABC"), Qt::CaseInsensitive) ||
                         qId.contains(QLatin1String("US"), Qt::CaseInsensitive) ||
                         qId.contains(QLatin1String("British"), Qt::CaseInsensitive);
    if (labelOut) *labelOut = isAscii ? QStringLiteral("EN") : QStringLiteral("双");
    if (descOut) *descOut = qName.isEmpty() ? (isAscii ? QStringLiteral("EN") : QStringLiteral("双")) : qName;
    return true;
}

struct LiveSensorsPack {
    QPointer<SystemStatusMonitor> monitor;
    QString lastImeLabel;
    QString lastImeDescription;
    std::shared_ptr<std::atomic<bool>> generation = std::make_shared<std::atomic<bool>>(true);
    void *notifToken = nullptr;
    id keyGlobalMonitor = nil;
    id keyLocalMonitor = nil;
    CFTimeInterval lastKeyNotifyTime = 0.0;
    std::atomic<bool> alive{true};
};

void dispatchKeyActivity(LiveSensorsPack *pack)
{
    if (!pack || !pack->alive.load() || !pack->monitor) return;
    const CFTimeInterval now = CACurrentMediaTime();
    if (now - pack->lastKeyNotifyTime < 0.03) return;
    pack->lastKeyNotifyTime = now;
    QPointer<SystemStatusMonitor> mon = pack->monitor;
    auto generation = pack->generation;
    QMetaObject::invokeMethod(mon, [mon, generation]() {
        if (generation->load() && mon) mon->notifyKeyboardActivity();
    }, Qt::QueuedConnection);
}

void onInputSourceChanged(CFNotificationCenterRef, void *observer, CFNotificationName,
                          const void *, CFDictionaryRef)
{
    auto *pack = static_cast<LiveSensorsPack *>(observer);
    if (!pack || !pack->alive.load() || !pack->monitor) return;
    QString label, desc;
    if (!readCurrentInputSource(&label, &desc)) return;
    if (label == pack->lastImeLabel && desc == pack->lastImeDescription) return;
    pack->lastImeLabel = label;
    pack->lastImeDescription = desc;
    QPointer<SystemStatusMonitor> mon = pack->monitor;
    auto generation = pack->generation;
    QMetaObject::invokeMethod(mon, [mon, generation, label, desc]() {
        if (generation->load() && mon) mon->handleMacInputSourceChanged(label, desc);
    }, Qt::QueuedConnection);
}

} // namespace

void populatePrivacyAndNightShift(SystemStatusSnapshot *out)
{
    if (!out) return;

    // HAL Process objects expose direction-specific activity (macOS 14.2+).
    // DeviceIsRunningSomewhere is device-wide and cannot prove input capture.
    out->micActive = false;
    out->micUsers.clear();
    if (@available(macOS 14.2, *)) {
        AudioObjectPropertyAddress listAddress{
            kAudioHardwarePropertyProcessObjectList, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
        };
        UInt32 bytes = 0;
        if (AudioObjectHasProperty(kAudioObjectSystemObject, &listAddress) &&
            AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &listAddress, 0, nullptr, &bytes) == noErr &&
            bytes > 0 && bytes <= 4096 * sizeof(AudioObjectID) && bytes % sizeof(AudioObjectID) == 0) {
            QVector<AudioObjectID> processes(bytes / sizeof(AudioObjectID));
            if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &listAddress, 0, nullptr, &bytes, processes.data()) == noErr) {
                processes.resize(bytes / sizeof(AudioObjectID));
                for (AudioObjectID process : processes) {
                    AudioObjectPropertyAddress activity{
                        kAudioProcessPropertyIsRunningInput, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
                    };
                    UInt32 active = 0, size = sizeof(active);
                    if (AudioObjectGetPropertyData(process, &activity, 0, nullptr, &size, &active) != noErr ||
                        size != sizeof(active) || !active) continue;
                    out->micActive = true;
                    AudioObjectPropertyAddress bundleAddress{
                        kAudioProcessPropertyBundleID, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
                    };
                    CFStringRef bundle = nullptr;
                    size = sizeof(bundle);
                    if (AudioObjectGetPropertyData(process, &bundleAddress, 0, nullptr, &size, &bundle) == noErr && bundle) {
                        if (CFGetTypeID(bundle) == CFStringGetTypeID()) {
                            const QString name = QString::fromNSString((__bridge NSString *)bundle);
                            if (!name.isEmpty() && !out->micUsers.contains(name)) out->micUsers.append(name);
                        }
                        CFRelease(bundle);
                    }
                }
            }
        }
    }

    // 2. Live Camera activity via CoreMediaIO
    bool camActive = false;
    QStringList camUsers;
    CMIOObjectPropertyAddress cmAddr{
        kCMIOHardwarePropertyDevices, kCMIOObjectPropertyScopeGlobal, kCMIOObjectPropertyElementMain
    };
    UInt32 cmSize = 0;
    if (CMIOObjectGetPropertyDataSize(kCMIOObjectSystemObject, &cmAddr, 0, nullptr, &cmSize) == noErr && cmSize > 0) {
        QVector<CMIODeviceID> cams(static_cast<int>(cmSize / sizeof(CMIODeviceID)));
        UInt32 used = 0;
        if (CMIOObjectGetPropertyData(kCMIOObjectSystemObject, &cmAddr, 0, nullptr, cmSize, &used, cams.data()) == noErr) {
            for (CMIODeviceID cam : cams) {
                CMIOObjectPropertyAddress runAddr{
                    kCMIODevicePropertyDeviceIsRunningSomewhere, kCMIOObjectPropertyScopeGlobal, kCMIOObjectPropertyElementMain
                };
                UInt32 running = 0, rUsed = 0;
                if (CMIOObjectGetPropertyData(cam, &runAddr, 0, nullptr, sizeof(running), &rUsed, &running) == noErr && running != 0) {
                    camActive = true;
                    camUsers.append(QStringLiteral("摄像头使用中"));
                    break;
                }
            }
        }
    }
    out->cameraActive = camActive;
    out->cameraUsers = camUsers;

    // 3. Native Night Shift state via CoreBrightness
    @autoreleasepool {
        id client = createBlueLightClient();
        SEL selGet = NSSelectorFromString(@"getBlueLightStatus:");
        if (client && [client respondsToSelector:selGet]) {
            CBBlueLightStatus st{};
            ((BOOL (*)(id, SEL, CBBlueLightStatus *))objc_msgSend)(client, selGet, &st);
            out->nightLightEnabled = (st.enabled != NO);
        }
        if (client) [client release];
    }
}

QString toggleNightLight()
{
    @autoreleasepool {
        id client = createBlueLightClient();
        SEL selGet = NSSelectorFromString(@"getBlueLightStatus:");
        SEL selSet = NSSelectorFromString(@"setEnabled:");
        if (client && [client respondsToSelector:selGet] && [client respondsToSelector:selSet]) {
            CBBlueLightStatus st{};
            ((BOOL (*)(id, SEL, CBBlueLightStatus *))objc_msgSend)(client, selGet, &st);
            const BOOL next = !st.enabled;
            ((BOOL (*)(id, SEL, BOOL))objc_msgSend)(client, selSet, next);
            [client release];
            return next ? QStringLiteral("✓ 夜览护眼已开启") : QStringLiteral("✓ 夜览护眼已关闭");
        }
        if (client) [client release];
    }
    openSystemSettings(QStringLiteral("display"));
    return QStringLiteral("✓ 已打开显示器与夜览设置");
}

void *startLiveWatchers(SystemStatusMonitor *monitor)
{
    if (!monitor) return nullptr;
    auto *pack = new LiveSensorsPack();
    pack->monitor = monitor;
    readCurrentInputSource(&pack->lastImeLabel, &pack->lastImeDescription);
    CFNotificationCenterAddObserver(
        CFNotificationCenterGetDistributedCenter(),
        pack,
        onInputSourceChanged,
        kTISNotifySelectedKeyboardInputSourceChanged,
        nullptr,
        CFNotificationSuspensionBehaviorDeliverImmediately);
    pack->notifToken = startNotificationWatchers(monitor);

    if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        @autoreleasepool {
            const NSEventMask keyMask = NSEventMaskKeyDown | NSEventMaskFlagsChanged;
            pack->keyGlobalMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:keyMask handler:^(NSEvent *) {
                dispatchKeyActivity(pack);
            }];
            pack->keyLocalMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:keyMask handler:^NSEvent *(NSEvent *ev) {
                dispatchKeyActivity(pack);
                return ev;
            }];
        }
    }
    return pack;
}

void stopLiveWatchers(void *raw)
{
    if (!raw) return;
    auto *pack = static_cast<LiveSensorsPack *>(raw);
    pack->alive.store(false);
    pack->generation->store(false);
    @autoreleasepool {
        if (pack->keyGlobalMonitor) {
            [NSEvent removeMonitor:pack->keyGlobalMonitor];
            pack->keyGlobalMonitor = nil;
        }
        if (pack->keyLocalMonitor) {
            [NSEvent removeMonitor:pack->keyLocalMonitor];
            pack->keyLocalMonitor = nil;
        }
    }
    CFNotificationCenterRemoveObserver(
        CFNotificationCenterGetDistributedCenter(),
        pack,
        kTISNotifySelectedKeyboardInputSourceChanged,
        nullptr);
    stopNotificationWatchers(pack->notifToken);
    pack->notifToken = nullptr;
    pack->monitor = nullptr;
    delete pack;
}

} // namespace SystemStatusMac

void SystemStatusMonitor::handleMacInputSourceChanged(const QString &label, const QString &description)
{
    SystemStatusSnapshot next = m_snapshot;
    next.inputPresent = !label.isEmpty();
    next.inputLabel = label;
    next.inputDescription = description;
    emitIfChanged(next);
    if (!label.isEmpty()) emit inputMethodActivity(label);
}
