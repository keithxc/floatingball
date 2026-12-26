#ifndef RADIALFAN_H
#define RADIALFAN_H

#include <QColor>
#include <QElapsedTimer>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>
#include "appdock.h"
#include "systemstatus.h"

class FloatingBall;
class QPainter;
class QTimer;

struct RadialSlotItem {
    enum Kind {
        ActionSlot,
        AppSlot,
        NotificationSlot,
        TraySlot,
        SystemSlot,
        TrayMenuSlot,
        BackSlot,
        CenterSlot
    };
    Kind kind = ActionSlot;
    int ringIndex = 0; // 0 = inner ring, 1+ = outer rings / drilled ring
    QString id;
    QString label;
    QString shortLabel; // Compact 2-6 char label shown beneath drilled/hub orbs
    QString drillKey;   // Non-empty for drillable hubs: "windows", "tray", "control", "tools"
    DockAppEntry app;
    NotificationItem notificationItem;
    int unreadCount = 0;
    QString notificationPreview;
    TrayItemInfo trayItem;
    TrayMenuEntry trayMenuEntry;
    bool isBranchHub = false;
    bool isBranchItem = false;
    bool toggleActive = false;
    QColor accentColor;
    QPointF finalCenterGlobal; // Resting target center (independent of open animation progress)
    QPointF centerGlobal;
    QRectF rectGlobal;
};

struct DrillFrame {
    QString key;   // "windows" | "tray" | "control" | "tools" | "tray_menu"
    QString title; // "窗口" | "托盘" | "控制" | "工具" | "<TrayApp>"
    QColor accentColor;
    QPointF centerGlobal;
    QPointF backGlobal;
    TrayItemInfo traySource;
    QList<TrayMenuEntry> trayMenuItems;
};

// Single-canvas overlay that renders both the 1..10 concentric Xiaomi Mi 5 /
// fooView multi-ring radial fan (with zero-jitter hover/slide magnetization
// and live Dock app switching) and the seamless fooView live crosshair reticle
// + dwell ring + region selection rectangle.
class RadialFanOverlay : public QWidget
{
    Q_OBJECT
public:
    enum Mode {
        HiddenMode,
        TapFanMode,
        FlickFanMode,
        CrosshairAimMode,
        CrosshairRectMode
    };

    enum BranchMode {
        BranchNone,
        BranchTray,
        BranchSystem
    };

    explicit RadialFanOverlay(FloatingBall *owner);

    void openTapFan();
    void openFlickFan(const QPointF &fingerGlobal);
    void enterCrosshairAim(const QPointF &fingerGlobal, qreal dwellProgress);
    void updateCrosshairRect(const QPointF &anchorGlobal, const QPointF &fingerGlobal);
    void updateFinger(const QPointF &fingerGlobal, int highlightedSlot, qreal dwellProgress = 0.0);
    void syncProgress(qreal progress);
    void refreshLiveLayout();
    void dismissOverlay(bool immediate = false);

    Mode overlayMode() const { return m_mode; }
    bool isDrilled() const { return !m_drillStack.isEmpty(); }
    void drillInto(const QString &key, const QString &title, const QColor &accent,
                   const QPointF &hubPos, const TrayItemInfo &traySource = {});
    void popDrill();
    void clearDrill();
    void handleContinuousDragAt(const QPointF &globalPt);
    int highlightedSlot() const { return m_highlightedSlot; }
    // Inner ring (ring 0, 5 classic slots) rects for backward compatibility
    QList<QRectF> slotGlobalRects() const;
    // All rings (ring 0 .. activeRingCount-1) slot rects
    QList<QRectF> allSlotGlobalRects() const;
    const QList<RadialSlotItem> &slotsData() const { return m_slots; }
    int activeRingCount() const { return m_activeRingCount; }
    int hitSlotAtGlobal(const QPointF &globalPt, bool magneticSector) const;
    qreal fanOuterRadius() const { return m_outermostRadius; }
    QString activeLabelText() const;
    QList<qreal> computeAttentionAnglesRad();

signals:
    void slotTapped(int slotIndex);
    void slotMiddleClicked(int slotIndex);
    void slotContextMenuRequested(int slotIndex, const QPoint &globalPos);
    void ringCountStepRequested(int delta);
    void dismissedByUser();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QPointF pointerGlobalPos(const QPointF &localPos, const QPointF &eventGlobalPos) const;
    void cancelTrayDwell();
    void recomputeFanLayout();
    void recomputeDrilledLayout(const QRect &bounds, qreal scale);
    void paintSlots(QPainter &p, const QPointF &origin, qreal reveal);
    void updateHitMask();
    QRectF labelPillRectLocal() const;

    FloatingBall *m_owner = nullptr;
    Mode m_mode = HiddenMode;
    QList<DrillFrame> m_drillStack;
    QElapsedTimer m_drillCooldown;
    QTimer *m_trayDwellTimer = nullptr;
    QPointF m_tapPressGlobal;
    bool m_tapDragged = false;
    TrayItemInfo m_pendingTrayDwell;
    quint64 m_trayDwellRevision = 0;
    qreal m_progress = 0.0;
    int m_highlightedSlot = -1;
    int m_pressedTapSlot = -1;
    qreal m_dwellProgress = 0.0;
    QPointF m_ballCenterGlobal;
    QPointF m_fingerGlobal;
    QPointF m_crosshairAnchorGlobal;
    qreal m_fanRadius = 104.0;
    qreal m_outermostRadius = 104.0;
    qreal m_slotDiameter = 52.0;
    int m_activeRingCount = 1;
    QList<qreal> m_ringRadii;
    QList<RadialSlotItem> m_slots;
};

#endif // RADIALFAN_H
