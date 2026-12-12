// Pure fake-IO test: never constructs Apis/Topology or calls hardware APIs.
#include "../display_brightness_mac_helpers.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace MacDisplayBrightnessDetail;
namespace {
void require(bool ok, const char *expression, int line)
{
    if (ok) return;
    std::fprintf(stderr, "Line %d: %s\n", line, expression);
    std::exit(EXIT_FAILURE);
}
#define REQUIRE(expr) require((expr), #expr, __LINE__)

std::vector<uint8_t> written;
std::array<uint8_t, 11> reply{};
BaseEdid edid{};
bool failWrite = false, failRead = false;
unsigned delays = 0;
IOReturn fakeWrite(CFTypeRef, uint32_t chip, uint32_t offset, void *bytes, uint32_t count)
{
    REQUIRE(chip == 0x37 && offset == 0x51);
    auto *data = static_cast<uint8_t *>(bytes);
    written.assign(data, data + count);
    return failWrite ? kIOReturnError : kIOReturnSuccess;
}
IOReturn fakeRead(CFTypeRef, uint32_t chip, uint32_t offset, void *bytes, uint32_t count)
{
    REQUIRE(offset == 0);
    if (failRead) return kIOReturnError;
    if (chip == 0x37) {
        REQUIRE(count == reply.size());
        std::memcpy(bytes, reply.data(), count);
    } else {
        REQUIRE(chip == 0x50 && count == edid.size());
        std::memcpy(bytes, edid.data(), count);
    }
    return kIOReturnSuccess;
}
void noDelay(std::chrono::milliseconds) { ++delays; }
void response(uint16_t current = 42, uint16_t maximum = 100)
{
    reply = {0x6e, 0x88, 0x02, 0, 0x10, 0,
             uint8_t(maximum >> 8), uint8_t(maximum),
             uint8_t(current >> 8), uint8_t(current), 0};
    uint8_t checksum = 0x50;
    for (size_t i = 0; i + 1 < reply.size(); ++i) checksum ^= reply[i];
    reply.back() = checksum;
}
void baseEdid(uint32_t serial)
{
    edid = {};
    constexpr uint8_t header[]{0, 255, 255, 255, 255, 255, 255, 0};
    std::memcpy(edid.data(), header, sizeof(header));
    edid[8] = 0x10; edid[9] = 0xac; edid[10] = 0x34; edid[11] = 0x12;
    for (unsigned i = 0; i < 4; ++i) edid[12 + i] = uint8_t(serial >> (8 * i));
    edid[126] = 1; // A base-only read is valid even with advertised extensions.
    unsigned sum = 0;
    for (size_t i = 0; i + 1 < edid.size(); ++i) sum += edid[i];
    edid.back() = uint8_t(0 - sum);
}
}

int main()
{
    AvIo io;
    io.avRead = fakeRead; io.avWrite = fakeWrite; io.delay = noDelay;
    auto service = reinterpret_cast<CFTypeRef>(uintptr_t(1));
    VcpBrightness value;
    response();
    REQUIRE(readVcp(io, service, value));
    REQUIRE(written == std::vector<uint8_t>({0x82, 0x01, 0x10, 0xac}));
    REQUIRE(value.current == 42 && value.maximum == 100 && delays == 2);
    REQUIRE(writeVcp(io, service, 0x1234));
    REQUIRE(written == std::vector<uint8_t>({0x84, 0x03, 0x10, 0x12, 0x34, 0x8e}));
    failWrite = true;
    REQUIRE(!writeVcp(io, service, 10));
    REQUIRE(!readVcp(io, service, value));
    failWrite = false; failRead = true;
    REQUIRE(!readVcp(io, service, value));
    failRead = false;
    reply.back() ^= 1;
    REQUIRE(!readVcp(io, service, value));
    response(101, 100);
    REQUIRE(!readVcp(io, service, value));
    response(0, 0);
    REQUIRE(!readVcp(io, service, value));
    response(); reply[4] = 0x12;
    uint8_t checksum = 0x50;
    for (size_t i = 0; i + 1 < reply.size(); ++i) checksum ^= reply[i];
    reply.back() = checksum;
    REQUIRE(!readVcp(io, service, value));

    Identity identity;
    baseEdid(1234);
    BaseEdid received{};
    REQUIRE(readBaseEdid(io, service, received, identity));
    REQUIRE(received == edid && identity.serial == 1234);
    REQUIRE(!edidIdentity(edid.data(), edid.size(), identity)); // Missing extension.
    std::array<uint8_t, 256> full{};
    std::memcpy(full.data(), edid.data(), edid.size());
    REQUIRE(edidIdentity(full.data(), full.size(), identity));
    full[200] = 1;
    REQUIRE(!edidIdentity(full.data(), full.size(), identity));
    baseEdid(UINT32_MAX);
    REQUIRE(readBaseEdid(io, service, received, identity));
    REQUIRE(!identity.hasSerial() && identity.serial == 0);
    baseEdid(0);
    REQUIRE(readBaseEdid(io, service, received, identity) && !identity.hasSerial());
    edid[8] ^= 1;
    REQUIRE(!readBaseEdid(io, service, received, identity));
    return 0;
}
