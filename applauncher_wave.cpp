#include "applauncher_wave.h"
#include "uilanguage.h"

#include <QCollator>
#include <QFont>
#include <QFontMetricsF>
#include <QLocale>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace AppLauncherWave {
namespace {

constexpr qreal kWaveSigmaPx = 44.0;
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

qreal railPadding(qreal height)
{
    return qMin(10.0, qMax(0.0, height / 6.0));
}

qreal railHeight(qreal height)
{
    return height > 0.0 ? qMax(1.0, height - 2.0 * railPadding(height)) : 1.0;
}

int railBucket(qreal y, qreal height, int bucketCount)
{
    if (bucketCount <= 0) return -1;
    const qreal usable = railHeight(height);
    const qreal rel = qBound(0.0, y - railPadding(height), usable);
    const int idx = int(std::floor(rel / (usable / bucketCount)));
    return qBound(0, idx, bucketCount - 1);
}

int railApp(qreal y, qreal height, int bucketCount, int appCount)
{
    if (appCount <= 0 || bucketCount <= 0) return -1;
    const qreal pad = railPadding(height);
    const qreal usable = railHeight(height);
    if (y >= pad + usable) return appCount - 1;
    const qreal rel = qBound(0.0, y - pad, usable);
    const qreal slot = usable / bucketCount;
    const int b = railBucket(y, height, bucketCount);
    const qreal frac = qBound(0.0, (rel - b * slot) / slot, 1.0);
    return qBound(0, int(std::floor(frac * appCount)), appCount - 1);
}

int fineApp(int anchorIndex, qreal deltaY, int appCount)
{
    if (appCount <= 0) return -1;
    const int delta = int(std::lround(deltaY / kFineStepPx));
    return qBound(0, anchorIndex + delta, appCount - 1);
}

// ---- WaveOverlay (full-host transient painter while scrubbing) ----

WaveOverlay::WaveOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAutoFillBackground(false);
    hide();
}

void WaveOverlay::updateState(const QList<LetterBucket> &buckets,
                              bool railOnLeft,
                              int railWidth,
                              int activeBucketIdx,
                              int activeAppIdx,
                              qreal touchY,
                              bool locked,
                              bool cancelled)
{
    m_buckets = buckets;
    m_railOnLeft = railOnLeft;
    m_railWidth = qMax(20, railWidth);
    m_activeBucketIdx = activeBucketIdx;
    m_activeAppIdx = activeAppIdx;
    m_touchY = touchY;
    m_locked = locked;
    m_cancelled = cancelled;
    update();
}

