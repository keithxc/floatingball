#include "systemstatus_win_p.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <powrprof.h>
#include <shellapi.h>
#include <wlanapi.h>

#include <QProcess>
#include <QSet>
#include <algorithm>
#include <cstring>

namespace SystemStatusWin {
namespace {

static constexpr GUID kPowerSaverGuid = {
    0xa1841308, 0x3541, 0x4fab, {0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a}
};
static constexpr GUID kBalancedGuid = {
    0x381b4222, 0xf694, 0x41f0, {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e}
};
static constexpr GUID kHighPerfGuid = {
    0x8c5e7fda, 0xe8bf, 0x4a96, {0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c}
};

template<class T> T proc(HMODULE m, const char *name)
{
    return m ? reinterpret_cast<T>(GetProcAddress(m, name)) : nullptr;
}

struct WlanApi {
    HMODULE mod = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using OpenFn = DWORD (WINAPI *)(DWORD, PVOID, PDWORD, PHANDLE);
    using CloseFn = DWORD (WINAPI *)(HANDLE, PVOID);
    using EnumFn = DWORD (WINAPI *)(HANDLE, PVOID, PWLAN_INTERFACE_INFO_LIST *);
    using QueryFn = DWORD (WINAPI *)(HANDLE, const GUID *, WLAN_INTF_OPCODE, PVOID, PDWORD, PVOID *, PWLAN_OPCODE_VALUE_TYPE);
    using AvailFn = DWORD (WINAPI *)(HANDLE, const GUID *, DWORD, PVOID, PWLAN_AVAILABLE_NETWORK_LIST *);
    using ConnectFn = DWORD (WINAPI *)(HANDLE, const GUID *, const PWLAN_CONNECTION_PARAMETERS, PVOID);
    using SetIntfFn = DWORD (WINAPI *)(HANDLE, const GUID *, WLAN_INTF_OPCODE, DWORD, const PVOID, PVOID);
    using FreeFn = VOID (WINAPI *)(PVOID);
    OpenFn openHandle = proc<OpenFn>(mod, "WlanOpenHandle");
    CloseFn closeHandle = proc<CloseFn>(mod, "WlanCloseHandle");
    EnumFn enumInterfaces = proc<EnumFn>(mod, "WlanEnumInterfaces");
    QueryFn queryInterface = proc<QueryFn>(mod, "WlanQueryInterface");
    AvailFn getAvailable = proc<AvailFn>(mod, "WlanGetAvailableNetworkList");
    ConnectFn connect = proc<ConnectFn>(mod, "WlanConnect");
    SetIntfFn setInterface = proc<SetIntfFn>(mod, "WlanSetInterface");
    FreeFn freeMemory = proc<FreeFn>(mod, "WlanFreeMemory");
    bool ok() const { return openHandle && closeHandle && enumInterfaces && queryInterface && freeMemory; }
};

const WlanApi &wlanApi()
{
    static const WlanApi api;
    return api;
}

struct BtAddress { ULONGLONG ullLong; };
struct BtRadioParams { DWORD dwSize; };
struct BtSearchParams {
    DWORD dwSize;
    BOOL fReturnAuthenticated;
    BOOL fReturnRemembered;
    BOOL fReturnUnknown;
    BOOL fReturnConnected;
    BOOL fIssueInquiry;
    UCHAR cTimeoutMultiplier;
    HANDLE hRadio;
};
struct BtDeviceInfo {
    DWORD dwSize;
    BtAddress Address;
    ULONG ulClassofDevice;
    BOOL fConnected;
    BOOL fRemembered;
    BOOL fAuthenticated;
    SYSTEMTIME stLastSeen;
    SYSTEMTIME stLastUsed;
    WCHAR szName[248];
};

struct BtApi {
    HMODULE mod = LoadLibraryExW(L"bthprops.cpl", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using FindRadioFn = HANDLE (WINAPI *)(const BtRadioParams *, HANDLE *);
    using CloseRadioFindFn = BOOL (WINAPI *)(HANDLE);
    using FindDevFn = HANDLE (WINAPI *)(const BtSearchParams *, BtDeviceInfo *);
    using NextDevFn = BOOL (WINAPI *)(HANDLE, BtDeviceInfo *);
    using CloseDevFindFn = BOOL (WINAPI *)(HANDLE);
    FindRadioFn findFirstRadio = proc<FindRadioFn>(mod, "BluetoothFindFirstRadio");
    CloseRadioFindFn findRadioClose = proc<CloseRadioFindFn>(mod, "BluetoothFindRadioClose");
    FindDevFn findFirstDevice = proc<FindDevFn>(mod, "BluetoothFindFirstDevice");
    NextDevFn findNextDevice = proc<NextDevFn>(mod, "BluetoothFindNextDevice");
    CloseDevFindFn findDeviceClose = proc<CloseDevFindFn>(mod, "BluetoothFindDeviceClose");
};

const BtApi &btApi()
{
    static const BtApi api;
    return api;
}

bool openMsSettings(const wchar_t *uri)
{
    const HINSTANCE res = ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<std::intptr_t>(res) > 32;
}

bool hasActiveEthernet(QString *labelOut)
{
    MIB_IF_TABLE2 *table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR || !table) return false;
    bool found = false;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2 &row = table->Table[i];
        if (row.OperStatus != IfOperStatusUp) continue;
        if (row.InterfaceAndOperStatusFlags.FilterInterface || !row.InterfaceAndOperStatusFlags.HardwareInterface)
            continue;
        if (row.Type == IF_TYPE_ETHERNET_CSMACD || row.Type == IF_TYPE_IEEE80211) {
            if (row.Type == IF_TYPE_ETHERNET_CSMACD) {
                found = true;
                if (labelOut) *labelOut = QStringLiteral("有线网络");
                break;
            }
        }
    }
    FreeMibTable(table);
    return found;
}

} // namespace

