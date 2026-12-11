#include "adaptive_flow_layout.h"

#include <QLabel>
#include <QVariant>
#include <QWidget>
#include <algorithm>
#include <utility>
#include <limits>

namespace AdaptiveUi {
namespace {
int dimension(qint64 value)
{
    return int(std::clamp<qint64>(value, 0, std::numeric_limits<int>::max()));
}
int coordinate(qint64 value, int extent)
{
    // QRect stores inclusive endpoints, including for empty rectangles.
    return int(std::clamp<qint64>(value, qint64(std::numeric_limits<int>::min()) + 1,
        qint64(std::numeric_limits<int>::max()) - std::max(0, extent - 1)));
}
} // namespace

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
    return QSize(dimension(qint64(result.width()) + margins.left() + margins.right()),
                 dimension(qint64(result.height()) + margins.top() + margins.bottom()));
}

QSize AdaptiveFlowLayout::sizeHint() const
{
    qint64 width = 0;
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
    width += qint64(std::max(0, n - 1)) * std::max(0, spacing()) + margins.left() + margins.right();
    const int hintWidth = dimension(width);
    return QSize(hintWidth, heightForWidth(hintWidth)).expandedTo(minimumSize());
}

void AdaptiveFlowLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int AdaptiveFlowLayout::arrange(const QRect &rect, bool apply) const
{
    const auto margins = contentsMargins();
    const qint64 areaX = qint64(rect.x()) + margins.left();
    const qint64 areaY = qint64(rect.y()) + margins.top();
    const int available = dimension(qint64(rect.width()) - margins.left() - margins.right());
    const int gap = std::max(0, spacing());
    const auto direction = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
    qint64 x = 0;
    qint64 y = 0;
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
            y += qint64(rowHeight) + gap;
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
            const qint64 visualX = direction == Qt::RightToLeft
                ? areaX + available - x - size.width() : areaX + x;
            const int left = coordinate(visualX, size.width());
            const int top = coordinate(areaY + y, size.height());
            item->setGeometry(QRect(QPoint(left, top),
                QPoint(int(qint64(left) + size.width() - 1),
                       int(qint64(top) + size.height() - 1))));
        }
        x += size.width();
        rowHeight = std::max(rowHeight, size.height());
        rowUsed = true;
    }
    return dimension(qint64(margins.top()) + y + rowHeight + margins.bottom());
}

} // namespace AdaptiveUi
