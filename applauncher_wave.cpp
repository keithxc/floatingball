#include "applauncher_wave.h"
#include "motionpreferences.h"
#include "uilanguage.h"

#include <QCollator>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLocale>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace AppLauncherWave {
namespace {

constexpr int kRailThicknessPx = 32;
constexpr qreal kWaveSigmaPx = 46.0;
constexpr qreal kWaveMaxShiftPx = 28.0;
constexpr qreal kLockGearInwardPx = 56.0;
constexpr qreal kFineStepPx = 28.0;
constexpr qint64 kQuickTapMaxMs = 175;
constexpr qreal kQuickTapMaxDistPx = 10.0;

QChar hanziPinyinInitial(QChar ch)
{
    static const QCollator collator = [] {
        QCollator c(QLocale(QLocale::Chinese, QLocale::China));
        c.setNumericMode(false);
        return c;
    }();
    // Standard 23 Pinyin initial boundary characters (I/U/V have no initial syllables).
    struct Anchor { char letter; char16_t ch; };
    static constexpr Anchor kAnchors[] = {
        {'A', u'啊'}, {'B', u'芭'}, {'C', u'擦'}, {'D', u'搭'}, {'E', u'蛾'},
        {'F', u'发'}, {'G', u'噶'}, {'H', u'哈'}, {'J', u'击'}, {'K', u'喀'},
        {'L', u'垃'}, {'M', u'妈'}, {'N', u'拿'}, {'O', u'哦'}, {'P', u'啪'},
        {'Q', u'期'}, {'R', u'然'}, {'S', u'撒'}, {'T', u'塌'}, {'W', u'挖'},
        {'X', u'昔'}, {'Y', u'压'}, {'Z', u'匝'}
    };
    const QString s(ch);
    if (collator.compare(s, QString(QChar(kAnchors[0].ch))) < 0) return kSectionOther;
    char best = 'A';
    for (const Anchor &a : kAnchors) {
        if (collator.compare(s, QString(QChar(a.ch))) >= 0) best = a.letter;
        else break;
    }
    return QChar(best);
}

QColor tealAccent() { return QColor(QStringLiteral("#5eead4")); }
QColor skyAccent() { return QColor(QStringLiteral("#7cc8ff")); }

} // namespace

RailEdge nearestEdge(const QPoint &anchorGlobal, const QRect &bounds)
{
    if (!bounds.isValid() || bounds.width() <= 0 || bounds.height() <= 0)
        return RailEdge::Right;
    const qreal rxRight = qreal(qAbs(bounds.right() - anchorGlobal.x())) / qreal(bounds.width());
    const qreal rxLeft = qreal(qAbs(anchorGlobal.x() - bounds.left())) / qreal(bounds.width());
    const qreal ryBottom = qreal(qAbs(bounds.bottom() - anchorGlobal.y())) / qreal(bounds.height());
    const qreal ryTop = qreal(qAbs(anchorGlobal.y() - bounds.top())) / qreal(bounds.height());

    // Tie-break order: Right > Left > Bottom > Top (matching FloatingBall default right-dock bias).
    RailEdge best = RailEdge::Right;
    qreal bestDist = rxRight;
    if (rxLeft < bestDist) { bestDist = rxLeft; best = RailEdge::Left; }
    if (ryBottom < bestDist) { bestDist = ryBottom; best = RailEdge::Bottom; }
    if (ryTop < bestDist) { best = RailEdge::Top; }
    return best;
}

QChar sectionCharFor(const QString &name)
{
    const QString trimmed = name.trimmed();
    for (const QChar c : trimmed) {
        if (c.isSpace()) continue;
        if (c.unicode() < 128) {
            if (c.isLetter()) return c.toUpper();
            if (c.isDigit()) return kSectionOther;
            continue;
        }
        // Basic Latin / accented Latin letters -> strip diacritics via NFKD
        const QString decomp = QString(c).normalized(QString::NormalizationForm_KD);
        if (!decomp.isEmpty() && decomp.at(0).unicode() < 128 && decomp.at(0).isLetter())
            return decomp.at(0).toUpper();
        // CJK Unified Ideographs -> Pinyin initial A-Z
        const ushort u = c.unicode();
        if ((u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3400 && u <= 0x4DBF))
            return hanziPinyinInitial(c);
        return kSectionOther;
    }
    return kSectionOther;
}

