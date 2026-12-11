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
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

using namespace SystemPopoverUi;

QWidget *SystemPopover::buildCellularPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    v->addWidget(makeIosSwitchCard(page, UiLanguage::text("4G 移动网络"), &m_cellToggle, QColor("#34c759")));
    m_cellToggle->onToggled = [this] { toggleWwanRadio(); };

    auto *infoCard = new QWidget(page);
    infoCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *iv = new QVBoxLayout(infoCard);
    iv->setContentsMargins(12, 10, 12, 12);
    iv->setSpacing(7);

    auto addInfoRow = [&](const QString &k, QLabel **outVal, const QString &init) {
        auto *r = new QHBoxLayout();
        r->setContentsMargins(0, 0, 0, 0);
        r->setSpacing(8);
        auto *kl = new QLabel(k, infoCard);
        kl->setObjectName(QStringLiteral("sliderTag"));
        AdaptiveUi::configureWrapLabel(kl);
        auto *vl = new QLabel(init, infoCard);
        vl->setObjectName(QStringLiteral("rowTitle"));
        vl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        vl->setWordWrap(true);
        r->addWidget(kl);
        r->addWidget(vl, 1);
        iv->addLayout(r);
        if (outVal) *outVal = vl;
    };

    addInfoRow(UiLanguage::text("运营商"), &m_cellOpLbl, UiLanguage::text("检测中…"));
    addInfoRow(UiLanguage::text("信号状态"), &m_cellSignalLbl, QStringLiteral("--"));
    addInfoRow(UiLanguage::text("IP / 接口"), &m_cellIpLbl, QStringLiteral("--"));
    addInfoRow(UiLanguage::text("实时网速"), &m_cellSpeedLbl, QStringLiteral("↓ 0 B/s  ·  ↑ 0 B/s"));
    addInfoRow(UiLanguage::text("本次流量"), &m_cellTrafficLbl, QStringLiteral("↓ 0 B  ·  ↑ 0 B"));

    v->addWidget(infoCard);
    v->addStretch(1);
    if (auto *sw = TouchScrollController::installSwipeOnly(page, [this](int d) { if (d < 0) showPage(PageHome); })) {
        sw->attachWidget(infoCard);
    }
    return page;
}

void SystemPopover::refreshCellular()
{
#ifdef Q_OS_LINUX
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;
    const quint64 seq = ++m_cellRefreshSeq;
    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, seq](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        if (!self || seq != self->m_cellRefreshSeq) return;

        bool wwanHw = false;
        bool wwanOn = false;
        bool hasModemDevice = false;
        bool connected = false;
        QString ipIface;
        QString ipAddr;
        QString opName;
        QString tech;
        QString mmState;
        QString model;
        int signal = -1;

        int section = 0;
        for (const QString &raw : out.split(QLatin1Char('\n'))) {
            const QString line = raw.trimmed();
            if (line == QLatin1String("---DEV---")) { section = 1; continue; }
            if (line == QLatin1String("---MM---")) { section = 2; continue; }
            if (line.isEmpty()) continue;

            if (section == 0) {
                const QStringList r = line.split(QLatin1Char(':'));
                if (r.size() >= 2) {
                    wwanHw = (r[0].compare(QStringLiteral("enabled"), Qt::CaseInsensitive) == 0);
                    wwanOn = (r[1].compare(QStringLiteral("enabled"), Qt::CaseInsensitive) == 0);
                }
            } else if (section == 1) {
                if (line.startsWith(QLatin1String("GDEV="))) {
                    hasModemDevice = !line.mid(5).trimmed().isEmpty();
                } else if (line.startsWith(QLatin1String("STATE="))) {
                    connected = line.mid(6).contains(QLatin1String("connected"), Qt::CaseInsensitive)
                             && !line.mid(6).contains(QLatin1String("disconnected"), Qt::CaseInsensitive);
                } else if (line.startsWith(QLatin1String("IPIF="))) {
                    ipIface = line.mid(5).trimmed();
                } else if (line.startsWith(QLatin1String("IP="))) {
                    ipAddr = line.mid(3).trimmed().section(QLatin1Char('/'), 0, 0);
                }
            } else if (section == 2) {
                const int colon = line.indexOf(QLatin1Char(':'));
                if (colon <= 0) continue;
                const QString k = line.left(colon).trimmed();
                const QString v = line.mid(colon + 1).trimmed();
                if (v.isEmpty() || v == QLatin1String("--")) continue;
                hasModemDevice = true;
                if (k == QLatin1String("modem.3gpp.operator-name")) opName = v;
                else if (k == QLatin1String("modem.generic.access-technologies.value[1]")) tech = v.toUpper();
                else if (k == QLatin1String("modem.generic.signal-quality.value")) signal = v.toInt();
                else if (k == QLatin1String("modem.generic.state")) mmState = v;
                else if (k == QLatin1String("modem.generic.model")) model = v;
            }
        }

        self->m_wwanAvailable = wwanHw && hasModemDevice;
        self->m_wwanEnabled = wwanOn;
        self->m_wwanConnected = connected || (mmState == QLatin1String("connected"));
        self->m_cellNetIface = ipIface;
        self->m_cellIp = ipAddr;
        self->m_cellOperator = opName;
        self->m_cellTech = (tech == QLatin1String("LTE")) ? QStringLiteral("4G LTE") : tech;
        self->m_cellSignal = signal;
        self->m_cellStateText = mmState;
        self->m_cellModemModel = model;
        self->rebuildCellularView();
        self->syncHomeFromSnapshot();
    });
    proc->start(QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"),
                 QStringLiteral(
                     "nmcli -t -f WWAN-HW,WWAN radio all 2>/dev/null; echo '---DEV---'; "
                     "GDEV=$(nmcli -t -f DEVICE,TYPE device status 2>/dev/null | awk -F: '$2==\"gsm\" || $2==\"cdma\"{print $1; exit}'); "
                     "echo \"GDEV=$GDEV\"; "
                     "if [ -n \"$GDEV\" ]; then "
                     "  echo \"STATE=$(nmcli -g GENERAL.STATE device show \"$GDEV\" 2>/dev/null | head -n1)\"; "
                     "  echo \"IPIF=$(nmcli -g GENERAL.IP-IFACE device show \"$GDEV\" 2>/dev/null | head -n1)\"; "
                     "  echo \"IP=$(nmcli -g IP4.ADDRESS device show \"$GDEV\" 2>/dev/null | head -n1)\"; "
                     "fi; echo '---MM---'; "
                     "command -v mmcli >/dev/null 2>&1 && mmcli -m any -K 2>/dev/null || true")});
