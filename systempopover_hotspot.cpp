#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"
#include "touchscroll.h"
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include <QClipboard>
#include <QHash>
#include <QHostInfo>
#include <QLineEdit>
#include <QRandomGenerator>
#include <QSettings>

#ifdef Q_OS_LINUX
#include <QStandardPaths>
#endif

using namespace SystemPopoverUi;

QWidget *SystemPopover::buildHotspotPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    // Pure iOS Hotspot capsule toggle row
    v->addWidget(makeIosSwitchCard(page, UiLanguage::text("个人热点"), &m_hsToggle, QColor("#34c759")));
    m_hsToggle->onToggled = [this] { toggleHotspot(); };

    // ---- View Mode Card (Default: SSID / Band / Security / Password + Edit button + Live Traffic) ----
    m_hsViewCard = new QWidget(page);
    m_hsViewCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *vv = new QVBoxLayout(m_hsViewCard);
    vv->setContentsMargins(12, 9, 10, 10);
    vv->setSpacing(6);

    auto *vh = new QHBoxLayout();
    vh->setSpacing(6);
    m_hsInfoTitle = new QLabel(m_hsViewCard);
    m_hsInfoTitle->setObjectName(QStringLiteral("rowTitle"));
    m_hsInfoTitle->setProperty("systemPopoverDataLabel", true);
    vh->addWidget(m_hsInfoTitle, 1);
    auto *editBtn = new QToolButton(m_hsViewCard);
    editBtn->setObjectName(QStringLiteral("tabBtn"));
    editBtn->setText(UiLanguage::text("编辑"));
    editBtn->setCursor(Qt::PointingHandCursor);
    connect(editBtn, &QToolButton::clicked, this, [this] { setHotspotEditMode(true); });
    vh->addWidget(editBtn);
    vv->addLayout(vh);

    auto *vp = new AdaptiveUi::AdaptiveFlowLayout();
    vp->setSpacing(6);
    auto *pTag = new QLabel(UiLanguage::text("密码"), m_hsViewCard);
    pTag->setObjectName(QStringLiteral("sliderTag"));
    AdaptiveUi::configureWrapLabel(pTag);
    vv->addWidget(pTag);
    m_hsPassValueLbl = new QLabel(QStringLiteral("••••••••"), m_hsViewCard);
    m_hsPassValueLbl->setObjectName(QStringLiteral("ccMeta"));
    m_hsPassValueLbl->setProperty("systemPopoverDataLabel", true);
    vv->addWidget(m_hsPassValueLbl);

    m_hsViewEyeBtn = new QToolButton(m_hsViewCard);
    m_hsViewEyeBtn->setObjectName(QStringLiteral("tabBtn"));
    m_hsViewEyeBtn->setText(UiLanguage::text("显示"));
    m_hsViewEyeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_hsViewEyeBtn, &QToolButton::clicked, this, [this] {
        m_hsPassRevealed = !m_hsPassRevealed;
        rebuildHotspotView();
    });
    vp->addWidget(m_hsViewEyeBtn);

    auto *copyBtn = new QToolButton(m_hsViewCard);
    copyBtn->setObjectName(QStringLiteral("tabBtn"));
    copyBtn->setText(UiLanguage::text("复制"));
    copyBtn->setCursor(Qt::PointingHandCursor);
    connect(copyBtn, &QToolButton::clicked, this, [this] {
        if (m_hsPassword.isEmpty()) return;
        if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(m_hsPassword);
        showStatusBanner(UiLanguage::text("✓ 已复制热点密码"));
    });
    vp->addWidget(copyBtn);
    vv->addLayout(vp);

    m_hsTrafficLbl = new QLabel(UiLanguage::text("速率  ↓ 0 B/s · ↑ 0 B/s   |   累计  ↓ 0 B · ↑ 0 B"), m_hsViewCard);
    m_hsTrafficLbl->setObjectName(QStringLiteral("ccSub"));
    m_hsTrafficLbl->setWordWrap(true);
    vv->addWidget(m_hsTrafficLbl);
    v->addWidget(m_hsViewCard);

    // ---- Edit Mode Card (Shown when user clicks "编辑", saves & returns to View Mode) ----
    m_hsEditCard = new QWidget(page);
    m_hsEditCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *ev = new QVBoxLayout(m_hsEditCard);
    ev->setContentsMargins(11, 9, 11, 10);
    ev->setSpacing(7);

    auto *ssidRow = new QVBoxLayout();
    ssidRow->setSpacing(6);
    auto *ssidLbl = new QLabel(UiLanguage::text("名称"), m_hsEditCard);
    ssidLbl->setObjectName(QStringLiteral("sliderTag"));
    AdaptiveUi::configureWrapLabel(ssidLbl);
    m_hsSsidEdit = new QLineEdit(m_hsSsid, m_hsEditCard);
    m_hsSsidEdit->setObjectName(QStringLiteral("hsInput"));
    m_hsSsidEdit->setPlaceholderText(QStringLiteral("SSID"));
    m_hsSsidEdit->setToolTip(defaultHotspotSsid());
    m_hsSsidEdit->setAccessibleDescription(m_hsSsidEdit->toolTip());
    ssidRow->addWidget(ssidLbl);
    ssidLbl->setBuddy(m_hsSsidEdit);
    ssidRow->addWidget(m_hsSsidEdit, 1);
    ev->addLayout(ssidRow);

    auto *passRow = new QVBoxLayout();
    passRow->setSpacing(6);
    auto *passLbl = new QLabel(UiLanguage::text("密码"), m_hsEditCard);
    passLbl->setObjectName(QStringLiteral("sliderTag"));
    AdaptiveUi::configureWrapLabel(passLbl);
    m_hsPassEdit = new QLineEdit(m_hsPassword, m_hsEditCard);
    m_hsPassEdit->setObjectName(QStringLiteral("hsInput"));
    m_hsPassEdit->setEchoMode(QLineEdit::Password);
    m_hsPassEdit->setPlaceholderText(UiLanguage::text("至少 8 位"));
    m_hsPassEdit->setToolTip(UiLanguage::text("至少 8 位密码"));
    m_hsPassEdit->setAccessibleDescription(m_hsPassEdit->toolTip());
    passRow->addWidget(passLbl);
    passLbl->setBuddy(m_hsPassEdit);
    passRow->addWidget(m_hsPassEdit, 1);
    ev->addLayout(passRow);

    auto *secRow = new AdaptiveUi::AdaptiveFlowLayout();
    secRow->setSpacing(6);
    auto *secLbl = new QLabel(UiLanguage::text("加密"), m_hsEditCard);
    secLbl->setObjectName(QStringLiteral("sliderTag"));
    AdaptiveUi::configureWrapLabel(secLbl);
    ev->addWidget(secLbl);
    static const char *kSecLabels[2]{"WPA3 (推荐)", "WPA2 兼容"};
    for (int i = 0; i < 2; ++i) {
        auto *b = new QToolButton(m_hsEditCard);
        b->setObjectName(QStringLiteral("modeBtn"));
        b->setText(UiLanguage::text(kSecLabels[i]));
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setMinimumHeight(28);
        b->setCursor(Qt::PointingHandCursor);
        const bool wantWpa3 = (i == 0);
        connect(b, &QToolButton::clicked, this, [this, wantWpa3] {
            m_hsUseWpa3 = wantWpa3;
            rebuildHotspotView();
        });
        secRow->addWidget(b);
        m_hsSecBtns[i] = b;
    }
    ev->addLayout(secRow);

    auto *actRow = new AdaptiveUi::AdaptiveFlowLayout();
    actRow->setSpacing(8);
    auto *cancelBtn = new QToolButton(m_hsEditCard);
    cancelBtn->setObjectName(QStringLiteral("footBtn"));
    cancelBtn->setText(UiLanguage::text("取消"));
    cancelBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    cancelBtn->setMinimumHeight(30);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    connect(cancelBtn, &QToolButton::clicked, this, [this] { setHotspotEditMode(false); });

    auto *saveBtn = new QToolButton(m_hsEditCard);
    saveBtn->setObjectName(QStringLiteral("primaryBtn"));
    saveBtn->setText(UiLanguage::text("保存"));
    saveBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    saveBtn->setMinimumHeight(30);
    saveBtn->setCursor(Qt::PointingHandCursor);
    connect(saveBtn, &QToolButton::clicked, this, [this] { applyHotspotConfig(m_hsActive); });
    actRow->addWidget(cancelBtn);
    actRow->addWidget(saveBtn);
    ev->addLayout(actRow);

    m_hsEditCard->hide();
    v->addWidget(m_hsEditCard);

    // Connected hotspot clients section
    m_hsClientsHeader = new QLabel(UiLanguage::text("已连接客户端 (0)"), page);
    m_hsClientsHeader->setObjectName(QStringLiteral("sliderTag"));
    AdaptiveUi::configureWrapLabel(m_hsClientsHeader);
    v->addWidget(m_hsClientsHeader);

    auto *scroll = makeTouchScrollArea(page, &m_hsClientsLayout);
    if (auto *ts = TouchScrollController::install(scroll)) {
        ts->onHorizontalSwipe = [this](int d) { if (d < 0) showPage(PageHome); };
    }
    v->addWidget(scroll, 1);

    rebuildHotspotView();
    return page;
}

