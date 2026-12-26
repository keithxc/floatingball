#include "adaptive_ui.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QAbstractTextDocumentLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFontMetricsF>
#include <QHelpEvent>
#include <QLabel>
#include <QPointer>
#include <QPersistentModelIndex>
#include <QPushButton>
#include <QRadioButton>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTextDocument>
#include <QTextLayout>
#include <QVariant>
#include <algorithm>
#include <cmath>

namespace AdaptiveUi {
namespace {
const QString sample = QStringLiteral("AgÄöü中文한글gy123");
int rounded(qreal value, const QWidget *device = nullptr)
{
    const qreal dpr = device ? std::max(qreal(0.01), device->devicePixelRatioF()) : 1;
    return int(std::ceil(std::ceil(value * dpr) / dpr));
}
qreal baselineHeight(const QFontMetricsF &fm, const QString &text)
{
    // Shape the complete run so fallback fonts, ligatures and combining marks
    // contribute their actual ink extents above and below the baseline.
    const QRectF ink = fm.tightBoundingRect(text);
    return std::max(fm.ascent(), -ink.top()) + std::max(fm.descent(), ink.bottom());
}
int textHeight(const QFontMetricsF &fm, const QWidget *device = nullptr)
{
    return rounded(baselineHeight(fm, sample), device);
}
QSize textSize(const QWidget *device, const QString &text, bool mnemonic = false)
{
    const QFontMetricsF fm(device->font(), device);
    QString display;
    display.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (mnemonic && text.at(i) == QLatin1Char('&')) {
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('&')) ++i;
            else continue;
        }
        display += text.at(i);
    }
    qreal width = 0, height = 0;
    // Account for advance (spaces), italic bearings and per-glyph baseline
    // extremes. Ink from two fallback fonts may exceed either font's height.
    const auto lines = display.split(QLatin1Char('\n'));
    for (const auto &line : lines) {
        const QRectF ink = fm.tightBoundingRect(line);
        width = std::max(width, std::max(fm.horizontalAdvance(line), ink.right())
                               - std::min(qreal(0), ink.left()));
        height += std::max({baselineHeight(fm, line), baselineHeight(fm, sample),
                            fm.boundingRect(QRectF(), Qt::TextSingleLine, line).height()});
    }
    return QSize(rounded(width, device), rounded(height, device));
}

// Measurement must never resolve HTML images or stylesheets from disk/network.
class LabelDocument final : public QTextDocument
{
protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

int labelTextHeight(QLabel *label, qreal width)
{
    const QFontMetricsF fm(label->font(), label);
    const bool rich = label->textFormat() == Qt::RichText
        || (label->textFormat() == Qt::AutoText && Qt::mightBeRichText(label->text()));
    if (rich) {
        LabelDocument document;
        document.setResourceProvider([](const QUrl &) { return QVariant(); });
        document.documentLayout()->setPaintDevice(label);
        document.setDefaultFont(label->font());
        document.setDocumentMargin(0);
        QTextOption option;
        option.setWrapMode(label->wordWrap() ? QTextOption::WordWrap : QTextOption::NoWrap);
        option.setTextDirection(label->layoutDirection());
        document.setDefaultTextOption(option);
        document.setHtml(label->text());
        document.setTextWidth(width);
        return rounded(document.size().height(), label);
    }
    QString text = label->text();
    if (label->buddy()) {
        text.replace(QStringLiteral("&&"), QChar(0xe000));
        text.remove(QLatin1Char('&'));
        text.replace(QChar(0xe000), QLatin1Char('&'));
    }
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text.replace(QLatin1Char('\t'), QLatin1Char(' '));
    text.replace(QLatin1Char('\n'), QChar::LineSeparator);
    QTextLayout layout(text, label->font(), label);
    QTextOption option;
    option.setWrapMode(label->wordWrap() ? QTextOption::WordWrap : QTextOption::NoWrap);
    option.setTextDirection(label->layoutDirection());
    layout.setTextOption(option);
    qreal height = -fm.leading(), top = 0, bottom = 0;
    layout.beginLayout();
    while (true) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(width);
        // drawText ceils each line's top, but keeps its shaped ascent/descent
        // fractional. A sample run or QTextLine::height() can miss half a DIP.
        const qreal lineTop = std::ceil(height + fm.leading());
        line.setPosition(QPointF(0, lineTop));
        QString run = text.mid(line.textStart(), line.textLength());
        run.remove(QChar::LineSeparator);
        const QRectF ink = fm.tightBoundingRect(run);
        const qreal baseline = lineTop + line.ascent();
        top = std::min(top, baseline + std::min(-line.ascent(), ink.top()));
        bottom = std::max(bottom, baseline + std::max(line.descent(), ink.bottom()));
        height = baseline + line.descent();
    }
    layout.endLayout();
    const int flags = label->wordWrap() ? Qt::TextWordWrap : 0;
    const QRectF bounds = fm.boundingRect(QRectF(0, 0, width, QWIDGETSIZE_MAX), flags, text);
    return rounded(std::max(bounds.height(), bottom - top), label);
}

