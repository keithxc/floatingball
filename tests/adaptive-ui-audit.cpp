#include "adaptive-ui-audit.h"
#include "panelkeyboard.h"
#include "systempopover_widgets.h"
#include "uilanguage.h"
#include <QAccessible>
#include <QAbstractSpinBox>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QSlider>
#include "clipboard_preview_delegate.h"
#include "adaptive_ui.h"
#include "orbfacestudio.h"

#include <QAbstractItemView>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFontMetricsF>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedLayout>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextStream>
#include <QToolButton>
#include <QtMath>

namespace AdaptiveGuard {
void settle()
{
    for (int i = 0; i < 8; ++i) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    }
}
QString sample(const QString &locale)
{
    if (locale == "zh_CN") return QStringLiteral("共享工作空间 · 网络连接与设备设置");
    if (locale == "zh_TW") return QStringLiteral("共享工作空間 · 網路連線與裝置設定");
    if (locale == "ja_JP") return QStringLiteral("共有ワークスペース・ネットワークとデバイス設定");
    if (locale == "ko_KR") return QStringLiteral("공유 작업 공간 · 네트워크 연결 및 장치 설정");
    if (locale == "de_DE") return QStringLiteral("Gemeinsamer Arbeitsbereich · Netzwerkverbindung und Geräteeinstellungen");
    return QStringLiteral("Shared workspace · Network connections and device settings");
}

