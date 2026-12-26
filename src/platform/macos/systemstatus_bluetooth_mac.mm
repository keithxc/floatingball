#include "systemstatus.h"
#include "systemstatus_mac_delivery_p.h"
#import <IOBluetooth/IOBluetooth.h>
#include <algorithm>

namespace SystemStatusMac {
bool bluetoothPoweredNow();
namespace {
QString iconTypeForBluetoothDevice(IOBluetoothDevice *dev)
{
    if (!dev) return {};
    const BluetoothDeviceClassMajor major = dev.deviceClassMajor;
    const BluetoothDeviceClassMinor minor = dev.deviceClassMinor;
    if (major == kBluetoothDeviceClassMajorAudio) {
        if (minor == kBluetoothDeviceClassMinorAudioLoudspeaker ||
            minor == kBluetoothDeviceClassMinorAudioPortable)
            return QStringLiteral("audio-speakers");
        return QStringLiteral("audio-headset");
    }
    if (major == kBluetoothDeviceClassMajorPeripheral) {
        if (minor & kBluetoothDeviceClassMinorPeripheral1Keyboard)
            return QStringLiteral("input-keyboard");
        if (minor & kBluetoothDeviceClassMinorPeripheral1Pointing)
            return QStringLiteral("input-mouse");
        if (minor == kBluetoothDeviceClassMinorPeripheral2Gamepad ||
            minor == kBluetoothDeviceClassMinorPeripheral2Joystick)
            return QStringLiteral("input-gaming");
    }
    if (major == kBluetoothDeviceClassMajorPhone) return QStringLiteral("phone");
    return {};
}

}
void queryBluetoothAsync(QObject *context,
                         std::function<void(bool powered, const QList<MacBluetoothDevice> &)> cb)
{
    if (!cb) return;
    auto delivery = std::make_shared<Private::Delivery>(context);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        bool powered = false;
        QList<MacBluetoothDevice> list;
        @autoreleasepool {
            powered = bluetoothPoweredNow();
            NSArray *paired = [IOBluetoothDevice pairedDevices];
            for (id obj in paired) {
                if (![obj isKindOfClass:[IOBluetoothDevice class]]) continue;
                IOBluetoothDevice *dev = (IOBluetoothDevice *)obj;
                MacBluetoothDevice d;
                d.address = dev.addressString ? QString::fromNSString(dev.addressString) : QString();
                d.name = dev.name ? QString::fromNSString(dev.name) : d.address;
                if (d.name.isEmpty()) continue;
                d.connected = dev.isConnected;
                d.iconType = iconTypeForBluetoothDevice(dev);
                list.append(d);
            }
            std::sort(list.begin(), list.end(), [](const MacBluetoothDevice &a, const MacBluetoothDevice &b) {
                if (a.connected != b.connected) return a.connected;
                return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
            });
        }
        delivery->post([cb, powered, list](QObject *) { cb(powered, list); });
    });
}

void toggleBluetoothDeviceAsync(QObject *context, const QString &address, bool currentlyConnected,
                                std::function<void(bool ok, const QString &msg)> cb)
{
    const QString addressValue = address;
    auto delivery = std::make_shared<Private::Delivery>(context);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        bool ok = false;
        QString msg;
        @autoreleasepool {
            IOBluetoothDevice *dev = [IOBluetoothDevice deviceWithAddressString:addressValue.toNSString()];
            if (!dev) {
                msg = QStringLiteral("未找到该蓝牙设备");
            } else {
                const QString name = dev.name ? QString::fromNSString(dev.name) : addressValue;
                if (currentlyConnected) {
                    ok = ([dev closeConnection] == kIOReturnSuccess);
                    msg = ok ? QStringLiteral("✓ 已断开 %1").arg(name) : QStringLiteral("断开 %1 失败").arg(name);
                } else {
                    ok = ([dev openConnection:nil withPageTimeout:5000 authenticationRequired:NO] == kIOReturnSuccess);
                    msg = ok ? QStringLiteral("✓ 已连接 %1").arg(name)
                             : QStringLiteral("连接 %1 未完成（设备可能未开机/未在附近）").arg(name);
                }
            }
        }
        if (cb) delivery->post([cb, ok, msg](QObject *) { cb(ok, msg); });
    });
}


} // namespace SystemStatusMac