qreal wrapTextWidth(QLabel *label)
{
    const bool rich = label->textFormat() == Qt::RichText
        || (label->textFormat() == Qt::AutoText && Qt::mightBeRichText(label->text()));
    if (!rich) {
        int flags = Qt::TextWordWrap | Qt::TextExpandTabs;
        if (label->buddy()) flags |= Qt::TextShowMnemonic;
        // Qt shapes complete runs and applies Unicode line breaking. Unlike
        // splitting on spaces, this preserves NBSP and allows CJK boundaries.
        return QFontMetricsF(label->font(), label).boundingRect(
            QRectF(0, 0, 1, QWIDGETSIZE_MAX), flags, label->text()).width();
    }
    LabelDocument document;
    document.setResourceProvider([](const QUrl &) { return QVariant(); });
    document.documentLayout()->setPaintDevice(label);
    document.setDefaultFont(label->font());
    document.setDocumentMargin(0);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    document.setDefaultTextOption(option);
    document.setHtml(label->text());
    document.setTextWidth(1);
    // idealWidth includes formatted runs, rather than measuring HTML source or
    // allowing WrapAtWordBoundaryOrAnywhere to split an unbreakable word.
    return document.idealWidth();
}
bool metricEvent(QEvent::Type type)
{
    return type == QEvent::FontChange || type == QEvent::ApplicationFontChange
        || type == QEvent::StyleChange || type == QEvent::LanguageChange
        || type == QEvent::LayoutDirectionChange || type == QEvent::ScreenChangeInternal
        || type == QEvent::DevicePixelRatioChange || type == QEvent::PolishRequest;
}
void minimum(QWidget *widget, QSize size)
{
    if (widget->minimumSize() != size)
        widget->setMinimumSize(size);
}
QSize buttonSize(QAbstractButton *button)
{
    QSize content = textSize(button, button->text(), true);
    if (!button->icon().isNull()) {
        const QSize icon = button->iconSize();
        content = QSize(content.width() + icon.width() + (button->text().isEmpty() ? 0 : 6),
                        std::max(content.height(), icon.height()));
    }
    QSize styled;
    if (auto *tool = qobject_cast<QToolButton *>(button)) {
        QStyleOptionToolButton option;
        option.initFrom(tool);
        option.text = tool->text();
        option.icon = tool->icon();
        option.iconSize = tool->iconSize();
        option.toolButtonStyle = tool->toolButtonStyle();
        if (tool->menu())
            option.features |= QStyleOptionToolButton::HasMenu;
        if (tool->toolButtonStyle() == Qt::ToolButtonIconOnly && !tool->icon().isNull())
            content = tool->iconSize();
        else if (tool->toolButtonStyle() == Qt::ToolButtonTextUnderIcon && !tool->icon().isNull())
            content = QSize(std::max(textSize(tool, tool->text(), true).width(), tool->iconSize().width()),
                            textSize(tool, tool->text(), true).height() + tool->iconSize().height() + 4);
        styled = tool->style()->sizeFromContents(QStyle::CT_ToolButton, &option, content, tool);
    } else {
        QStyleOptionButton option;
        option.initFrom(button);
        option.text = button->text();
        option.icon = button->icon();
        option.iconSize = button->iconSize();
        auto type = QStyle::CT_PushButton;
        if (qobject_cast<QCheckBox *>(button))
            type = QStyle::CT_CheckBox;
        else if (qobject_cast<QRadioButton *>(button))
            type = QStyle::CT_RadioButton;
        if (auto *push = qobject_cast<QPushButton *>(button)) {
            if (push->isDefault()) option.features |= QStyleOptionButton::DefaultButton;
            if (push->autoDefault()) option.features |= QStyleOptionButton::AutoDefaultButton;
            if (push->menu()) option.features |= QStyleOptionButton::HasMenu;
        }
        styled = button->style()->sizeFromContents(type, &option, content, button);
    }
    return styled.expandedTo(button->sizeHint()).expandedTo(
        QSize(content.width(),
              std::max(content.height(), textHeight(QFontMetricsF(button->font(), button), button)) + 8));
}

