#include "applauncher_chrome_p.h"
#include "adaptive_ui.h"
#include "systempopover_ui.h"
#include "uikit_widgets.h"

#include <QEvent>
#include <QFontMetricsF>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>

namespace AppLauncherChrome {

void LauncherDragBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        m_offset = e->globalPosition().toPoint() - window()->pos();
}

void LauncherDragBar::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton)
        window()->move(e->globalPosition().toPoint() - m_offset);
}

SmoothSearchBar::SmoothSearchBar(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_Hover, true);
    setAutoFillBackground(false);
}

void SmoothSearchBar::watchEdit(QLineEdit *edit)
{
    m_edit = edit;
    if (m_edit) m_edit->installEventFilter(this);
}

bool SmoothSearchBar::eventFilter(QObject *watched, QEvent *e)
{
    if (watched == m_edit && (e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut))
        update();
    return QWidget::eventFilter(watched, e);
}

bool SmoothSearchBar::event(QEvent *e)
{
    if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave) update();
    return QWidget::event(e);
}

void SmoothSearchBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool focused = m_edit && m_edit->hasFocus();
    const bool hovered = underMouse();
    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    const qreal rad = r.height() * 0.5;
    QPainterPath path;
    path.addRoundedRect(r, rad, rad);
    p.setBrush(focused ? QColor(255, 255, 255, 22)
                       : (hovered ? QColor(255, 255, 255, 19) : QColor(255, 255, 255, 14)));
    p.setPen(QPen(focused ? QColor(125, 211, 252, 165)
                          : (hovered ? QColor(255, 255, 255, 44) : QColor(255, 255, 255, 28)),
                  focused ? 1.25 : 1.0));
    p.drawPath(path);
}

VectorIconGlyph::VectorIconGlyph(FloatingIcons::Icon icon, const QColor &color, int px, QWidget *parent)
    : QWidget(parent), m_icon(icon), m_color(color)
{
    setFixedSize(px, px);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAutoFillBackground(false);
}

void VectorIconGlyph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    FloatingIcons::draw(p, m_icon, QRectF(0.0, 0.0, width(), height()), m_color);
}

SmoothCategoryPill::SmoothCategoryPill(FloatingIcons::Icon icon, QWidget *parent)
    : QToolButton(parent), m_icon(icon)
{
    setObjectName(QStringLiteral("catPill"));
    setAttribute(Qt::WA_Hover, true);
    setAttribute(Qt::WA_MacShowFocusRect, false);
    setAutoFillBackground(false);
    setProperty("panelKeyboardFocusStyle", true);
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setIconSize(QSize(12, 12));
    setIcon(FloatingIcons::make(icon, UiKit::DesignTokens::inkMuted(), 12));
}

bool SmoothCategoryPill::event(QEvent *e)
{
    if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave
        || e->type() == QEvent::DynamicPropertyChange) {
        update();
    }
    return QToolButton::event(e);
}

void SmoothCategoryPill::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);
    const bool active = property("active").toBool();
    const bool hovered = isEnabled() && (underMouse() || isDown());

    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    const qreal rad = r.height() * 0.5;
    QPainterPath path;
    path.addRoundedRect(r, rad, rad);

    const QColor bg = active
        ? QColor(59, 130, 246, hovered ? 210 : 185)
        : QColor(255, 255, 255, hovered ? 24 : 11);
    const QColor border = active
        ? QColor(147, 197, 253, hovered ? 225 : 195)
        : QColor(255, 255, 255, hovered ? 46 : 20);
    p.setBrush(bg);
    p.setPen(QPen(border, 1.0));
    p.drawPath(path);

    if (hasFocus() && isEnabled()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(UiKit::DesignTokens::focusRing(), 1.35));
        p.drawPath(path);
    }

    const QColor fg = active ? QColor(QStringLiteral("#ffffff"))
                             : (hovered ? QColor(QStringLiteral("#ffffff")) : QColor(QStringLiteral("#dce6f2")));
    const QColor iconInk = active ? QColor(QStringLiteral("#ffffff"))
                                  : (hovered ? QColor(QStringLiteral("#f1f5f9")) : QColor(QStringLiteral("#b6c6d8")));

    p.setFont(font());
    p.setPen(fg);
    const QString label = text();
    const QFontMetricsF fm(font(), this);
    const qreal iconSide = qMin(14.0, qMax(10.0, r.height() - 9.0));
    const qreal gap = label.isEmpty() ? 0.0 : 5.0;
    const qreal textW = label.isEmpty() ? 0.0 : fm.horizontalAdvance(label);
    const qreal totalW = iconSide + gap + textW;
    const qreal startX = qMax(r.left() + 6.0, r.center().x() - totalW * 0.5);
    const bool rtl = layoutDirection() == Qt::RightToLeft;

    const qreal ix = rtl ? (startX + textW + gap) : startX;
    FloatingIcons::draw(p, m_icon,
                        QRectF(ix, r.center().y() - iconSide * 0.5, iconSide, iconSide),
                        iconInk, 2.0);
    if (!label.isEmpty()) {
        const qreal tx = rtl ? startX : (startX + iconSide + gap);
        const QRectF textRect(tx, r.top(), qMax(1.0, r.right() - tx - 5.0), r.height());
        p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, label);
    }
}

