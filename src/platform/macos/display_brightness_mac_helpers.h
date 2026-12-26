#pragma once

// Private implementation details; all functions below run on the hardware queue.
#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#include <IOKit/graphics/IOGraphicsTypes.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <dlfcn.h>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace MacDisplayBrightnessDetail {

class CfOwner {
public:
    explicit CfOwner(CFTypeRef value = nullptr) : value(value) {}
    ~CfOwner() { if (value) CFRelease(value); }
    CfOwner(const CfOwner &) = delete;
    CfOwner &operator=(const CfOwner &) = delete;
    CfOwner(CfOwner &&other) noexcept : value(std::exchange(other.value, nullptr)) {}
    CfOwner &operator=(CfOwner &&other) noexcept
    {
        if (this != &other) {
            if (value) CFRelease(value);
            value = std::exchange(other.value, nullptr);
        }
        return *this;
    }
    CFTypeRef get() const { return value; }
private:
    CFTypeRef value;
};

class IoOwner {
public:
    explicit IoOwner(io_object_t value = IO_OBJECT_NULL) : value(value) {}
    ~IoOwner() { if (value) IOObjectRelease(value); }
    IoOwner(const IoOwner &) = delete;
    IoOwner &operator=(const IoOwner &) = delete;
    IoOwner(IoOwner &&other) noexcept : value(std::exchange(other.value, IO_OBJECT_NULL)) {}
    IoOwner &operator=(IoOwner &&other) noexcept
    {
        if (this != &other) {
            if (value) IOObjectRelease(value);
            value = std::exchange(other.value, IO_OBJECT_NULL);
        }
        return *this;
    }
    io_object_t get() const { return value; }
private:
    io_object_t value;
};

class Library {
public:
    explicit Library(const char *path) : handle(dlopen(path, RTLD_LAZY | RTLD_LOCAL)) {}
    ~Library() { if (handle) dlclose(handle); }
    Library(const Library &) = delete;
    Library &operator=(const Library &) = delete;
    template<typename T> T symbol(const char *name) const
    { return handle ? reinterpret_cast<T>(dlsym(handle, name)) : nullptr; }
private:
    void *handle;
};

class Topology {
public:
    Topology() : registered(CGDisplayRegisterReconfigurationCallback(changed, this) == kCGErrorSuccess) {}
    ~Topology() { if (registered) CGDisplayRemoveReconfigurationCallback(changed, this); }
    Topology(const Topology &) = delete;
    Topology &operator=(const Topology &) = delete;
    uint64_t generation() const { return revision.load(); }
    bool unchanged(uint64_t version) const { return registered && generation() == version; }
private:
    static void changed(CGDirectDisplayID, CGDisplayChangeSummaryFlags, void *context)
    { static_cast<Topology *>(context)->revision.fetch_add(1); }
    std::atomic<uint64_t> revision{0};
    bool registered;
};

// This injection surface has no framework loading or display callbacks, so fake
// protocol tests can provide functions and a no-op delay without constructing Apis.
struct AvIo {
    using I2c = IOReturn (*)(CFTypeRef, uint32_t, uint32_t, void *, uint32_t);
    using Delay = void (*)(std::chrono::milliseconds);
    static void workerDelay(std::chrono::milliseconds duration) { std::this_thread::sleep_for(duration); }
    I2c avRead = nullptr, avWrite = nullptr;
    Delay delay = workerDelay;
};