void populateSnapshot(SystemStatusSnapshot *snap)
{
    if (!snap) return;

    // 1. Battery
    SYSTEM_POWER_STATUS pwr{};
    if (GetSystemPowerStatus(&pwr)) {
        const bool hasBat = (pwr.BatteryFlag != 128 && pwr.BatteryFlag != 255 && pwr.BatteryLifePercent <= 100);
        snap->batteryPresent = hasBat;
        if (hasBat) {
            snap->batteryPercent = int(pwr.BatteryLifePercent);
            snap->batteryPluggedIn = (pwr.ACLineStatus == 1);
        }
    }

    // 2. Power profile (Power Saver / Balanced / High Performance)
    GUID *activeScheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &activeScheme) == ERROR_SUCCESS && activeScheme) {
        if (IsEqualGUID(*activeScheme, kPowerSaverGuid))
            snap->powerProfile = QStringLiteral("power-saver");
        else if (IsEqualGUID(*activeScheme, kHighPerfGuid))
            snap->powerProfile = QStringLiteral("performance");
        else
            snap->powerProfile = QStringLiteral("balanced");
        LocalFree(activeScheme);
    }

    // 3. Active foreground input method layout (Chinese -> 中, else EN)
    HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const HKL hkl = GetKeyboardLayout(fgThread);
    if (hkl) {
        const WORD langId = PRIMARYLANGID(LOWORD(reinterpret_cast<std::uintptr_t>(hkl)));
        snap->inputPresent = true;
        if (langId == LANG_CHINESE) {
            snap->inputLabel = QStringLiteral("双");
            snap->inputDescription = QStringLiteral("中文输入法");
        } else {
            snap->inputLabel = QStringLiteral("EN");
            snap->inputDescription = QStringLiteral("English");
        }
    }

    // 4. Wi-Fi / Ethernet network status
    bool radioOn = false;
    QString iface;
    QList<WinWifiEntry> nets;
    bool wifiConnected = false;
    if (queryWifiNetworks(&radioOn, &iface, &nets)) {
        for (const auto &n : nets) {
            if (n.active) {
                wifiConnected = true;
                snap->networkConnected = true;
                snap->signalQuality = n.signal;
                snap->networkText = QStringLiteral("%1 (%2%)").arg(n.ssid).arg(n.signal);
                break;
            }
        }
    }
    if (!wifiConnected) {
        QString ethLabel;
        if (hasActiveEthernet(&ethLabel)) {
            snap->networkConnected = true;
            snap->signalQuality = 100;
            snap->networkText = ethLabel;
        } else {
            snap->networkConnected = false;
            snap->signalQuality = 0;
            snap->networkText = QStringLiteral("未联网");
        }
    }

    // 5. Bluetooth radio availability
    bool btOn = false;
    QList<WinBluetoothDevice> devs;
    if (queryBluetoothDevices(&btOn, &devs)) {
        snap->bluetoothAvailable = true;
        snap->bluetoothPowered = btOn;
    } else {
        snap->bluetoothAvailable = false;
        snap->bluetoothPowered = false;
    }
}

