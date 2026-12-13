#include "adaptive_flow_layout.h"
#include "adaptive_ui.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFontMetricsF>
#include <QFontDatabase>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QTimer>
#include <QTextLayout>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <limits>
#include <vector>

// Deliberately exercises only the primitives and Qt Widgets; no application surfaces,
// QtTest, settings, host services, screenshots on disk, or private API access.
namespace {
int failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

// Timers, posted layout requests, and queued primitive refreshes may take several
// event-loop turns. Never use a fixed sleep or assume one processEvents is enough.
bool eventually(const std::function<bool()> &predicate, int timeout = 200)
{
    QElapsedTimer elapsed;
    elapsed.start();
    do {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        if (predicate())
            return true;
    } while (elapsed.elapsed() < timeout);
    return false;
}

void drain()
{
    // A queued sentinel, followed by another turn, drains zero-delay refreshes
    // posted by earlier refreshes without waiting for wall-clock time to pass.
    for (int i = 0; i < 3; ++i) {
        QObject context;
        bool reached = false;
        QTimer::singleShot(0, &context, [&] { reached = true; });
        eventually([&] { return reached; });
    }
}

QFont largerFont(const QWidget &widget)
{
    QFont font = widget.font();
    if (font.pixelSize() > 0)
        font.setPixelSize(font.pixelSize() * 2);
    else
        font.setPointSizeF(std::max(10.0, font.pointSizeF()) * 2.0);
    return font;
}

int textWidth(const QWidget &widget, const QString &text)
{
    return qCeil(QFontMetricsF(widget.font(), &widget).horizontalAdvance(text));
}

// Expose Qt's own paint options, including native style features and state.
class MeasuredButton : public QPushButton
{
public:
    using QPushButton::QPushButton;
    using QPushButton::initStyleOption;
};
class MeasuredCombo : public QComboBox
{
public:
    using QComboBox::initStyleOption;
};

bool textFits(const QWidget &widget, const QString &text, const QRect &area)
{
    const QFontMetricsF fm(widget.font(), &widget);
    const QRectF ink = fm.tightBoundingRect(text);
    return area.width() >= qCeil(std::max(fm.horizontalAdvance(text), ink.width()))
        && area.height() >= qCeil(std::max(fm.height(), ink.height()));
}

bool buttonFits(MeasuredButton &button)
{
    // Exercise both the tightest supported geometry and a larger allocation.
    // sizeFromContents is a style hint, not a cross-platform minimum contract.
    for (const QSize extra : {QSize(0, 0), QSize(80, 24)}) {
        const QSize requested = button.minimumSize() + extra;
        button.resize(requested);
        if (button.size() != requested) return false;
        QStyleOptionButton option;
        button.initStyleOption(&option);
        const QRect area = button.style()->subElementRect(
            QStyle::SE_PushButtonContents, &option, &button);
        if (!button.rect().contains(area) || !textFits(button, button.text(), area))
            return false;
    }
    return true;
}

bool comboFits(MeasuredCombo &combo)
{
    for (const QSize extra : {QSize(0, 0), QSize(80, 24)}) {
        const QSize requested = combo.minimumSize() + extra;
        combo.resize(requested);
        if (combo.size() != requested) return false;
        QStyleOptionComboBox option;
        combo.initStyleOption(&option);
        const QRect area = combo.style()->subControlRect(
            QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, &combo);
        if (!combo.rect().contains(area) || !textFits(combo, combo.currentText(), area))
            return false;
        for (int i = 0; i < combo.count(); ++i) {
            if (!textFits(combo, combo.itemText(i), area))
                return false;
        }
        if (auto *edit = combo.lineEdit()) {
            const QRect editArea = edit->contentsRect().marginsRemoved(edit->textMargins());
            if (!textFits(*edit, combo.currentText(), editArea))
                return false;
        }
    }
    return true;
}

void testPaintDeviceMetrics()
{
    QWidget device;
    device.resize(320, 160);
    device.show();
    drain();
    const qreal dpr = device.devicePixelRatioF();
    check(qIsFinite(dpr) && dpr > 0, "paint device has a positive qreal DPR");
    std::printf("QT_SCALE_FACTOR=%s; device DPR=%.4f; logical DPI=%d\n",
        qgetenv("QT_SCALE_FACTOR").constData(), double(dpr), device.logicalDpiY());

    QImage image(QSize(qCeil(device.width() * dpr), qCeil(device.height() * dpr)),
                 QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr); // Retain fractional scale factors.
    image.setDotsPerMeterX(qRound(device.logicalDpiX() / 0.0254));
    image.setDotsPerMeterY(qRound(device.logicalDpiY() / 0.0254));
    image.fill(Qt::transparent);
    QPainter painter(&image);
    const QFont normal = device.font();
    const QFont large = largerFont(device);
    for (const QFont &font : {normal, large}) {
        painter.setFont(font);
        painter.drawText(QPointF(8, 48), QStringLiteral("Ag 文字 العربية"));
        const QFontMetricsF widgetMetrics(font, &device);
        const QFontMetricsF paintMetrics(painter.fontMetrics());
        check(qAbs(widgetMetrics.height() - paintMetrics.height()) <= 2,
              "rendered and widget font metrics use the same logical units");
        check(AdaptiveUi::minControlHeight(font) >= qCeil(widgetMetrics.height()),
              "control minimum accommodates actual paint-device font height");
        check(AdaptiveUi::minControlHeight(font, 20) >= qCeil(widgetMetrics.height()) + 20
                  && AdaptiveUi::minControlHeight(font, 20) >= AdaptiveUi::minControlHeight(font, 0),
              "extra padding accommodates font height plus logical-pixel padding");
    }
    check(AdaptiveUi::minControlHeight(large) > AdaptiveUi::minControlHeight(normal),
          "larger font increases minimum control height");
}

void testButtonChanges()
{
    MeasuredButton button(QStringLiteral("Go"));
    button.setFixedSize(12, 12); // Legacy constraints must not keep clipping text.
    AdaptiveUi::fitButton(&button);
    button.show();
    check(eventually([&] { return buttonFits(button); }), "fitButton removes clipping constraints");
    const int shortWidth = button.minimumWidth();
    button.setText(QStringLiteral("Open the selected folder 開啟選取的資料夾"));
    check(eventually([&] { return buttonFits(button) && button.minimumWidth() > shortWidth; }),
          "button adapts after text changes without calling fitButton again");
    const int oldHeight = button.minimumHeight();
    button.setFont(largerFont(button));
    check(eventually([&] { return buttonFits(button) && button.minimumHeight() > oldHeight; }),
          "button adapts after font changes");
    button.setStyleSheet(QStringLiteral("QPushButton { padding: 11px 29px; border: 3px solid gray; }"));
    check(eventually([&] { return buttonFits(button); }), "button adapts to stylesheet metrics");
    // Repeated installation must be safe and must not retain the original text.
    AdaptiveUi::fitButton(&button);
    button.setText(QStringLiteral("Save 儲存"));
    check(eventually([&] { return buttonFits(button); }), "button rebinding remains adaptive");
}

void testComboChanges()
{
    MeasuredCombo combo;
    combo.addItems({QStringLiteral("A"), QStringLiteral("BB")});
    combo.setFixedSize(12, 12);
    AdaptiveUi::fitComboBox(&combo);
    combo.show();
    check(eventually([&] { return comboFits(combo); }), "combo removes clipping constraints");
    const int initial = combo.minimumWidth();
    combo.addItem(QStringLiteral("An inserted option much longer than the current selection 插入選項"));
    check(eventually([&] { return comboFits(combo) && combo.minimumWidth() > initial; }),
          "inserting a non-current longest option updates combo width");
    const int inserted = combo.minimumWidth();
    combo.setItemText(2, QStringLiteral("Replacement option ").repeated(8));
    check(eventually([&] { return comboFits(combo) && combo.minimumWidth() > inserted; }),
          "replacing the non-current longest option updates combo width");
    combo.setCurrentIndex(2);
    check(eventually([&] { return comboFits(combo); }), "changing current option preserves fit");
    combo.setEditable(true);
    combo.setEditText(QStringLiteral("Current editable text ").repeated(12));
    check(eventually([&] { return comboFits(combo); }), "editable current text participates in fitting");
    const int oldHeight = combo.minimumHeight();
    combo.setFont(largerFont(combo));
    check(eventually([&] { return comboFits(combo) && combo.minimumHeight() > oldHeight; }),
          "combo adapts to larger fonts");
    combo.setStyleSheet(QStringLiteral("QComboBox { padding: 9px 23px; border: 2px solid gray; }"));
    check(eventually([&] { return comboFits(combo); }), "combo adapts to stylesheet changes");
    combo.setEditable(false);
    combo.clear();
    combo.addItem(QStringLiteral("新的選項 New item"));
    check(eventually([&] { return comboFits(combo); }), "combo survives model clear and repopulation");
}

bool elidedFits(const QLabel &label)
{
    return !label.text().isEmpty()
        && textWidth(label, label.text()) <= label.contentsRect().width() - 2 * label.margin() + 2;
}

void testElidedData()
{
    QLabel label;
    label.setTextFormat(Qt::PlainText);
    const QString first = QStringLiteral("/資料/Reports/quarterly report with a long name.txt ").repeated(32);
    AdaptiveUi::configureElidedDataLabel(&label, first);
    label.resize(textWidth(label, QStringLiteral("Report…")) + 8, label.sizeHint().height() + 8);
    label.show();
    check(eventually([&] { return label.text() != first && elidedFits(label); }),
          "narrow data label displays fitting elided text");
    check(label.toolTip() == first && label.accessibleName() == first,
          "elided data preserves the complete external value for tooltip and accessibility");
    label.resize(textWidth(label, first) + 80, label.height());
    check(eventually([&] { return label.text() == first; }), "regrowing restores original data");
    label.resize(textWidth(label, QStringLiteral("Report…")) + 8, label.height());
    check(eventually([&] { return label.text() != first && elidedFits(label); }),
          "second shrink does not lose original data");
    const QString second = QStringLiteral("新資料 replacement with spaces and line breaks\n").repeated(32);
    label.setText(second); // External updates must replace, rather than elide, stale source data.
    check(eventually([&] {
        return label.toolTip() == second && label.accessibleName() == second && elidedFits(label);
    }), "external text replacement preserves full dynamic data");
    label.setFont(largerFont(label));
    check(eventually([&] { return elidedFits(label); }), "elision recomputes on font changes");
    QString singleLine = second;
    singleLine.replace(QLatin1Char('\n'), QLatin1Char(' '));
    label.resize(textWidth(label, singleLine) + 80, label.height());
    check(eventually([&] { return label.text() == singleLine; }),
          "dynamic value survives shrink and regrow without source truncation");
    AdaptiveUi::configureElidedDataLabel(&label, QString());
    check(eventually([&] {
        return label.text().isEmpty() && label.toolTip().isEmpty() && label.accessibleName().isEmpty();
    }),
          "empty rebind clears stale data and tooltip");
}

// Measure every explicit paragraph at Qt's painted line tops and fallback ink bounds.
int wrappedHeight(const QLabel &label, int width)
{
    const QFontMetricsF fm(label.font(), &label);
    qreal height = -fm.leading(), top = 0, bottom = 0;
    for (const QString &paragraph : label.text().split(QLatin1Char('\n'))) {
        QTextLayout layout(paragraph, label.font(), &label);
        QTextOption option; option.setWrapMode(QTextOption::WordWrap); layout.setTextOption(option);
        layout.beginLayout();
        bool any = false;
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            any = true; line.setLineWidth(width);
            const qreal lineTop = std::ceil(height + fm.leading()), baseline = lineTop + line.ascent();
            const QRectF ink = fm.tightBoundingRect(paragraph.mid(line.textStart(), line.textLength()));
            top = std::min(top, baseline + std::min(-line.ascent(), ink.top()));
            bottom = std::max(bottom, baseline + std::max(line.descent(), ink.bottom()));
            height = baseline + line.descent();
        }
        layout.endLayout();
        if (!any) { height = std::ceil(height + fm.leading()) + fm.height(); bottom = std::max(bottom, height); }
    }
    const qreal bounds = fm.boundingRect(QRectF(0, 0, width, QWIDGETSIZE_MAX), Qt::TextWordWrap, label.text()).height();
    return std::max(qCeil(bounds), qCeil(bottom - top));
}