struct Apis : AvIo {
    using Get = int (*)(CGDirectDisplayID, float *);
    using Set = int (*)(CGDirectDisplayID, float);
    using DisplayPort = io_service_t (*)(CGDirectDisplayID);
    using AvCreate = CFTypeRef (*)(CFAllocatorRef, io_service_t);
    Topology topology;
    Library displayServices{"/System/Library/PrivateFrameworks/DisplayServices.framework/DisplayServices"};
    Library ioKit{"/System/Library/Frameworks/IOKit.framework/IOKit"};
    std::unique_ptr<Library> coreDisplay;
    Get get = displayServices.symbol<Get>("DisplayServicesGetBrightness");
    Set set = displayServices.symbol<Set>("DisplayServicesSetBrightness");
    DisplayPort displayPort = reinterpret_cast<DisplayPort>(dlsym(RTLD_DEFAULT, "CGDisplayIOServicePort"));
    AvCreate avCreate = ioKit.symbol<AvCreate>("IOAVServiceCreateWithService");
    Apis()
    {
        avRead = ioKit.symbol<I2c>("IOAVServiceReadI2C");
        avWrite = ioKit.symbol<I2c>("IOAVServiceWriteI2C");
    }
    bool ensureAvApis()
    {
        if ((!avCreate || !avRead || !avWrite) && !coreDisplay) {
            coreDisplay = std::make_unique<Library>(
                "/System/Library/Frameworks/CoreDisplay.framework/CoreDisplay");
            if (!avCreate) avCreate = coreDisplay->symbol<AvCreate>("IOAVServiceCreateWithService");
            if (!avRead) avRead = coreDisplay->symbol<I2c>("IOAVServiceReadI2C");
            if (!avWrite) avWrite = coreDisplay->symbol<I2c>("IOAVServiceWriteI2C");
        }
        return avCreate && avRead && avWrite;
    }
};

struct Identity {
    uint32_t vendor = 0, product = 0, serial = 0;
    bool hasSerial() const { return serial && serial != UINT32_MAX; }
    bool modelUsable() const { return vendor && product; }
    bool usable() const { return modelUsable() && hasSerial(); }
    bool operator==(const Identity &other) const
    { return vendor == other.vendor && product == other.product && serial == other.serial; }
};

enum class EdidMode { FullRegistry, BaseOnly };

// Registry data remains extension-aware and serial-required. Direct IOAV reads
// explicitly select BaseOnly: byte 126 may advertise blocks not requested here.
inline bool edidIdentity(const UInt8 *bytes, size_t size, Identity &identity,
                         EdidMode mode = EdidMode::FullRegistry)
{
    if (!bytes || size < 128 || size > 4096 || size % 128) return false;
    constexpr std::array<UInt8, 8> header{0, 255, 255, 255, 255, 255, 255, 0};
    for (size_t i = 0; i < header.size(); ++i) if (bytes[i] != header[i]) return false;
    if (mode == EdidMode::BaseOnly ? size != 128 : size != (size_t(bytes[126]) + 1) * 128)
        return false;
    for (size_t offset = 0; offset < size; offset += 128) {
        unsigned sum = 0;
        for (size_t i = 0; i < 128; ++i) sum += bytes[offset + i];
        if (sum & 255) return false;
    }
    identity = {uint32_t(bytes[8]) << 8 | bytes[9],
                uint32_t(bytes[10]) | uint32_t(bytes[11]) << 8,
                uint32_t(bytes[12]) | uint32_t(bytes[13]) << 8 |
                    uint32_t(bytes[14]) << 16 | uint32_t(bytes[15]) << 24};
    if (!identity.hasSerial()) identity.serial = 0;
    return mode == EdidMode::BaseOnly ? identity.modelUsable() : identity.usable();
}

inline bool edidIdentity(CFTypeRef property, Identity &identity)
{
    if (!property || CFGetTypeID(property) != CFDataGetTypeID()) return false;
    auto data = static_cast<CFDataRef>(property);
    const CFIndex size = CFDataGetLength(data);
    return size >= 0 && edidIdentity(CFDataGetBytePtr(data), size_t(size), identity);
}

inline bool externalProxy(io_registry_entry_t entry)
{
    CfOwner location(IORegistryEntryCreateCFProperty(entry, CFSTR("Location"), kCFAllocatorDefault, 0));
    return location.get() && CFGetTypeID(location.get()) == CFStringGetTypeID() &&
        CFEqual(location.get(), CFSTR("External"));
}

using BaseEdid = std::array<uint8_t, 128>;
inline bool readBaseEdid(AvIo &io, CFTypeRef service, BaseEdid &bytes, Identity &identity)
{
    return service && io.avRead &&
        io.avRead(service, 0x50, 0x00, bytes.data(), uint32_t(bytes.size())) == kIOReturnSuccess &&
        edidIdentity(bytes.data(), bytes.size(), identity, EdidMode::BaseOnly);
}

inline bool nodeIdentity(io_registry_entry_t entry, Identity &identity, bool &found)
{
    for (CFStringRef key : {CFSTR("IODisplayEDID"), CFSTR("EDID")}) {
        CfOwner property(IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0));
        if (!property.get()) continue;
        Identity candidate;
        if (!edidIdentity(property.get(), candidate) || (found && !(candidate == identity))) return false;
        found = true;
        identity = candidate;
    }
    return true;
}