void WaveOverlay::paintEvent(QPaintEvent *)
{
    if (m_buckets.isEmpty() || m_activeBucketIdx < 0 || m_activeBucketIdx >= m_buckets.size()) return;

    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform, true);

    const qreal w = width();
    const qreal h = height();
    const qreal padTop = railPadding(h);
    const qreal usableH = railHeight(h);
    const qreal slotH = usableH / m_buckets.size();
    const qreal baseX = m_railOnLeft ? (m_railWidth * 0.5) : (w - m_railWidth * 0.5);
    const qreal dirSign = m_railOnLeft ? 1.0 : -1.0;

    const qreal idlePx = qBound(9.0, slotH * 0.62, 12.5);
    const qreal peakPx = idlePx * 1.78;
    const qreal refY = m_locked ? (padTop + (m_activeBucketIdx + 0.5) * slotH) : m_touchY;

    QFont railFont(QStringLiteral("monospace"));
    railFont.setStyleHint(QFont::Monospace);
    railFont.setWeight(QFont::Bold);

    for (int i = 0; i < m_buckets.size(); ++i) {
        const LetterBucket &b = m_buckets.at(i);
        const qreal cy = padTop + (i + 0.5) * slotH;
        const qreal dy = cy - refY;
        const qreal wave = std::exp(-(dy * dy) / (2.0 * kWaveSigmaPx * kWaveSigmaPx));
        const qreal cx = baseX + dirSign * (wave * kWaveMaxShiftPx);
        const bool isActive = (i == m_activeBucketIdx);

        if (isActive && !m_cancelled) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(94, 234, 212, 48));
            p.drawEllipse(QPointF(cx, cy), peakPx * 0.72, peakPx * 0.72);
        }

        railFont.setPixelSize(qMax(9, qRound(idlePx + wave * (peakPx - idlePx))));
        p.setFont(railFont);
        if (isActive) {
            p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8")) : QColor(QStringLiteral("#ffffff")));
        } else if (wave > 0.25) {
            p.setPen(m_cancelled ? QColor(QStringLiteral("#64748b")) : tealAccent());
        } else if (b.letter == kSectionPinned) {
            p.setPen(QColor(QStringLiteral("#fbbf24")));
        } else {
            p.setPen(QColor(148, 163, 184, 175));
        }

        const QRectF glyphRect(cx - peakPx, cy - peakPx * 0.8, peakPx * 2.0, peakPx * 1.6);
        p.drawText(glyphRect, Qt::AlignCenter, QString(b.letter));
    }

    // Floating obsidian preview pill (tracks wave peak cleanly without leaving host bounds)
    const LetterBucket &bucket = m_buckets.at(m_activeBucketIdx);
    const DockAppEntry *item = (!bucket.apps.isEmpty() && m_activeAppIdx >= 0 && m_activeAppIdx < bucket.apps.size())
        ? &bucket.apps.at(m_activeAppIdx)
        : nullptr;

    const QString title = m_cancelled
        ? UiLanguage::text("取消")
        : (item ? item->name : QString(bucket.letter));
    const QString hint = m_cancelled
        ? UiLanguage::text("松手取消")
        : (m_locked
               ? UiLanguage::text("已锁定 %1 · %2/%3 · 松手打开")
                     .arg(QString(bucket.letter))
                     .arg(m_activeAppIdx + 1)
                     .arg(bucket.apps.size())
               : UiLanguage::text("松手打开 · 向内拉锁定精挑"));

    const qreal pillH = 54.0;
    const qreal railClearance = m_railWidth + kWaveMaxShiftPx + 14.0;
    const qreal pillW = qBound(168.0, w - railClearance - 14.0, 268.0);
    const qreal leftX = m_railOnLeft ? railClearance : qMax(10.0, w - railClearance - pillW);
    const qreal topY = qBound(8.0, refY - pillH * 0.5, qMax(8.0, h - pillH - 8.0));
    const QRectF pillRect(leftX, topY, pillW, pillH);

    QPainterPath pillPath;
    pillPath.addRoundedRect(pillRect, 14.0, 14.0);
    p.setBrush(QColor(14, 20, 28, 242));
    p.setPen(QPen(m_cancelled ? QColor(148, 163, 184, 130)
                              : (m_locked ? tealAccent() : skyAccent()), 1.25));
    p.drawPath(pillPath);

    // Left badge inside pill: letter or app icon
    const QRectF badgeRect(pillRect.left() + 10.0, pillRect.center().y() - 16.0, 32.0, 32.0);
    p.setBrush(m_cancelled ? QColor(255, 255, 255, 14) : QColor(94, 234, 212, 26));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(badgeRect, 9.0, 9.0);
    if (!m_cancelled && item && !item->icon.isNull()) {
        item->icon.paint(&p, badgeRect.adjusted(4, 4, -4, -4).toRect(), Qt::AlignCenter);
    } else {
        QFont bf = railFont;
        bf.setPixelSize(16);
        p.setFont(bf);
        p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8")) : tealAccent());
        p.drawText(badgeRect, Qt::AlignCenter, m_cancelled ? QStringLiteral("×") : QString(bucket.letter));
    }

    // Title + compact status hint
    const qreal textLeft = badgeRect.right() + 10.0;
    const qreal textW = qMax(10.0, pillRect.right() - textLeft - 10.0);
    QFont tf = font();
    tf.setWeight(QFont::DemiBold);
    tf.setPixelSize(13);
    p.setFont(tf);
    p.setPen(m_cancelled ? QColor(QStringLiteral("#cbd5e1")) : QColor(QStringLiteral("#f8fafc")));
    const QString elidedTitle = QFontMetricsF(tf, this).elidedText(title, Qt::ElideRight, textW);
    p.drawText(QRectF(textLeft, pillRect.top() + 8.0, textW, 20.0),
               Qt::AlignLeft | Qt::AlignVCenter, elidedTitle);

    QFont hf = font();
    hf.setPixelSize(10);
    hf.setWeight(QFont::Medium);
    p.setFont(hf);
    p.setPen(m_cancelled ? QColor(QStringLiteral("#94a3b8"))
                         : (m_locked ? tealAccent() : skyAccent()));
    const QString elidedHint = QFontMetricsF(hf, this).elidedText(hint, Qt::ElideRight, textW);
    p.drawText(QRectF(textLeft, pillRect.top() + 29.0, textW, 18.0),
               Qt::AlignLeft | Qt::AlignVCenter, elidedHint);
}

