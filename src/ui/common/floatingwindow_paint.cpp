#include "floatingwindow.h"
#include <QBrush>
#include <QColor>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRectF>
#include <QVariant>
#include <QWidget>

void FloatingWindow::paintLiquidGlass(QPainter &p, const QRect &widgetRect, double inset, double radius)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);

    const QRectF base = QRectF(widgetRect).adjusted(inset, inset, -inset, -inset);
    bool nativeMacGlass = false;
    if (const auto *w = dynamic_cast<const QWidget *>(p.device())) {
        nativeMacGlass = (w->property("panelBackdropBlurStatus").toString() == QLatin1String("macos-liquid-glass"));
    }

    if (nativeMacGlass) {
        // On macOS 26/27+, native NSGlassEffectView renders real optical refraction,
        // adaptive lensing, specular edge highlights, and concentric shadow. Layer a
        // neutral Obsidian Frosted Glass veil + linear top catch-light so controls stay
        // crisp over bright windows while matching the unified Obsidian glass palette.
        QLinearGradient veil(base.topLeft(), base.bottomRight());
        veil.setColorAt(0.0, QColor(32, 35, 42, 46));
        veil.setColorAt(0.45, QColor(18, 20, 26, 58));
        veil.setColorAt(1.0, QColor(12, 14, 19, 72));
        p.setBrush(veil);
        p.drawRoundedRect(base, radius, radius);

        QPainterPath clip;
        clip.addRoundedRect(base, radius, radius);
        p.save();
        p.setClipPath(clip);
        const qreal sheenH = qMin(40.0, base.height() * 0.22);
        QLinearGradient topCatch(base.topLeft(), QPointF(base.left(), base.top() + sheenH));
        topCatch.setColorAt(0.0, QColor(255, 255, 255, 18));
        topCatch.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setBrush(topCatch);
        p.drawRect(QRectF(base.left(), base.top(), base.width(), sheenH));
        p.restore();

        QLinearGradient rimGrad(base.topLeft(), base.bottomRight());
        rimGrad.setColorAt(0.0, QColor(255, 255, 255, 54));
        rimGrad.setColorAt(0.42, QColor(255, 255, 255, 14));
        rimGrad.setColorAt(1.0, QColor(255, 255, 255, 28));
        p.setPen(QPen(QBrush(rimGrad), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(base.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5, radius - 0.5);
        p.restore();
        return;
    }

    // 1. Tight, clean dark ambient drop-shadow (neutral obsidian, no hazy blue-gray halo)
    struct FeatherStep { qreal expand; int alpha; };
    static const FeatherStep kFeather[] = {
        {5.0, 14}, {2.5, 28}
    };
    for (const FeatherStep &s : kFeather) {
        if (s.expand > inset + 0.5) continue;
        p.setBrush(QColor(0, 0, 0, s.alpha));
        p.drawRoundedRect(base.adjusted(-s.expand, -s.expand + 1.0, s.expand, s.expand + 1.5),
                          radius + s.expand * 0.4, radius + s.expand * 0.4);
    }

    // 2. Neutral Obsidian Frosted Glass body over compositor Gaussian blur
    //    (matches FloatingBall's carbon-obsidian sphere & dark KDE desktop with zero blue wash)
    QLinearGradient glass(base.topLeft(), base.bottomRight());
    glass.setColorAt(0.0, QColor(36, 39, 46, 186));
    glass.setColorAt(0.45, QColor(23, 25, 31, 198));
    glass.setColorAt(1.0, QColor(16, 18, 23, 210));
    p.setBrush(glass);
    p.drawRoundedRect(base, radius, radius);

    // 3. Banding-free top-edge linear specular catch-light (subtle beveled glass sheen)
    {
        QPainterPath clip;
        clip.addRoundedRect(base, radius, radius);
        p.save();
        p.setClipPath(clip);
        const qreal sheenH = qMin(42.0, base.height() * 0.24);
        QLinearGradient topCatch(base.topLeft(), QPointF(base.left(), base.top() + sheenH));
        topCatch.setColorAt(0.0, QColor(255, 255, 255, 16));
        topCatch.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setBrush(topCatch);
        p.drawRect(QRectF(base.left(), base.top(), base.width(), sheenH));
        p.restore();
    }

    // 4. Crisp 1px optical specular inner rim matching FloatingBall's obsidian sphere edge
    QLinearGradient rimGrad(base.topLeft(), base.bottomRight());
    rimGrad.setColorAt(0.0, QColor(255, 255, 255, 62));
    rimGrad.setColorAt(0.40, QColor(255, 255, 255, 16));
    rimGrad.setColorAt(1.0, QColor(255, 255, 255, 28));
    p.setPen(QPen(QBrush(rimGrad), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(base.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5, radius - 0.5);

    p.restore();
}
