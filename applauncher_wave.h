#pragma once

#include "appdock.h"

#include <QChar>
#include <QElapsedTimer>
#include <QList>
#include <QPointF>
#include <QPointer>
#include <QWidget>
#include <functional>

namespace AppLauncherWave {

constexpr QChar kSectionPinned = QChar(0x2605); // ★
constexpr QChar kSectionOther = QChar('#');

struct LetterBucket {
    QChar letter;
    QList<DockAppEntry> apps;
};

// Pure A-Z / Chinese Pinyin bucketing & KeyDeck 2-gear wave scrub math (unit-tested).
QChar sectionCharFor(const QString &name);
QList<LetterBucket> buildBuckets(const QList<DockAppEntry> &apps);
qreal railPadding(qreal height);
qreal railHeight(qreal height);
int railBucket(qreal y, qreal height, int bucketCount);
int railApp(qreal y, qreal height, int bucketCount, int appCount);
int fineApp(int anchorIndex, qreal deltaY, int appCount);

// Transparent full-host overlay shown ONLY while actively scrubbing so idle layout has zero sibling overlap.
class WaveOverlay final : public QWidget
{
public:
    explicit WaveOverlay(QWidget *parent = nullptr);

    void updateState(const QList<LetterBucket> &buckets,
                     bool railOnLeft,
                     int railWidth,
                     int activeBucketIdx,
                     int activeAppIdx,
                     qreal touchY,
                     bool locked,
                     bool cancelled);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<LetterBucket> m_buckets;
    bool m_railOnLeft = false;
    int m_railWidth = 26;
    int m_activeBucketIdx = -1;
    int m_activeAppIdx = -1;
    qreal m_touchY = 0.0;
    bool m_locked = false;
    bool m_cancelled = false;
};

// KeyDeck / Niagara-inspired A-Z wave rail that auto-mirrors to the edge closest to the FloatingBall.
class AlphabetWaveRail final : public QWidget
{
public:
    explicit AlphabetWaveRail(QWidget *parent = nullptr);

    void setOverlayHost(QWidget *host);
    void setRailOnLeft(bool left);
    bool railOnLeft() const { return m_railOnLeft; }
    void setBuckets(const QList<LetterBucket> &buckets);
    const QList<LetterBucket> &buckets() const { return m_buckets; }
    void setHighlightedLetter(QChar letter);
    bool isScrubbing() const { return m_scrubbing; }
    void cancelActiveScrub();

    std::function<void(QChar letter, const QList<DockAppEntry> &bucketApps,
                       int appIndex, bool lockedLetter, bool cancelled)> onScrubUpdate;
    std::function<void(const DockAppEntry &app)> onScrubCommit;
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
    void resetScrub();
    void syncOverlay();

    QPointer<QWidget> m_overlayHost;
    QPointer<WaveOverlay> m_overlay;
    QList<LetterBucket> m_buckets;
    bool m_railOnLeft = false;
    QChar m_highlightedLetter;

    bool m_scrubbing = false;
    bool m_letterLocked = false;
    bool m_cancelled = false;
    QElapsedTimer m_downTimer;
    QPointF m_downPos;
    QPointF m_curPos;
    qreal m_lockAnchorY = 0.0;
    int m_lockAnchorAppIdx = 0;
    int m_activeBucketIdx = -1;
    int m_activeAppIdx = -1;
};

} // namespace AppLauncherWave