QString cyclePowerProfile(SystemStatusSnapshot *snap)
{
    GUID nextGuid = kBalancedGuid;
    QString nextKey = QStringLiteral("balanced");
    QString label = QStringLiteral("平衡模式");
    if (snap && snap->powerProfile == QLatin1String("power-saver")) {
        nextGuid = kBalancedGuid;
        nextKey = QStringLiteral("balanced");
        label = QStringLiteral("平衡模式");
    } else if (snap && snap->powerProfile == QLatin1String("balanced")) {
        nextGuid = kHighPerfGuid;
        nextKey = QStringLiteral("performance");
        label = QStringLiteral("性能模式");
    } else {
        nextGuid = kPowerSaverGuid;
        nextKey = QStringLiteral("power-saver");
        label = QStringLiteral("节能模式");
    }
    if (PowerSetActiveScheme(nullptr, &nextGuid) == ERROR_SUCCESS) {
        if (snap) snap->powerProfile = nextKey;
        return QStringLiteral("✓ 电源模式：%1").arg(label);
    }
    openMsSettings(L"ms-settings:powersleep");
    return QStringLiteral("已打开 Windows 电源设置");
}

bool lockScreen()
{
    return LockWorkStation() != FALSE;
}

bool openPowerMenu()
{
    return openMsSettings(L"ms-settings:powersleep");
}

bool openSettingsModule(const QString &moduleName)
{
    const QString m = moduleName.trimmed().toLower();
    if (m.contains(QLatin1String("display"))) return openMsSettings(L"ms-settings:display");
    if (m.contains(QLatin1String("wifi")) || m.contains(QLatin1String("network")))
        return openMsSettings(L"ms-settings:network-wifi");
    if (m.contains(QLatin1String("hotspot"))) return openMsSettings(L"ms-settings:network-mobilehotspot");
    if (m.contains(QLatin1String("bluetooth"))) return openMsSettings(L"ms-settings:bluetooth");
    if (m.contains(QLatin1String("notif"))) return openMsSettings(L"ms-settings:notifications");
    return openMsSettings(L"ms-settings:");
}

bool openAppLauncher()
{
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_LWIN;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = VK_LWIN; inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, inputs, sizeof(INPUT)) == 2;
}

bool openSearch()
{
    INPUT inputs[4]{};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_LWIN;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = 'S';
    inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = 'S'; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_LWIN; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(4, inputs, sizeof(INPUT)) == 4;
}