int buttonMode(const QAbstractButton *button)
{
    if (const auto *tool = qobject_cast<const QToolButton *>(button))
        return int(tool->toolButtonStyle()) | (int(tool->popupMode()) << 4)
            | (tool->menu() ? 256 : 0);
    if (const auto *push = qobject_cast<const QPushButton *>(button))
        return int(push->isDefault()) | (int(push->autoDefault()) << 1) | (push->menu() ? 4 : 0);
    return 0;
}

// Paint observes only cheap setter state; geometry changes run in a queued turn.
class Binding final : public QObject
{
public:
    enum Kind { Button, Combo, Wrap, Data };
    Binding(QWidget *widget, Kind kind) : QObject(widget), w(widget), kind(kind), floor(widget->minimumSize())
    {
        widget->installEventFilter(this);
        if (auto *combo = qobject_cast<QComboBox *>(widget))
            connect(combo, &QComboBox::currentTextChanged, this, [this] { schedule(); });
    }
    QWidget *w;
    Kind kind;
    QString full, rendered;
    int preferredLines = 2;
    bool pending = false, updating = false, metricsDirty = true, modelDirty = true;
    QPointer<QAbstractItemModel> model;
    QPointer<QWidget> host;
    QList<QMetaObject::Connection> connections;
    QSize floor, applied = QSize(-1, -1), options;
    QString lastText;
    QSize lastIconSize, lastSize;
    qint64 lastIcon = -1;
    int lastMode = -1, lastColumn = -1, lastMargin = -1, lastIndent = -2;
    Qt::Alignment lastAlignment;
    Qt::TextFormat lastFormat = Qt::AutoText;
    bool lastHasBuddy = false;
    int lastFrameWidth = -1;
    QPersistentModelIndex lastRoot;
    QMargins lastMargins;
    bool initialized = false;

