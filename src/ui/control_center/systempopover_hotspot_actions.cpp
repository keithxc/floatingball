#include "systempopover.h"
#include "uilanguage.h"
#include "nmcliactions_p.h"
#include "desktopactions.h"
#include "systemstatus.h"
#ifdef Q_OS_WIN
#include "systemstatus_win_p.h"
#endif
#include <QLineEdit>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>

void SystemPopover::applyHotspotConfig(bool restartIfActive)
{
    const QString nextSsid = m_hsSsidEdit ? m_hsSsidEdit->text().trimmed() : m_hsSsid;
    const QString nextPass = m_hsPassEdit ? m_hsPassEdit->text() : m_hsPassword;
    if (nextSsid.isEmpty()) {
        showStatusBanner(UiLanguage::text("热点名称不能为空"), true);
        return;
    }
    if (nextPass.size() < 8) {
        showStatusBanner(UiLanguage::text("密码至少需要 8 位"), true);
        return;
    }
    m_hsSsid = nextSsid;
    m_hsPassword = nextPass;
    saveHotspotPrefs();
    setHotspotEditMode(false);
    syncHomeFromSnapshot();
    if (restartIfActive) {
        startHotspotAsync();
    } else {
        showStatusBanner(UiLanguage::text("✓ 热点配置已保存（%1 · %2）")
                             .arg(m_hsSsid, m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2")));
    }
}

void SystemPopover::toggleHotspot()
{
#ifdef Q_OS_MACOS
    SystemStatusMac::openSystemSettings(QStringLiteral("sharing"));
    showStatusBanner(UiLanguage::text("✓ 已打开 macOS 互联网共享设置"));
    return;
#elif defined(Q_OS_WIN)
    SystemStatusWin::openSettingsModule(QStringLiteral("hotspot"));
    showStatusBanner(QStringLiteral("✓ 已打开 Windows 移动热点设置"));
    return;
#endif
    if (m_hsBusy) return;
    if (m_hsActive) {
        stopHotspotAsync();
    } else {
        if (m_hsEditing) {
            const QString editSsid = m_hsSsidEdit ? m_hsSsidEdit->text().trimmed() : m_hsSsid;
            const QString editPass = m_hsPassEdit ? m_hsPassEdit->text() : m_hsPassword;
            if (!editSsid.isEmpty()) m_hsSsid = editSsid;
            if (editPass.size() >= 8) m_hsPassword = editPass;
            saveHotspotPrefs();
            setHotspotEditMode(false);
        }
        if (m_hsPassword.size() < 8) {
            showStatusBanner(UiLanguage::text("请先点击「编辑」设置至少 8 位密码"), true);
            return;
        }
        startHotspotAsync();
    }
}

void SystemPopover::startHotspotAsync()
{
#ifdef Q_OS_LINUX
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) {
        showStatusBanner(UiLanguage::text("未找到 nmcli"), true);
        return;
    }
    auto *proc = new QProcess(this);
    if (!NmcliActions::setPasswordInput(proc, m_hsPassword)) {
        delete proc;
        showStatusBanner(UiLanguage::text("无法安全传递热点密码"), true);
        return;
    }
    m_hsBusy = true;
    rebuildHotspotView();
    showStatusBanner(UiLanguage::text("正在启动 %1 热点 (%2)…")
                         .arg(m_hsSsid, m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2")));

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("FB_HS_CON"), QStringLiteral("FloatingBall-Hotspot"));
    env.insert(QStringLiteral("FB_HS_SSID"), m_hsSsid);
    env.remove(QStringLiteral("FB_HS_PSK"));
    env.insert(QStringLiteral("FB_HS_SEC"), m_hsUseWpa3 ? QStringLiteral("sae") : QStringLiteral("wpa-psk"));
    const QString effectiveDev = !m_hsWifiDev.isEmpty() ? m_hsWifiDev : m_wifiIface;
    env.insert(QStringLiteral("FB_HS_SKIP_5G"),
               shouldSkip5gHotspotFor(effectiveDev) ? QStringLiteral("1") : QStringLiteral("0"));
    proc->setProcessEnvironment(env);

    QPointer<SystemPopover> self(this);
    NmcliActions::onCompletion(proc, this,
            [self, proc](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_hsBusy = false;

        QString usedDev = self->m_hsWifiDev;
        for (const QString &line : out.split(QLatin1Char('\n'))) {
            if (line.startsWith(QLatin1String("FB_HS_DEV="))) {
                usedDev = line.mid(10).trimmed();
                if (!usedDev.isEmpty()) self->m_hsWifiDev = usedDev;
            }
        }
        const bool active5g = out.contains(QLatin1String("FB_BAND_5G"));
        const bool fellBack24g = out.contains(QLatin1String("FB_BAND_24G_FALLBACK"));
        const QString sec = self->m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2");
        if (st == QProcess::NormalExit && code == 0) {
            if (fellBack24g && !usedDev.isEmpty()) {
                self->markSkip5gHotspotFor(usedDev, true);
            }
            self->m_hsActive = true;
            self->m_hsActiveBand = active5g ? QStringLiteral("5GHz") : QStringLiteral("2.4GHz");
            const QString msg = UiLanguage::text("✓ 热点已开启 · %1 (%2 / %3)")
                .arg(self->m_hsSsid, sec, self->m_hsActiveBand);
            self->showStatusBanner(msg);
            if (!self->isVisible()) DesktopActions::showToast(msg, self->geometry().center());
        } else {
            QString msg = err.isEmpty() ? out : err;
            msg.remove(QStringLiteral("Error: "));
            const QString fullErr = UiLanguage::text("开启热点失败: %1")
                .arg(msg.isEmpty() ? UiLanguage::text("请检查 Wi-Fi 网卡状态") : msg);
            self->showStatusBanner(fullErr, true);
            if (!self->isVisible()) DesktopActions::showToast(fullErr, self->geometry().center());
        }
        if (self->m_monitor) self->m_monitor->refreshNow();
        self->refreshHotspot();
        self->refreshWifi(false);
    });

    proc->start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), NmcliActions::hotspotStartScript()});