namespace {
QString id(const QWidget *w)
{
    QStringList path;
    for (; w; w = w->parentWidget()) {
        path.prepend(QString::fromLatin1(w->metaObject()->className()) + ':' + w->objectName());
        if (w->isWindow()) break;
    }
    return path.join('/');
}
QString box(const QRectF &r)
{
    return QStringLiteral("[%1,%2 %3x%4]").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
}
qreal epsilon(const QWidget *w) { return .5 / qMax(qreal(1), w->devicePixelRatioF()) + .01; }
bool contains(const QRectF &outer, const QRectF &inner, qreal e)
{
    return inner.left() >= outer.left()-e && inner.top() >= outer.top()-e
        && inner.right() <= outer.right()+e && inner.bottom() <= outer.bottom()+e;
}
bool visible(QWidget *w, QWidget *root)
{
    for (auto *p = w; p; p = p->parentWidget()) {
        if (p->isHidden()) return false;
        if (p == root) return true;
        if (p->isWindow()) return false;
    }
    return false;
}
QString plain(const QString &s)
{
    if (!Qt::mightBeRichText(s)) return s;
    QTextDocument doc;
    doc.setHtml(s);
    return doc.toPlainText();
}
QString mnemonic(QString s)
{
    s.replace("&&", QChar(0xe000)); s.remove('&'); s.replace(QChar(0xe000), '&');
    return s;
}
// Only widgets that actually elide data may use this path. Rich escaped tooltips
// are decoded before comparison; presence alone does not prove full identity.
void identity(Audit &a, QWidget *w, const QString &full, const QString &tip, const QString &where)
{
    auto normalized = [](QString value) {
        value.replace("\r\n", "\n"); value.replace('\r', '\n');
        value.replace(QChar::ParagraphSeparator, '\n'); value.replace(QChar::LineSeparator, '\n');
        return value;
    };
    a.require(!full.isEmpty() && normalized(plain(tip)).contains(normalized(full)),
              id(w) + where + " elided data missing full accessible text/tooltip full=" + full);
}
void measure(Audit &a, QWidget *w, QString value, QRectF r, int flags,
             const QFont &font, bool rich = false, bool checkClip = true)
{
    if (value.isEmpty()) return;
    ++a.texts;
    const qreal e = epsilon(w);
    a.require(r.width() > 0 && r.height() > 0, id(w) + " empty text rect " + box(r));
    if (r.width() <= 0 || r.height() <= 0) return;
    if (flags & (Qt::TextShowMnemonic | Qt::TextHideMnemonic)) {
        value = mnemonic(value);
        flags &= ~(Qt::TextShowMnemonic | Qt::TextHideMnemonic);
    }
    if (rich) {
        QTextDocument doc;
        doc.documentLayout()->setPaintDevice(w);
        doc.setDefaultFont(font);
        doc.setDocumentMargin(0);
        QTextOption option;
        option.setWrapMode(flags & Qt::TextWordWrap ? QTextOption::WordWrap : QTextOption::NoWrap);
        option.setTextDirection(w->layoutDirection());
        doc.setDefaultTextOption(option);
        doc.setHtml(value);
        doc.setTextWidth(r.width());
        a.lines += doc.lineCount();
        a.require(doc.idealWidth() <= r.width()+e && doc.size().height() <= r.height()+e,
                  id(w) + " rich text clipping text=" + value + " paint=" + box(r)
                  + QStringLiteral(" need=%1x%2").arg(doc.idealWidth()).arg(doc.size().height()));
    } else {
        value.replace("\r\n", "\n"); value.replace('\r', '\n');
        value.replace(QChar::ParagraphSeparator, '\n'); value.replace(QChar::LineSeparator, '\n');
        if (flags & Qt::TextSingleLine) value.replace('\n', ' ');
        const QFontMetricsF fm(font, w);
        const qreal leading = fm.leading();
        qreal layoutHeight = -leading;
        qreal inkTop = 0;
        qreal inkBottom = 0;
        // qt_format_text (qpainter.cpp) uses one layout with line separators,
        // including leading/trailing and consecutive blank lines. Splitting
        // paragraphs would lose their actual fallback-font/empty-line metrics.
        QString layoutText = value;
        layoutText.replace('\n', QChar::LineSeparator);
        QTextLayout layout(layoutText, font, w);
        QTextOption option;
        option.setWrapMode(flags & Qt::TextWrapAnywhere ? QTextOption::WrapAnywhere
            : flags & Qt::TextWordWrap ? QTextOption::WordWrap : QTextOption::NoWrap);
        option.setTextDirection(w->layoutDirection());
        layout.setTextOption(option);
        layout.beginLayout();
        while (true) {
            QTextLine line = layout.createLine();
            if (!line.isValid()) break;
            line.setLineWidth(r.width());
            ++a.lines;
            // Qt adds font leading (even when negative), ceils the next line
            // top, then advances by QScriptLine's fractional ascent + descent.
            // QTextLine::height() rounds that height and accumulates false ink
            // overflow on Linux DPR1. Do not round the natural height here.
            const qreal lineTop = qCeil(layoutHeight + leading);
            line.setPosition(QPointF(0, lineTop));
            const qreal baseline = line.y() + line.ascent();
            QString run = layoutText.mid(line.textStart(), line.textLength());
            run.remove(QChar::LineSeparator); // Breaks have no glyph ink.
            const QRectF ink = fm.tightBoundingRect(run);
            inkTop = qMin(inkTop, baseline + qMin(-line.ascent(), ink.top()));
            inkBottom = qMax(inkBottom, baseline + qMax(line.descent(), ink.bottom()));
            layoutHeight = line.y() + line.ascent() + line.descent();
        }
        layout.endLayout();
        // Use the same drawText flag semantics as QLabel/QStylePainter. In
        // particular Qt handles trailing spaces and paragraph breaks differently
        // from summing independent QTextLine advances.
        const QRectF bounds = fm.boundingRect(QRectF(0,0,r.width(),1000000), flags, value);
        const qreal height = qMax(bounds.height(), inkBottom - inkTop);
        a.require(bounds.width() <= r.width()+e, id(w) + " text-width text=" + value + " paint=" + box(r)
                  + QStringLiteral(" need=%1").arg(bounds.width()));
        a.require(height <= r.height()+e, id(w) + " text-height text=" + value + " paint=" + box(r)
                  + QStringLiteral(" need=%1 font=%2").arg(height).arg(font.toString()));
    }
    if (checkClip) a.clips(w, r);
}
// Pixel displacement available from the CURRENT scrollbar position. Policies
// that remove user access do not provide a hypothetical range escape hatch.
QPair<qreal,qreal> travel(QAbstractScrollArea *area, Qt::Orientation axis)
{
    auto *bar = axis == Qt::Horizontal ? area->horizontalScrollBar() : area->verticalScrollBar();
    const auto policy = axis == Qt::Horizontal ? area->horizontalScrollBarPolicy() : area->verticalScrollBarPolicy();
    if (policy == Qt::ScrollBarAlwaysOff || !bar->isEnabled()) return {0,0};
    qreal lo = bar->minimum()-bar->value(), hi = bar->maximum()-bar->value();
    if (auto *view = qobject_cast<QListWidget *>(area)) {
        const auto mode = axis == Qt::Vertical ? view->verticalScrollMode() : view->horizontalScrollMode();
        if (mode == QAbstractItemView::ScrollPerItem) {
            // Derive item units from rendered index rectangles, without scrollTo.
            // QListWidget's vertical list layout is the only per-item layout used
            // by these panels. Other item-view layouts must expose pixel ranges.
            if (axis == Qt::Vertical && view->viewMode() == QListView::ListMode && !view->isWrapping()) {
                auto offset = [view](int count) {
                    int admitted = 0;
                    for (int row = 0; row < view->count(); ++row) {
                        if (view->item(row)->isHidden()) continue;
                        if (admitted++ == count) return qreal(view->visualItemRect(view->item(row)).top());
                    }
                    return qreal(0);
                };
                const qreal current = offset(bar->value());
                lo = offset(bar->minimum())-current;
                hi = offset(bar->maximum())-current;
            } else if (bar->maximum() != bar->minimum()) return {0,0};
        }
    }
    // LTR content moves left/up when the scrollbar value increases.
    if (axis == Qt::Horizontal && area->layoutDirection() == Qt::RightToLeft) return {lo,hi};
    return {-hi,-lo};
}
void reachable(Audit &a, QWidget *source, QAbstractScrollArea *area, const QRectF &r)
{
    const auto x = travel(area, Qt::Horizontal), y = travel(area, Qt::Vertical);
    QRectF reachable = area->viewport()->rect();
    reachable.adjust(-x.second, -y.second, -x.first, -y.first);
    ++a.scrollChecks;
    a.require(contains(reachable, r, epsilon(source)), id(source) + " unreachable through " + id(area)
              + " paint=" + box(r) + " reachable=" + box(reachable)
              + QStringLiteral(" ranges=x[%1,%2]@%3 y[%4,%5]@%6 policies=%7,%8")
                  .arg(area->horizontalScrollBar()->minimum()).arg(area->horizontalScrollBar()->maximum())
                  .arg(area->horizontalScrollBar()->value()).arg(area->verticalScrollBar()->minimum())
                  .arg(area->verticalScrollBar()->maximum()).arg(area->verticalScrollBar()->value())
                  .arg(int(area->horizontalScrollBarPolicy())).arg(int(area->verticalScrollBarPolicy())));
}
void overlap(Audit &a, const QList<QWidget *> &widgets)
{
    for (int i = 0; i < widgets.size(); ++i) for (int j = i+1; j < widgets.size(); ++j) {
        auto *first = widgets[i], *second = widgets[j];
        if (first == second || first->parentWidget() != second->parentWidget()) continue;
        ++a.siblingPairs;
        const QRectF r = QRectF(first->geometry()).intersected(second->geometry());
        a.require(r.width() <= epsilon(first) || r.height() <= epsilon(first),
                  "overlap " + id(first) + " with " + id(second) + " " + box(r));
    }
}
} // namespace

