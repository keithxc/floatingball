#pragma once
#include <QString>
#include <QHash>
#include <QMetaType>
#include <CoreWLAN/CoreWLAN.h>

namespace SystemStatusMac::Private {
struct WifiIdentity {
    QString bssid;
    quint32 security = 0;
    int rssi = -1000;
    bool ambiguous = false;
    bool usable() const { return !ambiguous && !bssid.isEmpty() && security != 0; }
};
inline quint32 wifiSecurity(CWNetwork *network)
{
    quint32 mask = 0;
    for (int mode = 0; mode <= 15; ++mode)
        if ([network supportsSecurity:static_cast<CWSecurity>(mode)]) mask |= quint32(1) << mode;
    return mask;
}
inline void addWifiCandidate(WifiIdentity &choice, const QString &bssid, quint32 security, int rssi)
{
    if (choice.security && choice.security != security) choice.ambiguous = true;
    if (choice.bssid.isEmpty() || rssi > choice.rssi) {
        choice.bssid = bssid; choice.rssi = rssi;
    }
    if (!security) choice.ambiguous = true;
    choice.security = security;
}
// The external API accepts an SSID only. The caller retains this scan snapshot
// on the UI context so it is updated together with the list presented to the user.
struct WifiScan {
    QHash<QString, WifiIdentity> choices;
};
inline bool matchesWifi(const WifiIdentity &expected, const QString &bssid, quint32 security)
{
    return expected.usable() && expected.bssid == bssid && expected.security == security;
}
}

Q_DECLARE_METATYPE(SystemStatusMac::Private::WifiScan)