QString SystemPopover::defaultHotspotSsid() const
{
    QString host = QHostInfo::localHostName().section(QLatin1Char('.'), 0, 0).trimmed();
    if (host.isEmpty()) host = QStringLiteral("Hotspot");
    return host;
}

void SystemPopover::loadHotspotPrefs()
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    m_hsSsid = s.value(QStringLiteral("hotspot/ssid"), defaultHotspotSsid()).toString().trimmed();
    if (m_hsSsid.isEmpty()) m_hsSsid = defaultHotspotSsid();
    m_hsPassword = s.value(QStringLiteral("hotspot/password")).toString();
    if (m_hsPassword.size() < 8) {
        // Auto-generate an unambiguous 10-character passphrase on first run (never hardcoded)
        static const QString kAlphabet = QStringLiteral("abcdefghjkmnpqrstuvwxyz23456789ABCDEFGHJKLMNPQRSTUVWXYZ");
        QString gen;
        gen.reserve(10);
        for (int i = 0; i < 10; ++i) {
            gen.append(kAlphabet.at(QRandomGenerator::system()->bounded(kAlphabet.size())));
        }
        m_hsPassword = gen;
        s.setValue(QStringLiteral("hotspot/password"), m_hsPassword);
    }
    m_hsUseWpa3 = s.value(QStringLiteral("hotspot/wpa3"), true).toBool();
}