void testSwitchFromWrappedChromeToData()
{
    QWidget parent;
    auto *flow = new AdaptiveUi::AdaptiveFlowLayout(&parent);
    auto *label = new QLabel(QStringLiteral("Network connection settings"), &parent);
    AdaptiveUi::configureWrapLabel(label);
    flow->addWidget(label);
    parent.show();
    drain();
    check(label->property("adaptiveUiPreferredSize").isValid(),
          "flow receives a wrapped label's preferred geometry");
    const QString data = QStringLiteral("Guest network for a visiting team");
    AdaptiveUi::configureElidedDataLabel(label, data);
    drain();
    check(!label->property("adaptiveUiPreferredLines").isValid()
               && !label->property("adaptiveUiPreferredSize").isValid()
               && !label->wordWrap() && label->toolTip() == data,
          "switching a wrapped flow item to data removes its chrome geometry hints");
}

void testWrapLabels()
{
    const QString mixed = QStringLiteral("繁體中文 English العربية 日本語 한국어 — ").repeated(4)
        + QStringLiteral("\nExplicit second paragraph\n")
        + QStringLiteral("Donaudampfschifffahrtsgesellschaftskapitän");
    for (int preferredLines : {2, 0, 1}) {
        QWidget parent;
        auto *layout = new QVBoxLayout(&parent);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSizeConstraint(QLayout::SetNoConstraint);
        QString source = mixed;
        auto *label = new QLabel(source, &parent);
        AdaptiveUi::configureWrapLabel(label, preferredLines);
        layout->addWidget(label);
        parent.show();
        auto reflow = [&] {
            drain();
            const int narrow = std::max(label->minimumWidth(),
                std::max(100, textWidth(*label, QStringLiteral("繁體中文 English"))));
            int narrowHeight = 0;
            for (int width : {narrow, narrow * 3}) {
                const int required = wrappedHeight(*label, width);
                parent.resize(width, required);
                check(eventually([&] {
                    layout->invalidate(); layout->activate();
                    auto *accessible = QAccessible::queryAccessibleInterface(label);
                    return label->wordWrap() && label->sizePolicy().hasHeightForWidth() && label->hasHeightForWidth()
                        && label->text() == source && accessible && accessible->text(QAccessible::Name) == source
                        && label->width() == width && label->height() >= required && parent.contentsRect().contains(label->geometry());
                }), "wrapped chrome keeps all explicit and wrapped lines visible and accessible");
                if (width == narrow) narrowHeight = required;
                else check(required < narrowHeight, "widening reflows full mixed text into fewer lines");
            }
            check(narrowHeight > 2 * QFontMetricsF(label->font(), label).lineSpacing(),
                  "preferred line count does not cap chrome content");
        };
        reflow();
        label->setFont(largerFont(*label));
        reflow();
        if (preferredLines == 2) {
            source = QStringLiteral("更新文字 Updated words\n") + mixed;
            label->setText(source);
            reflow();
        }
    }
}

