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
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QHash>
#include <algorithm>

using namespace SystemPopoverUi;

QWidget *SystemPopover::buildWifiPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    // iOS-style Wi-Fi capsule toggle row
    v->addWidget(makeIosSwitchCard(page, QStringLiteral("Wi-Fi"), &m_wifiToggle, QColor("#34c759")));
    m_wifiToggle->onToggled = [this] { toggleWifiRadio(); };

    // Connected Wi-Fi live details card (SSID, signal, security, IP, rate/band, live speed)
    m_wifiDetailCard = new QWidget(page);
    m_wifiDetailCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *dv = new QVBoxLayout(m_wifiDetailCard);
    dv->setContentsMargins(12, 9, 12, 9);
    dv->setSpacing(3);
    m_wifiDetailTitle = new QLabel(m_wifiDetailCard);
    m_wifiDetailTitle->setObjectName(QStringLiteral("rowTitle"));
    m_wifiDetailMeta = new QLabel(m_wifiDetailCard);
    m_wifiDetailMeta->setObjectName(QStringLiteral("ccSub"));
    m_wifiDetailMeta->setWordWrap(true);
    m_wifiSpeedLbl = new QLabel(UiLanguage::text("网速  ↓ 0 B/s  ·  ↑ 0 B/s"), m_wifiDetailCard);
    m_wifiSpeedLbl->setObjectName(QStringLiteral("sliderVal"));
    dv->addWidget(m_wifiDetailTitle);
    dv->addWidget(m_wifiDetailMeta);
    dv->addWidget(m_wifiSpeedLbl);
    m_wifiDetailCard->hide();
    v->addWidget(m_wifiDetailCard);

    // Inline Wi-Fi password prompt (for unsaved secured networks or auth retry —
    // avoids firing doomed passwordless nmcli calls or launching KDE System Settings)
    m_wifiPassCard = new QWidget(page);
    m_wifiPassCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *pv = new QVBoxLayout(m_wifiPassCard);
    pv->setContentsMargins(11, 9, 11, 10);
    pv->setSpacing(7);

    m_wifiPassTitle = new QLabel(m_wifiPassCard);
    m_wifiPassTitle->setObjectName(QStringLiteral("rowTitle"));
    m_wifiPassTitle->setWordWrap(true);
    pv->addWidget(m_wifiPassTitle);

    auto *passInputRow = new QHBoxLayout();
    passInputRow->setSpacing(6);
    m_wifiPassEdit = new QLineEdit(m_wifiPassCard);
    m_wifiPassEdit->setObjectName(QStringLiteral("hsInput"));
    m_wifiPassEdit->setEchoMode(QLineEdit::Password);
    m_wifiPassEdit->setPlaceholderText(UiLanguage::text("密码"));
    m_wifiPassEdit->setToolTip(UiLanguage::text("输入 Wi-Fi 密码"));
    m_wifiPassEdit->setAccessibleDescription(m_wifiPassEdit->toolTip());
    passInputRow->addWidget(m_wifiPassEdit, 1);

    m_wifiPassEyeBtn = new QToolButton(m_wifiPassCard);
    m_wifiPassEyeBtn->setObjectName(QStringLiteral("tabBtn"));
    m_wifiPassEyeBtn->setText(UiLanguage::text("显示"));
    m_wifiPassEyeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_wifiPassEyeBtn, &QToolButton::clicked, this, [this] {
        const bool show = (m_wifiPassEdit->echoMode() == QLineEdit::Password);
        m_wifiPassEdit->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
        m_wifiPassEyeBtn->setText(show ? UiLanguage::text("隐藏") : UiLanguage::text("显示"));
    });
    passInputRow->addWidget(m_wifiPassEyeBtn);
    pv->addLayout(passInputRow);

    auto *passActRow = new AdaptiveUi::AdaptiveFlowLayout();
    passActRow->setSpacing(8);
    auto *cancelPassBtn = new QToolButton(m_wifiPassCard);
    cancelPassBtn->setObjectName(QStringLiteral("footBtn"));
    cancelPassBtn->setText(UiLanguage::text("取消"));
    cancelPassBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    cancelPassBtn->setMinimumHeight(30);
    cancelPassBtn->setCursor(Qt::PointingHandCursor);
    connect(cancelPassBtn, &QToolButton::clicked, this, [this] { hideWifiPasswordPrompt(); });

    auto *joinPassBtn = new QToolButton(m_wifiPassCard);
    joinPassBtn->setObjectName(QStringLiteral("primaryBtn"));
    joinPassBtn->setText(UiLanguage::text("连接"));
    joinPassBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    joinPassBtn->setMinimumHeight(30);
    joinPassBtn->setCursor(Qt::PointingHandCursor);
    auto submitWifiPass = [this] {
        const QString psk = m_wifiPassEdit ? m_wifiPassEdit->text() : QString();
        if (psk.size() < 8) {
            showStatusBanner(UiLanguage::text("Wi-Fi 密码至少需要 8 位"), true);
            return;
        }
        const WifiEntry target = m_pendingWifiEntry;
        hideWifiPasswordPrompt();
        connectWifiWithPassword(target, psk);
    };
    connect(joinPassBtn, &QToolButton::clicked, this, submitWifiPass);
    connect(m_wifiPassEdit, &QLineEdit::returnPressed, this, submitWifiPass);
    passActRow->addWidget(cancelPassBtn);
    passActRow->addWidget(joinPassBtn);
    pv->addLayout(passActRow);

    m_wifiPassCard->hide();
    v->addWidget(m_wifiPassCard);

    auto *scroll = makeTouchScrollArea(page, &m_wifiListLayout);
    if (auto *ts = TouchScrollController::install(scroll)) {
        ts->onHorizontalSwipe = [this](int d) { if (d < 0) showPage(PageHome); };
    }
    v->addWidget(scroll, 1);

    return page;
}

