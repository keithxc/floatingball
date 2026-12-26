#pragma once

#include "adaptive_ui.h"
#include "appdock.h"
#include "uiicons.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>

namespace AppLauncherPrivate {

// Compact pinned tile for the top 4-5 column favorites mini-grid (~68px tall).
class AppMiniTile final : public QToolButton
{
public:
    AppMiniTile(const DockAppEntry &entry, QWidget *parent = nullptr)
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
        setIcon(entry.icon.isNull() ? FloatingIcons::make(FloatingIcons::Overview, QColor("#e2e8f0"), 36) : entry.icon);
        setAccessibleName(entry.name);
        const QString detail = entry.genericName.isEmpty() ? entry.name
            : QStringLiteral("%1 · %2").arg(entry.name, entry.genericName);
        setToolTip(QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped()));

        auto *tileLayout = new QVBoxLayout(this);
        tileLayout->setContentsMargins(4, 6, 4, 9);
        tileLayout->setSpacing(5);
        tileLayout->addSpacing(kWellSize);

        auto *caption = new QLabel(this);
        caption->setObjectName(QStringLiteral("appTileCaption"));
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        caption->setAlignment(Qt::AlignCenter);
        QFont cf = font();
        if (cf.pointSizeF() > 0.0) cf.setPointSizeF(qMax(8.5, cf.pointSizeF() * 0.86));
        else if (cf.pixelSize() > 0) cf.setPixelSize(qMax(10, qRound(cf.pixelSize() * 0.86)));
        cf.setWeight(QFont::Medium);
        caption->setFont(cf);
        AdaptiveUi::configureElidedDataLabel(caption, entry.name);
        tileLayout->addWidget(caption);
        setMinimumHeight(sizeHint().height());
    }

    QSize sizeHint() const override
    {
        const int captionH = fontMetrics().height();
        return QSize(qMax(76, fontMetrics().horizontalAdvance(QStringLiteral("MMMM")) + 16),
                     6 + kWellSize + 5 + captionH + 9);
    }

    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void changeEvent(QEvent *e) override
    {
        QToolButton::changeEvent(e);
        if (e->type() == QEvent::FontChange || e->type() == QEvent::ApplicationFontChange) {
            setMinimumHeight(sizeHint().height());
            updateGeometry();
        }
    }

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

        if (isDown() && isEnabled()) {
            const QPointF c = QRectF(rect()).center();
            p.translate(c);
            p.scale(0.955, 0.955);
            p.translate(-c);
        }

        const bool hovered = isEnabled() && (underMouse() || isDown());
        const bool scrubSel = property("scrubSelected").toBool();
        const QRectF tileRect = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
        QPainterPath tilePath;
        tilePath.addRoundedRect(tileRect, 11.0, 11.0);
        if (scrubSel) {
            p.setBrush(QColor(26, 62, 60, 220));
            p.setPen(QPen(QColor(94, 234, 212, 200), 1.15));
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

        const QRectF well((width() - kWellSize) * 0.5, 6.0, kWellSize, kWellSize);
        QPainterPath wellPath;
        wellPath.addRoundedRect(well, 13.0, 13.0);
        p.setBrush(scrubSel ? QColor(94, 234, 212, 34)
                            : (hovered ? QColor(255, 255, 255, 26) : QColor(255, 255, 255, 16)));
        p.setPen(QPen(scrubSel ? QColor(94, 234, 212, 120)
                               : (hovered ? QColor(255, 255, 255, 48) : QColor(255, 255, 255, 28)), 1.0));
        p.drawPath(wellPath);

        const int iconDim = 40;
        const QRect iconRect(qRound(well.center().x() - iconDim * 0.5),
                             qRound(well.center().y() - iconDim * 0.5),
                             iconDim, iconDim);
        icon().paint(&p, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

        if (m_pinned) {
            const qreal badgeD = 15.0;
            const QRectF badgeRect(well.right() - badgeD * 0.55, well.top() - badgeD * 0.25, badgeD, badgeD);
            p.setBrush(QColor(15, 22, 34, 240));
            p.setPen(QPen(QColor(251, 191, 36, 200), 1.0));
            p.drawEllipse(badgeRect);
            FloatingIcons::draw(p, FloatingIcons::Star, badgeRect.adjusted(3.0, 3.0, -3.0, -3.0),
                                QColor(QStringLiteral("#fbbf24")), 2.1);
        }

        if (m_running) {
            p.setPen(Qt::NoPen);
            if (m_active) {
                p.setBrush(QColor(QStringLiteral("#7cc8ff")));
                p.drawRoundedRect(QRectF(width() * 0.5 - 6.5, height() - 4.5, 13.0, 2.5), 1.25, 1.25);
            } else {
                p.setBrush(QColor(148, 197, 255, 195));
                p.drawEllipse(QPointF(width() * 0.5, height() - 3.5), 2.0, 2.0);
            }
        }
    }

private:
    static constexpr int kWellSize = 50;
    bool m_running = false;
    bool m_active = false;
    bool m_pinned = false;
};