QList<LetterBucket> buildBuckets(const QList<DockAppEntry> &apps)
{
    QList<LetterBucket> result;
    QList<DockAppEntry> pinned;
    QMap<QChar, QList<DockAppEntry>> byLetter;
    QList<DockAppEntry> other;

    for (const DockAppEntry &e : apps) {
        if (e.pinned) pinned.append(e);
        const QChar sec = sectionCharFor(e.name);
        if (sec >= QLatin1Char('A') && sec <= QLatin1Char('Z')) byLetter[sec].append(e);
        else other.append(e);
    }

    auto sortAlpha = [](QList<DockAppEntry> &list) {
        static const QCollator collator = [] {
            QCollator c(QLocale(QLocale::Chinese, QLocale::China));
            c.setCaseSensitivity(Qt::CaseInsensitive);
            return c;
        }();
        std::stable_sort(list.begin(), list.end(), [](const DockAppEntry &a, const DockAppEntry &b) {
            return collator.compare(a.name, b.name) < 0;
        });
    };

    if (!pinned.isEmpty()) result.append({kSectionPinned, pinned});
    for (auto it = byLetter.begin(); it != byLetter.end(); ++it) {
        sortAlpha(it.value());
        result.append({it.key(), it.value()});
    }
    if (!other.isEmpty()) {
        sortAlpha(other);
        result.append({kSectionOther, other});
    }
    return result;
}

qreal railPadding(qreal span)
{
    return qMin(10.0, qMax(0.0, span / 6.0));
}

qreal railHeight(qreal span)
{
    return span > 0.0 ? qMax(1.0, span - 2.0 * railPadding(span)) : 1.0;
}

int railBucket(qreal pos, qreal span, int bucketCount)
{
    if (bucketCount <= 0) return -1;
    const qreal usable = railHeight(span);
    const qreal rel = qBound(0.0, pos - railPadding(span), usable);
    const int idx = int(std::floor(rel / (usable / bucketCount)));
    return qBound(0, idx, bucketCount - 1);
}

int railApp(qreal pos, qreal span, int bucketCount, int appCount)
{
    if (appCount <= 0 || bucketCount <= 0) return -1;
    const qreal pad = railPadding(span);
    const qreal usable = railHeight(span);
    if (pos >= pad + usable) return appCount - 1;
    const qreal rel = qBound(0.0, pos - pad, usable);
    const qreal slot = usable / bucketCount;
    const int b = railBucket(pos, span, bucketCount);
    const qreal frac = qBound(0.0, (rel - b * slot) / slot, 1.0);
    return qBound(0, int(std::floor(frac * appCount)), appCount - 1);
}

int fineApp(int anchorIndex, qreal deltaAxis, int appCount)
{
    if (appCount <= 0) return -1;
    const int delta = int(std::lround(deltaAxis / kFineStepPx));
    return qBound(0, anchorIndex + delta, appCount - 1);
}

// ---- WaveOverlay (full-host transient elastic spring painter while scrubbing / recoiling) ----

WaveOverlay::WaveOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAutoFillBackground(false);
    m_tickTimer = new QTimer(this);
    m_tickTimer->setTimerType(Qt::PreciseTimer);
    m_tickTimer->setInterval(8); // ~120Hz silky spring integration
    connect(m_tickTimer, &QTimer::timeout, this, &WaveOverlay::stepSprings);
    hide();
}

bool WaveOverlay::animateEnabled()
{
    return !MotionPreferences::reduced()
        && QGuiApplication::platformName() != QLatin1String("offscreen");
}

void WaveOverlay::ensureTickRunning()
{
    if (!m_tickTimer->isActive()) {
        m_frameClock.restart();
        m_tickTimer->start();
    }
}

