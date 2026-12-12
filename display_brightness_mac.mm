#include "display_brightness.h"
#include "display_brightness_mac_helpers.h"
#include "uilanguage.h"

#include <QCoreApplication>
#include <QHash>
#include <QMetaObject>
#import <AppKit/AppKit.h>
#import <dispatch/dispatch.h>
#include <cmath>
#include <memory>

namespace {
using namespace MacDisplayBrightnessDetail;

struct Display {
    CGDirectDisplayID number = kCGNullDirectDisplay;
    QString id;
    Identity identity;
    bool primary = false, builtIn = false;
};

QString stableId(CGDirectDisplayID number)
{
    CfOwner uuid(CGDisplayCreateUUIDFromDisplayID(number));
    if (!uuid.get()) return {};
    CfOwner string(CFUUIDCreateString(kCFAllocatorDefault, static_cast<CFUUIDRef>(uuid.get())));
    if (!string.get()) return {};
    return QStringLiteral("mac:") + QString::fromCFString(static_cast<CFStringRef>(string.get())).toLower();
}

std::vector<Display> activeDisplays()
{
    uint32_t count = 0;
    if (CGGetActiveDisplayList(0, nullptr, &count) != kCGErrorSuccess || !count || count > 128) return {};
    std::vector<CGDirectDisplayID> numbers(count);
    if (CGGetActiveDisplayList(count, numbers.data(), &count) != kCGErrorSuccess || count > numbers.size())
        return {};
    std::vector<Display> result;
    for (uint32_t index = 0; index < count; ++index) {
        const auto number = numbers[index];
        result.push_back({number, stableId(number),
                          {CGDisplayVendorNumber(number), CGDisplayModelNumber(number), CGDisplaySerialNumber(number)},
                          number == CGMainDisplayID(), bool(CGDisplayIsBuiltin(number))});
    }
    return result;
}

bool uniqueId(const Display &display, const std::vector<Display> &displays)
{
    if (display.id.isEmpty()) return false;
    unsigned count = 0;
    for (const auto &other : displays) if (display.id == other.id) ++count;
    return count == 1;
}

bool stillConnected(const Display &display)
{
    return CGDisplayIsActive(display.number) && stableId(display.number) == display.id &&
        CGDisplayVendorNumber(display.number) == display.identity.vendor &&
        CGDisplayModelNumber(display.number) == display.identity.product &&
        CGDisplaySerialNumber(display.number) == display.identity.serial;
}

IoOwner indirectService(const Display &display, const std::vector<Display> &displays, const char *className)
{
    if (!display.identity.usable()) return IoOwner();
    unsigned matches = 0;
    for (const auto &other : displays) if (display.identity == other.identity) ++matches;
    if (matches != 1) return IoOwner();
    IoOwner found;
    for (auto &candidate : services(className)) {
        Identity identity;
        if (!serviceIdentity(candidate.get(), identity) || !(identity == display.identity)) continue;
        if (found.get()) return IoOwner(); // No enumeration-order selection.
        found = std::move(candidate);
    }
    return found;
}

bool ioMetadataMatches(io_service_t port, const Display &display)
{
    CfOwner info(IODisplayCreateInfoDictionary(port, kIODisplayMatchingInfo));
    if (!info.get() || CFGetTypeID(info.get()) != CFDictionaryGetTypeID()) return false;
    auto dictionary = static_cast<CFDictionaryRef>(info.get());
    const auto number = [dictionary](CFStringRef key, uint32_t &result) {
        auto property = CFDictionaryGetValue(dictionary, key);
        int64_t value = 0;
        if (!property || CFGetTypeID(property) != CFNumberGetTypeID() ||
            !CFNumberGetValue(static_cast<CFNumberRef>(property), kCFNumberSInt64Type, &value) ||
            value < 0 || uint64_t(value) > UINT32_MAX) return false;
        result = uint32_t(value);
        return true;
    };
    Identity identity;
    if (!number(CFSTR("DisplayVendorID"), identity.vendor) ||
        !number(CFSTR("DisplayProductID"), identity.product)) return false;
    // Missing serial metadata is allowed only for the exact CGDisplay-to-port
    // mapping, never for the indirect EDID path.
    if (!number(CFSTR("DisplaySerialNumber"), identity.serial) && display.identity.serial) return false;
    return identity == display.identity;
}

IoOwner ioDisplayService(Apis &api, const Display &display, const std::vector<Display> &displays)
{
    if (api.displayPort) {
        const io_service_t port = api.displayPort(display.number); // Borrowed reference.
        if (port) {
            uint64_t registryId = 0;
            bool unique = IORegistryEntryGetRegistryEntryID(port, &registryId) == KERN_SUCCESS &&
                          ioMetadataMatches(port, display);
            for (const auto &other : displays) {
                if (other.number == display.number) continue;
                const io_service_t otherPort = api.displayPort(other.number);
                uint64_t otherId = 0;
                if (otherPort && (IORegistryEntryGetRegistryEntryID(otherPort, &otherId) != KERN_SUCCESS ||
                                  otherId == registryId)) unique = false;
            }
            if (unique && IOObjectRetain(port) == KERN_SUCCESS) return IoOwner(port);
        }
    }
    return indirectService(display, displays, "IODisplayConnect");
}

struct AvProxy {
    IoOwner registry;
    CfOwner service;
    BaseEdid edid{};
    Identity identity;
};

bool sameModel(const Identity &a, const Identity &b)
{ return a.modelUsable() && a.vendor == b.vendor && a.product == b.product; }

bool compatibleIdentity(const Identity &a, const Identity &b)
{
    return sameModel(a, b) &&
        (!a.hasSerial() || !b.hasSerial() || a.serial == b.serial);
}

std::unique_ptr<AvProxy> avDisplayService(Apis &api, const Display &display,
                                         const std::vector<Display> &displays)
{
    std::vector<AvProxy> proxies;
    // AppleDisplay/AppleCLCD2 EDID may be a sibling of this proxy. Read the
    // addressed service itself; never infer a route from a registry subtree.
    for (auto &registry : services("DCPAVServiceProxy")) {
        if (!externalProxy(registry.get())) continue;
        CfOwner service(api.avCreate(kCFAllocatorDefault, registry.get()));
        BaseEdid edid{};
        Identity identity;
        // An unreadable External proxy could be a duplicate of our display.
        if (!readBaseEdid(api, service.get(), edid, identity)) return {};
        proxies.push_back({std::move(registry), std::move(service), edid, identity});
    }
    std::unique_ptr<AvProxy> found;
    for (auto &proxy : proxies) {
        if (!compatibleIdentity(proxy.identity, display.identity)) continue;
        unsigned displayMatches = 0, proxyMatches = 0;
        // If either serial is absent (including 0xffffffff), model identity
        // must be unique across both complete sets. Two present serials must
        // agree; an absent serial never resolves otherwise ambiguous models.
        const bool missingSerial = !proxy.identity.hasSerial() || !display.identity.hasSerial();
        for (const auto &other : displays) {
            if (other.builtIn) continue;
            if (missingSerial ? sameModel(proxy.identity, other.identity)
                              : compatibleIdentity(proxy.identity, other.identity)) ++displayMatches;
        }
        for (const auto &other : proxies)
            if (missingSerial ? sameModel(display.identity, other.identity)
                              : compatibleIdentity(display.identity, other.identity)) ++proxyMatches;
        if (displayMatches != 1 || proxyMatches != 1) continue;
        if (found) return {};
        // Do not move until all counts have been computed: moved services are
        // harmless, but keeping registry snapshots intact makes auditing clear.
        found = std::make_unique<AvProxy>(AvProxy{
            std::move(proxy.registry), std::move(proxy.service), proxy.edid, proxy.identity});
    }
    return found;
}

bool scalarPercent(float scalar, int &percent)
{
    if (!std::isfinite(scalar) || scalar < 0.0f || scalar > 1.0f) return false;
    percent = qRound(scalar * 100.0f);
    return true;
}

struct Reading {
    int percent = -1;
    QString backend = QStringLiteral("unsupported");
};

// Read before selecting a write path. Once a write is attempted it is never
// retried through another backend, because a failure may follow an applied write.
Reading accessDisplay(Apis &api, const Display &display, const std::vector<Display> &displays,
                      uint64_t generation, const int *target = nullptr)
{
    const auto valid = [&] { return api.topology.unchanged(generation) && stillConnected(display); };
    if (!uniqueId(display, displays) || !valid()) return {};
    int percent = -1;
    float scalar = 0.0f;
    const auto fresh = [](std::chrono::steady_clock::time_point start) {
        return std::chrono::steady_clock::now() - start <= std::chrono::milliseconds(250);
    };
    const auto nativeReadStarted = std::chrono::steady_clock::now();
    if (api.get && api.set && api.get(display.number, &scalar) == 0 && scalarPercent(scalar, percent)) {
        if (!valid()) return {};
        if (target) {
            if (!fresh(nativeReadStarted)) return {};
            if (api.set(display.number, float(*target) / 100.0f) != 0 ||
                api.get(display.number, &scalar) != 0 || !scalarPercent(scalar, percent) || !valid()) return {};
        }
        return {percent, QStringLiteral("displayservices")};
    }
    IoOwner service = ioDisplayService(api, display, displays);
    const auto ioReadStarted = std::chrono::steady_clock::now();
    if (service.get() && IODisplayGetFloatParameter(service.get(), 0, CFSTR(kIODisplayBrightnessKey), &scalar)
            == kIOReturnSuccess && scalarPercent(scalar, percent)) {
        if (!valid()) return {};
        if (target) {
            if (!fresh(ioReadStarted)) return {};
            if (IODisplaySetFloatParameter(service.get(), 0, CFSTR(kIODisplayBrightnessKey), float(*target) / 100.0f)
                    != kIOReturnSuccess ||
                IODisplayGetFloatParameter(service.get(), 0, CFSTR(kIODisplayBrightnessKey), &scalar)
                    != kIOReturnSuccess || !scalarPercent(scalar, percent) || !valid()) return {};
        }
        return {percent, QStringLiteral("iokit")};
    }
#if defined(__arm64__) || defined(__aarch64__)
    if (!display.builtIn && api.ensureAvApis()) {
        auto proxy = avDisplayService(api, display, displays);
        if (!proxy) return {};
        VcpBrightness value;
        if (!readVcp(api, proxy->service.get(), value) || !valid()) return {};
        if (target) {
            const auto raw = uint16_t((uint32_t(*target) * value.maximum + 50) / 100);
            // A per-display gate after the mandatory read prevents a long batch
            // from treating an old identity check as fresh. Bound the gate itself
            // because direct I2C can block while a display is being unplugged.
            const auto checked = std::chrono::steady_clock::now();
            BaseEdid current{};
            Identity identity;
            if (!valid() || !externalProxy(proxy->registry.get()) ||
                !readBaseEdid(api, proxy->service.get(), current, identity) || current != proxy->edid ||
                !(identity == proxy->identity) || !valid() || !fresh(checked)) return {};
            if (!writeVcp(api, proxy->service.get(), raw) ||
                !readVcp(api, proxy->service.get(), value) || !valid()) return {};
        }
        return {qRound(double(value.current) * 100.0 / value.maximum), QStringLiteral("ioav-ddc")};
    }
#endif
    return {};
}

struct Executor {
    dispatch_queue_t queue = dispatch_queue_create("FloatingBall.display-brightness", DISPATCH_QUEUE_SERIAL);
    std::unique_ptr<Apis> apis;
    ~Executor()
    {
#if !__has_feature(objc_arc)
        if (queue) dispatch_release(queue);
#endif
    }
    Apis &api()
    {
        if (!apis) apis = std::make_unique<Apis>();
        return *apis;
    }
};

class MacDisplayBrightnessBackend final : public DisplayBrightnessBackend {
public:
    void query(std::function<void(QList<DisplayBrightnessInfo>)> callback) override
    {
        if (!callback) return;
        const auto state = executor;
        // Cocoa screen metadata is looked up only on the main thread. No monitor
        // I/O or sleeps occur here; the serial queue owns all hardware access.
        dispatch_async(dispatch_get_main_queue(), ^{
            @autoreleasepool {
                if (!QCoreApplication::instance()) return;
                QHash<quint32, QString> names;
                for (NSScreen *screen in [NSScreen screens]) {
                    NSNumber *number = screen.deviceDescription[@"NSScreenNumber"];
                    if (number && screen.localizedName.length)
                        names.insert(number.unsignedIntValue, QString::fromNSString(screen.localizedName));
                }
                const QString fallback = UiLanguage::text("显示器 %1");
                dispatch_async(state->queue, ^{
                    @autoreleasepool {
                        auto &api = state->api();
                        const auto generation = api.topology.generation();
                        const auto displays = activeDisplays();
                        QList<DisplayBrightnessInfo> infos;
                        for (size_t index = 0; index < displays.size(); ++index) {
                            const auto &display = displays[index];
                            const Reading reading = accessDisplay(api, display, displays, generation);
                            DisplayBrightnessInfo info;
                            info.id = display.id;
                            info.name = names.value(display.number, fallback.arg(index + 1));
                            info.isPrimary = display.primary;
                            info.isBuiltIn = display.builtIn;
                            info.percent = reading.percent;
                            info.controllable = reading.percent >= 0;
                            info.backend = reading.backend;
                            infos.append(info);
                        }
                        if (api.topology.generation() != generation) infos.clear();
                        if (auto *app = QCoreApplication::instance())
                            QMetaObject::invokeMethod(app, [callback, infos] { callback(infos); }, Qt::QueuedConnection);
                    }
                });
            }
        });
    }

    void set(const QString &id, int percent) override
    {
        if (id.isEmpty()) return;
        const auto state = executor;
        const int target = qBound(0, percent, 100);
        dispatch_async(state->queue, ^{
            @autoreleasepool {
                // Resolve afresh on every mutation; never cache a display's port
                // or select a device by its position in an enumeration.
                auto &api = state->api();
                const auto generation = api.topology.generation();
                const auto displays = activeDisplays();
                for (const auto &display : displays) {
                    if (display.id != id) continue;
                    accessDisplay(api, display, displays, generation, &target);
                    break;
                }
            }
        });
    }
private:
    std::shared_ptr<Executor> executor = std::make_shared<Executor>();
};
} // namespace

DisplayBrightnessBackend &platformDisplayBrightnessBackend()
{
    static MacDisplayBrightnessBackend backend;
    return backend;
}