void SystemPopover::refreshWifi(bool rescan)
{
#ifdef Q_OS_LINUX
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;
    if (rescan && (!m_wifiRadioEnabled || m_hsActive)) {
        rescan = false;
    }
    if (rescan) showStatusBanner(UiLanguage::text("正在扫描附近 Wi-Fi…"));
    const quint64 seq = ++m_wifiRefreshSeq;
    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, seq](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        if (!self || seq != self->m_wifiRefreshSeq) return;

        bool wifiEnabled = true;
        QString wifiIface;
        QString wifiIp;
        QHash<QString, QString> savedUuids;
        QList<WifiEntry> entries;
        QHash<QString, int> seenIndex;
        int section = 0;
        for (const QString &raw : out.split(QLatin1Char('\n'))) {
            const QString line = raw.trimmed();
            if (line == QLatin1String("---DEV---")) { section = 1; continue; }
            if (line == QLatin1String("---SAVED---")) { section = 2; continue; }
            if (line == QLatin1String("---WIFI---")) { section = 3; continue; }
            if (line.isEmpty()) continue;

            if (section == 0) {
                wifiEnabled = (line.compare(QStringLiteral("enabled"), Qt::CaseInsensitive) == 0);
            } else if (section == 1) {
                if (line.startsWith(QLatin1String("IFACE="))) wifiIface = line.mid(6).trimmed();
                else if (line.startsWith(QLatin1String("IP="))) wifiIp = line.mid(3).trimmed().section(QLatin1Char('/'), 0, 0);
            } else if (section == 2) {
                const int tab = raw.indexOf(QLatin1Char('\t'));
                if (tab > 0) {
                    const QString uuid = raw.left(tab).trimmed();
                    const QString ssid = raw.mid(tab + 1).trimmed();
                    if (!uuid.isEmpty() && !ssid.isEmpty() && !savedUuids.contains(ssid)) {
                        savedUuids.insert(ssid, uuid);
                    }
                }
            } else if (section == 3) {
                QStringList parts;
                QString cur;
                for (int i = 0; i < line.size(); ++i) {
                    if (line[i] == QLatin1Char('\\') && i + 1 < line.size() && line[i + 1] == QLatin1Char(':')) {
                        cur.append(QLatin1Char(':'));
                        ++i;
                    } else if (line[i] == QLatin1Char(':')) {
                        parts.append(cur);
                        cur.clear();
                    } else {
                        cur.append(line[i]);
                    }
                }
                parts.append(cur);
                if (parts.size() < 4) continue;
                const QString ssid = parts[1].trimmed();
                if (ssid.isEmpty()) continue;
                WifiEntry e;
                e.active = (parts[0].trimmed() == QLatin1String("*"));
                e.ssid = ssid;
                e.signal = parts[2].toInt();
                e.security = parts[3].trimmed();
                if (parts.size() >= 5) e.rate = parts[4].trimmed();
                if (parts.size() >= 6) e.freq = parts[5].trimmed();
                if (savedUuids.contains(ssid)) {
                    e.saved = true;
                    e.savedUuid = savedUuids.value(ssid);
                }
                if (seenIndex.contains(ssid)) {
                    WifiEntry &ex = entries[seenIndex[ssid]];
                    if (e.active) {
                        ex.active = true;
                        if (!e.rate.isEmpty()) ex.rate = e.rate;
                        if (!e.freq.isEmpty()) ex.freq = e.freq;
                    }
                    if (e.saved && !ex.saved) {
                        ex.saved = true;
                        ex.savedUuid = e.savedUuid;
                    }
                    ex.signal = qMax(ex.signal, e.signal);
                } else {
                    seenIndex.insert(ssid, entries.size());
                    entries.append(e);
                }
            }
        }
        std::sort(entries.begin(), entries.end(), [](const WifiEntry &a, const WifiEntry &b) {
            if (a.active != b.active) return a.active;
            if (a.saved != b.saved) return a.saved;
            return a.signal > b.signal;
        });
        self->m_wifiIface = wifiIface;
        self->m_wifiIp = wifiIp;
        self->rebuildWifiList(wifiEnabled, entries);
    });
    const QString rescanFlag = rescan ? QStringLiteral("yes") : QStringLiteral("no");
    proc->start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"),
                 QStringLiteral(
                     "RADIO=$(nmcli -t -f WIFI radio wifi 2>/dev/null | head -n1); "
                     "echo \"$RADIO\"; echo '---DEV---'; "
                     "WDEV=$(nmcli -t -f DEVICE,TYPE device status 2>/dev/null | awk -F: '$2==\"wifi\"{print $1; exit}'); "
                     "echo \"IFACE=$WDEV\"; "
                     "[ -n \"$WDEV\" ] && echo \"IP=$(nmcli -g IP4.ADDRESS device show \"$WDEV\" 2>/dev/null | head -n1)\"; "
                     "echo '---SAVED---'; "
                     "nmcli -t -f UUID,TYPE connection show 2>/dev/null | awk -F: '$2==\"802-11-wireless\"{print $1}' | while read -r U; do "
                     "  M=$(nmcli -g 802-11-wireless.mode connection show \"$U\" 2>/dev/null | head -n1); "
                     "  [ \"$M\" = \"ap\" ] && continue; "
                     "  S=$(nmcli -g 802-11-wireless.ssid connection show \"$U\" 2>/dev/null | head -n1); "
                     "  [ -n \"$S\" ] && printf '%s\\t%s\\n' \"$U\" \"$S\"; "
                     "done; "
                     "echo '---WIFI---'; "
                     "if [ \"$RADIO\" = \"enabled\" ]; then "
                     "  if [ \"%1\" = \"yes\" ]; then "
                     "    nmcli -t -f IN-USE,SSID,SIGNAL,SECURITY,RATE,FREQ device wifi list --rescan yes 2>/dev/null "
                     "      || nmcli -t -f IN-USE,SSID,SIGNAL,SECURITY,RATE,FREQ device wifi list --rescan no 2>/dev/null || true; "
                     "  else "
                     "    nmcli -t -f IN-USE,SSID,SIGNAL,SECURITY,RATE,FREQ device wifi list --rescan no 2>/dev/null || true; "
                     "  fi; "
                     "fi").arg(rescanFlag)});
