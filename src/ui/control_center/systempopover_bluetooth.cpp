#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"
#include "touchscroll.h"
#ifdef Q_OS_WIN
#include "systemstatus_win_p.h"
#endif
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

using namespace SystemPopoverUi;

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QProcess>
#include <QStandardPaths>
#endif

namespace {
QString btDeviceEmoji(const QString &iconType, const QString &name)
{
    const QString lo = (iconType + QLatin1Char(' ') + name).toLower();
    if (lo.contains(QLatin1String("mouse"))) return QStringLiteral("🖱");
    if (lo.contains(QLatin1String("keyboard"))) return QStringLiteral("⌨");
    if (lo.contains(QLatin1String("audio")) || lo.contains(QLatin1String("headset")) ||
        lo.contains(QLatin1String("headphone")))
        return QStringLiteral("🎧");
    if (lo.contains(QLatin1String("gaming")) || lo.contains(QLatin1String("xbox")) ||
        lo.contains(QLatin1String("gamepad")))
        return QStringLiteral("🎮");
    if (lo.contains(QLatin1String("phone"))) return QStringLiteral("📱");
    return QStringLiteral("ᛒ");
}
} // namespace

QWidget *SystemPopover::buildBluetoothPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    v->addWidget(makeIosSwitchCard(page, UiLanguage::text("蓝牙"), &m_btToggle, QColor("#3b82f6")));
    m_btToggle->onToggled = [this] { toggleBluetoothPower(); };

    m_btSummaryLbl = new QLabel(UiLanguage::text("正在读取蓝牙设备…"), page);
    m_btSummaryLbl->setObjectName(QStringLiteral("ccSub"));
    m_btSummaryLbl->setWordWrap(true);
    v->addWidget(m_btSummaryLbl);

    auto *scroll = makeTouchScrollArea(page, &m_btListLayout);
    if (auto *ts = TouchScrollController::install(scroll)) {
        ts->onHorizontalSwipe = [this](int d) { if (d < 0) showPage(PageHome); };
    }
    v->addWidget(scroll, 1);
    return page;
}

void SystemPopover::refreshBluetooth()
{
#ifdef Q_OS_LINUX
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    auto system = QDBusConnection::systemBus();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.bluez"), QStringLiteral("/"),
        QStringLiteral("org.freedesktop.DBus.ObjectManager"),
        QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(system.asyncCall(msg, 1200), this);
    QPointer<SystemPopover> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (!self) return;
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty() ||
            !reply.arguments().first().canConvert<QDBusArgument>()) {
            setStatusText(self->m_btSummaryLbl, UiLanguage::text("无法读取 BlueZ 蓝牙状态"));
            return;
        }

        bool adapterPowered = false;
        QList<BluetoothDevice> devices;

        const QDBusArgument root = reply.arguments().first().value<QDBusArgument>();
        root.beginMap();
        while (!root.atEnd()) {
            QDBusObjectPath objPath;
            root.beginMapEntry();
            root >> objPath;

            bool isPaired = false;
            BluetoothDevice dev;
            bool hasDevice = false;

            root.beginMap();
            while (!root.atEnd()) {
                QString iface;
                QVariantMap props;
                root.beginMapEntry();
                root >> iface >> props;
                root.endMapEntry();

                if (iface == QLatin1String("org.bluez.Adapter1")) {
                    if (props.value(QStringLiteral("Powered")).toBool())
                        adapterPowered = true;
                } else if (iface == QLatin1String("org.bluez.Device1")) {
                    hasDevice = true;
                    isPaired = props.value(QStringLiteral("Paired")).toBool();
                    dev.address = props.value(QStringLiteral("Address")).toString();
                    dev.name = props.value(QStringLiteral("Alias")).toString();
                    if (dev.name.isEmpty()) dev.name = props.value(QStringLiteral("Name")).toString();
                    if (dev.name.isEmpty()) dev.name = dev.address;
                    dev.iconType = props.value(QStringLiteral("Icon")).toString();
                    dev.connected = props.value(QStringLiteral("Connected")).toBool();
                } else if (iface == QLatin1String("org.bluez.Battery1")) {
                    if (props.contains(QStringLiteral("Percentage")))
                        dev.batteryPercent = props.value(QStringLiteral("Percentage")).toInt();
                }
            }
            root.endMap();
            root.endMapEntry();

            if (hasDevice && isPaired && !dev.address.isEmpty()) {
                devices.append(dev);
            }
        }
        root.endMap();

        std::sort(devices.begin(), devices.end(), [](const BluetoothDevice &a, const BluetoothDevice &b) {
            if (a.connected != b.connected) return a.connected;
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
        self->rebuildBluetoothList(adapterPowered, devices);
    });
#elif defined(Q_OS_MACOS)
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    QPointer<SystemPopover> self(this);
    SystemStatusMac::queryBluetoothAsync(
        this, [self](bool powered, const QList<SystemStatusMac::MacBluetoothDevice> &macDevs) {
            if (!self) return;
            QList<BluetoothDevice> list;
            list.reserve(macDevs.size());
            for (const auto &d : macDevs) {
                BluetoothDevice bd;
                bd.address = d.address;
                bd.name = d.name;
                bd.iconType = d.iconType;
                bd.connected = d.connected;
                bd.batteryPercent = d.batteryPercent;
                list.append(bd);
            }
            self->rebuildBluetoothList(powered, list);
        });
