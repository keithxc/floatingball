#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systemstatus.h"
#ifdef Q_OS_WIN
#include "systemstatus_win_p.h"
#endif
#include <QFile>
#include <QLabel>
#include <QTimer>

namespace {
bool readSysfsNetBytes(const QString &iface, quint64 *rxOut, quint64 *txOut)
{
    if (iface.isEmpty()) return false;
    QFile fRx(QStringLiteral("/sys/class/net/%1/statistics/rx_bytes").arg(iface));
    QFile fTx(QStringLiteral("/sys/class/net/%1/statistics/tx_bytes").arg(iface));
    if (!fRx.open(QIODevice::ReadOnly) || !fTx.open(QIODevice::ReadOnly)) return false;
    bool okRx = false, okTx = false;
    const quint64 rx = QString::fromLatin1(fRx.readAll()).trimmed().toULongLong(&okRx);
    const quint64 tx = QString::fromLatin1(fTx.readAll()).trimmed().toULongLong(&okTx);
    if (!okRx || !okTx) return false;
    if (rxOut) *rxOut = rx;
    if (txOut) *txOut = tx;
    return true;
}

QString formatByteCount(quint64 bytes)
{
    if (bytes < 1024ULL) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024ULL * 1024ULL) return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024ULL * 1024ULL * 1024ULL) return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString formatByteRate(quint64 bytesPerSec)
{
    if (bytesPerSec < 1024ULL) return QStringLiteral("%1 B/s").arg(bytesPerSec);
    if (bytesPerSec < 1024ULL * 1024ULL) return QStringLiteral("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 2);
}
} // namespace

void SystemPopover::syncNetStatsTimer()
{
    if (!m_netStatsTimer) return;
    m_hasLastStats = false;
    m_lastStatsIface.clear();
    const bool needLive = isVisible() &&
        (m_currentPage == PageWifi || m_currentPage == PageCellular || m_currentPage == PageHotspot);
    if (needLive) {
        pollLiveNetStats();
        if (!m_netStatsTimer->isActive()) m_netStatsTimer->start();
    } else {
        m_netStatsTimer->stop();
    }
}

void SystemPopover::pollLiveNetStats()
{
#ifdef Q_OS_LINUX
    QString iface;
    if (m_currentPage == PageWifi && !m_cachedWifiSsid.isEmpty() && !m_hsActive) {
        iface = m_wifiIface;
    } else if (m_currentPage == PageCellular && m_wwanConnected) {
        iface = m_cellNetIface;
    } else if (m_currentPage == PageHotspot && m_hsActive) {
        iface = m_hsWifiDev;
    }

    if (iface.isEmpty()) {
        if (m_currentPage == PageCellular) {
            if (m_cellSpeedLbl) SystemPopoverUi::setStatusText(m_cellSpeedLbl, QStringLiteral("↓ 0 B/s  ·  ↑ 0 B/s"));
            if (m_cellTrafficLbl) SystemPopoverUi::setStatusText(m_cellTrafficLbl, QStringLiteral("↓ 0 B  ·  ↑ 0 B"));
        } else if (m_currentPage == PageHotspot && m_hsTrafficLbl) {
            SystemPopoverUi::setStatusText(m_hsTrafficLbl, UiLanguage::text("速率  ↓ 0 B/s · ↑ 0 B/s  |  累计  ↓ 0 B · ↑ 0 B"));
        }
        return;
    }

    quint64 rx = 0, tx = 0;
    if (!readSysfsNetBytes(iface, &rx, &tx)) return;

    quint64 rxRate = 0, txRate = 0;
    if (m_hasLastStats && m_lastStatsIface == iface) {
        rxRate = (rx >= m_lastRxBytes) ? (rx - m_lastRxBytes) : 0;
        txRate = (tx >= m_lastTxBytes) ? (tx - m_lastTxBytes) : 0;
    }
    m_lastStatsIface = iface;
    m_lastRxBytes = rx;
    m_lastTxBytes = tx;
    m_hasLastStats = true;

    if (m_currentPage == PageWifi && m_wifiSpeedLbl) {
        SystemPopoverUi::setStatusText(m_wifiSpeedLbl, UiLanguage::text("实时网速  ↓ %1  ·  ↑ %2")
                                    .arg(formatByteRate(rxRate), formatByteRate(txRate)));
    } else if (m_currentPage == PageCellular) {
        if (m_cellSpeedLbl)
            SystemPopoverUi::setStatusText(m_cellSpeedLbl, QStringLiteral("↓ %1  ·  ↑ %2")
                                        .arg(formatByteRate(rxRate), formatByteRate(txRate)));
        if (m_cellTrafficLbl)
            SystemPopoverUi::setStatusText(m_cellTrafficLbl, QStringLiteral("↓ %1  ·  ↑ %2")
                                          .arg(formatByteCount(rx), formatByteCount(tx)));
    } else if (m_currentPage == PageHotspot && m_hsTrafficLbl) {
        // On AP interface, tx_bytes = downstream delivered to clients, rx_bytes = upstream from clients
        SystemPopoverUi::setStatusText(m_hsTrafficLbl, UiLanguage::text("速率  ↓ %1 · ↑ %2\n累计  ↓ %3 · ↑ %4")
                                    .arg(formatByteRate(txRate), formatByteRate(rxRate),
                                         formatByteCount(tx), formatByteCount(rx)));
    }
#elif defined(Q_OS_MACOS)
    if (m_currentPage != PageWifi || m_wifiIface.isEmpty() || m_cachedWifiSsid.isEmpty()) return;
    quint64 rx = 0, tx = 0;
    if (!SystemStatusMac::readNetInterfaceBytes(m_wifiIface, &rx, &tx)) return;
    quint64 rxRate = 0, txRate = 0;
    if (m_hasLastStats && m_lastStatsIface == m_wifiIface) {
        rxRate = (rx >= m_lastRxBytes) ? (rx - m_lastRxBytes) : 0;
        txRate = (tx >= m_lastTxBytes) ? (tx - m_lastTxBytes) : 0;
    }
    m_lastStatsIface = m_wifiIface;
    m_lastRxBytes = rx;
    m_lastTxBytes = tx;
    m_hasLastStats = true;
    if (m_wifiSpeedLbl) {
        SystemPopoverUi::setStatusText(m_wifiSpeedLbl, UiLanguage::text("实时网速  ↓ %1  ·  ↑ %2")
                                    .arg(formatByteRate(rxRate), formatByteRate(txRate)));
    }
#elif defined(Q_OS_WIN)
    if (m_currentPage != PageWifi || m_cachedWifiSsid.isEmpty()) return;
    quint64 rx = 0, tx = 0;
    if (!SystemStatusWin::readNetInterfaceBytes(&rx, &tx)) return;
    quint64 rxRate = 0, txRate = 0;
    if (m_hasLastStats && m_lastStatsIface == QLatin1String("win_net")) {
        rxRate = (rx >= m_lastRxBytes) ? (rx - m_lastRxBytes) : 0;
        txRate = (tx >= m_lastTxBytes) ? (tx - m_lastTxBytes) : 0;
    }
    m_lastStatsIface = QStringLiteral("win_net");
    m_lastRxBytes = rx;
    m_lastTxBytes = tx;
    m_hasLastStats = true;
    if (m_wifiSpeedLbl) {
        SystemPopoverUi::setStatusText(m_wifiSpeedLbl, UiLanguage::text("实时网速  ↓ %1  ·  ↑ %2")
                                    .arg(formatByteRate(rxRate), formatByteRate(txRate)));
    }
#endif
}