#elif defined(Q_OS_MACOS)
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    if (rescan) showStatusBanner(UiLanguage::text("正在扫描附近 Wi-Fi…"));
    QPointer<SystemPopover> self(this);
    SystemStatusMac::queryWifiAsync(this, rescan, [self](const SystemStatusMac::MacWifiState &st) {
        if (!self) return;
        self->m_wifiIface = st.iface;
        self->m_wifiIp = st.ip;
        QList<WifiEntry> entries;
        entries.reserve(st.networks.size());
        for (const auto &n : st.networks) {
            WifiEntry e;
            e.ssid = n.ssid;
            e.signal = n.signal;
            e.security = n.security;
            e.rate = n.rate;
            e.freq = n.freq;
            e.active = n.active;
            entries.append(e);
        }
        self->rebuildWifiList(st.powered, entries);
    });
#elif defined(Q_OS_WIN)
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    Q_UNUSED(rescan);
    bool radioOn = false;
    QString iface;
    QList<SystemStatusWin::WinWifiEntry> raw;
    SystemStatusWin::queryWifiNetworks(&radioOn, &iface, &raw);
    m_wifiIface = iface;
    QList<WifiEntry> entries;
    entries.reserve(raw.size());
    for (const auto &n : raw) {
        WifiEntry e;
        e.ssid = n.ssid;
        e.signal = n.signal;
        e.security = n.security;
        e.active = n.active;
        e.saved = n.saved;
        entries.append(e);
    }
    std::sort(entries.begin(), entries.end(), [](const WifiEntry &a, const WifiEntry &b) {
        if (a.active != b.active) return a.active;
        if (a.saved != b.saved) return a.saved;
        return a.signal > b.signal;
    });
    rebuildWifiList(radioOn, entries);
#else
    Q_UNUSED(rescan);
#endif
}