void SystemPopover::saveHotspotPrefs()
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue(QStringLiteral("hotspot/ssid"), m_hsSsid);
    s.setValue(QStringLiteral("hotspot/password"), m_hsPassword);
    s.setValue(QStringLiteral("hotspot/wpa3"), m_hsUseWpa3);
}

bool SystemPopover::shouldSkip5gHotspotFor(const QString &wifiDev) const
{
    if (wifiDev.trimmed().isEmpty()) return false;
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    return s.value(QStringLiteral("hotspot/skip5g_") + wifiDev.trimmed(), false).toBool();
}

void SystemPopover::markSkip5gHotspotFor(const QString &wifiDev, bool skip)
{
    if (wifiDev.trimmed().isEmpty()) return;
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue(QStringLiteral("hotspot/skip5g_") + wifiDev.trimmed(), skip);
}

void SystemPopover::refreshHotspot()
{
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
#ifdef Q_OS_LINUX
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;

    const quint64 seq = ++m_hsRefreshSeq;
    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, seq](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        if (!self || seq != self->m_hsRefreshSeq) return;

        QString wifiDev;
        bool apActive = false;
        QString apSsid;
        QString apBand;
        QHash<QString, QString> macToHost;
        QList<HotspotClient> clients;

        int section = 0;
        for (const QString &raw : out.split(QLatin1Char('\n'))) {
            const QString line = raw.trimmed();
            if (line == QLatin1String("---AP---")) { section = 1; continue; }
            if (line == QLatin1String("---LEASES---")) { section = 2; continue; }
            if (line == QLatin1String("---NEIGH---")) { section = 3; continue; }
            if (line.isEmpty()) continue;

            if (section == 0) {
                const QStringList p = line.split(QLatin1Char(':'));
                if (p.size() >= 2 && p[1] == QLatin1String("wifi") && wifiDev.isEmpty()) {
                    wifiDev = p[0];
                }
            } else if (section == 1) {
                if (line.startsWith(QLatin1String("MODE="))) {
                    apActive = (line.mid(5).trimmed() == QLatin1String("ap"));
                } else if (line.startsWith(QLatin1String("SSID="))) {
                    apSsid = line.mid(5).trimmed();
                } else if (line.startsWith(QLatin1String("BAND="))) {
                    const QString b = line.mid(5).trimmed();
                    if (b == QLatin1String("a")) apBand = QStringLiteral("5GHz");
                    else if (b == QLatin1String("bg")) apBand = QStringLiteral("2.4GHz");
                }
            } else if (section == 2) {
                const QStringList p = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (p.size() >= 4) {
                    const QString mac = p[1].toLower();
                    const QString host = (p[3] == QLatin1String("*")) ? QString() : p[3];
                    if (!host.isEmpty()) macToHost.insert(mac, host);
                }
            } else if (section == 3) {
                const QStringList p = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (p.size() >= 4 && p[1] == QLatin1String("lladdr")) {
                    const QString state = p.last().toUpper();
                    if (state == QLatin1String("FAILED") || state == QLatin1String("INCOMPLETE"))
                        continue;
                    HotspotClient c;
                    c.ip = p[0];
                    c.mac = p[2].toLower();
                    c.host = macToHost.value(c.mac);
                    clients.append(c);
                }
            }
        }

        self->m_hsWifiDev = wifiDev;
        self->m_hsActive = apActive;
        if (apActive && !apSsid.isEmpty()) self->m_hsSsid = apSsid;
        self->m_hsActiveBand = apActive ? apBand : QString();
        self->m_hsClients = apActive ? clients : QList<HotspotClient>{};
        self->rebuildHotspotView();
        self->syncHomeFromSnapshot();
    });

    proc->start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"),
                 QStringLiteral(
                     "nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status; "
                     "WIFI_DEV=$(nmcli -t -f DEVICE,TYPE device status | awk -F: '$2==\"wifi\"{print $1; exit}'); "
                     "ACTIVE_CON=$(nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status | awk -F: '$2==\"wifi\" && $3==\"connected\"{print $4; exit}'); "
                     "echo '---AP---'; "
                     "if [ -n \"$ACTIVE_CON\" ]; then "
                     "  echo \"MODE=$(nmcli -g 802-11-wireless.mode connection show \"$ACTIVE_CON\" 2>/dev/null)\"; "
                     "  echo \"SSID=$(nmcli -g 802-11-wireless.ssid connection show \"$ACTIVE_CON\" 2>/dev/null)\"; "
                     "  echo \"BAND=$(nmcli -g 802-11-wireless.band connection show \"$ACTIVE_CON\" 2>/dev/null)\"; "
                     "fi; "
                     "echo '---LEASES---'; "
                     "[ -n \"$WIFI_DEV\" ] && [ -r \"/var/lib/NetworkManager/dnsmasq-$WIFI_DEV.leases\" ] && cat \"/var/lib/NetworkManager/dnsmasq-$WIFI_DEV.leases\" || true; "
                     "echo '---NEIGH---'; "
                     "[ -n \"$WIFI_DEV\" ] && ip -4 neigh show dev \"$WIFI_DEV\" 2>/dev/null || true")});
