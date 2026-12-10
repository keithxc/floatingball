#include "systempopover.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>

using namespace SystemPopoverUi;

void SystemPopover::toggleWifiRadio()
{
#ifdef Q_OS_LINUX
    if (m_wifiRadioBusy) return;
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;
    const bool turnOn = !m_wifiRadioEnabled;
    m_wifiRadioBusy = true;
    m_wifiRadioEnabled = turnOn;
    if (!turnOn) {
        m_hsActive = false;
        m_cachedWifiSsid.clear();
        hideWifiPasswordPrompt();
    }
    if (m_wifiToggle) {
        m_wifiToggle->setChecked(turnOn);
        m_wifiToggle->setEnabled(false);
    }
    syncHomeFromSnapshot();
    showStatusBanner(turnOn ? QStringLiteral("正在开启 Wi-Fi…") : QStringLiteral("正在关闭 Wi-Fi…"));

    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, turnOn](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_wifiRadioBusy = false;
        if (self->m_wifiToggle) self->m_wifiToggle->setEnabled(true);
        if (st != QProcess::NormalExit || code != 0) {
            self->m_wifiRadioEnabled = !turnOn;
            if (self->m_wifiToggle) self->m_wifiToggle->setChecked(self->m_wifiRadioEnabled);
            self->syncHomeFromSnapshot();
            self->showStatusBanner(err.isEmpty() ? QStringLiteral("切换 Wi-Fi 失败")
                                                 : QStringLiteral("切换 Wi-Fi 失败: %1").arg(err.left(60)),
                                   true);
            return;
        }
        self->showStatusBanner(turnOn ? QStringLiteral("✓ Wi-Fi 已开启") : QStringLiteral("✓ Wi-Fi 已关闭"));
        if (self->m_monitor) self->m_monitor->refreshNow();
        QTimer::singleShot(1200, self, [self] {
            if (!self) return;
            self->refreshWifi(false);
            self->refreshHotspot();
        });
        if (turnOn) {
            QTimer::singleShot(3800, self, [self] {
                if (self) self->refreshWifi(false);
            });
        }
    });
    proc->start(nm, {QStringLiteral("radio"), QStringLiteral("wifi"),
                     turnOn ? QStringLiteral("on") : QStringLiteral("off")});
#elif defined(Q_OS_MACOS)
    showStatusBanner(SystemStatusMac::toggleWifi());
    QTimer::singleShot(1100, this, [this] { refreshWifi(false); });
#endif
}

void SystemPopover::showWifiPasswordPrompt(const WifiEntry &entry, const QString &hint)
{
    m_pendingWifiEntry = entry;
    if (m_wifiPassTitle) {
        m_wifiPassTitle->setText(hint.isEmpty()
            ? QStringLiteral("输入「%1」的密码").arg(elideText(entry.ssid, 20))
            : QStringLiteral("%1 · %2").arg(elideText(entry.ssid, 14), hint));
    }
    if (m_wifiPassEdit) {
        m_wifiPassEdit->clear();
        m_wifiPassEdit->setEchoMode(QLineEdit::Password);
        if (m_wifiPassEyeBtn) m_wifiPassEyeBtn->setText(QStringLiteral("显示"));
    }
    if (m_wifiPassCard) m_wifiPassCard->show();
    if (m_wifiPassEdit) m_wifiPassEdit->setFocus(Qt::ActiveWindowFocusReason);
}

void SystemPopover::hideWifiPasswordPrompt()
{
    if (m_wifiPassEdit) m_wifiPassEdit->clear();
    if (m_wifiPassCard) m_wifiPassCard->hide();
}

void SystemPopover::connectWifi(const WifiEntry &entry)
{
#ifdef Q_OS_LINUX
    if (entry.active) {
        showStatusBanner(QStringLiteral("当前已连接 %1").arg(entry.ssid));
        return;
    }
    if (m_wifiConnecting) {
        showStatusBanner(QStringLiteral("正在连接网络，请稍候…"));
        return;
    }
    const bool secured = !entry.security.isEmpty() && entry.security != QLatin1String("--");
    if (!entry.saved && secured) {
        showWifiPasswordPrompt(entry);
        return;
    }
    connectWifiWithPassword(entry, QString());
#elif defined(Q_OS_MACOS)
    if (entry.active) {
        showStatusBanner(QStringLiteral("当前已连接 %1").arg(entry.ssid));
        return;
    }
    showStatusBanner(QStringLiteral("正在连接 %1…").arg(entry.ssid));
    QPointer<SystemPopover> self(this);
    SystemStatusMac::connectWifiAsync(this, entry.ssid, QString(), [self, entry](bool ok, const QString &msg) {
        if (!self) return;
        if (ok) {
            self->showStatusBanner(msg);
            self->refreshWifi(false);
        } else {
            self->showStatusBanner(QStringLiteral("需输入密码，正在打开 macOS Wi-Fi 设置…"), true);
            SystemStatusMac::openSystemSettings(QStringLiteral("wifi"));
        }
    });
#else
    Q_UNUSED(entry);
#endif
}