// ---- AlphabetWaveRail ----

AlphabetWaveRail::AlphabetWaveRail(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("launcherWaveRail"));
    setFixedWidth(26);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::NoFocus);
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
        m_overlay->hide();
    }
}

void AlphabetWaveRail::setRailOnLeft(bool left)
{
    if (m_railOnLeft == left) return;
    m_railOnLeft = left;
    update();
}

void AlphabetWaveRail::setBuckets(const QList<LetterBucket> &buckets)
{
    const bool wasScrubbing = m_scrubbing;
    resetScrub();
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
    if (!m_scrubbing) return;
    resetScrub();
    if (onScrubCancel) onScrubCancel();
}

void AlphabetWaveRail::paintEvent(QPaintEvent *)
{
    if (m_buckets.isEmpty() || m_scrubbing) return; // WaveOverlay paints active wave letters

    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);

    const qreal w = width();
    const qreal h = height();
    const qreal padTop = railPadding(h);
    const qreal usableH = railHeight(h);
    const qreal slotH = usableH / m_buckets.size();

    // Subtle frosted rail track
    const QRectF track(3.0, qMax(2.0, padTop - 4.0), w - 6.0, qMax(8.0, usableH + 8.0));
    QPainterPath trackPath;
    trackPath.addRoundedRect(track, track.width() * 0.5, track.width() * 0.5);
    p.setBrush(QColor(255, 255, 255, underMouse() ? 16 : 9));
    p.setPen(QPen(QColor(255, 255, 255, underMouse() ? 32 : 16), 1.0));
    p.drawPath(trackPath);

    QFont railFont(QStringLiteral("monospace"));
    railFont.setStyleHint(QFont::Monospace);
    railFont.setWeight(QFont::Bold);
    const int px = qBound(8, qRound(slotH * 0.62), 12);
    railFont.setPixelSize(px);
    p.setFont(railFont);

    for (int i = 0; i < m_buckets.size(); ++i) {
        const LetterBucket &b = m_buckets.at(i);
        const qreal cy = padTop + (i + 0.5) * slotH;
        const bool isHighlighted = !m_highlightedLetter.isNull() && b.letter == m_highlightedLetter;
        if (isHighlighted) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(94, 234, 212, 48));
            p.drawEllipse(QPointF(w * 0.5, cy), 8.5, 8.5);
            p.setPen(QColor(QStringLiteral("#ffffff")));
        } else if (b.letter == kSectionPinned) {
            p.setPen(QColor(QStringLiteral("#fbbf24")));
        } else {
            p.setPen(QColor(203, 213, 225, underMouse() ? 220 : 165));
        }
        p.drawText(QRectF(0.0, cy - slotH * 0.5, w, slotH), Qt::AlignCenter, QString(b.letter));
    }
}

void AlphabetWaveRail::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_buckets.isEmpty()) {
        QWidget::mousePressEvent(event);
        return;
    }
    m_scrubbing = true;
    m_letterLocked = false;
    m_cancelled = false;
    m_downTimer.restart();
    m_downPos = m_curPos = event->position();
    m_activeBucketIdx = -1;
    m_activeAppIdx = -1;
    updateFromLocalPos(m_curPos);
    syncOverlay();
    update();
    event->accept();
}

