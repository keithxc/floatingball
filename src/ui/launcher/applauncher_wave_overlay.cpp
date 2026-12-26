#include "applauncher_wave.h"
#include "motionpreferences.h"
#include "uikit_widgets.h"
#include "uilanguage.h"

#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QtMath>
#include <cmath>

namespace AppLauncherWave {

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

    const qreal amp = m_ampSpring.value; // may gently overshoot >1.0 or recoil slightly <0.0
    const qreal ampVis = qBound(0.0, amp, 1.25);
    const qreal idlePx = qBound(8.5, slot * 0.62, 12.5);
    const qreal peakPx = idlePx * 1.78;
    const qreal refAxis = m_axisSeeded ? m_axisSpring.value
                                       : (m_locked ? (pad + (m_activeBucketIdx + 0.5) * slot) : m_touchAxisPos);
    const qreal pillAxis = m_axisSeeded ? m_pillAxisSpring.value : refAxis;

    QFont railFont = UiKit::DesignTokens::monospaceFont(QFont::Bold);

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
            p.setPen(m_cancelled ? QColor(QStringLiteral("#64748b")) : UiKit::DesignTokens::accentTeal());
        } else if (b.letter == kSectionPinned) {
            p.setPen(UiKit::DesignTokens::accentAmber());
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
                              : (m_locked ? UiKit::DesignTokens::accentTeal()
                                          : UiKit::DesignTokens::accentSky()), 1.35));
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
        p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8")) : UiKit::DesignTokens::accentTeal());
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
                         : (m_locked ? UiKit::DesignTokens::accentTeal()
                                     : UiKit::DesignTokens::accentSky()));
    const QString elidedHint = QFontMetricsF(hf, this).elidedText(hint, Qt::ElideRight, textW);
    p.drawText(QRectF(textLeft, pillRect.top() + 36.0, textW, 18.0),
               Qt::AlignLeft | Qt::AlignVCenter, elidedHint);
    p.restore();
}

} // namespace AppLauncherWave