// High-density single-row app item (~38px tall) for the A-Z list, search results, and wave scrub view.
class AppListRow final : public QToolButton
{
public:
    AppListRow(const DockAppEntry &entry, QWidget *parent = nullptr)
        : QToolButton(parent)
        , m_running(entry.running)
        , m_active(entry.active)
        , m_pinned(entry.pinned)
        , m_generic(entry.genericName)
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
        setIconSize(QSize(32, 32));
        setIcon(entry.icon.isNull() ? FloatingIcons::make(FloatingIcons::Overview, QColor("#e2e8f0"), 30) : entry.icon);
        setAccessibleName(entry.name);
        const QString detail = entry.genericName.isEmpty() ? entry.name
            : QStringLiteral("%1 · %2").arg(entry.name, entry.genericName);
        setToolTip(QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped()));

        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(8, 5, 26, 5); // Right inset leaves room for running dot / enter arrow
        row->setSpacing(0);
        row->addSpacing(kWellSize + 11);

        auto *caption = new QLabel(this);
        caption->setObjectName(QStringLiteral("appTileCaption"));
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        caption->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        QFont cf = font();
        if (cf.pointSizeF() > 0.0) cf.setPointSizeF(qMax(9.0, cf.pointSizeF() * 0.98));
        else if (cf.pixelSize() > 0) cf.setPixelSize(qMax(12, qRound(cf.pixelSize() * 0.98)));
        cf.setWeight(QFont::Medium);
        caption->setFont(cf);
        AdaptiveUi::configureElidedDataLabel(caption, entry.name);
        row->addWidget(caption, 1);
        setMinimumHeight(sizeHint().height());
    }

    QSize sizeHint() const override
    {
        const int h = qMax(48, qMax(kWellSize + 10, fontMetrics().height() + 18));
        return QSize(qMax(150, fontMetrics().horizontalAdvance(QStringLiteral("MMMMMMMM")) + kWellSize + 48), h);
    }

    QSize minimumSizeHint() const override { return QSize(120, sizeHint().height()); }

protected:
    void changeEvent(QEvent *e) override
    {
        QToolButton::changeEvent(e);
        if (e->type() == QEvent::FontChange || e->type() == QEvent::ApplicationFontChange) {
            setMinimumHeight(sizeHint().height());
            updateGeometry();
        }
    }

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
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform, true);

        if (isDown() && isEnabled()) {
            const QPointF c = QRectF(rect()).center();
            p.translate(c);
            p.scale(0.975, 0.960);
            p.translate(-c);
        }

        const bool hovered = isEnabled() && (underMouse() || isDown());
        const bool firstMatch = property("firstMatch").toBool();
        const bool scrubSel = property("scrubSelected").toBool();

        const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
        QPainterPath path;
        path.addRoundedRect(r, 10.0, 10.0);

        if (scrubSel) {
            p.setBrush(QColor(26, 62, 60, 220));
            p.setPen(QPen(QColor(94, 234, 212, 200), 1.15));
            p.drawPath(path);
        } else if (firstMatch) {
            p.setBrush(QColor(56, 189, 248, hovered ? 46 : 30));
            p.setPen(QPen(QColor(125, 211, 252, hovered ? 165 : 125), 1.0));
            p.drawPath(path);
        } else if (hovered) {
            p.setBrush(QColor(255, 255, 255, isDown() ? 28 : 16));
            p.setPen(QPen(QColor(255, 255, 255, 30), 1.0));
            p.drawPath(path);
        } else {
            p.setBrush(QColor(255, 255, 255, 6));
            p.setPen(QPen(QColor(255, 255, 255, 13), 1.0));
            p.drawPath(path);
        }

        if (hasFocus() && isEnabled()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(124, 200, 255, 220), 1.35));
            p.drawPath(path);
        }

        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const qreal wellX = rtl ? (width() - 8.0 - kWellSize) : 8.0;
        const QRectF well(wellX, (height() - kWellSize) * 0.5, kWellSize, kWellSize);
        QPainterPath wellPath;
        wellPath.addRoundedRect(well, 10.0, 10.0);
        p.setBrush(scrubSel ? QColor(94, 234, 212, 34)
                            : (hovered ? QColor(255, 255, 255, 24) : QColor(255, 255, 255, 15)));
        p.setPen(QPen(scrubSel ? QColor(94, 234, 212, 120)
                               : (hovered ? QColor(255, 255, 255, 42) : QColor(255, 255, 255, 26)),
                      0.95));
        p.drawPath(wellPath);

        const int iconDim = 32;
        const QRect iconRect(qRound(well.center().x() - iconDim * 0.5),
                             qRound(well.center().y() - iconDim * 0.5),
                             iconDim, iconDim);
        icon().paint(&p, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);

        // Right-edge status indicator: Enter glyph on scrub/firstMatch, amber star if pinned, or running dot
        const qreal rightEdge = rtl ? 10.0 : (width() - 14.0);
        if (scrubSel || firstMatch) {
            QFont ef = font();
            ef.setPixelSize(13);
            ef.setWeight(QFont::Bold);
            p.setFont(ef);
            p.setPen(scrubSel ? QColor(QStringLiteral("#5eead4")) : QColor(QStringLiteral("#7cc8ff")));
            p.drawText(QRectF(rightEdge - 8.0, 0.0, 18.0, height()), Qt::AlignCenter, QStringLiteral("⏎"));
        } else if (m_running) {
            p.setPen(Qt::NoPen);
            p.setBrush(m_active ? QColor(QStringLiteral("#7cc8ff")) : QColor(148, 197, 255, 185));
            if (m_active) {
                p.drawRoundedRect(QRectF(rightEdge - 5.0, height() * 0.5 - 2.0, 10.0, 4.0), 2.0, 2.0);
            } else {
                p.drawEllipse(QPointF(rightEdge, height() * 0.5), 2.6, 2.6);
            }
        } else if (m_pinned) {
            FloatingIcons::draw(p, FloatingIcons::Star,
                                QRectF(rightEdge - 5.0, height() * 0.5 - 5.0, 10.0, 10.0),
                                QColor(251, 191, 36, 175), 1.9);
        }
    }

private:
    static constexpr int kWellSize = 38;
    bool m_running = false;
    bool m_active = false;
    bool m_pinned = false;
    QString m_generic;
};

} // namespace AppLauncherPrivate
