#include "nmcliactions_p.h"

#ifdef Q_OS_LINUX
#include <QFile>
#include <sys/mman.h>
#include <unistd.h>

bool NmcliActions::setPasswordInput(QProcess *process, const QString &password, bool wep)
{
    // passwd-file is line-oriented. A second record and embedded NUL are invalid.
    if (password.isEmpty() || password.contains(QLatin1Char('\n')) ||
        password.contains(QLatin1Char('\r')) || password.contains(QChar::Null))
        return false;
    const int fd = memfd_create("floatingball-nmcli", MFD_CLOEXEC);
    if (fd < 0) return false;
    auto *file = new QFile(process);
    if (!file->open(fd, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        delete file;
        return false;
    }
    QByteArray record = wep ? "802-11-wireless-security.wep-key0:" : "802-11-wireless-security.psk:";
    record += password.toUtf8();
    record += '\n';
    if (file->write(record) != record.size() || !file->flush())
        return false;
    process->setStandardInputFile(QStringLiteral("/proc/self/fd/%1").arg(fd));
    return true;
}

QString NmcliActions::keyManagement(const QString &security)
{
    if (security.contains(QLatin1String("802.1X"), Qt::CaseInsensitive) ||
        security.contains(QLatin1String("EAP"), Qt::CaseInsensitive))
        return {};
    if (security.contains(QLatin1String("WPA2")) || security.contains(QLatin1String("WPA1")))
        return QStringLiteral("wpa-psk"); // includes WPA2/WPA3 transition networks
    if (security.contains(QLatin1String("WPA3")))
        return QStringLiteral("sae");
    if (security.contains(QLatin1String("WEP")))
        return QStringLiteral("none");
    return {};
}

QString NmcliActions::wifiConnectScript()
{
    return QStringLiteral(R"SH(
set -e
if [ "$FB_WIFI_STOP_HS" = 1 ]; then
    nmcli connection down FloatingBall-Hotspot >/dev/null 2>&1 || true
fi
if [ -n "$FB_WIFI_UUID" ]; then
    if [ "$FB_WIFI_PASSWORD_INPUT" = 1 ]; then
        exec nmcli -w 15 connection up uuid "$FB_WIFI_UUID" passwd-file /proc/self/fd/0
    fi
    exec nmcli -w 15 connection up uuid "$FB_WIFI_UUID"
fi
if [ "$FB_WIFI_PASSWORD_INPUT" != 1 ]; then
    exec nmcli -w 15 device wifi connect "$FB_WIFI_SSID"
fi

# Only retain a new profile once this connection has actually succeeded.
nmcli connection add type wifi con-name "$FB_WIFI_SSID" ssid "$FB_WIFI_SSID" \
    connection.uuid "$FB_WIFI_NEW_UUID" autoconnect no save no wifi-sec.key-mgmt "$FB_WIFI_KEY_MGMT" >/dev/null
if nmcli -w 15 connection up uuid "$FB_WIFI_NEW_UUID" passwd-file /proc/self/fd/0; then
    nmcli connection modify uuid "$FB_WIFI_NEW_UUID" connection.autoconnect yes
else
    status=$?
    nmcli connection delete uuid "$FB_WIFI_NEW_UUID" >/dev/null 2>&1 || true
    exit "$status"
fi
)SH");
}

QString NmcliActions::hotspotStartScript()
{
    return QStringLiteral(R"SH(
set -e
if [ "$(nmcli radio wifi 2>/dev/null)" != "enabled" ]; then
    nmcli radio wifi on
    for attempt in 1 2 3 4 5 6 7 8; do
        state=$(nmcli -t -f TYPE,STATE device status | awk -F: '$1=="wifi"{print $2; exit}')
        [ -n "$state" ] && [ "$state" != "unavailable" ] && break
        sleep 0.4
    done
fi
device=$(nmcli -t -f DEVICE,TYPE device status | awk -F: '$2=="wifi"{print $1; exit}')
if [ -z "$device" ]; then
    echo '未找到可用 Wi-Fi 网卡' >&2
    exit 2
fi
echo "FB_HS_DEV=$device"
previous=$(nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status |
           awk -F: '$2=="wifi" && $3=="connected"{print $4; exit}')
if [ -n "$previous" ] && [ "$previous" != "$FB_HS_CON" ]; then
    nmcli connection down "$previous" >/dev/null 2>&1 || true
fi

create_ap() {
    band=$1
    nmcli connection down "$FB_HS_CON" >/dev/null 2>&1 || true
    nmcli connection delete "$FB_HS_CON" >/dev/null 2>&1 || true
    if [ "$FB_HS_SEC" = "sae" ]; then
        set -- wifi-sec.pmf 3
    else
        set --
    fi
    nmcli connection add type wifi ifname "$device" con-name "$FB_HS_CON" autoconnect no \
        ssid "$FB_HS_SSID" 802-11-wireless.mode ap 802-11-wireless.band "$band" \
        ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method ignore \
        wifi-sec.key-mgmt "$FB_HS_SEC" wifi-sec.proto rsn wifi-sec.pairwise ccmp wifi-sec.group ccmp "$@" >/dev/null
}

if [ "$FB_HS_SKIP_5G" = 1 ]; then
    create_ap bg
    nmcli -w 15 connection up "$FB_HS_CON" passwd-file /proc/self/fd/0 >/dev/null
    echo FB_BAND_24G
else
    create_ap a
    if nmcli -w 6 connection up "$FB_HS_CON" passwd-file /proc/self/fd/0 >/dev/null 2>&1; then
        echo FB_BAND_5G
    else
        create_ap bg
        nmcli -w 15 connection up "$FB_HS_CON" passwd-file /proc/self/fd/0 >/dev/null
        echo FB_BAND_24G_FALLBACK
    fi
fi
)SH");
}
#endif