void WaveOverlay::updateState(const QList<LetterBucket> &buckets,
                              RailEdge edge,
                              int railThickness,
                              int activeBucketIdx,
                              int activeAppIdx,
                              qreal touchAxisPos,
                              bool locked,
                              bool cancelled)
{
    const bool selectionChanged = (activeBucketIdx != m_activeBucketIdx)
        || (activeAppIdx != m_activeAppIdx)
        || (locked != m_locked);
    const bool wasHiddenOrReleasing = !isVisible() || m_releasing;

    m_buckets = buckets;
    m_edge = edge;
    m_railThickness = qMax(22, railThickness);
    m_activeBucketIdx = activeBucketIdx;
    m_activeAppIdx = activeAppIdx;
    m_touchAxisPos = touchAxisPos;
    m_locked = locked;
    m_cancelled = cancelled;
    m_releasing = false;

    const bool horiz = isHorizontalEdge(m_edge);
    const qreal span = horiz ? qreal(width()) : qreal(height());
    const qreal pad = railPadding(span);
    const qreal slot = m_buckets.isEmpty() ? 1.0 : (railHeight(span) / m_buckets.size());
    const qreal targetAxis = (m_locked && m_activeBucketIdx >= 0)
        ? (pad + (m_activeBucketIdx + 0.5) * slot)
        : m_touchAxisPos;

    if (!animateEnabled()) {
        m_ampSpring.snap(1.0);
        m_axisSpring.snap(targetAxis);
        m_pillAxisSpring.snap(targetAxis);
        m_pillPopSpring.snap(1.0);
        m_axisSeeded = true;
        if (m_tickTimer->isActive()) m_tickTimer->stop();
        update();
        return;
    }

    if (wasHiddenOrReleasing || !m_axisSeeded) {
        m_axisSpring.snap(targetAxis);
        m_pillAxisSpring.snap(targetAxis);
        m_axisSeeded = true;
        if (!isVisible()) {
            m_ampSpring.value = 0.0;
            m_ampSpring.velocity = 3.2; // crisp elastic pop-out impulse
        }
        m_pillPopSpring.value = 0.90;
        m_pillPopSpring.velocity = 2.8;
    } else if (selectionChanged && !m_cancelled) {
        // Subtle tactile Taptic-style pop on every bucket/app detent change
        m_pillPopSpring.velocity = qMin(m_pillPopSpring.velocity + 2.2, 4.2);
    }

    m_ampSpring.target = 1.0;
    m_axisSpring.target = targetAxis;
    m_pillAxisSpring.target = targetAxis;
    m_pillPopSpring.target = 1.0;
    ensureTickRunning();
    update();
}

void WaveOverlay::beginRelease()
{
    if (!isVisible()) return;
    if (!animateEnabled()) {
        snapHidden();
        if (onReleaseFinished) onReleaseFinished();
        return;
    }
    m_releasing = true;
    m_ampSpring.target = 0.0;
    m_pillPopSpring.target = 0.88;
    ensureTickRunning();
    update();
}

void WaveOverlay::snapHidden()
{
    if (m_tickTimer && m_tickTimer->isActive()) m_tickTimer->stop();
    m_releasing = false;
    m_axisSeeded = false;
    m_ampSpring.snap(0.0);
    m_pillPopSpring.snap(1.0);
    hide();
}

void WaveOverlay::stepSprings()
{
    const qreal dt = m_frameClock.isValid()
        ? qBound(0.001, m_frameClock.restart() / 1000.0, 0.033)
        : 0.008;

    const bool a = m_ampSpring.step(dt, 0.003, 0.015);
    const bool x = m_axisSpring.step(dt, 0.25, 0.5);
    const bool px = m_pillAxisSpring.step(dt, 0.25, 0.5);
    const bool pop = m_pillPopSpring.step(dt, 0.002, 0.01);

    if (m_releasing && !a && std::abs(m_ampSpring.value) <= 0.01) {
        snapHidden();
        if (onReleaseFinished) onReleaseFinished();
        return;
    }
    if (!a && !x && !px && !pop) {
        m_tickTimer->stop();
    }
    update();
}