    void schedule()
    {
        if (pending || updating) return;
        pending = true;
        QTimer::singleShot(0, this, [this] { pending = false; refresh(); });
    }
    bool changed() const
    {
        if (!initialized || metricsDirty || (applied.isValid() && w->minimumSize() != applied)) return true;
        if (auto *button = qobject_cast<QAbstractButton *>(w)) {
            const int mode = buttonMode(button);
            return button->text() != lastText || button->icon().cacheKey() != lastIcon
                || button->iconSize() != lastIconSize || mode != lastMode;
        }
        if (auto *combo = qobject_cast<QComboBox *>(w))
            return modelDirty || combo->model() != model || combo->currentText() != lastText
                || combo->itemIcon(combo->currentIndex()).cacheKey() != lastIcon || combo->iconSize() != lastIconSize
                || (int(combo->isEditable()) | (int(combo->hasFrame()) << 1)) != lastMode
                || combo->modelColumn() != lastColumn || combo->rootModelIndex() != lastRoot;
        auto *label = static_cast<QLabel *>(w);
        return label->text() != lastText || w->size() != lastSize
            || label->contentsMargins() != lastMargins || label->margin() != lastMargin
            || label->indent() != lastIndent
            || (kind == Wrap && (label->alignment() != lastAlignment
                || label->textFormat() != lastFormat || bool(label->buddy()) != lastHasBuddy
                || label->frameWidth() != lastFrameWidth));
    }
    void applyMinimum(QSize size)
    {
        // Preserve external touch targets, but do not feed our own last result back
        // into the floor: that would prevent shrinking after a text/font change.
        if (applied.isValid()) {
            if (w->minimumWidth() != applied.width()) floor.setWidth(w->minimumWidth());
            if (w->minimumHeight() != applied.height()) floor.setHeight(w->minimumHeight());
        }
        size = size.expandedTo(floor);
        QSize maximum = w->maximumSize();
        if (maximum.width() < size.width()) maximum.setWidth(QWIDGETSIZE_MAX);
        if (maximum.height() < size.height()) maximum.setHeight(QWIDGETSIZE_MAX);
        if (maximum != w->maximumSize()) w->setMaximumSize(maximum);
        minimum(w, size);
        applied = size;
    }
    void watchModel(QComboBox *combo)
    {
        if (model == combo->model()) return;
        for (const auto &connection : connections) QObject::disconnect(connection);
        connections.clear();
        model = combo->model();
        modelDirty = true;
        if (!model) return;
        const auto changed = [this] { modelDirty = true; schedule(); };
        connections << connect(model, &QAbstractItemModel::dataChanged, this, changed)
                    << connect(model, &QAbstractItemModel::rowsInserted, this, changed)
                    << connect(model, &QAbstractItemModel::rowsRemoved, this, changed)
                    << connect(model, &QAbstractItemModel::rowsMoved, this, changed)
                    << connect(model, &QAbstractItemModel::columnsInserted, this, changed)
                    << connect(model, &QAbstractItemModel::columnsRemoved, this, changed)
                    << connect(model, &QAbstractItemModel::columnsMoved, this, changed)
                    << connect(model, &QAbstractItemModel::modelReset, this, changed)
                    << connect(model, &QAbstractItemModel::layoutChanged, this, changed);
    }
    void refresh()
    {
        if (updating) return;
        if (host != w->parentWidget()) {
            if (host) host->removeEventFilter(this);
            host = w->parentWidget();
            if (host) host->installEventFilter(this);
        }
        if (!changed()) return;
        updating = true;
        if (kind == Button) {
            auto *button = static_cast<QAbstractButton *>(w);
            applyMinimum(buttonSize(button));
            lastText = button->text();
            lastIcon = button->icon().cacheKey();
            lastIconSize = button->iconSize();
            lastMode = buttonMode(button);
        }
        if (kind == Combo) {
            auto *combo = static_cast<QComboBox *>(w);
            watchModel(combo);
            if (metricsDirty || modelDirty || combo->iconSize() != lastIconSize
                || combo->modelColumn() != lastColumn || combo->rootModelIndex() != lastRoot) {
                options = QSize(0, 0);
                for (int row = 0; row < combo->count(); ++row) {
                    QSize item = textSize(combo, combo->itemText(row));
                    if (!combo->itemIcon(row).isNull())
                        item = QSize(item.width() + combo->iconSize().width() + 6,
                                     std::max(item.height(), combo->iconSize().height()));
                    options = options.expandedTo(item);
                }
                modelDirty = false;
            }
            QSize content = textSize(combo, combo->currentText()).expandedTo(options);
            if (!combo->itemIcon(combo->currentIndex()).isNull())
                content = content.expandedTo(textSize(combo, combo->currentText())
                    + QSize(combo->iconSize().width() + 6, 0));
            QStyleOptionComboBox option;
            option.initFrom(combo);
            option.editable = combo->isEditable();
            option.frame = combo->hasFrame();
            option.currentText = combo->currentText();
            option.currentIcon = combo->itemIcon(combo->currentIndex());
            option.iconSize = combo->iconSize();
            applyMinimum(combo->style()->sizeFromContents(QStyle::CT_ComboBox, &option,
                content, combo).expandedTo(QSize(content.width(), textHeight(
                    QFontMetricsF(combo->font(), combo), combo) + 8)));
            lastText = combo->currentText();
            lastIcon = combo->itemIcon(combo->currentIndex()).cacheKey();
            lastIconSize = combo->iconSize();
            lastMode = int(combo->isEditable()) | (int(combo->hasFrame()) << 1);
            lastColumn = combo->modelColumn();
            lastRoot = combo->rootModelIndex();
        }
        if (kind == Data) {
            auto *label = static_cast<QLabel *>(w);
            if (label->text() != rendered) full = label->text();
            const int width = std::max(0, label->contentsRect().width() - 2 * label->margin()
                                          - std::max(0, label->indent()));
            const QFontMetricsF fm(label->font(), label);
            QString display = full;
            display.replace(QLatin1Char('\n'), QLatin1Char(' '));
            display.replace(QLatin1Char('\r'), QLatin1Char(' '));
            rendered = elidedDataText(fm, display, width);
            if (label->text() != rendered) label->setText(rendered);
            if (label->toolTip() != full) label->setToolTip(full);
            if (label->accessibleName() != full) label->setAccessibleName(full);
            const int lineHeight = std::max(textHeight(fm, label), labelTextHeight(label, width));
            applyMinimum(QSize(0, lineHeight + 2 * label->margin()
                + label->contentsMargins().top() + label->contentsMargins().bottom()));
        }
        if (kind == Wrap) {
            auto *label = static_cast<QLabel *>(w);
            const QFontMetricsF fm(label->font(), label);
            const auto margins = label->contentsMargins();
            int inset = 2 * label->margin() + margins.left() + margins.right();
            int verticalInset = 2 * label->margin() + margins.top() + margins.bottom();
            qreal indent = label->indent();
            if (indent < 0)
                indent = label->frameWidth() > 0
                    ? fm.horizontalAdvance(QLatin1Char('x')) / 2 - label->margin() : 0;
            if (indent > 0) {
                if (label->alignment() & (Qt::AlignLeft | Qt::AlignRight))
                    inset += qCeil(indent);
                if (label->alignment() & (Qt::AlignTop | Qt::AlignBottom))
                    verticalInset += qCeil(indent);
            }
            const QSize preferred(std::max(1, rounded(fm.horizontalAdvance(label->text())
                                      / std::max(1, preferredLines), label)) + inset,
                                  std::max(1, preferredLines) * textHeight(fm, label) + verticalInset);
            if (label->property("adaptiveUiPreferredSize").toSize() != preferred)
                label->setProperty("adaptiveUiPreferredSize", preferred);
            // QLabel's integer height-for-width can round down the final shaped
            // line. Recompute at the current width (including after widening),
            // rather than adding padding to every line or retaining a tall floor.
            const int height = std::max(textHeight(fm, label),
                labelTextHeight(label, std::max(1, label->width() - inset)));
            applyMinimum(QSize(std::max(1, rounded(wrapTextWidth(label), label))
                               + inset, height + verticalInset));
        }
        if (auto *label = qobject_cast<QLabel *>(w)) {
            lastText = label->text();
            lastMargins = label->contentsMargins();
            lastMargin = label->margin();
            lastIndent = label->indent();
            lastAlignment = label->alignment();
            lastFormat = label->textFormat();
            lastHasBuddy = bool(label->buddy());
            lastFrameWidth = label->frameWidth();
        }
        lastSize = w->size();
        initialized = true;
        metricsDirty = false;
        updating = false;

    }
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object != w) {
            if (event->type() == QEvent::LayoutRequest) schedule();
            return false;
        }
        if (kind == Data && event->type() == QEvent::ToolTip && Qt::mightBeRichText(full)) {
            auto *help = static_cast<QHelpEvent *>(event);
            QToolTip::showText(help->globalPos(), Qt::convertFromPlainText(full), w);
            return true;
        }
        if (metricEvent(event->type()) || event->type() == QEvent::ContentsRectChange) {
            metricsDirty = true;
            schedule();
        } else if (event->type() == QEvent::Paint) {
            if (changed()) schedule();
        } else if (event->type() == QEvent::Resize || event->type() == QEvent::Show
                   || event->type() == QEvent::LayoutRequest || event->type() == QEvent::UpdateRequest
                   || event->type() == QEvent::DynamicPropertyChange) {
            schedule();
        }
        return false;
    }
};
Binding *binding(QWidget *widget, Binding::Kind kind)
{
    for (auto *child : widget->children()) {
        if (auto *existing = dynamic_cast<Binding *>(child)) {
            if (existing->kind == Binding::Wrap && kind == Binding::Data) {
                widget->setProperty("adaptiveUiPreferredLines", QVariant());
                widget->setProperty("adaptiveUiPreferredSize", QVariant());
            }
            existing->kind = kind;
            return existing;
        }
    }
    return new Binding(widget, kind);
}
} // namespace