void testWrapMinimumWidths()
{
    // Hidden widgets have no paint delivery. Drive the same queued refresh used
    // after a native setter without opening a window or reconfiguring the binding.
    const auto update = [](QLabel &label) {
        QEvent event(QEvent::UpdateRequest);
        QCoreApplication::sendEvent(&label, &event);
        drain();
    };
    const QString german = QStringLiteral("Donaudampfschifffahrtsgesellschaftskapitän");
    const QString paragraph = QStringLiteral("Bitte die ") + german
        + QStringLiteral(" und die weiteren Informationen anzeigen.");
    QLabel label(paragraph);
    label.setTextFormat(Qt::PlainText);
    AdaptiveUi::configureWrapLabel(&label);
    const int wordWidth = textWidth(label, german);
    check(label.minimumWidth() >= wordWidth - 1,
          "native WordWrap minimum protects a real German compound word");
    check(label.minimumWidth() < textWidth(label, paragraph) * 3 / 4,
          "wrapped paragraph minimum does not expand to the whole sentence");
    check(label.hasHeightForWidth()
              && label.heightForWidth(label.minimumWidth())
                  > label.heightForWidth(textWidth(label, paragraph)),
          "long-word floor retains QLabel native height-for-width reflow");

    const int originalWidth = label.minimumWidth();
    const QFont originalFont = label.font();
    label.setFont(largerFont(label));
    update(label);
    check(label.minimumWidth() > originalWidth, "wrap floor grows with shaped font metrics");
    label.setFont(originalFont);
    update(label);
    check(label.minimumWidth() == originalWidth, "wrap floor recovers after shrinking the font");
    label.setText(QStringLiteral("short words in a rather ordinary English wrapped paragraph"));
    update(label);
    check(label.minimumWidth() < originalWidth / 2,
          "replacing a German compound with English words releases the old width floor");

    const QString cjk = QStringLiteral("漢字中文日本語測試文字").repeated(5);
    label.setText(cjk);
    update(label);
    check(label.minimumWidth() <= textWidth(label, QStringLiteral("漢字")) + 2,
          "Unicode WordWrap permits CJK character boundaries without spaces");
    check(label.minimumWidth() >= textWidth(label, QStringLiteral("漢")) - 1,
          "CJK floor still contains a complete shaped glyph");

    label.setText(QStringLiteral("alpha\u00a0beta\u00a0gamma"));
    update(label);
    check(label.minimumWidth() >= textWidth(label, label.text()) - 1,
          "Unicode nonbreaking spaces keep their shaped run intact");

    label.setText(german);
    label.setContentsMargins(3, 5, 7, 11);
    label.setMargin(4);
    label.setIndent(13);
    label.setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    update(label);
    const int leftWidth = label.minimumWidth();
    const int centeredHeight = label.minimumHeight();
    check(leftWidth == originalWidth + 10 + 8 + 13,
          "wrap minimum includes contents margins, label margin and horizontal indent");
    label.setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    update(label);
    check(label.minimumWidth() == leftWidth - 13
              && label.minimumHeight() == centeredHeight + 13,
          "indent follows alignment and can release the horizontal floor");
    label.setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    update(label);
    check(label.minimumWidth() == leftWidth, "right alignment also reserves horizontal indent");

    QLabel framed(german);
    framed.setFrameStyle(QFrame::Box | QFrame::Plain);
    framed.setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    framed.setIndent(0);
    AdaptiveUi::configureWrapLabel(&framed);
    const int noIndentWidth = framed.minimumWidth();
    framed.setIndent(-1);
    update(framed);
    const int automaticIndent = qCeil(QFontMetricsF(framed.font(), &framed)
                                        .horizontalAdvance(QLatin1Char('x')) / 2);
    check(framed.minimumWidth() == noIndentWidth + automaticIndent,
          "framed QLabel reserves its implicit half-x indent");
    framed.setAlignment(Qt::AlignCenter);
    update(framed);
    check(framed.minimumWidth() == noIndentWidth,
          "centered framed QLabel releases its implicit horizontal indent");

    QLabel mnemonic(QStringLiteral("&Donaudampfschifffahrtsgesellschaftskapitän"));
    mnemonic.setTextFormat(Qt::PlainText);
    AdaptiveUi::configureWrapLabel(&mnemonic);
    const int literalWidth = mnemonic.minimumWidth();
    QWidget buddy;
    mnemonic.setBuddy(&buddy);
    update(mnemonic);
    check(mnemonic.minimumWidth() < literalWidth
              && mnemonic.minimumWidth() >= textWidth(mnemonic, german) - 1,
          "buddy changes apply QLabel mnemonic measurement without counting the ampersand");
    mnemonic.setBuddy(nullptr);
    update(mnemonic);
    check(mnemonic.minimumWidth() == literalWidth, "removing buddy restores literal ampersand width");

    for (Qt::TextFormat format : {Qt::RichText, Qt::AutoText}) {
        QLabel rich(QStringLiteral("<p>Bitte <span style='font-size:28pt; font-weight:700'>")
                    + german + QStringLiteral("</span> und weitere Informationen anzeigen.</p>"));
        rich.setTextFormat(format);
        AdaptiveUi::configureWrapLabel(&rich);
        QFont formatted = rich.font();
        formatted.setPointSizeF(28);
        formatted.setBold(true);
        const int formattedWidth = qCeil(QFontMetricsF(formatted, &rich).horizontalAdvance(german));
        check(rich.minimumWidth() >= formattedWidth - 2,
              "rich and auto-rich floors include the formatted German word width");
        check(rich.minimumWidth() < formattedWidth + textWidth(rich, QStringLiteral("Bitte und weitere Informationen anzeigen.")),
              "rich paragraph floor uses its longest formatted fragment instead of the full paragraph");
        const int longWidth = rich.minimumWidth();
        rich.setText(QStringLiteral("<p><b>short words</b> in an ordinary wrapped paragraph</p>"));
        update(rich);
        check(rich.minimumWidth() < longWidth / 2,
              "rich and auto-rich floors shrink after text replacement");
        rich.setText(QStringLiteral("<b>") + cjk + QStringLiteral("</b>"));
        update(rich);
        QFont bold = rich.font();
        bold.setBold(true);
        check(rich.minimumWidth() <= qCeil(QFontMetricsF(bold, &rich).horizontalAdvance(QStringLiteral("漢字"))) + 2,
              "formatted CJK also uses Unicode character wrapping");
    }

    QLabel formatChange(QStringLiteral("<b>short words</b>"));
    formatChange.setTextFormat(Qt::PlainText);
    AdaptiveUi::configureWrapLabel(&formatChange);
    const int sourceWidth = formatChange.minimumWidth();
    formatChange.setTextFormat(Qt::AutoText);
    update(formatChange);
    check(formatChange.minimumWidth() < sourceWidth,
          "text-format-only changes invalidate the cached wrap measurement");
}