void AlphabetWaveRail::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_scrubbing) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    m_curPos = event->position();
    updateFromLocalPos(m_curPos);
    syncOverlay();
    event->accept();
}

void AlphabetWaveRail::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_scrubbing || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    m_curPos = event->position();
    updateFromLocalPos(m_curPos);
    finishScrub(m_curPos);
    event->accept();
}

void AlphabetWaveRail::hideEvent(QHideEvent *event)
{
    resetScrub();
    QWidget::hideEvent(event);
}

void AlphabetWaveRail::updateFromLocalPos(const QPointF &pos)
{
    if (m_buckets.isEmpty()) return;
    const qreal hostW = m_overlayHost ? qreal(m_overlayHost->width()) : 380.0;
    // Distance pulled inward from the rail toward the opposite side of the launcher
    const qreal inwardDist = m_railOnLeft ? (pos.x() - width()) : (-pos.x());
    const qreal cancelThreshold = qMax(kLockGearInwardPx + 120.0, hostW - 76.0);
    const bool nowCancelled = inwardDist >= cancelThreshold;
    const bool wantLock = !nowCancelled && (inwardDist >= kLockGearInwardPx);

    m_cancelled = nowCancelled;
    if (!wantLock) {
        m_letterLocked = false;
        const int bIdx = railBucket(pos.y(), height(), m_buckets.size());
        const LetterBucket &bucket = m_buckets.at(bIdx);
        const int aIdx = railApp(pos.y(), height(), m_buckets.size(), bucket.apps.size());
        m_activeBucketIdx = bIdx;
        m_activeAppIdx = aIdx;
    } else {
        if (!m_letterLocked || m_activeBucketIdx < 0 || m_activeBucketIdx >= m_buckets.size()) {
            if (m_activeBucketIdx < 0 || m_activeBucketIdx >= m_buckets.size()) {
                m_activeBucketIdx = railBucket(pos.y(), height(), m_buckets.size());
                m_activeAppIdx = 0;
            }
            m_letterLocked = true;
            m_lockAnchorY = pos.y();
            m_lockAnchorAppIdx = qMax(0, m_activeAppIdx);
        }
        const LetterBucket &bucket = m_buckets.at(m_activeBucketIdx);
        m_activeAppIdx = fineApp(m_lockAnchorAppIdx, pos.y() - m_lockAnchorY, bucket.apps.size());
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
    resetScrub();

    if (wasCancelled || bIdx < 0 || bIdx >= m_buckets.size()) {
        if (onScrubCancel) onScrubCancel();
        return;
    }
    const LetterBucket &bucket = m_buckets.at(bIdx);
    if (elapsed <= kQuickTapMaxMs && dist <= kQuickTapMaxDistPx) {
        if (onScrubQuickTap) onScrubQuickTap(bucket.letter, bucket.apps);
        return;
    }
    if (!bucket.apps.isEmpty() && aIdx >= 0 && aIdx < bucket.apps.size()) {
        if (onScrubCommit) onScrubCommit(bucket.apps.at(aIdx));
    } else if (onScrubCancel) {
        onScrubCancel();
    }
}

void AlphabetWaveRail::resetScrub()
{
    m_scrubbing = false;
    m_letterLocked = false;
    m_cancelled = false;
    m_activeBucketIdx = -1;
    m_activeAppIdx = -1;
    if (m_overlay) m_overlay->hide();
    update();
}

void AlphabetWaveRail::syncOverlay()
{
    if (!m_overlay || !m_overlayHost) return;
    if (!m_scrubbing) {
        m_overlay->hide();
        return;
    }
    m_overlay->setGeometry(m_overlayHost->rect());
    const QPointF hostPt = mapTo(m_overlayHost, m_curPos);
    m_overlay->updateState(m_buckets, m_railOnLeft, width(),
                           m_activeBucketIdx, m_activeAppIdx,
                           hostPt.y(), m_letterLocked, m_cancelled);
    m_overlay->show();
    m_overlay->raise();
}

} // namespace AppLauncherWave
