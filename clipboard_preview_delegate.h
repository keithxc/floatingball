#pragma once

#include "adaptive_ui.h"
#include <QApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <QStyle>
#include <QStyledItemDelegate>

class ClipboardPreviewDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QStyleOptionViewItem paintOption(const QStyleOptionViewItem &option,
                                     const QModelIndex &index) const
    {
        QStyleOptionViewItem result(option);
        initStyleOption(&result, index);
        QStyle *style = result.widget ? result.widget->style() : QApplication::style();
        const QRect area = style->subElementRect(QStyle::SE_ItemViewItemText, &result, result.widget);
        const int inset = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &result, result.widget) + 1;
        result.text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        result.text = AdaptiveUi::elidedDataText(QFontMetricsF(result.font, result.widget),
                                                 result.text, area.width() - 2 * inset);
        result.textElideMode = Qt::ElideNone;
        return result;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const auto prepared = paintOption(option, index);
        QStyle *style = option.widget ? option.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &prepared, painter, option.widget);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setWidth(0); // The row fills the viewport and elides its own preview.
        return size;
    }
};