// A deterministic HFW child proves flow uses heightForWidth rather than just a
// size hint. Sizes are derived from the current font, not a platform pixel width.
class HeightForWidthWidget final : public QWidget
{
public:
    explicit HeightForWidthWidget(QWidget *parent) : QWidget(parent)
    {
        const QFontMetricsF fm(font(), this);
        m_hint = QSize(qCeil(fm.horizontalAdvance(QStringLiteral("HFW item"))) + 12,
                       qCeil(fm.height()) + 4);
        setMinimumSize(m_hint);
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }
    QSize sizeHint() const override { return m_hint; }
    int heightForWidth(int width) const override { return m_hint.height() + std::max(1, width / 4); }
private:
    QSize m_hint;
};

void checkFlowGeometry(QWidget &parent, const std::vector<QWidget *> &items)
{
    for (size_t i = 0; i < items.size(); ++i) {
        if (!items[i]->isVisible())
            continue;
        check(parent.contentsRect().contains(items[i]->geometry()),
              "flow child fits its sized parent");
        check(items[i]->width() >= items[i]->minimumWidth()
                  && items[i]->height() >= items[i]->minimumHeight(),
              "flow respects child minimum size");
        for (size_t j = i + 1; j < items.size(); ++j) {
            if (items[j]->isVisible())
                check(!items[i]->geometry().intersects(items[j]->geometry()),
                      "visible flow items do not overlap");
        }
    }
}

