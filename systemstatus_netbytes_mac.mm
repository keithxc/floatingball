#include "systemstatus.h"
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>

namespace SystemStatusMac {
bool readNetInterfaceBytes(const QString &iface, quint64 *rxBytes, quint64 *txBytes)
{
    if (iface.isEmpty()) return false;
    const QByteArray target = iface.toUtf8();
    struct ifaddrs *ifap = nullptr;
    if (getifaddrs(&ifap) != 0 || !ifap) return false;
    bool ok = false;
    for (struct ifaddrs *ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name || !ifa->ifa_addr || !ifa->ifa_data) continue;
        if (ifa->ifa_addr->sa_family != AF_LINK) continue;
        if (target != ifa->ifa_name) continue;
        const auto *data = reinterpret_cast<const struct if_data *>(ifa->ifa_data);
        if (rxBytes) *rxBytes = static_cast<quint64>(data->ifi_ibytes);
        if (txBytes) *txBytes = static_cast<quint64>(data->ifi_obytes);
        ok = true;
        break;
    }
    freeifaddrs(ifap);
    return ok;
}

} // namespace SystemStatusMac