bool queryWifiNetworks(bool *radioEnabledOut, QString *ifaceNameOut, QList<WinWifiEntry> *entriesOut)
{
    if (radioEnabledOut) *radioEnabledOut = false;
    if (entriesOut) entriesOut->clear();
    const auto &api = wlanApi();
    if (!api.ok()) return false;

    DWORD negVer = 0;
    HANDLE client = nullptr;
    if (api.openHandle(2, nullptr, &negVer, &client) != ERROR_SUCCESS || !client) return false;

    PWLAN_INTERFACE_INFO_LIST list = nullptr;
    bool hasInterface = false;
    if (api.enumInterfaces(client, nullptr, &list) == ERROR_SUCCESS && list && list->dwNumberOfItems > 0) {
        hasInterface = true;
        const WLAN_INTERFACE_INFO &intf = list->InterfaceInfo[0];
        if (ifaceNameOut) *ifaceNameOut = QString::fromWCharArray(intf.strInterfaceDescription);

        // Radio state
        DWORD radioSz = 0;
        PWLAN_RADIO_STATE radioState = nullptr;
        bool radioOn = (intf.isState != wlan_interface_state_not_ready);
        if (api.queryInterface(client, &intf.InterfaceGuid, wlan_intf_opcode_radio_state, nullptr,
                               &radioSz, reinterpret_cast<PVOID *>(&radioState), nullptr) == ERROR_SUCCESS && radioState) {
            if (radioState->dwNumberOfPhys > 0) {
                radioOn = (radioState->PhyRadioState[0].dot11SoftwareRadioState == dot11_radio_state_on &&
                           radioState->PhyRadioState[0].dot11HardwareRadioState == dot11_radio_state_on);
            }
            api.freeMemory(radioState);
        }
        if (radioEnabledOut) *radioEnabledOut = radioOn;

        // Connected network
        QString activeSsid;
        DWORD connSz = 0;
        PWLAN_CONNECTION_ATTRIBUTES conn = nullptr;
        if (api.queryInterface(client, &intf.InterfaceGuid, wlan_intf_opcode_current_connection, nullptr,
                               &connSz, reinterpret_cast<PVOID *>(&conn), nullptr) == ERROR_SUCCESS && conn) {
            if (conn->isState == wlan_interface_state_connected && conn->wlanAssociationAttributes.dot11Ssid.uSSIDLength > 0) {
                activeSsid = QString::fromUtf8(
                    reinterpret_cast<const char *>(conn->wlanAssociationAttributes.dot11Ssid.ucSSID),
                    int(conn->wlanAssociationAttributes.dot11Ssid.uSSIDLength));
            }
            api.freeMemory(conn);
        }

        // Available networks
        if (radioOn && api.getAvailable && entriesOut) {
            PWLAN_AVAILABLE_NETWORK_LIST avail = nullptr;
            if (api.getAvailable(client, &intf.InterfaceGuid, 0, nullptr, &avail) == ERROR_SUCCESS && avail) {
                QSet<QString> seen;
                for (DWORD i = 0; i < avail->dwNumberOfItems; ++i) {
                    const WLAN_AVAILABLE_NETWORK &net = avail->Network[i];
                    if (net.dot11Ssid.uSSIDLength == 0) continue;
                    const QString ssid = QString::fromUtf8(
                        reinterpret_cast<const char *>(net.dot11Ssid.ucSSID),
                        int(net.dot11Ssid.uSSIDLength));
                    if (ssid.isEmpty() || seen.contains(ssid)) continue;
                    seen.insert(ssid);
                    WinWifiEntry e;
                    e.ssid = ssid;
                    e.signal = int(net.wlanSignalQuality);
                    e.active = (!activeSsid.isEmpty() && ssid == activeSsid) ||
                               ((net.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0);
                    e.saved = ((net.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) != 0);
                    e.security = net.bSecurityEnabled ? QStringLiteral("WPA2/WPA3") : QStringLiteral("--");
                    entriesOut->append(e);
                }
                api.freeMemory(avail);
            }
        }
        api.freeMemory(list);
    }
    api.closeHandle(client, nullptr);
    return hasInterface;
}

QString toggleWifiRadio()
{
    const auto &api = wlanApi();
    if (!api.ok() || !api.setInterface) {
        openMsSettings(L"ms-settings:network-wifi");
        return QStringLiteral("已打开 Wi-Fi 设置");
    }
    DWORD negVer = 0;
    HANDLE client = nullptr;
    if (api.openHandle(2, nullptr, &negVer, &client) != ERROR_SUCCESS || !client) {
        openMsSettings(L"ms-settings:network-wifi");
        return QStringLiteral("已打开 Wi-Fi 设置");
    }
    PWLAN_INTERFACE_INFO_LIST list = nullptr;
    QString result;
    if (api.enumInterfaces(client, nullptr, &list) == ERROR_SUCCESS && list && list->dwNumberOfItems > 0) {
        const GUID guid = list->InterfaceInfo[0].InterfaceGuid;
        DWORD radioSz = 0;
        PWLAN_RADIO_STATE rs = nullptr;
        bool currentlyOn = true;
        if (api.queryInterface(client, &guid, wlan_intf_opcode_radio_state, nullptr,
                               &radioSz, reinterpret_cast<PVOID *>(&rs), nullptr) == ERROR_SUCCESS && rs) {
            if (rs->dwNumberOfPhys > 0)
                currentlyOn = (rs->PhyRadioState[0].dot11SoftwareRadioState == dot11_radio_state_on);
            api.freeMemory(rs);
        }
        WLAN_PHY_RADIO_STATE target{};
        target.dwPhyIndex = 0;
        target.dot11SoftwareRadioState = currentlyOn ? dot11_radio_state_off : dot11_radio_state_on;
        const DWORD rc = api.setInterface(client, &guid, wlan_intf_opcode_radio_state, sizeof(target), &target, nullptr);
        if (rc == ERROR_SUCCESS) {
            result = currentlyOn ? QStringLiteral("✓ 已关闭 Wi-Fi") : QStringLiteral("✓ 正在开启 Wi-Fi");
        } else {
            openMsSettings(L"ms-settings:network-wifi");
            result = QStringLiteral("已打开 Windows Wi-Fi 设置");
        }
        api.freeMemory(list);
    } else {
        openMsSettings(L"ms-settings:network-wifi");
        result = QStringLiteral("未检测到无线网卡");
    }
    api.closeHandle(client, nullptr);
    return result;
}

bool connectWifiNetwork(const QString &ssid, QString *messageOut)
{
    const auto &api = wlanApi();
    if (!api.ok() || !api.connect || ssid.isEmpty()) return false;
    DWORD negVer = 0;
    HANDLE client = nullptr;
    if (api.openHandle(2, nullptr, &negVer, &client) != ERROR_SUCCESS || !client) return false;
    PWLAN_INTERFACE_INFO_LIST list = nullptr;
    bool ok = false;
    if (api.enumInterfaces(client, nullptr, &list) == ERROR_SUCCESS && list && list->dwNumberOfItems > 0) {
        const std::wstring profile = ssid.toStdWString();
        WLAN_CONNECTION_PARAMETERS params{};
        params.wlanConnectionMode = wlan_connection_mode_profile;
        params.strProfile = profile.c_str();
        params.dot11BssType = dot11_BSS_type_any;
        ok = (api.connect(client, &list->InterfaceInfo[0].InterfaceGuid, &params, nullptr) == ERROR_SUCCESS);
        api.freeMemory(list);
    }
    api.closeHandle(client, nullptr);
    if (messageOut) {
        *messageOut = ok ? QStringLiteral("✓ 正在连接 %1").arg(ssid) : QStringLiteral("请在系统 Wi-Fi 设置中输入密码");
    }
    return ok;
}

bool readNetInterfaceBytes(quint64 *rxOut, quint64 *txOut)
{
    MIB_IF_TABLE2 *table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR || !table) return false;
    quint64 rx = 0, tx = 0;
    bool any = false;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2 &row = table->Table[i];
        if (row.OperStatus != IfOperStatusUp) continue;
        if (row.InterfaceAndOperStatusFlags.FilterInterface || !row.InterfaceAndOperStatusFlags.HardwareInterface)
            continue;
        if (row.Type == IF_TYPE_ETHERNET_CSMACD || row.Type == IF_TYPE_IEEE80211) {
            rx += row.InOctets;
            tx += row.OutOctets;
            any = true;
        }
    }
    FreeMibTable(table);
    if (!any) return false;
    if (rxOut) *rxOut = rx;
    if (txOut) *txOut = tx;
    return true;
}