void WaveOverlay::paintEvent(QPaintEvent *)
{
    if (m_buckets.isEmpty() || m_activeBucketIdx < 0 || m_activeBucketIdx >= m_buckets.size()) return;

    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform, true);

    const qreal w = width();
    const qreal h = height();
    const bool horiz = isHorizontalEdge(m_edge);
    const qreal span = horiz ? w : h;
    const qreal pad = railPadding(span);
    const qreal usable = railHeight(span);
    const qreal slot = usable / m_buckets.size();

    const qreal baseCross = (m_edge == RailEdge::Left || m_edge == RailEdge::Top)
        ? (m_railThickness * 0.5)
        : ((horiz ? h : w) - m_railThickness * 0.5);
    const qreal dirSign = (m_edge == RailEdge::Left || m_edge == RailEdge::Top) ? 1.0 : -1.0;

    const qreal amp = m_ampSpring.value; // may gently overshoot >1.0 or recoil slightly <0.0!
    const qreal ampVis = qBound(0.0, amp, 1.25);
    const qreal idlePx = qBound(8.5, slot * 0.62, 12.5);
    const qreal peakPx = idlePx * 1.78;
    const qreal refAxis = m_axisSeeded ? m_axisSpring.value
                                       : (m_locked ? (pad + (m_activeBucketIdx + 0.5) * slot) : m_touchAxisPos);
    const qreal pillAxis = m_axisSeeded ? m_pillAxisSpring.value : refAxis;

    QFont railFont(QStringLiteral("monospace"));
    railFont.setStyleHint(QFont::Monospace);
    railFont.setWeight(QFont::Bold);

    for (int i = 0; i < m_buckets.size(); ++i) {
        const LetterBucket &b = m_buckets.at(i);
        const qreal cAxis = pad + (i + 0.5) * slot;
        const qreal dAxis = cAxis - refAxis;
        const qreal wave = std::exp(-(dAxis * dAxis) / (2.0 * kWaveSigmaPx * kWaveSigmaPx));
        const qreal effWave = wave * amp;
        const qreal cCross = baseCross + dirSign * (effWave * kWaveMaxShiftPx);
        const qreal cx = horiz ? cAxis : cCross;
        const qreal cy = horiz ? cCross : cAxis;
        const bool isActive = (i == m_activeBucketIdx);

        if (isActive && !m_cancelled && ampVis > 0.05) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(94, 234, 212, qRound(48.0 * qMin(1.0, ampVis))));
            const qreal haloR = (idlePx * 0.65) + (peakPx * 0.72 - idlePx * 0.65) * ampVis;
            p.drawEllipse(QPointF(cx, cy), haloR, haloR);
        }

        const qreal pxSize = idlePx + qMax(0.0, effWave) * (peakPx - idlePx);
        railFont.setPixelSize(qMax(8, qRound(pxSize)));
        p.setFont(railFont);
        if (isActive) {
            p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8")) : QColor(QStringLiteral("#ffffff")));
        } else if (wave * ampVis > 0.25) {
            p.setPen(m_cancelled ? QColor(QStringLiteral("#64748b")) : tealAccent());
        } else if (b.letter == kSectionPinned) {
            p.setPen(QColor(QStringLiteral("#fbbf24")));
        } else {
            p.setPen(QColor(148, 163, 184, 175));
        }

        const QRectF glyphRect(cx - peakPx, cy - peakPx * 0.8, peakPx * 2.0, peakPx * 1.6);
        p.drawText(glyphRect, Qt::AlignCenter, QString(b.letter));
    }

    // Floating obsidian preview pill (elastic pop-in, smooth follow-through, gentle fade-out on release)
    const qreal pillAlpha = qBound(0.0, amp * 1.25, 1.0);
    if (pillAlpha <= 0.02) return;

    const LetterBucket &bucket = m_buckets.at(m_activeBucketIdx);
    const DockAppEntry *item = (!bucket.apps.isEmpty() && m_activeAppIdx >= 0 && m_activeAppIdx < bucket.apps.size())
        ? &bucket.apps.at(m_activeAppIdx)
        : nullptr;

    const QString title = m_cancelled
        ? UiLanguage::text("取消")
        : (item ? item->name : QString(bucket.letter));
    const QString hint = m_cancelled
        ? UiLanguage::text("松手返回全部")
        : (m_locked
               ? UiLanguage::text("已锁定 %1 · %2/%3 · 松手定位")
                     .arg(QString(bucket.letter))
                     .arg(m_activeAppIdx + 1)
                     .arg(bucket.apps.size())
               : UiLanguage::text("%1 · %2/%3 · 松手定位 · 内拉精挑")
                     .arg(QString(bucket.letter))
                     .arg(qBound(1, m_activeAppIdx + 1, qMax(1, int(bucket.apps.size()))))
                     .arg(bucket.apps.size()));

    const qreal pillH = 64.0;
    const qreal railClearance = m_railThickness + kWaveMaxShiftPx + 14.0;
    QRectF pillRect;
    if (horiz) {
        const qreal pillW = qBound(196.0, w * 0.58, 296.0);
        const qreal leftX = qBound(10.0, pillAxis - pillW * 0.5, qMax(10.0, w - pillW - 10.0));
        const qreal topY = (m_edge == RailEdge::Top)
            ? qMin(railClearance, qMax(8.0, h - pillH - 8.0))
            : qMax(8.0, h - railClearance - pillH);
        pillRect = QRectF(leftX, topY, pillW, pillH);
    } else {
        const qreal pillW = qBound(184.0, w - railClearance - 14.0, 286.0);
        const qreal leftX = (m_edge == RailEdge::Left)
            ? railClearance
            : qMax(10.0, w - railClearance - pillW);
        const qreal topY = qBound(8.0, pillAxis - pillH * 0.5, qMax(8.0, h - pillH - 8.0));
        pillRect = QRectF(leftX, topY, pillW, pillH);
    }

    p.save();
    p.setOpacity(pillAlpha);
    const qreal scale = qBound(0.84, m_pillPopSpring.value * (0.90 + 0.10 * qMin(1.08, ampVis)), 1.12);
    const QPointF pivot = pillRect.center();
    p.translate(pivot);
    p.scale(scale, scale);
    p.translate(-pivot);

    QPainterPath pillPath;
    pillPath.addRoundedRect(pillRect, 16.0, 16.0);
    p.setBrush(QColor(14, 20, 28, 244));
    p.setPen(QPen(m_cancelled ? QColor(148, 163, 184, 130)
                              : (m_locked ? tealAccent() : skyAccent()), 1.35));
    p.drawPath(pillPath);

    // Prominent 44x44 luminous icon badge inside preview pill (36x36 crisp app icon)
    const QRectF badgeRect(pillRect.left() + 10.0, pillRect.center().y() - 22.0, 44.0, 44.0);
    p.setBrush(m_cancelled ? QColor(255, 255, 255, 16) : QColor(255, 255, 255, 22));
    p.setPen(QPen(m_cancelled ? QColor(255, 255, 255, 26) : QColor(94, 234, 212, 72), 1.0));
    p.drawRoundedRect(badgeRect, 11.0, 11.0);
    if (!m_cancelled && item && !item->icon.isNull()) {
        item->icon.paint(&p, badgeRect.adjusted(4, 4, -4, -4).toRect(), Qt::AlignCenter);
    } else {
        QFont bf = railFont;
        bf.setPixelSize(19);
        p.setFont(bf);
        p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8")) : tealAccent());
        p.drawText(badgeRect, Qt::AlignCenter, m_cancelled ? QStringLiteral("×") : QString(bucket.letter));
    }

    // Title + compact status hint
    const qreal textLeft = badgeRect.right() + 11.0;
    const qreal textW = qMax(10.0, pillRect.right() - textLeft - 10.0);
    QFont tf = font();
    tf.setWeight(QFont::DemiBold);
    tf.setPixelSize(15);
    p.setFont(tf);
    p.setPen(m_cancelled ? QColor(QStringLiteral("#cbd5e1")) : QColor(QStringLiteral("#ffffff")));
    const QString elidedTitle = QFontMetricsF(tf, this).elidedText(title, Qt::ElideRight, textW);
    p.drawText(QRectF(textLeft, pillRect.top() + 10.0, textW, 22.0),
               Qt::AlignLeft | Qt::AlignVCenter, elidedTitle);

    QFont hf = font();
    hf.setPixelSize(10);
    hf.setWeight(QFont::Medium);
    p.setFont(hf);
    p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8"))
                         : (m_locked ? tealAccent() : skyAccent()));
    const QString elidedHint = QFontMetricsF(hf, this).elidedText(hint, Qt::ElideRight, textW);
    p.drawText(QRectF(textLeft, pillRect.top() + 36.0, textW, 18.0),
               Qt::AlignLeft | Qt::AlignVCenter, elidedHint);
    p.restore();
}