void Audit::require(bool ok, const QString &message)
{
    ++checks;
    if (!ok) { ++failures; QTextStream(stderr) << "FAIL " << context << " " << message << '\n'; }
}
void Audit::text(QWidget *w, QString value, QRectF r, int flags)
{
    measure(*this, w, value, r, flags, w->font());
}
void Audit::text(QWidget *w, QString value, QRectF r, int flags, const QFont &font)
{
    measure(*this, w, value, r, flags, font);
}
void Audit::clips(QWidget *w, const QRectF &paintRect)
{
    if (paintRect.isEmpty()) return;
    QWidget *child = w;
    QRectF r = paintRect;
    // Walk only direct parent edges. A viewport's scrollbar containers are
    // siblings of its content and never get mapped into that content widget.
    for (;;) {
        auto *area = qobject_cast<QAbstractScrollArea *>(child->parentWidget());
        const bool viewport = !child->isWindow() && area && area->viewport() == child;
        ++clipChecks;
        if (viewport) {
            reachable(*this, w, area, r);
            // The content's entire extent need not be simultaneously visible.
            // Propagate the visible aperture to outer scroll areas/ancestors;
            // their clipping must still be checked (including nested viewports).
            r = child->rect();
        } else {
            require(contains(child->rect(), r, epsilon(w)), id(w) + " clipped by " + id(child)
                    + " paint=" + box(r) + " ancestor=" + box(child->rect()));
        }
        if (!child->mask().isEmpty()) {
            const QRect inner = r.adjusted(epsilon(w),epsilon(w),-epsilon(w),-epsilon(w)).toAlignedRect();
            require(child->mask().contains(inner), id(w) + " mask clips paint at " + id(child));
        }
        if (child->isWindow() || !child->parentWidget()) break;
        r.translate(child->pos());
        child = child->parentWidget();
    }
}
void Audit::siblings(QLayout *layout)
{
    if (!layout) return;
    // A stack intentionally overlays pages; only its visible page is audited.
    if (qobject_cast<QStackedLayout *>(layout)) return;
    QList<QWidget *> widgets;
    const auto collect = [&](auto &&self, QLayout *l) -> void {
        if (qobject_cast<QStackedLayout *>(l)) return;
        for (int i = 0; i < l->count(); ++i) {
            auto *item = l->itemAt(i);
            if (auto *w = item->widget(); w && w->isVisible() && !w->isWindow()) widgets.append(w);
            else if (item->layout()) self(self, item->layout());
        }
    };
    collect(collect, layout);
    overlap(*this, widgets);
}
namespace {
void auditLabel(Audit &a, QLabel *label)
{
    if (label->text().isEmpty()) return;
    QStyleOptionFrame opt; opt.initFrom(label);
    QRectF r = label->style()->subElementRect(QStyle::SE_ShapedFrameContents, &opt, label);
    r = r.intersected(label->contentsRect());
    r.adjust(label->margin(), label->margin(), -label->margin(), -label->margin());
    const int indent = label->indent() >= 0 ? label->indent()
        : label->frameWidth() > 0 ? QFontMetricsF(label->font(), label).horizontalAdvance('x') / 2 : 0;
    const auto alignment = QStyle::visualAlignment(label->layoutDirection(), label->alignment());
    if (alignment & Qt::AlignLeft) r.adjust(indent,0,0,0);
    else if (alignment & Qt::AlignRight) r.adjust(0,0,-indent,0);
    if (alignment & Qt::AlignTop) r.adjust(0,indent,0,0);
    else if (alignment & Qt::AlignBottom) r.adjust(0,0,0,-indent);
    int flags = label->wordWrap() ? Qt::TextWordWrap : 0;
    if (label->buddy()) flags |= Qt::TextShowMnemonic;
    const bool rich = label->textFormat() == Qt::RichText
        || (label->textFormat() == Qt::AutoText && Qt::mightBeRichText(label->text()));
    measure(a, label, label->text(), r, flags, label->font(), rich);
    const QString full = label->accessibleName();
    if (!full.isEmpty() && full != label->text())
        identity(a, label, full, label->toolTip(), " label");
}
void auditButton(Audit &a, QAbstractButton *button)
{
    if (button->text().isEmpty()) return; // Child labels are independently inspected.
    if (auto *check = dynamic_cast<OrbSettingsCheckBox *>(button)) {
        a.text(check, check->text(), check->captionRect(), Qt::TextWordWrap | Qt::TextShowMnemonic);
        return;
    }
    QRectF r;
    if (auto *tool = qobject_cast<QToolButton *>(button)) {
        QStyleOptionToolButton opt; opt.initFrom(tool);
        opt.icon = tool->icon(); opt.iconSize = tool->iconSize(); opt.text = tool->text();
        opt.toolButtonStyle = tool->toolButtonStyle();
        opt.arrowType = tool->arrowType();
        if (tool->menu()) opt.features |= QStyleOptionToolButton::HasMenu;
        if (tool->popupMode() == QToolButton::MenuButtonPopup) opt.features |= QStyleOptionToolButton::MenuButtonPopup;
        r = tool->style()->subControlRect(QStyle::CC_ToolButton, &opt, QStyle::SC_ToolButton, tool);
        const int margin = tool->style()->pixelMetric(QStyle::PM_ButtonMargin, &opt, tool) / 2;
        r.adjust(margin,margin,-margin,-margin);
        const bool hasIcon = !tool->icon().isNull() || tool->arrowType() != Qt::NoArrow;
        const auto style = tool->toolButtonStyle() == Qt::ToolButtonFollowStyle
            ? static_cast<Qt::ToolButtonStyle>(tool->style()->styleHint(QStyle::SH_ToolButtonStyle, &opt, tool))
            : tool->toolButtonStyle();
        if (hasIcon && style == Qt::ToolButtonIconOnly) return;
        if (!tool->icon().isNull() || tool->arrowType() != Qt::NoArrow) {
            if (tool->toolButtonStyle() == Qt::ToolButtonTextUnderIcon) r.adjust(0,tool->iconSize().height()+4,0,0);
            else if (tool->layoutDirection() == Qt::RightToLeft) r.adjust(0,0,-tool->iconSize().width()-4,0);
            else r.adjust(tool->iconSize().width()+4,0,0,0);
        }
    } else {
        QStyleOptionButton opt; opt.initFrom(button);
        opt.text = button->text(); opt.icon = button->icon(); opt.iconSize = button->iconSize();
        if (auto *push = qobject_cast<QPushButton *>(button)) {
            if (push->isFlat()) opt.features |= QStyleOptionButton::Flat;
            if (push->isDefault()) opt.features |= QStyleOptionButton::DefaultButton;
            if (push->autoDefault()) opt.features |= QStyleOptionButton::AutoDefaultButton;
            if (push->menu()) opt.features |= QStyleOptionButton::HasMenu;
        }
        if (button->isChecked()) opt.state |= QStyle::State_On;
        QStyle::SubElement se = QStyle::SE_PushButtonContents;
        if (qobject_cast<QCheckBox *>(button)) se = QStyle::SE_CheckBoxContents;
        if (qobject_cast<QRadioButton *>(button)) se = QStyle::SE_RadioButtonContents;
        r = button->style()->subElementRect(se, &opt, button);
        if (opt.features & QStyleOptionButton::HasMenu) {
            const int menu = button->style()->pixelMetric(QStyle::PM_MenuButtonIndicator, &opt, button);
            if (button->layoutDirection() == Qt::RightToLeft) r.adjust(menu,0,0,0);
            else r.adjust(0,0,-menu,0);
        }
        if (!button->icon().isNull()) {
            if (button->layoutDirection() == Qt::RightToLeft) r.adjust(0,0,-button->iconSize().width()-4,0);
            else r.adjust(button->iconSize().width()+4,0,0,0);
        }
    }
    a.text(button, button->text(), r, Qt::TextShowMnemonic);
}
void auditCombo(Audit &a, QComboBox *combo)
{
    for (int i = 0; i < combo->count(); ++i) {
        QStyleOptionComboBox opt; opt.initFrom(combo);
        opt.editable = combo->isEditable(); opt.frame = combo->hasFrame();
        opt.currentText = combo->itemText(i); opt.currentIcon = combo->itemIcon(i); opt.iconSize = combo->iconSize();
        QRectF r = combo->style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, combo);
        r.adjust(1,0,-1,0); // Native CE_ComboBoxLabel's text inset.
        if (!opt.currentIcon.isNull()) {
            const int width = combo->iconSize().width()+4;
            if (combo->layoutDirection() == Qt::RightToLeft) r.adjust(0,0,-width,0);
            else r.adjust(width,0,0,0);
        }
        const QString old = a.context;
        a.context += QStringLiteral("/combo-item-%1").arg(i);
        measure(a, combo, opt.currentText, r, Qt::TextSingleLine, combo->font());
        a.context = old;
    }
}
void auditTabs(Audit &a, QTabBar *tabs)
{
    for (int i = 0; i < tabs->count(); ++i) {
        if (!tabs->isTabVisible(i)) continue;
        QStyleOptionTab opt; opt.initFrom(tabs); opt.rect = tabs->tabRect(i);
        opt.text = tabs->tabText(i); opt.icon = tabs->tabIcon(i); opt.iconSize = tabs->iconSize();
        opt.shape = tabs->shape(); opt.documentMode = tabs->documentMode();
        opt.position = i == 0 ? QStyleOptionTab::Beginning : i == tabs->count()-1 ? QStyleOptionTab::End : QStyleOptionTab::Middle;
        if (auto *b = tabs->tabButton(i, QTabBar::LeftSide)) opt.leftButtonSize = b->size();
        if (auto *b = tabs->tabButton(i, QTabBar::RightSide)) opt.rightButtonSize = b->size();
        QRectF r = tabs->style()->subElementRect(QStyle::SE_TabBarTabText, &opt, tabs);
        const bool vertical = tabs->shape() == QTabBar::RoundedWest || tabs->shape() == QTabBar::RoundedEast
            || tabs->shape() == QTabBar::TriangularWest || tabs->shape() == QTabBar::TriangularEast;
        if (vertical) r = QRectF(0,0,r.height(),r.width());
        measure(a, tabs, opt.text, r, Qt::TextShowMnemonic, tabs->font(), false, false);
        // Scroll-button tabs can move; never mutate selection/scroll state here.
        // Their label capacity is still mandatory even when currently offscreen.
        if (!tabs->usesScrollButtons()) a.clips(tabs, tabs->tabRect(i));
    }
}
void auditGroup(Audit &a, QGroupBox *group)
{
    QStyleOptionGroupBox opt; opt.initFrom(group);
    opt.text = group->title(); opt.textAlignment = group->alignment();
    opt.lineWidth = group->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &opt, group);
    if (group->isFlat()) opt.features |= QStyleOptionFrame::Flat;
    opt.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel;
    if (group->isCheckable()) opt.subControls |= QStyle::SC_GroupBoxCheckBox;
    a.text(group, group->title(), group->style()->subControlRect(QStyle::CC_GroupBox, &opt, QStyle::SC_GroupBoxLabel, group), Qt::TextShowMnemonic);
}
class ItemProbe : public QStyledItemDelegate {
public: using QStyledItemDelegate::initStyleOption;
};
void auditList(Audit &a, QListWidget *list)
{
    ItemProbe probe;
    const auto *preview = dynamic_cast<const ClipboardPreviewDelegate *>(list->itemDelegate());
    if (list->objectName() == QStringLiteral("clipHistoryList"))
        a.require(preview != nullptr, id(list) + " missing production clipboard preview delegate");
    for (int i = 0; i < list->count(); ++i) {
        auto *item = list->item(i);
        if (item->isHidden()) continue;
        const QString old = a.context;
        a.context += QStringLiteral("/list-item-%1").arg(i);
        QStyleOptionViewItem opt; opt.initFrom(list->viewport());
        opt.rect = list->visualItemRect(item);
        opt.widget = list;
        opt.font = list->font(); opt.fontMetrics = QFontMetrics(opt.font, list->viewport());
        opt.decorationSize = list->iconSize().isValid() ? list->iconSize() : QSize(
            list->style()->pixelMetric(QStyle::PM_SmallIconSize, &opt, list),
            list->style()->pixelMetric(QStyle::PM_SmallIconSize, &opt, list));
        if (list->wordWrap()) opt.features |= QStyleOptionViewItem::WrapText;
        opt.textElideMode = list->textElideMode();
        const auto index = list->model()->index(i, 0);
        if (preview) opt = preview->paintOption(opt, index);
        else probe.initStyleOption(&opt, index);
        QRect r = list->style()->subElementRect(QStyle::SE_ItemViewItemText, &opt, list);
        const int inset = list->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, &opt, list) + 1;
        r.adjust(inset, 0, -inset, 0);
        measure(a, list->viewport(), opt.text, r, list->wordWrap() ? Qt::TextWordWrap : Qt::TextSingleLine,
                opt.font, false, false);
        a.clips(list->viewport(), opt.rect);
        if (preview) {
            const QString full = item->data(Qt::AccessibleTextRole).toString();
            identity(a, list, full, item->toolTip(), " item=" + QString::number(i));
            a.require(!opt.text.isEmpty() && opt.textElideMode == Qt::ElideNone,
                      id(list) + " preview delegate must supply visible text");
        }
        a.context = old;
    }
}
void auditHeader(Audit &a, QHeaderView *header)
{
    for (int i = 0; i < header->count(); ++i) {
        if (header->isSectionHidden(i)) continue;
        QStyleOptionHeader opt; opt.initFrom(header);
        opt.section = i; opt.orientation = header->orientation();
        opt.text = header->model()->headerData(i, opt.orientation).toString();
        opt.textAlignment = header->defaultAlignment(); opt.iconAlignment = Qt::AlignVCenter;
        opt.icon = qvariant_cast<QIcon>(header->model()->headerData(i,opt.orientation,Qt::DecorationRole));
        opt.rect = opt.orientation == Qt::Horizontal
            ? QRect(header->sectionViewportPosition(i),0,header->sectionSize(i),header->height())
            : QRect(0,header->sectionViewportPosition(i),header->width(),header->sectionSize(i));
        if (header->isSortIndicatorShown() && header->sortIndicatorSection() == i)
            opt.sortIndicator = header->sortIndicatorOrder() == Qt::AscendingOrder ? QStyleOptionHeader::SortDown : QStyleOptionHeader::SortUp;
        QRectF r = header->style()->subElementRect(QStyle::SE_HeaderLabel, &opt, header);
        if (!opt.icon.isNull()) r.adjust(header->style()->pixelMetric(QStyle::PM_SmallIconSize, &opt, header)+2,0,0,0);
        const QVariant roleFont = header->model()->headerData(i,opt.orientation,Qt::FontRole);
        const QFont font = roleFont.isValid() ? qvariant_cast<QFont>(roleFont).resolve(header->font()) : header->font();
        measure(a, header, opt.text, r, Qt::TextSingleLine, font, false, false);
    }
}