QSize LauncherListScrollArea::sizeHint() const
{
    return QSize(320, qMax(minimumHeight(), 220));
}

UniformMiniGridLayout::UniformMiniGridLayout(QWidget *parent, int gap)
    : QLayout(parent), m_gap(gap)
{
    setContentsMargins(0, 0, 0, 0);
}

UniformMiniGridLayout::~UniformMiniGridLayout()
{
    while (auto *it = takeAt(0)) delete it;
}

void UniformMiniGridLayout::addItem(QLayoutItem *item)
{
    m_items.append(item);
    invalidate();
}

int UniformMiniGridLayout::count() const { return int(m_items.size()); }
QLayoutItem *UniformMiniGridLayout::itemAt(int i) const { return m_items.value(i); }

QLayoutItem *UniformMiniGridLayout::takeAt(int i)
{
    if (i < 0 || i >= count()) return nullptr;
    auto *it = m_items.takeAt(i);
    invalidate();
    return it;
}

Qt::Orientations UniformMiniGridLayout::expandingDirections() const { return {}; }
bool UniformMiniGridLayout::hasHeightForWidth() const { return true; }

int UniformMiniGridLayout::heightForWidth(int width) const
{
    return arrange(QRect(0, 0, qMax(0, width), 0), false);
}

QSize UniformMiniGridLayout::minimumSize() const
{
    QSize s(0, 0);
    for (auto *it : m_items) {
        if (!it->isEmpty()) s = s.expandedTo(it->minimumSize());
    }
    return s;
}

QSize UniformMiniGridLayout::sizeHint() const
{
    const int w = 340;
    return QSize(w, heightForWidth(w));
}

void UniformMiniGridLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int UniformMiniGridLayout::arrange(const QRect &rect, bool apply) const
{
    const auto m = contentsMargins();
    const int areaX = rect.x() + m.left();
    const int areaY = rect.y() + m.top();
    const int avail = qMax(1, rect.width() - m.left() - m.right());
    const Qt::LayoutDirection dir = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;

    QList<QLayoutItem *> visible;
    for (auto *it : m_items) {
        if (!it->isEmpty()) visible.append(it);
    }
    if (visible.isEmpty()) return m.top() + m.bottom();

    int minCellW = 76;
    int cellH = 78;
    for (auto *it : visible) {
        const QSize sh = it->sizeHint().expandedTo(it->minimumSize());
        minCellW = qMax(minCellW, sh.width());
        cellH = qMax(cellH, sh.height());
    }

    const int cols = qBound(1, (avail + m_gap) / (minCellW + m_gap), 4);
    const int cellW = qMax(minCellW, (avail - (cols - 1) * m_gap) / cols);
    const int rows = (int(visible.size()) + cols - 1) / cols;

    if (apply) {
        for (int i = 0; i < visible.size(); ++i) {
            const int r = i / cols;
            const int c = i % cols;
            const int lx = c * (cellW + m_gap);
            const int ly = r * (cellH + m_gap);
            const QRect rowRect(areaX, areaY + ly, avail, cellH);
            const QRect logical(areaX + lx, areaY + ly, cellW, cellH);
            visible[i]->setGeometry(QStyle::visualRect(dir, rowRect, logical));
        }
    }
    return m.top() + rows * cellH + qMax(0, rows - 1) * m_gap + m.bottom();
}

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *it = layout->takeAt(0)) {
        if (QLayout *childLayout = it->layout()) clearLayout(childLayout);
        if (QWidget *w = it->widget()) { w->hide(); w->deleteLater(); }
        delete it;
    }
}

QLabel *makeSectionHeader(const QString &text, QWidget *parent, bool accentTeal)
{
    auto *lbl = new QLabel(text, parent);
    lbl->setObjectName(QStringLiteral("launcherSectionLbl"));
    SystemPopoverUi::applyFontScale(lbl, 0.78, QFont::Bold);
    AdaptiveUi::configureWrapLabel(lbl);
    lbl->setStyleSheet(accentTeal
        ? QStringLiteral("QLabel#launcherSectionLbl { color:#5eead4; background:transparent; padding:4px 4px 2px 4px; }")
        : QStringLiteral("QLabel#launcherSectionLbl { color:rgba(148,163,184,185); background:transparent; padding:4px 4px 2px 4px; }"));
    lbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    return lbl;
}

} // namespace AppLauncherChrome