// ---- AlphabetWaveRail ----

AlphabetWaveRail::AlphabetWaveRail(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("launcherWaveRail"));
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::NoFocus);
    setRailEdge(RailEdge::Right);
}

void AlphabetWaveRail::setOverlayHost(QWidget *host)
{
    m_overlayHost = host;
    if (m_overlay) {
        m_overlay->deleteLater();
        m_overlay = nullptr;
    }
    if (m_overlayHost) {
        m_overlay = new WaveOverlay(m_overlayHost);
        m_overlay->setGeometry(m_overlayHost->rect());
        QPointer<AlphabetWaveRail> self(this);
        m_overlay->onReleaseFinished = [self] {
            if (self) self->update();
        };
        m_overlay->hide();
    }
}

void AlphabetWaveRail::setRailEdge(RailEdge edge)
{
    m_railEdge = edge;
    if (isHorizontalEdge(edge)) {
        setMinimumWidth(0);
        setMaximumWidth(QWIDGETSIZE_MAX);
        setFixedHeight(kRailThicknessPx);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    } else {
        setMinimumHeight(0);
        setMaximumHeight(QWIDGETSIZE_MAX);
        setFixedWidth(kRailThicknessPx);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    }
    updateGeometry();
    update();
}

void AlphabetWaveRail::setBuckets(const QList<LetterBucket> &buckets)
{
    const bool wasScrubbing = m_scrubbing;
    resetScrub(false);
    m_buckets = buckets;
    setVisible(!m_buckets.isEmpty());
    if (wasScrubbing && onScrubCancel) onScrubCancel();
    update();
}

