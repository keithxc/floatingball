#pragma once

#include "appdock.h"

#include <QChar>
#include <QElapsedTimer>
#include <QList>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QWidget>
#include <cmath>
#include <functional>

class QTimer;

namespace AppLauncherWave {

constexpr QChar kSectionPinned = QChar(0x2605); // ★
constexpr QChar kSectionOther = QChar('#');
inline constexpr qreal kWaveSigmaPx = 46.0;
inline constexpr qreal kWaveMaxShiftPx = 28.0;

enum class RailEdge {
    Right,
    Left,
    Top,
    Bottom
};

inline bool isHorizontalEdge(RailEdge edge)
{
    return edge == RailEdge::Top || edge == RailEdge::Bottom;
}

// Frame-rate-independent underdamped harmonic spring for silky, elastic ("Q弹") UI motion.
struct Spring1D {
    qreal value = 0.0;
    qreal velocity = 0.0;
    qreal target = 0.0;
    qreal stiffness = 440.0;
    qreal damping = 24.0;

    void snap(qreal v)
    {
        value = target = v;
        velocity = 0.0;
    }

    bool step(qreal dtSec, qreal epsPos = 0.002, qreal epsVel = 0.01)
    {
        qreal rem = qBound(0.0, dtSec, 0.05);
        while (rem > 1e-6) {
            const qreal h = qMin(rem, 0.004);
            const qreal accel = stiffness * (target - value) - damping * velocity;
            velocity += accel * h;
            value += velocity * h;
            rem -= h;
        }
        if (std::abs(target - value) <= epsPos && std::abs(velocity) <= epsVel) {
            value = target;
            velocity = 0.0;
            return false;
        }
        return true;
    }
};

struct LetterBucket {
    QChar letter;
    QList<DockAppEntry> apps;
};

enum class BucketMode {
    IncludePinnedInBoth,
    SeparatePinnedSection,
    AlphaOnly
};

// Pure A-Z / Chinese Pinyin bucketing, 4-edge proximity & KeyDeck 2-gear wave scrub math (unit-tested).
RailEdge nearestEdge(const QPoint &anchorGlobal, const QRect &bounds);
QChar sectionCharFor(const QString &name);
QList<LetterBucket> buildBuckets(const QList<DockAppEntry> &apps,
                                 BucketMode mode = BucketMode::IncludePinnedInBoth);
qreal railPadding(qreal span);
qreal railHeight(qreal span);
int railBucket(qreal pos, qreal span, int bucketCount);
int railApp(qreal pos, qreal span, int bucketCount, int appCount);
int fineApp(int anchorIndex, qreal deltaAxis, int appCount);

// Transparent full-host overlay shown ONLY while actively scrubbing or springing back so idle layout has zero overlap.
class WaveOverlay final : public QWidget
{
public:
    explicit WaveOverlay(QWidget *parent = nullptr);

    void updateState(const QList<LetterBucket> &buckets,
                     RailEdge edge,
                     int railThickness,
                     int activeBucketIdx,
                     int activeAppIdx,
                     qreal touchAxisPos,
                     bool locked,
                     bool cancelled);
    void beginRelease();
    void snapHidden();
    bool isAnimatingRelease() const { return m_releasing; }

    std::function<void()> onReleaseFinished;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void ensureTickRunning();
    void stepSprings();
    static bool animateEnabled();

    QList<LetterBucket> m_buckets;
    RailEdge m_edge = RailEdge::Right;
    int m_railThickness = 30;
    int m_activeBucketIdx = -1;
    int m_activeAppIdx = -1;
    qreal m_touchAxisPos = 0.0;
    bool m_locked = false;
    bool m_cancelled = false;
    bool m_releasing = false;
    bool m_axisSeeded = false;

    Spring1D m_ampSpring{0.0, 0.0, 0.0, 500.0, 22.0};
    Spring1D m_axisSpring{0.0, 0.0, 0.0, 620.0, 34.0};
    Spring1D m_pillAxisSpring{0.0, 0.0, 0.0, 380.0, 25.0};
    Spring1D m_pillPopSpring{1.0, 0.0, 1.0, 520.0, 20.0};
    QTimer *m_tickTimer = nullptr;
    QElapsedTimer m_frameClock;
};

// Four-edge KeyDeck / Niagara-inspired A-Z wave scrubber rail with elastic spring physics.
// Docks flush along the FloatingBall's screen edge (vertical on Left/Right, horizontal on Top/Bottom).
// Sliding scrubs smoothly and holds the chosen letter/app on release so the user taps once to open.
class AlphabetWaveRail final : public QWidget
{
public:
    explicit AlphabetWaveRail(QWidget *parent = nullptr);

    void setOverlayHost(QWidget *host);
    void setRailEdge(RailEdge edge);
    RailEdge railEdge() const { return m_railEdge; }
    bool railOnLeft() const { return m_railEdge == RailEdge::Left; }
    void setBuckets(const QList<LetterBucket> &buckets);
    const QList<LetterBucket> &buckets() const { return m_buckets; }
    void setHighlightedLetter(QChar letter);
    bool isScrubbing() const { return m_scrubbing; }
    void cancelActiveScrub();

    // Forwarding hooks so touching pixel-0 of the docked bezel rim seamlessly drives the rail.
    void beginExternalScrub(const QPointF &railLocalPos);
    void moveExternalScrub(const QPointF &railLocalPos);
    void endExternalScrub(const QPointF &railLocalPos);

    std::function<void(QChar letter, const QList<DockAppEntry> &bucketApps,
                       int appIndex, bool lockedLetter, bool cancelled)> onScrubUpdate;
    std::function<void(QChar letter, const QList<DockAppEntry> &bucketApps, int appIndex)> onScrubSelect;
    std::function<void(QChar letter, const QList<DockAppEntry> &bucketApps)> onScrubQuickTap;
    std::function<void()> onScrubCancel;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void updateFromLocalPos(const QPointF &pos);
    void finishScrub(const QPointF &pos);
    void resetScrub(bool animatedRelease = false);
    void syncOverlay();

    QPointer<QWidget> m_overlayHost;
    QPointer<WaveOverlay> m_overlay;
    QList<LetterBucket> m_buckets;
    RailEdge m_railEdge = RailEdge::Right;
    QChar m_highlightedLetter;

    bool m_scrubbing = false;
    bool m_letterLocked = false;
    bool m_cancelled = false;
    QElapsedTimer m_downTimer;
    QPointF m_downPos;
    QPointF m_curPos;
    qreal m_lockAnchorAxis = 0.0;
    int m_lockAnchorAppIdx = 0;
    int m_activeBucketIdx = -1;
    int m_activeAppIdx = -1;
};

} // namespace AppLauncherWave