void testFlowLayout()
{
    QWidget parent;
    auto *flow = new AdaptiveUi::AdaptiveFlowLayout(&parent);
    flow->setContentsMargins(7, 9, 11, 13);
    std::vector<QWidget *> items;
    for (const QString &text : {QStringLiteral("First 第一"), QStringLiteral("Second 第二"),
                                QStringLiteral("Third 第三")}) {
        auto *button = new QPushButton(text, &parent);
        AdaptiveUi::fitButton(button);
        flow->addWidget(button);
        items.push_back(button);
    }
    auto *hfw = new HeightForWidthWidget(&parent);
    flow->addWidget(hfw);
    items.push_back(hfw);
    parent.show();
    drain();
    check(flow->count() == 4 && flow->hasHeightForWidth(), "flow exposes its items and HFW capability");
    const int wide = flow->sizeHint().width() + 40;
    const int narrow = flow->minimumSize().width() + 4;
    const int narrowHeight = flow->heightForWidth(narrow);
    check(narrowHeight > flow->heightForWidth(wide), "narrow parent requires additional flow rows");
    auto resizeParent = [&](int width) {
        parent.resize(width, flow->heightForWidth(width));
        flow->invalidate();
        flow->activate();
        drain();
    };
    resizeParent(narrow);
    checkFlowGeometry(parent, items);
    check(hfw->height() >= hfw->heightForWidth(hfw->width()), "flow allocates the child's HFW height");
    resizeParent(wide);
    checkFlowGeometry(parent, items);
    check(items[0]->y() == items[1]->y() && items[0]->x() < items[1]->x(),
          "wide LTR flow preserves insertion order on one row");
    const QRect firstLtr = items[0]->geometry();
    parent.setLayoutDirection(Qt::RightToLeft);
    resizeParent(wide);
    checkFlowGeometry(parent, items);
    check(items[0]->x() > items[1]->x() && items[0]->size() == firstLtr.size(),
          "RTL reverses visual placement without changing item size");
    resizeParent(narrow);
    checkFlowGeometry(parent, items);

    const int beforeHide = flow->heightForWidth(narrow);
    items[1]->hide();
    items[2]->hide();
    drain();
    resizeParent(narrow);
    check(flow->heightForWidth(narrow) < beforeHide, "hidden items consume no flow rows");
    checkFlowGeometry(parent, items);
    items[1]->show();
    items[2]->show();
    drain();
    resizeParent(narrow);
    check(flow->heightForWidth(narrow) == beforeHide, "showing flow items restores parent height requirement");
    checkFlowGeometry(parent, items);
    check(flow->itemAt(-1) == nullptr && flow->itemAt(flow->count()) == nullptr,
          "out-of-range flow item lookup is safe");
}

