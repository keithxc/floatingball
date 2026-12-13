#pragma once

#include "adaptive_ui.h"
#include "appdock.h"
#include "uiicons.h"

#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>

namespace AppLauncherPrivate {

class AppGridTile final : public QToolButton
{
public:
    AppGridTile(const DockAppEntry &entry, QWidget *parent = nullptr)
        : QToolButton(parent), m_running(entry.running), m_active(entry.active), m_pinned(entry.pinned)
    {
        setObjectName(QStringLiteral("appTile"));
        setAttribute(Qt::WA_Hover, true);
        setAttribute(Qt::WA_MacShowFocusRect, false);
        setAutoFillBackground(false);
        setProperty("panelKeyboardFocusStyle", true);
        setStyleSheet(QStringLiteral("QToolButton#appTile { background:transparent; border:none; outline:none; }"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setToolButtonStyle(Qt::ToolButtonIconOnly);
        setIconSize(QSize(40, 40));
        setIcon(entry.icon.isNull() ? FloatingIcons::make(FloatingIcons::Overview, QColor("#cbd5e1"), 40) : entry.icon);
        setAccessibleName(entry.name);
        const QString detail = entry.genericName.isEmpty() ? entry.name
            : QStringLiteral("%1 · %2").arg(entry.name, entry.genericName);
        setToolTip(QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped()));

        auto *tileLayout = new QVBoxLayout(this);
        tileLayout->setContentsMargins(6, 9, 6, 13);
        tileLayout->setSpacing(6);
        tileLayout->addSpacing(kWellSize); // Reserve the frosted squircle icon well above the caption.

        auto *caption = new QLabel(this);
        caption->setObjectName(QStringLiteral("appTileCaption"));
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        caption->setAlignment(Qt::AlignCenter);
        QFont cf = font();
        if (cf.pointSizeF() > 0.0) cf.setPointSizeF(qMax(8.5, cf.pointSizeF() * 0.92));
        else if (cf.pixelSize() > 0) cf.setPixelSize(qMax(10, qRound(cf.pixelSize() * 0.92)));
        cf.setWeight(QFont::Medium);
        caption->setFont(cf);
        AdaptiveUi::configureElidedDataLabel(caption, entry.name);
        tileLayout->addWidget(caption);
    }

    QSize sizeHint() const override
    {
        const int captionH = fontMetrics().height();
        return QSize(qMax(92, fontMetrics().horizontalAdvance(QStringLiteral("MMMMMM")) + 16),
                     9 + kWellSize + 6 + captionH + 13);
    }

    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave
            || e->type() == QEvent::DynamicPropertyChange) {
            update();
        }
        return QToolButton::event(e);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);

        const bool hovered = isEnabled() && (underMouse() || isDown());
        const bool firstMatch = property("firstMatch").toBool();

        // Smooth anti-aliased tile backdrop on hover / first search match / keyboard focus
        const QRectF tileRect = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
        QPainterPath tilePath;
        tilePath.addRoundedRect(tileRect, 14.0, 14.0);
        if (firstMatch) {
            p.setBrush(QColor(56, 189, 248, hovered ? 46 : 32));
            p.setPen(QPen(QColor(125, 211, 252, hovered ? 165 : 128), 1.0));
            p.drawPath(tilePath);
        } else if (hovered) {
            p.setBrush(QColor(255, 255, 255, isDown() ? 30 : 18));
            p.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
            p.drawPath(tilePath);
        }
        if (hasFocus() && isEnabled()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(124, 200, 255, 220), 1.35));
            p.drawPath(tilePath);
        }

        // Uniform frosted squircle icon well gives ragged app silhouettes cohesive visual rhythm
        const QRectF well((width() - kWellSize) * 0.5, 9.0, kWellSize, kWellSize);
        QPainterPath wellPath;
        wellPath.addRoundedRect(well, 14.0, 14.0);
        p.setBrush(firstMatch ? QColor(56, 189, 248, 22)
                              : (hovered ? QColor(255, 255, 255, 16) : QColor(255, 255, 255, 9)));
        p.setPen(QPen(firstMatch ? QColor(125, 211, 252, 72)
                                 : (hovered ? QColor(255, 255, 255, 36) : QColor(255, 255, 255, 18)),
                      1.0));
        p.drawPath(wellPath);

        const int iconDim = 40;
        const QRect iconRect(qRound(well.center().x() - iconDim * 0.5),
                             qRound(well.center().y() - iconDim * 0.5),
                             iconDim, iconDim);
        icon().paint(&p, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

        if (m_pinned) {
            // Crisp amber Lucide Star micro-badge anchored cleanly to the icon well's top-right corner
            const qreal badgeD = 16.0;
            const QRectF badgeRect(well.right() - badgeD * 0.55,
                                   well.top() - badgeD * 0.25,
                                   badgeD, badgeD);
            p.setBrush(QColor(15, 22, 34, 236));
            p.setPen(QPen(QColor(251, 191, 36, 185), 1.0));
            p.drawEllipse(badgeRect);
            const QRectF starRect = badgeRect.adjusted(3.5, 3.5, -3.5, -3.5);
            FloatingIcons::draw(p, FloatingIcons::Star, starRect, QColor(QStringLiteral("#fbbf24")), 2.1);
        }

        if (m_running) {
            // Refined macOS Dock / Tahoe running indicator cleanly below the caption
            p.setPen(Qt::NoPen);
            if (m_active) {
                p.setBrush(QColor(QStringLiteral("#7cc8ff")));
                p.drawRoundedRect(QRectF(width() * 0.5 - 8.0, height() - 6.5, 16.0, 3.0), 1.5, 1.5);
            } else {
                p.setBrush(QColor(148, 197, 255, 195));
                p.drawEllipse(QPointF(width() * 0.5, height() - 5.0), 2.3, 2.3);
            }
        }
    }

private:
    static constexpr int kWellSize = 54;
    bool m_running = false;
    bool m_active = false;
    bool m_pinned = false;
};

} // namespace AppLauncherPrivate