#endif
}

void SystemPopover::stopHotspotAsync()
{
#ifdef Q_OS_LINUX
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;
    m_hsBusy = true;
    rebuildHotspotView();
    showStatusBanner(UiLanguage::text("正在关闭热点…"));

    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    NmcliActions::onCompletion(proc, this,
            [self, proc](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_hsBusy = false;
        if (st == QProcess::NormalExit && code == 0) {
            self->m_hsActive = false;
            self->showStatusBanner(UiLanguage::text("✓ 热点已关闭"));
        } else {
            self->showStatusBanner(err.isEmpty() ? UiLanguage::text("关闭热点失败")
                                                 : UiLanguage::text("关闭热点失败: %1").arg(err),
                                   true);
        }
        if (self->m_monitor) self->m_monitor->refreshNow();
        self->refreshHotspot();
        self->refreshWifi(false);
        QTimer::singleShot(2600, self, [self] {
            if (!self) return;
            self->refreshWifi(false);
            self->refreshHotspot();
        });
    });
    proc->start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"),
                 QStringLiteral(
                     "ACTIVE_CON=$(nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status 2>/dev/null | awk -F: '$2==\"wifi\" && $3==\"connected\"{print $4; exit}'); "
                     "if [ -n \"$ACTIVE_CON\" ] && [ \"$(nmcli -g 802-11-wireless.mode connection show \"$ACTIVE_CON\" 2>/dev/null)\" = \"ap\" ]; then "
                     "  nmcli connection down \"$ACTIVE_CON\" >/dev/null; "
                     "elif nmcli -t -f NAME connection show --active 2>/dev/null | grep -Fxq FloatingBall-Hotspot; then "
                     "  nmcli connection down FloatingBall-Hotspot >/dev/null; "
                     "fi")});
#endif
}
