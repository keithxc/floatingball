#include "adaptive_flow_layout.h"

#include <QStyle>
#include <QLabel>
#include <QVariant>
#include <QWidget>
#include <algorithm>
#include <utility>

namespace AdaptiveUi {

AdaptiveFlowLayout::AdaptiveFlowLayout(QWidget *parent, int spacing) : QLayout(parent)
{
    setSpacing(spacing);
    setContentsMargins(0, 0, 0, 0);
}

AdaptiveFlowLayout::~AdaptiveFlowLayout()
{
    while (auto *item = takeAt(0))
        delete item;
}

void AdaptiveFlowLayout::addItem(QLayoutItem *item)
{
    m_items.append(item);
    invalidate();
}

int AdaptiveFlowLayout::count() const { return int(m_items.size()); }
QLayoutItem *AdaptiveFlowLayout::itemAt(int index) const { return m_items.value(index); }
QLayoutItem *AdaptiveFlowLayout::takeAt(int index)
{
    if (index < 0 || index >= count())
        return nullptr;
    auto *item = m_items.takeAt(index);
    invalidate();
    return item;
}

Qt::Orientations AdaptiveFlowLayout::expandingDirections() const { return {}; }
bool AdaptiveFlowLayout::hasHeightForWidth() const { return true; }
int AdaptiveFlowLayout::heightForWidth(int width) const
{
    return arrange(QRect(0, 0, std::max(0, width), 0), false);
}

QSize AdaptiveFlowLayout::minimumSize() const
{
    QSize result(0, 0);
    for (auto *item : m_items) {
        if (!item->isEmpty())
            result = result.expandedTo(item->minimumSize());
    }
    const auto margins = contentsMargins();
    return result + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
}

QSize AdaptiveFlowLayout::sizeHint() const
{
    int width = 0;
    int n = 0;
    for (auto *item : m_items) {
        if (item->isEmpty())
            continue;
        const auto *widget = item->widget();
        const QSize preferred = widget ? widget->property("adaptiveUiPreferredSize").toSize() : QSize();
        width += (preferred.isValid() ? preferred : item->sizeHint()).expandedTo(item->minimumSize()).width();
        ++n;
    }
    const auto margins = contentsMargins();
    width += std::max(0, n - 1) * std::max(0, spacing()) + margins.left() + margins.right();
    return QSize(width, heightForWidth(width)).expandedTo(minimumSize());
}

void AdaptiveFlowLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int AdaptiveFlowLayout::arrange(const QRect &rect, bool apply) const
{
    const auto margins = contentsMargins();
    const QRect area = rect.adjusted(margins.left(), margins.top(), -margins.right(),
                                    -margins.bottom());
    const int available = std::max(0, area.width());
    const int gap = std::max(0, spacing());
    const auto direction = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
    int x = 0;
    int y = 0;
    int rowHeight = 0;
    bool rowUsed = false;
    for (auto *item : m_items) {
        if (item->isEmpty())
            continue;
        QSize size = item->sizeHint().expandedTo(item->minimumSize()).boundedTo(item->maximumSize());
        const auto *label = qobject_cast<QLabel *>(item->widget());
        const bool adaptiveWrap = label && label->property("adaptiveUiPreferredLines").isValid();
        if (item->hasHeightForWidth() || adaptiveWrap) {
            if (adaptiveWrap)
                size = label->property("adaptiveUiPreferredSize").toSize()
                    .expandedTo(item->minimumSize()).boundedTo(item->maximumSize());
            else if (auto *widget = item->widget())
                size = size.expandedTo(widget->sizeHint());
            size.setWidth(std::max(item->minimumSize().width(), std::min(size.width(), available)));
        }
        // An indivisible item may exceed available width; never silently clip its label.
        if (rowUsed && x + gap + size.width() > available) {
            y += rowHeight + gap;
            x = 0;
            rowHeight = 0;
            rowUsed = false;
        }
        if (rowUsed)
            x += gap;
        if (item->hasHeightForWidth()) {
            const int height = item->heightForWidth(size.width());
            if (height >= 0) size.setHeight(height);
        }
        size = size.expandedTo(item->minimumSize()).boundedTo(item->maximumSize());
        if (apply) {
            const QRect logical(area.x() + x, area.y() + y, size.width(), size.height());
            item->setGeometry(QStyle::visualRect(direction,
                QRect(area.x(), area.y(), available, std::max(area.height(), y + size.height())), logical));
        }
        x += size.width();
        rowHeight = std::max(rowHeight, size.height());
        rowUsed = true;
    }
    return margins.top() + y + rowHeight + margins.bottom();
}

} // namespace AdaptiveUi