void AlphabetWaveRail::setHighlightedLetter(QChar letter)
{
    if (m_highlightedLetter == letter) return;
    m_highlightedLetter = letter;
    update();
}

void AlphabetWaveRail::cancelActiveScrub()
{
    if (!m_scrubbing) {
        if (m_overlay) m_overlay->snapHidden();
        return;
    }
    resetScrub(false);
    if (onScrubCancel) onScrubCancel();
}

void AlphabetWaveRail::beginExternalScrub(const QPointF &railLocalPos)
{
    if (m_buckets.isEmpty()) return;
    m_scrubbing = true;
    m_letterLocked = false;
    m_cancelled = false;
    m_downTimer.restart();
    m_downPos = m_curPos = railLocalPos;
    m_activeBucketIdx = -1;
    m_activeAppIdx = -1;
    updateFromLocalPos(m_curPos);
    syncOverlay();
    update();
}

void AlphabetWaveRail::moveExternalScrub(const QPointF &railLocalPos)
{
    if (!m_scrubbing) return;
    m_curPos = railLocalPos;
    updateFromLocalPos(m_curPos);
    syncOverlay();
}

void AlphabetWaveRail::endExternalScrub(const QPointF &railLocalPos)
{
    if (!m_scrubbing) return;
    m_curPos = railLocalPos;
    updateFromLocalPos(m_curPos);
    finishScrub(m_curPos);
}