inline bool serviceIdentity(io_service_t service, Identity &identity)
{
    bool found = false;
    if (!nodeIdentity(service, identity, found)) return false;
    io_iterator_t raw = IO_OBJECT_NULL;
    const kern_return_t result = IORegistryEntryCreateIterator(
        service, kIOServicePlane, kIORegistryIterateRecursively, &raw);
    IoOwner iterator(raw);
    if (result != KERN_SUCCESS) return false;
    unsigned nodes = 0;
    while (io_object_t next = IOIteratorNext(iterator.get())) {
        IoOwner entry(next);
        if (++nodes > 128) return false;
        bool childFound = false;
        Identity child;
        if (!nodeIdentity(entry.get(), child, childFound)) return false;
        if (!childFound) continue;
        // Never search ancestors: their subtree can contain sibling displays.
        // Multiple EDID-bearing nodes are also ambiguous, even if bytes agree.
        if (found) return false;
        identity = child;
        found = true;
    }
    return found && IOIteratorIsValid(iterator.get());
}

inline std::vector<IoOwner> services(const char *className)
{
    std::vector<IoOwner> result;
    CFMutableDictionaryRef matching = IOServiceMatching(className);
    if (!matching) return result;
    io_iterator_t raw = IO_OBJECT_NULL;
    // IOServiceGetMatchingServices consumes the matching dictionary on all paths.
    const kern_return_t status = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &raw);
    IoOwner iterator(raw);
    if (status != KERN_SUCCESS) return result;
    while (io_object_t next = IOIteratorNext(iterator.get())) {
        result.emplace_back(next);
        if (result.size() > 128) { result.clear(); break; }
    }
    if (!IOIteratorIsValid(iterator.get())) result.clear();
    return result;
}

struct VcpBrightness { uint16_t current = 0, maximum = 0; };

inline bool readVcp(AvIo &api, CFTypeRef service, VcpBrightness &value)
{
    if (!service || !api.avRead || !api.avWrite) return false;
    // IOAV supplies the source/subaddress 0x51; do not include it in the payload.
    std::array<uint8_t, 4> request{0x82, 0x01, 0x10, 0};
    request[3] = 0x6e ^ 0x51 ^ request[0] ^ request[1] ^ request[2];
    if (api.avWrite(service, 0x37, 0x51, request.data(), uint32_t(request.size())) != kIOReturnSuccess)
        return false;
    // MCCS Get VCP requires a monitor processing interval. This is worker-only.
    if (api.delay) api.delay(std::chrono::milliseconds(40));
    std::array<uint8_t, 11> reply{};
    const auto status = api.avRead(service, 0x37, 0x00, reply.data(), uint32_t(reply.size()));
    if (api.delay) api.delay(std::chrono::milliseconds(10));
    if (status != kIOReturnSuccess) return false;
    uint8_t checksum = 0x50; // DDC reply checksum uses the virtual host address.
    for (uint8_t byte : reply) checksum ^= byte;
    // Successful Get VCP 0x10, continuous feature, eight-byte payload, full checksum.
    if (checksum || reply[0] != 0x6e || reply[1] != 0x88 || reply[2] != 0x02 ||
        reply[3] != 0 || reply[4] != 0x10 || reply[5] != 0) return false;
    value = {uint16_t(uint16_t(reply[8]) << 8 | reply[9]),
             uint16_t(uint16_t(reply[6]) << 8 | reply[7])};
    return value.maximum > 0 && value.current <= value.maximum;
}

inline bool writeVcp(AvIo &api, CFTypeRef service, uint16_t target)
{
    if (!service || !api.avWrite) return false;
    std::array<uint8_t, 6> packet{0x84, 0x03, 0x10,
                               uint8_t(target >> 8), uint8_t(target & 255), 0};
    uint8_t checksum = 0x6e ^ 0x51;
    for (size_t i = 0; i + 1 < packet.size(); ++i) checksum ^= packet[i];
    packet.back() = checksum;
    const auto status = api.avWrite(service, 0x37, 0x51, packet.data(), uint32_t(packet.size()));
    if (api.delay) api.delay(std::chrono::milliseconds(50));
    return status == kIOReturnSuccess;
}

} // namespace MacDisplayBrightnessDetail
