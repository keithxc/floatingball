#include "floatingball.h"
#include "desktopactions.h"
#include <QGuiApplication>
#include <QTimer>

void FloatingBall::triggerImeFlash(const QString &label, int durationMs)
{
    QString clean = label.trimmed();
    if (clean.isEmpty() && m_statusMonitor) {
        clean = m_statusMonitor->snapshot().inputLabel;
    }
    if (clean.isEmpty()) return;
    const int holdMs = qMax(300, durationMs);
    const bool alreadyShowing = (m_imeFlashTimer && m_imeFlashTimer->isActive() && m_imeFlashLabel == clean);
    m_imeFlashLabel = clean;
    if (m_imeFlashTimer) m_imeFlashTimer->start(holdMs);
    if (!alreadyShowing) update();
    if (isPrimaryBall()) {
        for (FloatingBall *rep : replicaBalls()) {
            const bool repShowing =
                (rep->m_imeFlashTimer && rep->m_imeFlashTimer->isActive() && rep->m_imeFlashLabel == clean);
            rep->m_imeFlashLabel = clean;
            if (rep->m_imeFlashTimer) rep->m_imeFlashTimer->start(holdMs);
            if (!repShowing) rep->update();
        }
    }
}

QString FloatingBall::activeImeFlashLabel() const
{
    if (m_imeFlashTimer && m_imeFlashTimer->isActive() && !m_imeFlashLabel.isEmpty())
        return m_imeFlashLabel;
    return {};
}

void FloatingBall::refreshAttentionBearings()
{
    if (!m_fanOverlay) return;
    const QList<qreal> next = m_fanOverlay->computeAttentionAnglesRad();
    if (m_attentionAnglesRad != next) {
        m_attentionAnglesRad = next;
        update();
    }
}

SystemStatusMonitor *FloatingBall::statusMonitor()
{
    if (m_primaryPeer) return m_primaryPeer->statusMonitor();
    if (!m_statusMonitor) {
        m_statusMonitor = new SystemStatusMonitor(this);
        connect(m_statusMonitor, &SystemStatusMonitor::statusChanged, this, [this](const SystemStatusSnapshot &st) {
            if (m_statusOrbMode) {
                const QString tipStr = StatusOrbRenderer::buildTooltip(st, m_orbFaceConfig);
                if (!tipStr.isEmpty()) {
                    setToolTip(tipStr);
                    for (FloatingBall *rep : replicaBalls()) rep->setToolTip(tipStr);
                }
            }
            refreshAttentionBearings();
            update();
            if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
        });
        connect(m_statusMonitor, &SystemStatusMonitor::notificationReceived, this,
                [this](const QString &appName, const QString &desktopEntry, const QString &) {
            dockModel()->notifyAppAttention(appName, desktopEntry);
            refreshAttentionBearings();
            if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
        });
        connect(m_statusMonitor, &SystemStatusMonitor::notificationsChanged, this, [this] {
            refreshAttentionBearings();
            update();
            if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
            for (FloatingBall *rep : replicaBalls()) {
                rep->refreshAttentionBearings();
                rep->update();
                if (rep->isOrbitVisible() && rep->fanOverlay()) rep->fanOverlay()->refreshLiveLayout();
            }
        });
        connect(m_statusMonitor, &SystemStatusMonitor::inputMethodActivity, this,
                [this](const QString &lbl) {
            triggerImeFlash(lbl);
        });
        connect(m_statusMonitor, &SystemStatusMonitor::trayItemsChanged, this, [this] {
            refreshAttentionBearings();
            if (m_orbitVisible && m_fanOverlay && m_fanOverlay->isDrilled())
                m_fanOverlay->refreshLiveLayout();
            for (FloatingBall *rep : replicaBalls()) {
                rep->refreshAttentionBearings();
                if (rep->isOrbitVisible() && rep->fanOverlay() && rep->fanOverlay()->isDrilled())
                    rep->fanOverlay()->refreshLiveLayout();
            }
        });
    }
    return m_statusMonitor;
}

void FloatingBall::clearNotificationDot()
{
    if (m_primaryPeer) {
        m_primaryPeer->clearNotificationDot();
        return;
    }
    if (m_statusMonitor) m_statusMonitor->clearNotifications();
    if (m_dockModel) m_dockModel->clearAllAttention();
    refreshAttentionBearings();
    update();
    for (FloatingBall *rep : replicaBalls()) {
        rep->refreshAttentionBearings();
        rep->update();
    }
}

void FloatingBall::setSystemAudioState(int percent, bool muted)
{
    if (m_primaryPeer) {
        m_primaryPeer->setSystemAudioState(percent, muted);
        return;
    }
    const int clamped = qBound(0, percent, 100);
    if (m_statusMonitor) m_statusMonitor->updateAudio(clamped, muted, true);
    if (m_systemVolume == clamped && m_systemMuted == muted) return;
    m_systemVolume = clamped;
    m_systemMuted = muted;
    if (!m_statusOrbMode) {
        setToolTip(m_systemMuted
            ? tr("系统已静音 · 短按展开多层扇形（含悬浮 Dock）· 原地长按移位")
            : tr("短按展开多层扇形（含悬浮 Dock）· 按住内拉一划即选 / 拉出外环变准星 · 原地长按移位"));
    }
    update();
    for (FloatingBall *rep : replicaBalls()) {
        rep->m_systemVolume = clamped;
        rep->m_systemMuted = muted;
        rep->update();
    }
}

void FloatingBall::refreshSystemAudioState()
{
    if (m_primaryPeer) {
        m_primaryPeer->refreshSystemAudioState();
        return;
    }
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
    QPointer<FloatingBall> self(this);
    DesktopActions::queryVolume([self](int vol, bool muted, bool supported) {
        if (!self || !supported) return;
        self->setSystemAudioState(vol, muted);
    });
}

AppDockModel *FloatingBall::dockModel()
{
    if (m_primaryPeer) return m_primaryPeer->dockModel();
    if (!m_dockModel) {
        m_dockModel = new AppDockModel(this);
        connect(m_dockModel, &AppDockModel::appsChanged, this, [this] {
            refreshAttentionBearings();
            if (m_orbitVisible && m_fanOverlay) m_fanOverlay->refreshLiveLayout();
        });
        connect(m_dockModel, &AppDockModel::windowActivated, this,
                [this](const QString &appKey, const QString &appName, const QString &desktopEntry) {
            if (m_statusMonitor) {
                m_statusMonitor->markNotificationsReadForApp(appKey, appName, desktopEntry);
            }
            refreshAttentionBearings();
        });
        connect(m_dockModel, &AppDockModel::activeFullscreenChanged, this, [this](bool fs) {
            m_fullscreenTucked = (m_autoTuckFullscreen && fs);
            if (m_fullscreenTucked) tuckToEdgeCapsule(false, true);
            else if (!m_manualTucked && !m_autoHideEnabled) expandFromEdge();
        });
    }
    return m_dockModel;
}