// Synthetic items isolate integer boundaries from native style/font limits.
class BoundaryItem final : public QLayoutItem
{
public:
    explicit BoundaryItem(QSize size) : m_size(size) {}
    QSize sizeHint() const override { return m_size; }
    QSize minimumSize() const override { return m_size; }
    QSize maximumSize() const override { return m_size; }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool isEmpty() const override { return false; }
    QRect geometry() const override { return m_geometry; }
    void setGeometry(const QRect &rect) override { m_geometry = rect; }
private:
    QSize m_size;
    QRect m_geometry;
};
// A controlled legal hint avoids fixed-size sentinel semantics and fitButton adjustments.
class BoundaryButton final : public QPushButton
{
public:
    BoundaryButton() : QPushButton(QStringLiteral("x")) {}
    QSize sizeHint() const override { return QSize(QWIDGETSIZE_MAX - 1, QPushButton::sizeHint().height()); }
};
void testLayoutBoundaries()
{
    const int maximum = std::numeric_limits<int>::max();
    AdaptiveUi::AdaptiveFlowLayout large;
    large.setSpacing(maximum);
    large.setContentsMargins(3, 5, 7, 11);
    for (int i = 0; i < 3; ++i) large.addItem(new BoundaryItem(QSize(maximum, maximum)));
    check(large.sizeHint() == QSize(maximum, maximum)
              && large.minimumSize() == QSize(maximum, maximum), "flow hints saturate instead of wrapping");
    for (int width : {std::numeric_limits<int>::min(), 0, 1, maximum}) {
        check(large.heightForWidth(width) == maximum, "flow row sums and extreme spacing saturate");
        large.setGeometry(QRect(-100, -100, std::max(0, width), 100));
        for (int i = 0; i < large.count(); ++i)
            check(large.itemAt(i)->geometry().size() == QSize(maximum, maximum),
                  "flow retains indivisible sizes at coordinate limits");
    }
    QWidget host;
    AdaptiveUi::AdaptiveOverflowBar huge(&host);
    for (int i = 0; i < 130; ++i) huge.addButton(new BoundaryButton);
    check(huge.sizeHint().width() == maximum, "overflow aggregate width saturates");
    huge.resize(200, huge.sizeHint().height());
    host.show();
    huge.show();
    drain();
    for (auto *button : huge.findChildren<QPushButton *>())
        check(button->isHidden(), "oversized actions consistently enter overflow");
    for (int pixels : {1, 128, 512}) {
        for (int factor : {1, 2, 4}) {
            QWidget parent;
            QFont font = parent.font();
            font.setPixelSize(pixels);
            parent.setFont(font);
            auto *flow = new AdaptiveUi::AdaptiveFlowLayout(&parent, factor * 6);
            AdaptiveUi::AdaptiveOverflowBar bar(&parent);
            bar.setFont(font);
            std::vector<QPushButton *> buttons;
            for (int i = 0; i < 3; ++i) {
                auto *item = new QPushButton(QStringLiteral("Action"), &parent);
                AdaptiveUi::fitButton(item);
                item->setMinimumWidth(item->minimumWidth() * factor);
                flow->addWidget(item);
                item->show();
                auto *action = new QPushButton(QStringLiteral("Action"));
                bar.addButton(action, i);
                action->setMinimumWidth(action->minimumWidth() * factor);
                buttons.push_back(action);
            }
            // A shown child receives real resize events, including width zero on offscreen QPA.
            parent.show();
            bar.show();
            drain();
            const int wide = flow->sizeHint().width();
            const int narrow = flow->minimumSize().width();
            check(flow->heightForWidth(narrow) >= flow->heightForWidth(wide),
                  "extreme legal font and size factors preserve flow wrap ordering");
            for (auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
                parent.setLayoutDirection(direction);
                bar.setLayoutDirection(direction);
                for (int width : {narrow, wide}) {
                    const QRect area(0, 0, width, flow->heightForWidth(width));
                    flow->setGeometry(area);
                    for (int i = 0; i < flow->count(); ++i) {
                        const QRect geometry = flow->itemAt(i)->geometry();
                        check(area.contains(geometry), "font/size flow stays inside its required area");
                        for (int j = 0; j < i; ++j)
                            check(!geometry.intersects(flow->itemAt(j)->geometry()),
                                  "font/size flow items stay disjoint in either direction");
                    }
                }
                bar.resize(bar.sizeHint());
                drain();
                for (auto *button : buttons)
                    check(!button->isHidden() && bar.rect().contains(button->geometry()),
                          "extreme-font overflow expands to restore every action in either direction");
                bar.resize(0, bar.sizeHint().height());
                drain();
                check(bar.width() == 0, "overflow fixture reaches zero width");
                for (auto *button : buttons)
                    check(button->isHidden(), "zero-width overflow retains all actions in the menu");
            }
        }
    }
}