Qt::ToolButtonStyle effectiveToolButtonStyle(QToolButton *tool)
{
    QStyleOptionToolButton option;
    option.initFrom(tool);
    option.text = tool->text();
    option.icon = tool->icon();
    option.iconSize = tool->iconSize();
    option.arrowType = tool->arrowType();
    option.toolButtonStyle = tool->toolButtonStyle();
    return option.toolButtonStyle == Qt::ToolButtonFollowStyle
        ? static_cast<Qt::ToolButtonStyle>(tool->style()->styleHint(QStyle::SH_ToolButtonStyle, &option, tool))
        : option.toolButtonStyle;
}

void buttonName(Audit &a, QAbstractButton *button, QAccessibleInterface *iface)
{
    // QAbstractButton text is plain text with mnemonics, even if it resembles HTML.
    // Explicit names may add context, but must retain every painted caption.
    const QString actual = iface ? iface->text(QAccessible::Name) : QString();
    const auto caption = [&](const QString &painted, const QString &expected) {
        if (expected.trimmed().isEmpty()) return;
        a.require(iface && actual.simplified().contains(expected.simplified()),
                  id(button) + " accessible name differs from displayed control text"
                  + " visible=[" + painted + "] expected=[" + expected + "] actual=[" + actual + ']');
    };
    bool paintsText = true;
    if (auto *tool = qobject_cast<QToolButton *>(button)) {
        if (effectiveToolButtonStyle(tool) == Qt::ToolButtonIconOnly) {
            paintsText = tool->icon().isNull() && tool->arrowType() == Qt::NoArrow;
            // IconOnly can fall back to a text glyph (the overflow button's ⋯).
            // Its descriptive accessible name must not be forced to name the glyph.
            bool hasWords = false;
            for (const QChar ch : tool->text()) hasWords |= ch.isLetterOrNumber();
            paintsText = paintsText && hasWords;
        }
    }
    // A menu may paint a punctuation glyph instead of a word. Its accessible
    // name describes the action, independently of the selected QStyle.
    if (auto *tool = qobject_cast<QToolButton *>(button); tool && tool->menu() &&
        tool->text() == QStringLiteral("⋯")) paintsText = false;
    if (paintsText) caption(button->text(), mnemonic(button->text()));
    // A composite's author-supplied accessible name identifies its action.
    // Details such as timestamps and indicators are independently audited on
    // the child labels. Generated names must preserve the labels they use.
    if (button->property("panelKeyboardGeneratedName").toString() != actual || actual.isEmpty()) return;
    // Layout buttons and launcher tiles paint real child labels rather than
    // button->text(). IconOnly does not hide these independent child captions.
    for (auto *label : button->findChildren<QLabel *>()) {
        if (!visible(label, button) || label->text().isEmpty()) continue;
        // Do not attribute another nested control's caption to this button.
        QWidget *owner = label->parentWidget();
        while (owner && owner != button && !qobject_cast<QAbstractButton *>(owner)) owner = owner->parentWidget();
        if (owner != button) continue;
        const bool rich = label->textFormat() == Qt::RichText ||
            (label->textFormat() == Qt::AutoText && Qt::mightBeRichText(label->text()));
        QString painted = rich ? plain(label->text()) : label->text();
        if (label->buddy()) painted = mnemonic(painted);
        QString expected = painted;
        const QString full = label->accessibleName();
        if (!full.isEmpty() && full != label->text()) {
            // Only accept the full identity when the production data binding
            // really painted its elision. Keep the independent tooltip check.
            const int width = qMax(0, label->contentsRect().width() -
                2 * label->margin() - qMax(0, label->indent()));
            QString display = full;
            display.replace('\n', ' '); display.replace('\r', ' ');
            if (!rich && !label->wordWrap() && label->text() == AdaptiveUi::elidedDataText(
                    QFontMetricsF(label->font(), label), display, width)) {
                identity(a, label, full, label->toolTip(), " button caption");
                expected = full;
            }
        }
        caption(painted, expected);
    }
}
} // namespace


