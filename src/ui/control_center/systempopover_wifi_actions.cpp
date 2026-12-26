#include "systempopover.h"
#include "uilanguage.h"
#include "nmcliactions_p.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"
#ifdef Q_OS_WIN
#include "systemstatus_win_p.h"
#endif
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QUuid>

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
    showStatusBanner(turnOn ? UiLanguage::text("正在开启 Wi-Fi…") : UiLanguage::text("正在关闭 Wi-Fi…"));

    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    NmcliActions::onCompletion(proc, this,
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
            self->showStatusBanner(err.isEmpty() ? UiLanguage::text("切换 Wi-Fi 失败")
                                                 : UiLanguage::text("切换 Wi-Fi 失败: %1").arg(err),
                                   true);
            return;
        }
        self->showStatusBanner(turnOn ? UiLanguage::text("✓ Wi-Fi 已开启") : UiLanguage::text("✓ Wi-Fi 已关闭"));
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
#elif defined(Q_OS_WIN)
    showStatusBanner(SystemStatusWin::toggleWifiRadio());
    QTimer::singleShot(1100, this, [this] { refreshWifi(false); });
#endif
}

void SystemPopover::showWifiPasswordPrompt(const WifiEntry &entry, const QString &hint)
{
    m_pendingWifiEntry = entry;
    if (m_wifiPassTitle) {
        AdaptiveUi::configureElidedDataLabel(m_wifiPassTitle, hint.isEmpty()
            ? UiLanguage::text("输入「%1」的密码").arg(entry.ssid)
            : QStringLiteral("%1 · %2").arg(entry.ssid, hint));
    }
    if (m_wifiPassEdit) {
        m_wifiPassEdit->clear();
        m_wifiPassEdit->setEchoMode(QLineEdit::Password);
        if (m_wifiPassEyeBtn) m_wifiPassEyeBtn->setText(UiLanguage::text("显示"));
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
        showStatusBanner(UiLanguage::text("当前已连接 %1").arg(entry.ssid));
        return;
    }
    if (m_wifiConnecting) {
        showStatusBanner(UiLanguage::text("正在连接网络，请稍候…"));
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
        showStatusBanner(UiLanguage::text("当前已连接 %1").arg(entry.ssid));
        return;
    }
    showStatusBanner(UiLanguage::text("正在连接 %1…").arg(entry.ssid));
    QPointer<SystemPopover> self(this);
    SystemStatusMac::connectWifiAsync(this, entry.ssid, QString(), [self, entry](bool ok, const QString &msg) {
        if (!self) return;
        if (ok) {
            self->showStatusBanner(msg);
            self->refreshWifi(false);
        } else {
            self->showStatusBanner(UiLanguage::text("需输入密码，正在打开 macOS Wi-Fi 设置…"), true);
            SystemStatusMac::openSystemSettings(QStringLiteral("wifi"));
        }
    });
#elif defined(Q_OS_WIN)
    if (entry.active) {
        showStatusBanner(UiLanguage::text("当前已连接 %1").arg(entry.ssid));
        return;
    }
    QString msg;
    if (SystemStatusWin::connectWifiNetwork(entry.ssid, &msg)) {
        showStatusBanner(msg);
        QTimer::singleShot(1400, this, [this] { refreshWifi(false); });
    } else {
        showStatusBanner(msg.isEmpty() ? QStringLiteral("请在 Windows 网络设置中连接") : msg, true);
        SystemStatusWin::openSettingsModule(QStringLiteral("wifi"));
    }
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

    auto *proc = new QProcess(this);
    const QString keyMgmt = NmcliActions::keyManagement(entry.security);
    if (!password.isEmpty()) {
        if (keyMgmt.isEmpty()) {
            delete proc;
            showStatusBanner(UiLanguage::text("请在系统网络设置中配置此认证方式"), true);
            return;
        }
        if (!NmcliActions::setPasswordInput(proc, password, keyMgmt == QStringLiteral("none"))) {
            delete proc;
            showStatusBanner(UiLanguage::text("无法安全传递 Wi-Fi 密码"), true);
            return;
        }
    }
    m_wifiConnecting = true;
    showStatusBanner(UiLanguage::text("正在连接 %1…").arg(entry.ssid));
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("FB_WIFI_SSID"), entry.ssid);
    env.insert(QStringLiteral("FB_WIFI_UUID"), entry.saved ? entry.savedUuid : QString());
    env.remove(QStringLiteral("FB_WIFI_PSK"));
    env.insert(QStringLiteral("FB_WIFI_PASSWORD_INPUT"), password.isEmpty() ? QStringLiteral("0") : QStringLiteral("1"));
    env.insert(QStringLiteral("FB_WIFI_KEY_MGMT"), keyMgmt);
    env.insert(QStringLiteral("FB_WIFI_NEW_UUID"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    env.insert(QStringLiteral("FB_WIFI_STOP_HS"), m_hsActive ? QStringLiteral("1") : QStringLiteral("0"));
    proc->setProcessEnvironment(env);

    QPointer<SystemPopover> self(this);
    NmcliActions::onCompletion(proc, this,
            [self, proc, entry](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_wifiConnecting = false;
        if (st == QProcess::NormalExit && code == 0) {
            self->m_hsActive = false;
            self->hideWifiPasswordPrompt();
            self->showStatusBanner(UiLanguage::text("✓ 已连接到 %1").arg(entry.ssid));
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
                self->showWifiPasswordPrompt(entry, UiLanguage::text("密码错误或需要密码"));
                self->showStatusBanner(UiLanguage::text("请输入「%1」的密码").arg(entry.ssid), true);
            } else if (combined.contains(QLatin1String("timeout")) || combined.contains(QLatin1String("timed out"))) {
                self->showStatusBanner(UiLanguage::text("连接 %1 超时，请重试").arg(entry.ssid), true);
            } else if (combined.contains(QLatin1String("no network with ssid"))) {
                self->showStatusBanner(UiLanguage::text("未找到 %1，请刷新列表").arg(entry.ssid), true);
            } else {
                QString detail = err.isEmpty() ? out : err;
                detail.remove(QStringLiteral("Error: "));
                self->showStatusBanner(detail.isEmpty()
                    ? UiLanguage::text("连接 %1 失败").arg(entry.ssid)
                    : UiLanguage::text("连接失败: %1").arg(detail), true);
            }
            self->refreshWifi(false);
        }
    });

    proc->start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), NmcliActions::wifiConnectScript()});
#else
    Q_UNUSED(entry);
    Q_UNUSED(password);
#endif
}