void AlphabetWaveRail::paintEvent(QPaintEvent *)
{
    // While actively scrubbing or springing back, WaveOverlay owns the letters seamlessly.
    if (m_buckets.isEmpty() || m_scrubbing || (m_overlay && m_overlay->isVisible())) return;

    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);

    const qreal w = width();
    const qreal h = height();
    const bool horiz = isHorizontalEdge(m_railEdge);
    const qreal span = horiz ? w : h;
    const qreal pad = railPadding(span);
    const qreal usable = railHeight(span);
    const qreal slot = usable / m_buckets.size();

    // Subtle frosted rail track hugging the docked screen edge
    const QRectF track = horiz
        ? QRectF(qMax(2.0, pad - 4.0), 3.0, qMax(8.0, usable + 8.0), h - 6.0)
        : QRectF(3.0, qMax(2.0, pad - 4.0), w - 6.0, qMax(8.0, usable + 8.0));
    const qreal trackRad = (horiz ? track.height() : track.width()) * 0.5;
    QPainterPath trackPath;
    trackPath.addRoundedRect(track, trackRad, trackRad);
    p.setBrush(QColor(255, 255, 255, underMouse() ? 22 : 13));
    p.setPen(QPen(QColor(255, 255, 255, underMouse() ? 42 : 24), 1.0));
    p.drawPath(trackPath);

    QFont railFont(QStringLiteral("monospace"));
    railFont.setStyleHint(QFont::Monospace);
    railFont.setWeight(QFont::Bold);
    const int px = qBound(8, qRound(slot * 0.64), 13);
    railFont.setPixelSize(px);
    p.setFont(railFont);

    for (int i = 0; i < m_buckets.size(); ++i) {
        const LetterBucket &b = m_buckets.at(i);
        const qreal cAxis = pad + (i + 0.5) * slot;
        const QPointF center = horiz ? QPointF(cAxis, h * 0.5) : QPointF(w * 0.5, cAxis);
        const bool isHighlighted = !m_highlightedLetter.isNull() && b.letter == m_highlightedLetter;
        if (isHighlighted) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(94, 234, 212, 64));
            p.drawEllipse(center, 9.5, 9.5);
            p.setPen(QColor(QStringLiteral("#ffffff")));
        } else if (b.letter == kSectionPinned) {
            p.setPen(QColor(QStringLiteral("#fbbf24")));
        } else {
            p.setPen(QColor(218, 228, 240, underMouse() ? 245 : 196));
        }
        const QRectF cell = horiz
            ? QRectF(cAxis - slot * 0.5, 0.0, slot, h)
            : QRectF(0.0, cAxis - slot * 0.5, w, slot);
        p.drawText(cell, Qt::AlignCenter, QString(b.letter));
    }
}

void AlphabetWaveRail::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_buckets.isEmpty()) {
        QWidget::mousePressEvent(event);
        return;
    }
    beginExternalScrub(event->position());
    event->accept();
}

void AlphabetWaveRail::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_scrubbing) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    moveExternalScrub(event->position());
    event->accept();
}

void AlphabetWaveRail::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_scrubbing || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    endExternalScrub(event->position());
    event->accept();
}

void AlphabetWaveRail::hideEvent(QHideEvent *event)
{
    resetScrub(false);
    QWidget::hideEvent(event);
}