void Audit::accessibility(QWidget *root)
{
    // Do not install a controller here: a missing production integration must fail.
    require(root->findChild<QObject *>(QStringLiteral("panelKeyboardController")),
            id(root) + " missing production keyboard controller");
    auto *surface = QAccessible::queryAccessibleInterface(root);
    require(surface && !surface->text(QAccessible::Name).isEmpty() &&
            !surface->text(QAccessible::Description).isEmpty(), id(root) + " unnamed/undescribed surface");
    if (UiLanguage::text("触控剪贴板") != QStringLiteral("触控剪贴板"))
        require(UiLanguage::text("按 Tab 或 Shift+Tab 移动焦点，按 Esc 返回或关闭") !=
                QStringLiteral("按 Tab 或 Shift+Tab 移动焦点，按 Esc 返回或关闭"),
                "missing translated keyboard navigation description");
    const auto declared = PanelKeyboard::focusOrder(root);
    for (auto *w : root->findChildren<QWidget *>()) {
        if (!visible(w, root) || !w->isEnabled() || qobject_cast<QScrollBar *>(w)) continue;
        if (w->parentWidget() && (qobject_cast<QAbstractSpinBox *>(w->parentWidget()) ||
                                 qobject_cast<QComboBox *>(w->parentWidget()))) continue;
        const bool control = qobject_cast<QAbstractButton *>(w) || qobject_cast<QLineEdit *>(w) ||
            qobject_cast<QComboBox *>(w) || qobject_cast<QAbstractSpinBox *>(w) ||
            qobject_cast<QSlider *>(w) || qobject_cast<QListWidget *>(w) ||
            qobject_cast<QPlainTextEdit *>(w) || w->property("panelKeyboardControl").toBool();
        if (!control) continue;
        ++accessibleControls;
        auto *iface = QAccessible::queryAccessibleInterface(w);
        require(iface && !iface->text(QAccessible::Name).trimmed().isEmpty(), id(w) + " empty accessible name");
        require(iface && !iface->text(QAccessible::Description).trimmed().isEmpty(), id(w) + " empty accessible description");
        require(declared.contains(w), id(w) + " actionable control excluded from Tab traversal");
        if (auto *button = qobject_cast<QAbstractButton *>(w)) buttonName(*this, button, iface);
        if (dynamic_cast<CapsuleSlider *>(w))
            require(iface && iface->role() == QAccessible::Slider && iface->valueInterface() && iface->actionInterface(),
                    id(w) + " custom slider lacks real accessible value/action interface");
        if (dynamic_cast<IosToggleSwitch *>(w))
            require(iface && iface->state().checkable && iface->actionInterface(), id(w) + " custom switch lacks accessible state/action");
        if (auto *list = qobject_cast<QListWidget *>(w)) {
            for (int row = 0; row < list->count(); ++row) {
                require(!list->item(row)->data(Qt::AccessibleTextRole).toString().isEmpty() &&
                        !list->item(row)->data(Qt::AccessibleDescriptionRole).toString().isEmpty(),
                        id(w) + " custom delegate row lacks full accessible identity/description");
            }
        }
    }
    if (declared.isEmpty()) return;
    // Tab/Backtab only. Never activate controls or change slider values here.
    // Model the source application retaining focus while the non-activating
    // touch panel is shown. Offscreen QPA keeps a stale focusWindow if the
    // previous top-level widget was hidden without a foreground successor.
    QWidget foreground;
    if (root->testAttribute(Qt::WA_ShowWithoutActivating) ||
        root->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus)) {
        foreground.show();
        foreground.activateWindow();
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
    PanelKeyboard::begin(root, declared.first());
    // begin() requests native activation; the offscreen/modal Settings window
    // receives it through the event queue. Drain once before asserting focus.
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    const auto order = PanelKeyboard::focusOrder(root);
    require(!order.isEmpty(), id(root) + " empty keyboard-mode focus order");
    if (order.isEmpty()) return;
    auto focusedControl = [&](QWidget *expected, const QString &direction) {
        QWidget *focused = QApplication::focusWidget();
        require(focused == expected, id(expected) + " not reached by actual " + direction
                + " event actual=" + (focused ? id(focused) : QStringLiteral("<none>")));
        ++keyboardVisits;
        if (!focused) return;
        // Check the actual focused widget after every forward/reverse visit,
        // including the initial focus and wrap, through every nested viewport.
        for (auto *p = focused->parentWidget(); p; p = p->parentWidget()) {
            if (auto *scroll = qobject_cast<QAbstractScrollArea *>(p)) {
                const QRect exposed(focused->mapTo(scroll->viewport(), QPoint()), focused->size());
                require(exposed.intersects(scroll->viewport()->rect()),
                        id(focused) + " focus did not reveal scroll content through " + id(scroll)
                        + " focus=" + box(exposed) + " viewport=" + box(scroll->viewport()->rect()));
            }
        }
    };
    auto tab = [&](int key, Qt::KeyboardModifiers modifiers) {
        QWidget *focused = QApplication::focusWidget();
        require(focused && focused->window() == root, id(root) + " focus left surface");
        if (!focused) return;
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QApplication::sendEvent(focused, &event);
        // The production event filter sets focus and reveals it synchronously.
        // Per-key event-loop pumping multiplies the full sanitizer matrix cost.
    };
    for (int i = 0; i < order.size(); ++i) {
        focusedControl(order[i], QStringLiteral("Tab"));
        tab(Qt::Key_Tab, Qt::NoModifier);
    }
    require(QApplication::focusWidget() == order.first(), id(root) + " Tab did not wrap");
    focusedControl(order.first(), QStringLiteral("Tab wrap"));
    for (int i = order.size()-1; i >= 0; --i) {
        tab(Qt::Key_Backtab, Qt::ShiftModifier);
        focusedControl(order[i], QStringLiteral("Backtab"));
    }
}