bool queryBluetoothDevices(bool *poweredOut, QList<WinBluetoothDevice> *devicesOut)
{
    if (poweredOut) *poweredOut = false;
    if (devicesOut) devicesOut->clear();
    const auto &api = btApi();
    if (!api.findFirstRadio || !api.findRadioClose) return false;

    BtRadioParams rp{sizeof(BtRadioParams)};
    HANDLE hRadio = nullptr;
    HANDLE hFindRadio = api.findFirstRadio(&rp, &hRadio);
    if (!hFindRadio) return false;
    if (poweredOut) *poweredOut = true;

    if (api.findFirstDevice && api.findNextDevice && api.findDeviceClose && devicesOut) {
        BtSearchParams sp{};
        sp.dwSize = sizeof(sp);
        sp.fReturnAuthenticated = TRUE;
        sp.fReturnRemembered = TRUE;
        sp.fReturnConnected = TRUE;
        sp.hRadio = hRadio;
        BtDeviceInfo di{};
        di.dwSize = sizeof(di);
        HANDLE hDev = api.findFirstDevice(&sp, &di);
        if (hDev) {
            do {
                WinBluetoothDevice dev;
                dev.name = QString::fromWCharArray(di.szName).trimmed();
                dev.address = QStringLiteral("%1").arg(di.Address.ullLong, 12, 16, QLatin1Char('0')).toUpper();
                dev.connected = (di.fConnected != FALSE);
                if (!dev.name.isEmpty()) devicesOut->append(dev);
            } while (api.findNextDevice(hDev, &di));
            api.findDeviceClose(hDev);
        }
    }
    if (hRadio) CloseHandle(hRadio);
    api.findRadioClose(hFindRadio);
    return true;
}

QString toggleBluetooth()
{
    openMsSettings(L"ms-settings:bluetooth");
    return QStringLiteral("已打开 Windows 蓝牙设置");
}

QString toggleDoNotDisturb()
{
    openMsSettings(L"ms-settings:notifications");
    return QStringLiteral("已打开 Windows 勿扰/通知设置");
}

QString toggleNightLight()
{
    openMsSettings(L"ms-settings:nightlight");
    return QStringLiteral("已打开 Windows 夜间模式设置");
}

} // namespace SystemStatusWin
#endif