void SystemPopover::rebuildWifiList(bool wifiEnabled, const QList<WifiEntry> &entries)
{
    m_wifiRadioEnabled = wifiEnabled;
    if (m_wifiToggle) m_wifiToggle->setChecked(wifiEnabled);

    m_cachedWifiSsid.clear();
    m_cachedWifiSignal = 0;
    m_wifiRate.clear();
    m_wifiFreq.clear();
    m_wifiSecurity.clear();
    for (const WifiEntry &e : entries) {
        if (e.active) {
            m_cachedWifiSsid = e.ssid;
            m_cachedWifiSignal = e.signal;
            m_wifiSecurity = e.security;
            m_wifiRate = e.rate;
            m_wifiFreq = e.freq;
            break;
        }
    }
    syncHomeFromSnapshot();

    // Update Connected Wi-Fi Info Card (SSID, signal, security, IP, band/rate, live speed)
    const bool showDetails = wifiEnabled && !m_cachedWifiSsid.isEmpty() && !m_hsActive;
    if (m_wifiDetailCard) {
        m_wifiDetailCard->setVisible(showDetails);
        if (showDetails) {
            const QString sec = (m_wifiSecurity.isEmpty() || m_wifiSecurity == QLatin1String("--"))
                ? UiLanguage::text("开放") : m_wifiSecurity;
            AdaptiveUi::configureElidedDataLabel(m_wifiDetailTitle, QStringLiteral("✓ %1  ·  %2%")
                                           .arg(m_cachedWifiSsid).arg(m_cachedWifiSignal));
            QStringList meta;
            if (!m_wifiIp.isEmpty()) meta.append(QStringLiteral("IP ") + m_wifiIp);
            if (!m_wifiFreq.isEmpty()) {
                const int mhz = m_wifiFreq.section(QLatin1Char(' '), 0, 0).toInt();
                if (mhz >= 5900) meta.append(QStringLiteral("6GHz"));
                else if (mhz >= 4900) meta.append(QStringLiteral("5GHz"));
                else if (mhz > 0) meta.append(QStringLiteral("2.4GHz"));
            }
            if (!m_wifiRate.isEmpty()) meta.append(m_wifiRate);
            meta.append(sec);
            AdaptiveUi::configureElidedDataLabel(m_wifiDetailMeta, meta.join(QStringLiteral(" · ")));
            pollLiveNetStats();
        }
    }

    clearLayout(m_wifiListLayout);
    if (!wifiEnabled) {
        auto *lbl = new QLabel(UiLanguage::text("Wi-Fi 已关闭"), m_wifiListLayout->parentWidget());
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_wifiListLayout->addWidget(lbl);
        m_wifiListLayout->addStretch(1);
        return;
    }
    if (m_hsActive) {
        auto *lbl = new QLabel(UiLanguage::text("当前无线网卡正在提供个人热点"), m_wifiListLayout->parentWidget());
        lbl->setWordWrap(true);
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_wifiListLayout->addWidget(lbl);
        m_wifiListLayout->addStretch(1);
        return;
    }
    if (entries.isEmpty()) {
        auto *lbl = new QLabel(UiLanguage::text("附近暂未发现 Wi-Fi（点右上角 ↻ 扫描）"), m_wifiListLayout->parentWidget());
        lbl->setWordWrap(true);
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_wifiListLayout->addWidget(lbl);
        m_wifiListLayout->addStretch(1);
        return;
    }

    QWidget *rowParent = m_wifiListLayout->parentWidget();
    const int limit = qMin(entries.size(), 16);
    for (int i = 0; i < limit; ++i) {
        const WifiEntry entry = entries[i];
        auto *btn = new LayoutButton(rowParent);
        btn->setObjectName(QStringLiteral("rowBtn"));
        btn->setProperty("connected", entry.active);
        btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        btn->setMinimumHeight(40);
        const QString lock = (!entry.security.isEmpty() && entry.security != QLatin1String("--"))
            ? QStringLiteral("🔒 ") : QString();
        const QString rightTag = entry.active
            ? UiLanguage::text("已连 · %1%").arg(entry.signal)
            : (entry.saved ? UiLanguage::text("已存 · %1%").arg(entry.signal)
                           : QStringLiteral("%1%").arg(entry.signal));
        setDataButtonText(btn, QStringLiteral("%1%2   [%3]").arg(lock, entry.ssid, rightTag));
        btn->setToolTip(entry.ssid);
        connect(btn, &QPushButton::clicked, this, [this, entry] { connectWifi(entry); });
        attachTouchScroll(m_wifiListLayout, btn);
        m_wifiListLayout->addWidget(btn);
    }
    m_wifiListLayout->addStretch(1);
}
