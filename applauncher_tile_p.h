#pragma once

#include "adaptive_ui.h"
#include "appdock.h"
#include "uiicons.h"

#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionToolButton>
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
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setToolButtonStyle(Qt::ToolButtonIconOnly);
        setIconSize(QSize(38, 38));
        setIcon(entry.icon.isNull() ? FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 38) : entry.icon);
        setAccessibleName(entry.name);
        const QString detail = entry.genericName.isEmpty() ? entry.name
            : QStringLiteral("%1 · %2").arg(entry.name, entry.genericName);
        setToolTip(QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped()));

        auto *tileLayout = new QVBoxLayout(this);
        tileLayout->setContentsMargins(6, 8, 6, 10);
        tileLayout->setSpacing(4);
        tileLayout->addSpacing(iconSize().height()); // Reserve the painted icon above the caption.

        auto *caption = new QLabel(this);
        caption->setObjectName(QStringLiteral("appTileCaption"));
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
        caption->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureElidedDataLabel(caption, entry.name);
        tileLayout->addWidget(caption);
    }

    QSize sizeHint() const override
    {
        return QSize(qMax(88, fontMetrics().horizontalAdvance(QStringLiteral("MMMMMM")) + 16),
                     38 + fontMetrics().height() + 26);
    }

    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStyleOptionToolButton option;
        initStyleOption(&option);
        option.text.clear();
        option.icon = QIcon();
        QPainter p(this);
        style()->drawComplexControl(QStyle::CC_ToolButton, &option, &p, this);
        icon().paint(&p, QRect((width() - 38) / 2, 8, 38, 38), Qt::AlignCenter,
                     isEnabled() ? QIcon::Normal : QIcon::Disabled);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        if (m_running) {
            // Subtle macOS Dock / Tahoe running indicator pill beneath the tile
            p.setBrush(m_active ? QColor("#7cc8ff") : QColor("#94a3b8"));
            p.drawRoundedRect(QRectF(width() * 0.5 - (m_active ? 7.0 : 2.5), height() - 5.5,
                                     m_active ? 14.0 : 5.0, 2.8),
                              1.4, 1.4);
        }
        if (m_pinned) {
            // Tiny amber favorite dot at top-right corner
            p.setBrush(QColor(251, 191, 36, 210));
            p.drawEllipse(QPointF(width() - 9.0, 9.0), 2.2, 2.2);
        }
    }

private:
    bool m_running = false;
    bool m_active = false;
    bool m_pinned = false;
};

} // namespace AppLauncherPrivate