QAbstractButton *overflowTrigger(QWidget &bar, const std::vector<QAbstractButton *> &originals)
{
    for (auto *button : bar.findChildren<QAbstractButton *>()) {
        if (button->isVisible() && std::find(originals.begin(), originals.end(), button) == originals.end())
            return button;
    }
    return nullptr;
}

QMenu *visibleMenu()
{
    for (auto *widget : QApplication::topLevelWidgets()) {
        if (auto *menu = qobject_cast<QMenu *>(widget); menu && menu->isVisible())
            return menu;
    }
    return nullptr;
}

// Open the actual popup through the exposed button's public API. A timer services
// even QToolButton's nested menu exec loop; the watchdog closes it on failure.
bool withOverflowMenu(QAbstractButton *trigger, const std::function<void(QMenu &)> &inspect)
{
    if (!trigger)
        return false;
    QEventLoop loop;
    QTimer poll;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    bool observed = false;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (auto *menu = visibleMenu()) {
            poll.stop();
            observed = true;
            QPointer<QMenu> guard(menu);
            inspect(*menu);
            if (guard)
                guard->close();
            loop.quit();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&] {
        poll.stop();
        if (auto *menu = visibleMenu())
            menu->close();
        loop.quit();
    });
    QPointer<QAbstractButton> guard(trigger);
    QTimer::singleShot(0, &loop, [&] {
        if (!guard)
            return;
        if (auto *tool = qobject_cast<QToolButton *>(guard.data()); tool && tool->menu()) {
            tool->showMenu(); // Independent of style-specific popup arrow geometry.
            return;
        }
        const QPointF local = guard->rect().center();
        const QPointF global = guard->mapToGlobal(local.toPoint());
        QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(guard, &press);
        if (guard) {
            QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(guard, &release);
        }
    });
    poll.start(1);
    watchdog.start(400);
    loop.exec();
    drain();
    return observed;
}

QAction *actionFor(QMenu &menu, const QAbstractButton &button)
{
    for (auto *action : menu.actions()) {
        if (action->isVisible() && !action->isSeparator() && action->text() == button.text())
            return action;
    }
    return nullptr;
}