#elif defined(Q_OS_MACOS)
    m_hsActive = SystemStatusMac::isInternetSharingActive();
    rebuildHotspotView();
    syncHomeFromSnapshot();
#endif
}

void SystemPopover::setHotspotEditMode(bool editing)
{
    m_hsEditing = editing;
    if (editing) {
        m_hsPassRevealed = false;
        if (m_hsSsidEdit) m_hsSsidEdit->setText(m_hsSsid);
        if (m_hsPassEdit) {
            m_hsPassEdit->setText(m_hsPassword);
            m_hsPassEdit->setCursorPosition(0);
        }
    }
    if (m_hsViewCard) m_hsViewCard->setVisible(!editing);
    if (m_hsEditCard) m_hsEditCard->setVisible(editing);
    rebuildHotspotView();
}

void SystemPopover::rebuildHotspotView()
{
    if (m_hsToggle) {
        m_hsToggle->setEnabled(!m_hsBusy);
        m_hsToggle->setChecked(m_hsActive);
    }

    const QString secTxt = m_hsUseWpa3 ? QStringLiteral("WPA3") : QStringLiteral("WPA2");
    if (m_hsInfoTitle) {
        const QString bandPart = (m_hsActive && !m_hsActiveBand.isEmpty())
            ? (QStringLiteral(" · ") + m_hsActiveBand) : QString();
        const QString stateTxt = m_hsBusy ? UiLanguage::text("切换中…")
                                          : (m_hsActive ? UiLanguage::text("运行中") : UiLanguage::text("已关闭"));
        AdaptiveUi::configureElidedDataLabel(m_hsInfoTitle, QStringLiteral("%1 · %2%3 (%4)")
                                   .arg(m_hsSsid, secTxt, bandPart, stateTxt));
    }
    if (m_hsPassValueLbl) {
        // Supply only the mask while hidden, including tooltip/accessibility data.
        AdaptiveUi::configureElidedDataLabel(m_hsPassValueLbl, m_hsPassRevealed ? m_hsPassword
                                                   : QString(qMin(10, qMax(8, m_hsPassword.size())), QChar(0x2022)));
    }
    if (m_hsViewEyeBtn) {
        m_hsViewEyeBtn->setText(m_hsPassRevealed ? UiLanguage::text("隐藏") : UiLanguage::text("显示"));
    }

    if (m_hsSecBtns[0] && m_hsSecBtns[1]) {
        m_hsSecBtns[0]->setProperty("active", m_hsUseWpa3);
        m_hsSecBtns[1]->setProperty("active", !m_hsUseWpa3);
        repolish(m_hsSecBtns[0]);
        repolish(m_hsSecBtns[1]);
    }

    if (m_hsClientsHeader) {
        m_hsClientsHeader->setText(UiLanguage::text("已连接客户端 (%1)").arg(m_hsClients.size()));
    }

    clearLayout(m_hsClientsLayout);
    if (!m_hsActive) {
        auto *lbl = new QLabel(UiLanguage::text("开启热点后将在此显示接入设备"), m_hsClientsLayout->parentWidget());
        lbl->setWordWrap(true);
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_hsClientsLayout->addWidget(lbl);
        m_hsClientsLayout->addStretch(1);
    } else if (m_hsClients.isEmpty()) {
        auto *lbl = new QLabel(UiLanguage::text("热点已广播（10.42.0.1/24），等待设备连接…"), m_hsClientsLayout->parentWidget());
        lbl->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(lbl);
        m_hsClientsLayout->addWidget(lbl);
        m_hsClientsLayout->addStretch(1);
    } else {
        for (const HotspotClient &c : m_hsClients) {
            auto *row = new LayoutButton(m_hsClientsLayout->parentWidget());
            row->setObjectName(QStringLiteral("rowBtn"));
            row->setProperty("connected", true);
            row->setMinimumHeight(38);
            const QString title = c.host.isEmpty() ? c.ip : QStringLiteral("%1 (%2)").arg(c.host, c.ip);
            setDataButtonText(row, QStringLiteral("📱 %1 · %2").arg(title, c.mac));
            connect(row, &QPushButton::clicked, this, [this, c] {
                if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(c.ip);
                showStatusBanner(UiLanguage::text("✓ 已复制设备 IP: %1").arg(c.ip));
            });
            attachTouchScroll(m_hsClientsLayout, row);
            m_hsClientsLayout->addWidget(row);
        }
        m_hsClientsLayout->addStretch(1);
    }
    pollLiveNetStats();
}