#endif
}

void SystemPopover::rebuildCellularView()
{
    if (m_cellToggle) m_cellToggle->setChecked(m_wwanEnabled);
    if (!m_cellOpLbl) return;

    if (!m_wwanEnabled) {
        setStatusText(m_cellOpLbl, UiLanguage::text("已关闭"));
        setStatusText(m_cellSignalLbl, UiLanguage::text("无信号"));
        setStatusText(m_cellIpLbl, QStringLiteral("--"));
        setStatusText(m_cellSpeedLbl, QStringLiteral("↓ 0 B/s  ·  ↑ 0 B/s"));
        setStatusText(m_cellTrafficLbl, QStringLiteral("↓ 0 B  ·  ↑ 0 B"));
        return;
    }

    QString opStr = m_cellOperator.isEmpty() ? UiLanguage::text("搜网中…") : m_cellOperator;
    if (!m_cellTech.isEmpty()) opStr += QStringLiteral(" · ") + m_cellTech;
    if (m_cellOperator.isEmpty() && m_cellTech.isEmpty())
        setStatusText(m_cellOpLbl, opStr);
    else
        AdaptiveUi::configureElidedDataLabel(m_cellOpLbl, opStr);

    const QString stCn = m_wwanConnected ? UiLanguage::text("已连接")
        : (m_cellStateText == QLatin1String("registered") ? UiLanguage::text("已注册") : UiLanguage::text("连接中…"));
    setStatusText(m_cellSignalLbl, m_cellSignal >= 0
        ? QStringLiteral("%1 · %2%").arg(stCn).arg(m_cellSignal)
        : stCn);

    QStringList ipParts;
    if (!m_cellIp.isEmpty()) ipParts.append(m_cellIp);
    if (!m_cellNetIface.isEmpty()) ipParts.append(m_cellNetIface);
    if (ipParts.isEmpty()) setStatusText(m_cellIpLbl, UiLanguage::text("未分配"));
    else AdaptiveUi::configureElidedDataLabel(m_cellIpLbl, ipParts.join(QStringLiteral(" · ")));

    pollLiveNetStats();
}

void SystemPopover::toggleWwanRadio()
{
#ifdef Q_OS_LINUX
    if (m_wwanBusy) return;
    const QString nm = QStandardPaths::findExecutable(QStringLiteral("nmcli"));
    if (nm.isEmpty()) return;
    const bool turnOn = !m_wwanEnabled;
    m_wwanBusy = true;
    m_wwanEnabled = turnOn;
    if (!turnOn) m_wwanConnected = false;
    if (m_cellToggle) {
        m_cellToggle->setChecked(turnOn);
        m_cellToggle->setEnabled(false);
    }
    rebuildCellularView();
    syncHomeFromSnapshot();
    showStatusBanner(turnOn ? UiLanguage::text("正在开启 4G 移动网络…") : UiLanguage::text("正在关闭 4G 移动网络…"));

    auto *proc = new QProcess(this);
    QPointer<SystemPopover> self(this);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [self, proc, turnOn](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        if (!self) return;
        self->m_wwanBusy = false;
        if (self->m_cellToggle) self->m_cellToggle->setEnabled(true);
        if (st != QProcess::NormalExit || code != 0) {
            self->m_wwanEnabled = !turnOn;
            if (self->m_cellToggle) self->m_cellToggle->setChecked(self->m_wwanEnabled);
            self->rebuildCellularView();
            self->syncHomeFromSnapshot();
            self->showStatusBanner(err.isEmpty() ? UiLanguage::text("切换 4G 网络失败")
                                                 : UiLanguage::text("切换 4G 失败: %1").arg(err),
                                   true);
            return;
        }
        self->showStatusBanner(turnOn ? UiLanguage::text("✓ 4G 已开启，正在注网…") : UiLanguage::text("✓ 4G 网络已关闭"));
        if (self->m_monitor) self->m_monitor->refreshNow();
        QTimer::singleShot(1500, self, [self] {
            if (self) self->refreshCellular();
        });
        if (turnOn) {
            QTimer::singleShot(5000, self, [self] {
                if (self) self->refreshCellular();
            });
            QTimer::singleShot(12000, self, [self] {
                if (self) self->refreshCellular();
            });
        }
    });
    proc->start(nm, {QStringLiteral("radio"), QStringLiteral("wwan"),
                     turnOn ? QStringLiteral("on") : QStringLiteral("off")});
#endif
}