void AlphabetWaveRail::updateFromLocalPos(const QPointF &pos)
{
    if (m_buckets.isEmpty()) return;
    const bool horiz = isHorizontalEdge(m_railEdge);
    const qreal axisPos = horiz ? pos.x() : pos.y();
    const qreal axisSpan = horiz ? qreal(width()) : qreal(height());
    const qreal hostSpan = m_overlayHost
        ? qreal(horiz ? m_overlayHost->height() : m_overlayHost->width())
        : (horiz ? 300.0 : 380.0);

    // Distance pulled inward away from the docked screen edge toward the opposite side of the launcher.
    qreal inwardDist = 0.0;
    switch (m_railEdge) {
    case RailEdge::Right:  inwardDist = -pos.x(); break;
    case RailEdge::Left:   inwardDist = pos.x() - width(); break;
    case RailEdge::Bottom: inwardDist = -pos.y(); break;
    case RailEdge::Top:    inwardDist = pos.y() - height(); break;
    }
    const qreal cancelThreshold = qMax(kLockGearInwardPx + 100.0, hostSpan - 72.0);
    const bool nowCancelled = inwardDist >= cancelThreshold;
    const bool wantLock = !nowCancelled && (inwardDist >= kLockGearInwardPx);

    m_cancelled = nowCancelled;
    if (!wantLock) {
        m_letterLocked = false;
        const int bIdx = railBucket(axisPos, axisSpan, m_buckets.size());
        const LetterBucket &bucket = m_buckets.at(bIdx);
        const int aIdx = railApp(axisPos, axisSpan, m_buckets.size(), bucket.apps.size());
        m_activeBucketIdx = bIdx;
        m_activeAppIdx = aIdx;
    } else {
        if (!m_letterLocked || m_activeBucketIdx < 0 || m_activeBucketIdx >= m_buckets.size()) {
            if (m_activeBucketIdx < 0 || m_activeBucketIdx >= m_buckets.size()) {
                m_activeBucketIdx = railBucket(axisPos, axisSpan, m_buckets.size());
                m_activeAppIdx = 0;
            }
            m_letterLocked = true;
            m_lockAnchorAxis = axisPos;
            m_lockAnchorAppIdx = qMax(0, m_activeAppIdx);
        }
        const LetterBucket &bucket = m_buckets.at(m_activeBucketIdx);
        m_activeAppIdx = fineApp(m_lockAnchorAppIdx, axisPos - m_lockAnchorAxis, bucket.apps.size());
    }

    if (onScrubUpdate && m_activeBucketIdx >= 0 && m_activeBucketIdx < m_buckets.size()) {
        const LetterBucket &bucket = m_buckets.at(m_activeBucketIdx);
        onScrubUpdate(bucket.letter, bucket.apps, m_activeAppIdx, m_letterLocked, m_cancelled);
    }
}

void AlphabetWaveRail::finishScrub(const QPointF &pos)
{
    const qint64 elapsed = m_downTimer.isValid() ? m_downTimer.elapsed() : 999;
    const qreal dist = std::hypot(pos.x() - m_downPos.x(), pos.y() - m_downPos.y());
    const int bIdx = m_activeBucketIdx;
    const int aIdx = m_activeAppIdx;
    const bool wasCancelled = m_cancelled;
    resetScrub(true);

    if (wasCancelled || bIdx < 0 || bIdx >= m_buckets.size()) {
        if (onScrubCancel) onScrubCancel();
        return;
    }
    const LetterBucket &bucket = m_buckets.at(bIdx);
    if (elapsed <= kQuickTapMaxMs && dist <= kQuickTapMaxDistPx) {
        if (onScrubQuickTap) onScrubQuickTap(bucket.letter, bucket.apps);
        return;
    }
    // Slide-to-select & stay: never auto-launch on release; user taps the chosen app once to open.
    if (onScrubSelect) {
        onScrubSelect(bucket.letter, bucket.apps, aIdx);
    }
}

void AlphabetWaveRail::resetScrub(bool animatedRelease)
{
    m_scrubbing = false;
    m_letterLocked = false;
    m_cancelled = false;
    m_activeBucketIdx = -1;
    m_activeAppIdx = -1;
    if (m_overlay) {
        if (animatedRelease) m_overlay->beginRelease();
        else m_overlay->snapHidden();
    }
    update();
}

void AlphabetWaveRail::syncOverlay()
{
    if (!m_overlay || !m_overlayHost) return;
    if (!m_scrubbing) {
        m_overlay->snapHidden();
        return;
    }
    m_overlay->setGeometry(m_overlayHost->rect());
    const QPointF hostPt = mapTo(m_overlayHost, m_curPos);
    const bool horiz = isHorizontalEdge(m_railEdge);
    m_overlay->updateState(m_buckets, m_railEdge, horiz ? height() : width(),
                           m_activeBucketIdx, m_activeAppIdx,
                           horiz ? hostPt.x() : hostPt.y(), m_letterLocked, m_cancelled);
    m_overlay->show();
    m_overlay->raise();
}

} // namespace AppLauncherWave
