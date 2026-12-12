#include "floatingball.h"
#include "uiicons.h"
#include "motionpreferences.h"
#include <QDateTime>
#include <QPainter>
#include <cmath>

void FloatingBall::paintEvent(QPaintEvent *)
{
    const qreal dpr = devicePixelRatioF();
    QPixmap face(QSize(qRound(width() * dpr), qRound(height() * dpr)));
    face.setDevicePixelRatio(dpr);
    face.fill(Qt::transparent);

    QPainter p(&face);
    p.setRenderHint(QPainter::Antialiasing);

    const SystemStatusSnapshot &st = statusMonitor()->snapshot();
    const QString imeFlash = activeImeFlashLabel();
    const QTime now = QTime::currentTime();
    const QString hh = now.toString(QStringLiteral("HH"));
    const QString mm = now.toString(QStringLiteral("mm"));

    // ========================================================================
    // Supplement Morph: Slim Edge Capsule (Vertical on Left/Right, Horizontal on Top/Bottom)
    // ========================================================================
    if (m_edgeTucked || width() != height()) {
        const QRectF capRect = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        const qreal capR = qMin(capRect.width(), capRect.height()) * 0.5;
        const bool vertical = capRect.height() >= capRect.width();

        QLinearGradient bg(capRect.topLeft(), capRect.bottomRight());
        bg.setColorAt(0.0, QColor(34, 40, 52, 238));
        bg.setColorAt(1.0, QColor(16, 20, 28, 246));
        p.setBrush(bg);
        p.setPen(QPen(QColor(124, 200, 255, 92), 1.2));
        p.drawRoundedRect(capRect, capR, capR);

        if (m_statusOrbMode) {
            const QPointF c = capRect.center();
            if (vertical) {
                // Center 2-line 24H zero-padded clock ("09" / "05") or transient IME flash!
                if (!imeFlash.isEmpty()) {
                    QFont f = font();
                    f.setPixelSize(qRound(capRect.width() * 0.48));
                    f.setWeight(QFont::Bold);
                    p.setFont(f);
                    p.setPen(QColor("#7dd3fc"));
                    p.drawText(capRect, Qt::AlignCenter, imeFlash);
                } else {
                    QFont f = font();
                    f.setPixelSize(qMax(10, qRound(capRect.width() * 0.44)));
                    f.setWeight(QFont::Bold);
                    p.setFont(f);
                    p.setPen(QColor("#f8fafc"));
                    p.drawText(QRectF(capRect.left(), c.y() - 16.0, capRect.width(), 16.0), Qt::AlignCenter, hh);
                    p.setPen(QColor("#cbd5e1"));
                    p.drawText(QRectF(capRect.left(), c.y() + 0.5, capRect.width(), 16.0), Qt::AlignCenter, mm);
                }

                // Bottom compact bar (follows top gauge metric)
                StatusOrbRenderer::paintVerticalCapsuleBar(p, capRect, st, m_orbFaceConfig);

                // Project directional message radar dots onto the inner screen-facing edge!
                if (m_orbFaceConfig.showRadarDots) {
                    const qreal innerX = (m_dockSide == DockLeft) ? (capRect.right() - 3.2) : (capRect.left() + 3.2);
                    for (qreal rad : m_attentionAnglesRad) {
                        const qreal normY = qBound(-0.82, std::sin(rad), 0.82);
                        const QPointF dp(innerX, c.y() + normY * (capRect.height() * 0.36));
                        p.setPen(QPen(QColor("#ffffff"), 0.9));
                        p.setBrush(QColor("#ff4d6d"));
                        p.drawEllipse(dp, 3.2, 3.2);
                    }
                }
            } else {
                // Horizontal capsule on Top/Bottom screen edges
                QFont f = font();
                f.setPixelSize(qMax(10, qRound(capRect.height() * 0.46)));
                f.setWeight(QFont::Bold);
                p.setFont(f);
                p.setPen(!imeFlash.isEmpty() ? QColor("#7dd3fc") : QColor("#f8fafc"));
                p.drawText(capRect, Qt::AlignCenter, !imeFlash.isEmpty() ? imeFlash : (hh + QLatin1Char(':') + mm));

                if (m_orbFaceConfig.showRadarDots) {
                    const qreal innerY = (m_dockSide == DockTop) ? (capRect.bottom() - 3.2) : (capRect.top() + 3.2);
                    for (qreal rad : m_attentionAnglesRad) {
                        const qreal normX = qBound(-0.82, std::cos(rad), 0.82);
                        const QPointF dp(c.x() + normX * (capRect.width() * 0.36), innerY);
                        p.setPen(QPen(QColor("#ffffff"), 0.9));
                        p.setBrush(QColor("#ff4d6d"));
                        p.drawEllipse(dp, 3.2, 3.2);
                    }
                }
            }
        }

        p.end();
        QPainter out(this);
        out.setOpacity(qMax(0.58, m_ballOpacity));
        out.drawPixmap(0, 0, face);
        return;
    }

    // ========================================================================
    // Primary Hero Form: Circular Status & 2-Line 24H Clock Ball
    // ========================================================================
    const qreal d = qMax(width(), height());
    const QPointF sphereCenter = QRectF(rect()).center();
    const qreal radius = d * 0.5 - 2.2;
    const QRectF sphereRect(sphereCenter.x() - radius, sphereCenter.y() - radius, radius * 2.0, radius * 2.0);

    // Subtle soft shadow
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 48));
    p.drawEllipse(sphereRect.translated(0, 1.4));

    // Obsidian glass sphere body
    QLinearGradient surface(sphereRect.topLeft(), sphereRect.bottomRight());
    if (m_gestureMode == GestureMoveBall || (!MotionPreferences::reduced() && m_pickupPulse > 0.05)) {
        surface.setColorAt(0.0, QColor(46, 92, 168, 240));
        surface.setColorAt(1.0, QColor(24, 48, 96, 245));
    } else {
        surface.setColorAt(0.0, QColor(42, 46, 56, 236));
        surface.setColorAt(1.0, QColor(20, 23, 30, 244));
    }
    p.setBrush(surface);
    const QColor rimColor = (m_gestureMode == GestureMoveBall || m_orbitVisible || m_bezelTuckArmed)
        ? QColor("#7cc8ff")
        : QColor(255, 255, 255, 62);
    const qreal rimWidth = (m_gestureMode == GestureMoveBall || m_orbitVisible || m_bezelTuckArmed) ? 1.5 : 1.2;
    p.setPen(QPen(rimColor, rimWidth));
    p.drawEllipse(sphereRect);

    // Subtle bezel-hugging cyan morph arc when inward-then-outward bezel tuck is armed
    if (m_bezelTuckArmed && m_dockSide != DockFree) {
        int centerDeg = 0;
        if (m_dockSide == DockLeft) centerDeg = 180;
        else if (m_dockSide == DockTop) centerDeg = 90;
        else if (m_dockSide == DockBottom) centerDeg = 270;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#7dd3fc"), 2.8, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(sphereRect.adjusted(0.8, 0.8, -0.8, -0.8), (centerDeg - 40) * 16, 80 * 16);
    }

    if (m_orbitVisible) {
        const qreal iconDim = d * 0.34;
        FloatingIcons::draw(p, FloatingIcons::Close,
                            QRectF(sphereCenter.x() - iconDim * 0.5, sphereCenter.y() - iconDim * 0.5,
                                   iconDim, iconDim),
                            QColor("#f5f8fd"));
    } else if (m_statusOrbMode) {
        StatusOrbRenderer::paintFace(p, sphereCenter, d, radius, font(), st, hh, mm, imeFlash, m_orbFaceConfig);
    } else {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 130), qMax(1.4, d * 0.036)));
        p.drawEllipse(sphereCenter, d * 0.29, d * 0.29);

        p.setPen(QPen(QColor(255, 255, 255, 235), qMax(1.8, d * 0.048)));
        p.drawEllipse(sphereCenter, d * 0.19, d * 0.19);
    }

    // ★ 7. Directional Message Radar Dots on the Main Ball Rim! ★
    // Each notifying window in the outer rings (or tray attention) projects a crisp dot
    // at its exact expansion bearing angle on the main ball's perimeter!
    if (m_statusOrbMode && m_orbFaceConfig.showRadarDots && !m_attentionAnglesRad.isEmpty()) {
        const qreal rimR = radius * 0.89;
        const qreal dotR = qMax(2.6, d * 0.050);
        for (qreal rad : m_attentionAnglesRad) {
            const QPointF pt(sphereCenter.x() + std::cos(rad) * rimR,
                             sphereCenter.y() + std::sin(rad) * rimR);
            QRadialGradient glow(pt, dotR * 2.3);
            glow.setColorAt(0.0, QColor(255, 77, 109, 215));
            glow.setColorAt(1.0, QColor(255, 77, 109, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(glow);
            p.drawEllipse(pt, dotR * 2.3, dotR * 2.3);

            p.setBrush(QColor("#ff4d6d"));
            p.setPen(QPen(QColor("#ffffff"), 1.0));
            p.drawEllipse(pt, dotR, dotR);
        }
    }

    p.end();

    QPainter out(this);
    out.setOpacity(m_ballOpacity);
    out.drawPixmap(0, 0, face);
}
