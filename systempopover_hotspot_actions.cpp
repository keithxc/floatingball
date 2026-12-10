#include "systempopover.h"
#include "desktopactions.h"
#include "systemstatus.h"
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
        showStatusBanner(QStringLiteral("热点名称不能为空"), true);
        return;
    }
    if (nextPass.size() < 8) {
        showStatusBanner(QStringLiteral("密码至少需要 8 位"), true);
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
        showStatusBanner(QStringLiteral("✓ 热点配置已保存（%1 · %2）")
                             .arg(m_hsSsid, m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2")));
    }
}

void SystemPopover::toggleHotspot()
{
#ifdef Q_OS_MACOS
    SystemStatusMac::openSystemSettings(QStringLiteral("sharing"));
    showStatusBanner(QStringLiteral("✓ 已打开 macOS 互联网共享设置"));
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
            showStatusBanner(QStringLiteral("请先点击「编辑」设置至少 8 位密码"), true);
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
        showStatusBanner(QStringLiteral("未找到 nmcli"), true);
        return;
    }
    m_hsBusy = true;
    rebuildHotspotView();
    showStatusBanner(QStringLiteral("正在启动 %1 热点 (%2)…")
                         .arg(m_hsSsid, m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2")));

    auto *proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("FB_HS_CON"), QStringLiteral("FloatingBall-Hotspot"));
    env.insert(QStringLiteral("FB_HS_SSID"), m_hsSsid);
    env.insert(QStringLiteral("FB_HS_PSK"), m_hsPassword);
    env.insert(QStringLiteral("FB_HS_SEC"), m_hsUseWpa3 ? QStringLiteral("sae") : QStringLiteral("wpa-psk"));
    const QString effectiveDev = !m_hsWifiDev.isEmpty() ? m_hsWifiDev : m_wifiIface;
    env.insert(QStringLiteral("FB_HS_SKIP_5G"),
               shouldSkip5gHotspotFor(effectiveDev) ? QStringLiteral("1") : QStringLiteral("0"));
    proc->setProcessEnvironment(env);

    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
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
            const QString msg = QStringLiteral("✓ 热点已开启 · %1 (%2 / %3)")
                .arg(self->m_hsSsid, sec, self->m_hsActiveBand);
            self->showStatusBanner(msg);
            if (!self->isVisible()) DesktopActions::showToast(msg, self->geometry().center());
        } else {
            QString msg = err.isEmpty() ? out : err;
            msg.remove(QStringLiteral("Error: "));
            if (msg.size() > 80) msg = msg.left(80) + QStringLiteral("…");
            const QString fullErr = QStringLiteral("开启热点失败: %1")
                .arg(msg.isEmpty() ? QStringLiteral("请检查 Wi-Fi 网卡状态") : msg);
            self->showStatusBanner(fullErr, true);
            if (!self->isVisible()) DesktopActions::showToast(fullErr, self->geometry().center());
        }
        if (self->m_monitor) self->m_monitor->refreshNow();
        self->refreshHotspot();
        self->refreshWifi(false);
    });

    // Safe env-driven NM WPA3-SAE / WPA2-PSK shared AP startup:
    // - Cleanly brings down any existing client Wi-Fi connection before starting AP
    //   so NetworkManager autoconnect does not fight mid-transition.
    // - Once an adapter rejects 5GHz AP (e.g. regulatory LAR/NO-IR), skip 5GHz on
    //   future starts (FB_HS_SKIP_5G=1) to avoid repeated failed AP attempts & NM errors.
    proc->start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"),
                 QStringLiteral(
                     "set -e; "
                     "if [ \"$(nmcli radio wifi 2>/dev/null)\" != \"enabled\" ]; then "
                     "  nmcli radio wifi on; "
                     "  for _ in 1 2 3 4 5 6 7 8; do "
                     "    WST=$(nmcli -t -f TYPE,STATE device status 2>/dev/null | awk -F: '$1==\"wifi\"{print $2; exit}'); "
                     "    [ -n \"$WST\" ] && [ \"$WST\" != \"unavailable\" ] && break; "
                     "    sleep 0.4; "
                     "  done; "
                     "fi; "
                     "WIFI_DEV=$(nmcli -t -f DEVICE,TYPE device status 2>/dev/null | awk -F: '$2==\"wifi\"{print $1; exit}'); "
                     "if [ -z \"$WIFI_DEV\" ]; then echo '未找到可用 Wi-Fi 网卡' >&2; exit 2; fi; "
                     "echo \"FB_HS_DEV=$WIFI_DEV\"; "
                     "OLD_CON=$(nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status 2>/dev/null | awk -F: '$2==\"wifi\" && $3==\"connected\"{print $4; exit}'); "
                     "if [ -n \"$OLD_CON\" ] && [ \"$OLD_CON\" != \"$FB_HS_CON\" ]; then "
                     "  nmcli connection down \"$OLD_CON\" >/dev/null 2>&1 || true; "
                     "fi; "
                     "create_ap() { "
                     "  nmcli connection down \"$FB_HS_CON\" >/dev/null 2>&1 || true; "
                     "  nmcli connection delete \"$FB_HS_CON\" >/dev/null 2>&1 || true; "
                     "  if [ \"$FB_HS_SEC\" = \"sae\" ]; then "
                     "    nmcli connection add type wifi ifname \"$WIFI_DEV\" con-name \"$FB_HS_CON\" autoconnect no "
                     "      ssid \"$FB_HS_SSID\" 802-11-wireless.mode ap 802-11-wireless.band \"$1\" "
                     "      ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method ignore "
                     "      wifi-sec.key-mgmt sae wifi-sec.proto rsn wifi-sec.pairwise ccmp wifi-sec.group ccmp wifi-sec.pmf 3 "
                     "      wifi-sec.psk \"$FB_HS_PSK\" >/dev/null; "
                     "  else "
                     "    nmcli connection add type wifi ifname \"$WIFI_DEV\" con-name \"$FB_HS_CON\" autoconnect no "
                     "      ssid \"$FB_HS_SSID\" 802-11-wireless.mode ap 802-11-wireless.band \"$1\" "
                     "      ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method ignore "
                     "      wifi-sec.key-mgmt wpa-psk wifi-sec.proto rsn wifi-sec.pairwise ccmp wifi-sec.group ccmp "
                     "      wifi-sec.psk \"$FB_HS_PSK\" >/dev/null; "
                     "  fi; "
                     "}; "
                     "if [ \"$FB_HS_SKIP_5G\" = \"1\" ]; then "
                     "  create_ap bg; "
                     "  nmcli -w 15 connection up \"$FB_HS_CON\" >/dev/null; "
                     "  echo 'FB_BAND_24G'; "
                     "else "
                     "  create_ap a; "
                     "  if nmcli -w 6 connection up \"$FB_HS_CON\" >/dev/null 2>&1; then "
                     "    echo 'FB_BAND_5G'; "
                     "  else "
                     "    create_ap bg; "
                     "    nmcli -w 15 connection up \"$FB_HS_CON\" >/dev/null; "
                     "    echo 'FB_BAND_24G_FALLBACK'; "
                     "  fi; "
                     "fi")});
#endif
}

void SystemPopover::stopHotspotAsync()
{
#ifdef Q_OS_LINUX
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;
    m_hsBusy = true;
    rebuildHotspotView();
    showStatusBanner(QStringLiteral("正在关闭热点…"));

    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_hsBusy = false;
        if (st == QProcess::NormalExit && code == 0) {
            self->m_hsActive = false;
            self->showStatusBanner(QStringLiteral("✓ 热点已关闭"));
        } else {
            self->showStatusBanner(err.isEmpty() ? QStringLiteral("关闭热点失败")
                                                 : QStringLiteral("关闭热点失败: %1").arg(err.left(60)),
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