void Audit::panel(QWidget *root, int requestedWidth, const QString &name, const QString &screenshots)
{
    const QString old = context;
    context += '/' + name;
    ++panels;
    root->resize(requestedWidth, root->height());
    root->show(); settle();
    require(root->width() == requestedWidth, QStringLiteral("unintended width growth requested=%1 actual=%2 min=%3 appFont=%4")
        .arg(requestedWidth).arg(root->width()).arg(root->minimumWidth()).arg(QApplication::font().toString()));
    const QPixmap rendered = root->grab(); ++paints;
    require(!rendered.isNull(), "actual offscreen paint is empty");
    QList<QWidget *> widgets{root}; widgets.append(root->findChildren<QWidget *>());
    for (auto *w : widgets) {
        if (!visible(w, root)) continue;
        siblings(w->layout());
        if (dynamic_cast<AdaptiveUi::AdaptiveOverflowBar *>(w)) {
            QList<QWidget *> children;
            for (auto *child : w->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
                if (visible(child,root) && !child->isWindow()) children.append(child);
            overlap(*this, children);
        }
        // Scrollbar helper boxes are style-owned siblings of the viewport, not
        // scroll content. Checking the viewport and bars covers their geometry.
        const bool helper = w->objectName() == "qt_scrollarea_hcontainer" || w->objectName() == "qt_scrollarea_vcontainer";
        if (w != root && !helper) clips(w, w->rect());
        if (auto *label = qobject_cast<QLabel *>(w)) auditLabel(*this, label);
        else if (auto *button = qobject_cast<QAbstractButton *>(w)) auditButton(*this, button);
        else if (auto *combo = qobject_cast<QComboBox *>(w)) auditCombo(*this, combo);
        else if (auto *edit = qobject_cast<QLineEdit *>(w)) {
            QStyleOptionFrame opt; opt.initFrom(edit);
            opt.lineWidth = edit->hasFrame() ? edit->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &opt, edit) : 0;
            const QRectF r = edit->style()->subElementRect(QStyle::SE_LineEditContents, &opt, edit).marginsRemoved(edit->textMargins());
            const QFontMetricsF fm(edit->font(), edit);
            require(fm.height() <= r.height()+epsilon(edit), id(edit)+" editor vertical glyph clipping paint="+box(r));
            // An empty field cannot scroll its placeholder into view. Qt keeps
            // two logical pixels between the text and each horizontal edge.
            if (!edit->placeholderText().isEmpty())
                text(edit, edit->placeholderText(), r.adjusted(2, 0, -2, 0), Qt::TextSingleLine);
        }
        if (auto *tabs = qobject_cast<QTabBar *>(w)) auditTabs(*this, tabs);
        if (auto *group = qobject_cast<QGroupBox *>(w)) auditGroup(*this, group);
        if (auto *list = qobject_cast<QListWidget *>(w)) auditList(*this, list);
        if (auto *header = qobject_cast<QHeaderView *>(w)) auditHeader(*this, header);
    }
    if (!screenshots.isEmpty()) {
        const QString filename = QString(context).replace('/', '_').replace(' ', '_') + ".png";
        require(rendered.save(QDir(screenshots).filePath(filename)), "screenshot save " + filename);
    }
    accessibility(root);
    context = old;
}
} // namespace AdaptiveGuard