void activateMenuAction(QMenu &menu, QAction &action)
{
    // A disabled action cannot be selected on some styles. Click its actual
    // rectangle instead of accidentally activating a previously selected action.
    if (!action.isEnabled()) {
        const QRect rect = menu.actionGeometry(&action);
        check(!rect.isEmpty(), "disabled action has a real menu hit region");
        if (rect.isEmpty())
            return;
        const QPointF local = rect.center();
        const QPointF global = menu.mapToGlobal(local.toPoint());
        QMouseEvent press(QEvent::MouseButtonPress, local, global, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QPointer<QMenu> guard(&menu);
        QCoreApplication::sendEvent(&menu, &press);
        if (guard)
            QCoreApplication::sendEvent(guard.data(), &release);
        return;
    }
    menu.setActiveAction(&action);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
    QPointer<QMenu> guard(&menu);
    QCoreApplication::sendEvent(&menu, &press);
    if (guard)
        QCoreApplication::sendEvent(guard.data(), &release);
}

void testOverflowVisibilityAndHeight()
{
    AdaptiveUi::AdaptiveOverflowBar bar(nullptr, QStringLiteral("Weitere Aktionen"));
    auto *button = new QPushButton(QStringLiteral("Tall action"));
    button->setMinimumHeight(80);
    bar.setContentsMargins(3, 4, 3, 5);
    bar.addButton(button);
    const int height = bar.minimumSizeHint().height();
    check(height >= button->minimumHeight() + 9, "overflow minimum includes the tallest action and margins");
    bar.resize(bar.sizeHint().width(), height);
    bar.show();
    drain();
    check(button->isVisible() && bar.contentsRect().contains(button->geometry()),
          "tall action fits inside a bar allocated its minimum height");

    bar.setButtonVisible(button, true);
    button->hide();
    drain();
    check(button->isHidden(), "ordinary hide takes effect after explicit participation");
    bar.setButtonVisible(button, false);
    drain();
    button->show();
    drain();
    check(button->isVisible(), "ordinary show restores a previously excluded action");

    bar.resize(bar.minimumSizeHint().width(), height);
    drain();
    auto *trigger = overflowTrigger(bar, {button});
    check(trigger && trigger->accessibleName() == QStringLiteral("Weitere Aktionen"),
          "overflow affordance uses the supplied localized action name");
    bar.setButtonVisible(button, false);
    drain();
    check(button->isHidden() && !overflowTrigger(bar, {button}),
          "excluding an already overflowed action removes the menu affordance");
}

void testOverflowMenu()
{
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *bar = new AdaptiveUi::AdaptiveOverflowBar(&parent);
    layout->addWidget(bar);
    auto *low = new QPushButton(QStringLiteral("Low priority toggle"));
    auto *high = new QPushButton(QStringLiteral("Keep"));
    auto *disabled = new QPushButton(QStringLiteral("Disabled operation"));
    low->setCheckable(true);
    low->setChecked(true);
    disabled->setEnabled(false);
    for (auto *button : {low, high, disabled})
        AdaptiveUi::fitButton(button);
    bar->addButton(low, -10); // Insertion order must not override priority.
    bar->addButton(disabled, 0);
    bar->addButton(high, 100);
    const std::vector<QAbstractButton *> originals{low, high, disabled};
    int clicked = 0;
    int toggled = 0;
    int disabledClicks = 0;
    bool clickedState = true;
    QObject::connect(low, &QAbstractButton::clicked, &parent, [&](bool checked) {
        ++clicked;
        clickedState = checked;
    });
    QObject::connect(low, &QAbstractButton::toggled, &parent, [&](bool) { ++toggled; });
    QObject::connect(disabled, &QAbstractButton::clicked, &parent, [&] { ++disabledClicks; });
    const int expanded = bar->sizeHint().width() + 200;
    parent.resize(expanded, bar->sizeHint().height() + 30);
    parent.show();
    check(eventually([&] { return low->isVisible() && high->isVisible() && disabled->isVisible(); }),
          "expanded overflow bar initially displays all original buttons");

    // Search available widths rather than prescribing a platform-dependent
    // cutoff for the popup affordance and the styled buttons.
    bool priorityCase = false;
    for (int width = expanded; width >= std::max(1, bar->minimumSizeHint().width()); width -= 7) {
        parent.resize(width, parent.height());
        drain();
        if (high->isVisible() && !low->isVisible() && !disabled->isVisible()
            && overflowTrigger(*bar, originals)) {
            priorityCase = true;
            break;
        }
    }
    check(priorityCase, "highest priority remains visible when lower priority buttons overflow");
    if (!priorityCase)
        return;
    check(bar->rect().contains(high->geometry()), "retained button fits the overflow bar");
    auto *trigger = overflowTrigger(*bar, originals);
    check(trigger && !trigger->geometry().intersects(high->geometry()),
          "overflow trigger and retained button do not overlap");
    bool foundToggle = false;
    check(withOverflowMenu(trigger, [&](QMenu &menu) {
        check(actionFor(menu, *high) == nullptr, "visible high-priority button is absent from overflow menu");
        auto *action = actionFor(menu, *low);
        foundToggle = action != nullptr;
        check(foundToggle, "real overflow menu contains hidden original button");
        if (action) {
            check(action->isEnabled() && action->isCheckable() && action->isChecked(),
                  "overflow action mirrors enabled and checked state");
            activateMenuAction(menu, *action);
        }
    }), "overflow button opens a real popup");
    check(foundToggle && clicked == 1 && toggled == 1 && !low->isChecked() && !clickedState,
          "menu activation toggles original button and emits clicked/toggled exactly once");
    check(withOverflowMenu(overflowTrigger(*bar, originals), [&](QMenu &menu) {
        auto *toggle = actionFor(menu, *low);
        check(toggle && !toggle->isChecked(), "reopened menu reflects the new original check state");
        auto *action = actionFor(menu, *disabled);
        check(action && !action->isEnabled(), "disabled original produces a disabled menu action");
        if (action)
            activateMenuAction(menu, *action);
    }), "overflow popup can be reopened");
    check(disabledClicks == 0 && clicked == 1 && toggled == 1,
          "disabled menu activation emits no original button signals");
    disabled->setEnabled(true);
    low->setChecked(true);
    const int beforeToggle = toggled;
    check(withOverflowMenu(overflowTrigger(*bar, originals), [&](QMenu &menu) {
        auto *toggle = actionFor(menu, *low);
        check(toggle && toggle->isChecked(), "menu reflects externally changed checked state");
        auto *action = actionFor(menu, *disabled);
        check(action && action->isEnabled(), "menu reflects externally changed enabled state");
        if (action)
            activateMenuAction(menu, *action);
    }), "updated menu opens after original state changes");
    check(disabledClicks == 1 && clicked == 1 && toggled == beforeToggle,
          "newly enabled action fires its original button exactly once");
    parent.resize(expanded, parent.height());
    check(eventually([&] {
        return low->isVisible() && high->isVisible() && disabled->isVisible()
            && !overflowTrigger(*bar, originals);
    }), "expanding again restores original buttons and removes overflow affordance");
    low->click();
    drain();
    check(clicked == 2 && toggled == beforeToggle + 1 && !clickedState,
          "restored original button still activates once after menu rebuilds");
}
} // namespace

int main(int argc, char **argv)
{
    // CTest supplies QT_QPA_PLATFORM=offscreen and may supply QT_SCALE_FACTOR.
    // Do not override either: each invocation exercises its real paint device.
    QApplication app(argc, argv);
    QFont commonFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    commonFont.setPointSize(12);
    app.setFont(commonFont);
    app.setQuitOnLastWindowClosed(false);
    testPaintDeviceMetrics();
    testButtonChanges();
    testComboChanges();
    testElidedData();
    testWrapLabels();
    testSwitchFromWrappedChromeToData();
    testWrapMinimumWidths();
    testFlowLayout();
    testLayoutBoundaries();
    testOverflowVisibilityAndHeight();
    testOverflowMenu();
    std::printf("adaptive primitives: %d failure(s)\n", failures);
    return failures;
}