#elif defined(Q_OS_WIN)
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    bool powered = false;
    QList<SystemStatusWin::WinBluetoothDevice> raw;
    SystemStatusWin::queryBluetoothDevices(&powered, &raw);
    QList<BluetoothDevice> list;
    list.reserve(raw.size());
    for (const auto &d : raw) {
        BluetoothDevice bd;
        bd.address = d.address;
        bd.name = d.name;
        bd.connected = d.connected;
        list.append(bd);
    }
    rebuildBluetoothList(powered, list);
#endif
}

void SystemPopover::rebuildBluetoothList(bool powered, const QList<BluetoothDevice> &devices)
{
    m_btPowered = powered;
    if (m_btToggle) m_btToggle->setChecked(powered);

    int connectedCount = 0;
    QString firstConnected;
    for (const BluetoothDevice &d : devices) {
        if (d.connected) {
            ++connectedCount;
            if (firstConnected.isEmpty()) {
                firstConnected = (d.batteryPercent >= 0)
                    ? QStringLiteral("%1 · %2%").arg(d.name).arg(d.batteryPercent)
                    : d.name;
            }
        }
    }
    if (!powered) {
        m_cachedBtSummary = UiLanguage::text("已关闭");
    } else if (connectedCount == 1) {
        m_cachedBtSummary = firstConnected;
    } else if (connectedCount > 1) {
        m_cachedBtSummary = UiLanguage::text("已连 %1 台设备").arg(connectedCount);
    } else {
        m_cachedBtSummary = UiLanguage::text("已开启 · %1 台").arg(devices.size());
    }
    syncHomeFromSnapshot();

    setStatusText(m_btSummaryLbl, powered
        ? UiLanguage::text("已配对 %1 台 · 已连接 %2 台（点按单台连/断）").arg(devices.size()).arg(connectedCount)
        : UiLanguage::text("蓝牙适配器已关闭"));

    clearLayout(m_btListLayout);
    if (!powered) {
        auto *lbl = new QLabel(UiLanguage::text("点击右上角「蓝牙已关」可重新开启蓝牙"), this);
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_btListLayout->addWidget(lbl);
        m_btListLayout->addStretch(1);
        return;
    }
    if (devices.isEmpty()) {
        auto *lbl = new QLabel(UiLanguage::text("暂无已配对蓝牙设备"), this);
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_btListLayout->addWidget(lbl);
        m_btListLayout->addStretch(1);
        return;
    }

    for (const BluetoothDevice &dev : devices) {
        auto *btn = new LayoutButton(this);
        btn->setObjectName(QStringLiteral("rowBtn"));
        btn->setProperty("connected", dev.connected);
        btn->setMinimumHeight(48);
        const QString emoji = btDeviceEmoji(dev.iconType, dev.name);
        QString status = dev.connected ? UiLanguage::text("已连接") : UiLanguage::text("点按连接");
        if (dev.batteryPercent >= 0)
            status += QStringLiteral(" · 🔋%1%").arg(dev.batteryPercent);
        setDataButtonText(btn, QStringLiteral("%1  %2   [%3]").arg(emoji, dev.name, status));
        connect(btn, &QPushButton::clicked, this, [this, dev] { toggleBluetoothDevice(dev); });
        attachTouchScroll(m_btListLayout, btn);
        m_btListLayout->addWidget(btn);
    }
    m_btListLayout->addStretch(1);
}

void SystemPopover::toggleBluetoothPower()
{
    if (!m_monitor) return;
    showStatusBanner(m_monitor->toggleBluetooth());
    QTimer::singleShot(900, this, [this] { refreshBluetooth(); });
}

void SystemPopover::toggleBluetoothDevice(const BluetoothDevice &dev)
{
#ifdef Q_OS_LINUX
    const QString bt = QStandardPaths::findExecutable(QStringLiteral("bluetoothctl"));
    if (bt.isEmpty()) return;
    const QString verb = dev.connected ? QStringLiteral("disconnect") : QStringLiteral("connect");
    showStatusBanner(dev.connected ? UiLanguage::text("正在断开 %1…").arg(dev.name)
                                   : UiLanguage::text("正在连接 %1…").arg(dev.name));
    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, dev](int code, QProcess::ExitStatus st) {
        proc->deleteLater();
        if (!self) return;
        if (st == QProcess::NormalExit && code == 0) {
            self->showStatusBanner(dev.connected ? UiLanguage::text("✓ 已断开 %1").arg(dev.name)
                                                 : UiLanguage::text("✓ 已连接 %1").arg(dev.name));
        } else {
            self->showStatusBanner(UiLanguage::text("操作 %1 未完成（设备可能未开机/未在附近）").arg(dev.name), true);
        }
        QTimer::singleShot(450, self, [self] { if (self) self->refreshBluetooth(); });
    });
    proc->start(bt, {verb, dev.address});
#elif defined(Q_OS_MACOS)
    showStatusBanner(dev.connected ? UiLanguage::text("正在断开 %1…").arg(dev.name)
                                   : UiLanguage::text("正在连接 %1…").arg(dev.name));
    QPointer<SystemPopover> self(this);
    SystemStatusMac::toggleBluetoothDeviceAsync(this, dev.address, dev.connected,
                                                [self](bool ok, const QString &msg) {
        if (!self) return;
        self->showStatusBanner(msg, !ok);
        QTimer::singleShot(450, self, [self] { if (self) self->refreshBluetooth(); });
    });
#elif defined(Q_OS_WIN)
    Q_UNUSED(dev);
    SystemStatusWin::openSettingsModule(QStringLiteral("bluetooth"));
    showStatusBanner(QStringLiteral("已打开 Windows 蓝牙设置"));
#else
    Q_UNUSED(dev);
#endif
}