int minControlHeight(const QFont &font, int extraPad)
{
    return textHeight(QFontMetricsF(font)) + std::max(0, extraPad);
}
QString elidedDataText(const QFontMetricsF &metrics, const QString &source, int availableWidth)
{
    // Qt's elision uses advances. The actual drawText rectangle can be wider,
    // especially with mixed fallback fonts, emoji, or negative side bearings.
    int budget = availableWidth;
    while (budget > 0) {
        const QString candidate = metrics.elidedText(source, Qt::ElideRight, budget);
        const auto line = metrics.boundingRect(QRectF(), Qt::TextSingleLine, candidate);
        const auto ink = metrics.tightBoundingRect(candidate);
        const int width = qCeil(std::max(line.width(), ink.width()));
        if (width <= availableWidth) return candidate;
        budget -= width - availableWidth;
    }
    return {};
}
void fitButton(QAbstractButton *button)
{
    if (button) binding(button, Binding::Button)->refresh();
}
void fitComboBox(QComboBox *combo)
{
    if (!combo) return;
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    binding(combo, Binding::Combo)->refresh();
}
void configureWrapLabel(QLabel *label, int maxLines)
{
    if (!label) return;
    label->setWordWrap(true);
    label->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    label->setSizePolicy(policy);
    auto *b = binding(label, Binding::Wrap);
    b->preferredLines = std::max(0, maxLines);
    b->metricsDirty = true;
    label->setProperty("adaptiveUiPreferredLines", b->preferredLines);
    b->refresh();
}
void configureElidedDataLabel(QLabel *label, const QString &fullText)
{
    if (!label) return;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(false);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *b = binding(label, Binding::Data);
    b->metricsDirty = true;
    b->full = fullText;
    b->rendered = fullText;
    label->setText(fullText);
    b->refresh();
}

} // namespace AdaptiveUi