void SystemPopover::connectWifiWithPassword(const WifiEntry &entry, const QString &password)
{
#ifdef Q_OS_LINUX
    if (m_wifiConnecting) return;
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;

    m_wifiConnecting = true;
    showStatusBanner(QStringLiteral("正在连接 %1…").arg(entry.ssid));
    auto *proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("FB_WIFI_SSID"), entry.ssid);
    env.insert(QStringLiteral("FB_WIFI_UUID"), (entry.saved && password.isEmpty()) ? entry.savedUuid : QString());
    env.insert(QStringLiteral("FB_WIFI_PSK"), password);
    env.insert(QStringLiteral("FB_WIFI_STOP_HS"), m_hsActive ? QStringLiteral("1") : QStringLiteral("0"));
    proc->setProcessEnvironment(env);

    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, entry](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_wifiConnecting = false;
        if (st == QProcess::NormalExit && code == 0) {
            self->m_hsActive = false;
            self->hideWifiPasswordPrompt();
            self->showStatusBanner(QStringLiteral("✓ 已连接到 %1").arg(entry.ssid));
            if (self->m_monitor) self->m_monitor->refreshNow();
            self->refreshWifi(false);
            self->refreshHotspot();
        } else {
            const QString combined = (err + QLatin1Char(' ') + out).toLower();
            const bool authErr = combined.contains(QLatin1String("secrets were required")) ||
                                 combined.contains(QLatin1String("no-secrets")) ||
                                 combined.contains(QLatin1String("802-11-wireless-security")) ||
                                 combined.contains(QLatin1String("invalid password")) ||
                                 combined.contains(QLatin1String("psk"));
            if (authErr) {
                self->showWifiPasswordPrompt(entry, QStringLiteral("密码错误或需要密码"));
                self->showStatusBanner(QStringLiteral("请输入「%1」的密码").arg(entry.ssid), true);
            } else if (combined.contains(QLatin1String("timeout")) || combined.contains(QLatin1String("timed out"))) {
                self->showStatusBanner(QStringLiteral("连接 %1 超时，请重试").arg(entry.ssid), true);
            } else if (combined.contains(QLatin1String("no network with ssid"))) {
                self->showStatusBanner(QStringLiteral("未找到 %1，请刷新列表").arg(entry.ssid), true);
            } else {
                QString detail = err.isEmpty() ? out : err;
                detail.remove(QStringLiteral("Error: "));
                if (detail.size() > 54) detail = detail.left(54) + QStringLiteral("…");
                self->showStatusBanner(detail.isEmpty()
                    ? QStringLiteral("连接 %1 失败").arg(entry.ssid)
                    : QStringLiteral("连接失败: %1").arg(detail), true);
            }
            self->refreshWifi(false);
        }
    });

    // Prefer activating an existing saved profile by UUID (avoids duplicate profiles
    // and WPA3-SAE mismatch errors from `device wifi connect`). Only fall back to
    // `device wifi connect` when connecting to a new network or updating its password.
    proc->start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"),
                 QStringLiteral(
                     "if [ \"$FB_WIFI_STOP_HS\" = \"1\" ]; then "
                     "  nmcli connection down FloatingBall-Hotspot >/dev/null 2>&1 || true; "
                     "fi; "
                     "if [ -n \"$FB_WIFI_UUID\" ]; then "
                     "  exec nmcli -w 15 connection up uuid \"$FB_WIFI_UUID\"; "
                     "elif [ -n \"$FB_WIFI_PSK\" ]; then "
                     "  exec nmcli -w 15 device wifi connect \"$FB_WIFI_SSID\" password \"$FB_WIFI_PSK\"; "
                     "else "
                     "  exec nmcli -w 15 device wifi connect \"$FB_WIFI_SSID\"; "
                     "fi")});
#else
    Q_UNUSED(entry);
    Q_UNUSED(password);
#endif
}
