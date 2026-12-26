#pragma once

#include "systemstatus.h"
#include <QList>
#include <QString>

#ifdef Q_OS_WIN
namespace SystemStatusWin {

struct WinWifiEntry {
    QString ssid;
    QString security;
    int signal = 0;
    bool active = false;
    bool saved = false;
};

struct WinBluetoothDevice {
    QString address;
    QString name;
    bool connected = false;
};

void populateSnapshot(SystemStatusSnapshot *snap);
QString cyclePowerProfile(SystemStatusSnapshot *snap);
bool lockScreen();
bool openPowerMenu();
bool openSettingsModule(const QString &moduleName);
bool openAppLauncher();
bool openSearch();

bool queryWifiNetworks(bool *radioEnabledOut, QString *ifaceNameOut, QList<WinWifiEntry> *entriesOut);
QString toggleWifiRadio();
bool connectWifiNetwork(const QString &ssid, QString *messageOut);
bool readNetInterfaceBytes(quint64 *rxOut, quint64 *txOut);

bool queryBluetoothDevices(bool *poweredOut, QList<WinBluetoothDevice> *devicesOut);
QString toggleBluetooth();
QString toggleDoNotDisturb();
QString toggleNightLight();

} // namespace SystemStatusWin
#endif
