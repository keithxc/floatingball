#include "clipboardbubble.h"
#include "panelkeyboard.h"
#include "motionpreferences.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include "clipboardreader.h"
#include "desktopactions.h"
#include "floatingwindow.h"
#include "touchscroll.h"
#include "uiicons.h"
#include "uikit_widgets.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include "clipboard_preview_delegate.h"
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <typeinfo>

namespace {
QSettings clipSettings() { return QSettings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall"); }

class BubbleHeader final : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void mousePressEvent(QMouseEvent *e) override { if (e->button() == Qt::LeftButton) m_offset = e->globalPosition().toPoint() - window()->pos(); }
    void mouseMoveEvent(QMouseEvent *e) override { if (e->buttons() & Qt::LeftButton) window()->move(e->globalPosition().toPoint() - m_offset); }
private:
    QPoint m_offset;
};
} // namespace

ClipboardBubble::ClipboardBubble(QWidget *parent) : QWidget(parent), m_reader(new ClipboardReader(this))
{
    setObjectName(QStringLiteral("clipboardBubble"));
    setProperty("floatingballSurface", true);
    setWindowTitle(UiLanguage::text("FloatingBall · 触控剪贴板"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_TranslucentBackground);
    setProperty("panelBlurInset", 10);
    setProperty("panelBlurRadius", 24);
    resize(372, 444);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);
    auto *card = new QWidget(this);
    card->setObjectName(QStringLiteral("clipCard"));
    auto *contentScroll = new QScrollArea(this);
    contentScroll->setObjectName(QStringLiteral("adaptiveContentScroll"));
    contentScroll->setWidgetResizable(true);
    contentScroll->viewport()->setAutoFillBackground(false);
    contentScroll->setFrameShape(QFrame::NoFrame);
    contentScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    contentScroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background:transparent; border:none; }"
        "QScrollBar:vertical { width:5px; background:transparent; margin:2px 0; }"
        "QScrollBar::handle:vertical { background:rgba(255,255,255,46); border-radius:2px; min-height:24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }"));
    contentScroll->setWidget(card);
    outer->addWidget(contentScroll);

    FloatingWindow::setPanelStyleSheet(
        card,
        "QWidget#clipCard { background:transparent; border:none; }"
        "QLabel { color:rgba(226,232,240,195); background:transparent; }"
        "QLabel#clipTitle { color:#ffffff; font-weight:700; }"
        "QLabel#clipStatus { color:rgba(226,232,240,165); }"
        "QCheckBox { color:#e2e8f0; spacing:6px; }"
        "QCheckBox::indicator { width:16px; height:16px; border-radius:6px;"
        "                       border:1px solid rgba(255,255,255,56); background:rgba(255,255,255,16); }"
        "QCheckBox::indicator:checked { background:rgba(59,130,246,215); border:1px solid rgba(147,197,253,225); }"
        "QLineEdit { background:rgba(255,255,255,18); color:#ffffff; border:1px solid rgba(255,255,255,28);"
        "            border-radius:12px; padding:7px 10px; }"
        "QLineEdit:focus { border:1px solid rgba(125,211,252,185); }"
        "QListWidget { background:rgba(255,255,255,14); color:#f8fafc; border:1px solid rgba(255,255,255,24);"
        "              border-radius:16px; padding:4px; outline:0; }"
        "QListWidget::item { padding:10px 9px; border-radius:11px; margin:2px 0; }"
        "QListWidget::item:selected { background:rgba(59,130,246,84); color:#ffffff; }"
        "QListWidget::item:hover { background:rgba(255,255,255,18); }"
        "QScrollBar:vertical { width:5px; background:transparent; margin:4px 0; }"
        "QScrollBar::handle:vertical { background:rgba(255,255,255,54); border-radius:2px; min-height:24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }"
        "QScrollBar:horizontal { height:0px; background:transparent; }"
        "QToolButton { background:rgba(255,255,255,20); color:#f8fafc; border:1px solid rgba(255,255,255,28);"
        "              border-radius:13px; padding:6px 10px; font-weight:600; }"
        "QToolButton:hover { background:rgba(255,255,255,32); }"
        "QToolButton:pressed { background:rgba(255,255,255,44); }"
        "QToolButton::menu-indicator { image:none; width:0px; }"
        "QToolButton#pastePrimary { background:rgba(59,130,246,185); border:1px solid rgba(147,197,253,200); color:#ffffff; font-weight:600; }"
        "QToolButton#pastePrimary:hover { background:rgba(59,130,246,220); }"
        "QToolButton#clipClose, QToolButton#clipKeyboard { background:rgba(255,255,255,18); border:1px solid rgba(255,255,255,24); border-radius:16px; padding:0px; }"
        "QToolButton#clipClose:hover, QToolButton#clipKeyboard:hover { background:rgba(255,255,255,32); }");

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(9);

    auto *header = new BubbleHeader(card);
    header->setCursor(Qt::OpenHandCursor);
    auto *headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    auto *hRow = new QHBoxLayout();
    headerLayout->addLayout(hRow);
    auto *title = new QLabel(UiLanguage::text("触控剪贴板"), header);
    title->setObjectName(QStringLiteral("clipTitle"));
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
    AdaptiveUi::configureWrapLabel(title);
    hRow->addWidget(title, 1);

    auto *keyboardBtn = new QToolButton(header);
    keyboardBtn->setObjectName(QStringLiteral("clipKeyboard"));
    keyboardBtn->setAccessibleName(UiLanguage::text("键盘操作"));
    keyboardBtn->setToolTip(keyboardBtn->accessibleName());
    keyboardBtn->setIcon(FloatingIcons::make(FloatingIcons::Keyboard, QColor("#dce3ed"), 18));
    keyboardBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    keyboardBtn->setMinimumSize(32, 32);
    AdaptiveUi::fitButton(keyboardBtn);
    keyboardBtn->setCursor(Qt::PointingHandCursor);
    connect(keyboardBtn, &QToolButton::clicked, this, [this] { enableKeyboardMode(m_filterEdit); });
    hRow->addWidget(keyboardBtn);

    auto *closeBtn = new QToolButton(header);
    closeBtn->setObjectName(QStringLiteral("clipClose"));
    closeBtn->setAccessibleName(UiLanguage::text("关闭剪贴板"));
    closeBtn->setIcon(FloatingIcons::make(FloatingIcons::Close, QColor("#dce3ed"), 18));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    closeBtn->setMinimumSize(32, 32);
    AdaptiveUi::fitButton(closeBtn);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    hRow->addWidget(closeBtn);

    m_recordToggle = new UiKit::CrispCheckBox(UiLanguage::text("自动收录"), header);
    m_recordToggle->setObjectName(QStringLiteral("clipRecordToggle"));
    m_recordToggle->setChecked(clipSettings().value("clipboard/enabled", true).toBool());
    AdaptiveUi::fitButton(m_recordToggle);
    headerLayout->addWidget(m_recordToggle);
    layout->addWidget(header);

    // Hero Touch Action Row
    auto *heroRow = new AdaptiveUi::AdaptiveOverflowBar(card, UiLanguage::text("更多操作"));
    m_pasteNowBtn = new QToolButton(card);
    m_pasteNowBtn->setObjectName(QStringLiteral("pastePrimary"));
    m_pasteNowBtn->setText(UiLanguage::text("复制并收起"));
    m_pasteNowBtn->setAccessibleName(UiLanguage::text("复制并收起"));
    m_pasteNowBtn->setIcon(FloatingIcons::make(FloatingIcons::Paste, QColor("#ffffff"), 18));
    m_pasteNowBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    AdaptiveUi::fitButton(m_pasteNowBtn);
    m_pasteNowBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_pasteNowBtn->setCursor(Qt::PointingHandCursor);
    heroRow->addButton(m_pasteNowBtn, 10);

    auto *scratchToggle = new QToolButton(card);
    scratchToggle->setObjectName(QStringLiteral("toggleScratchBtn"));
    scratchToggle->setText(UiLanguage::text("＋速记"));
    scratchToggle->setToolButtonStyle(Qt::ToolButtonTextOnly);
    scratchToggle->setAccessibleName(scratchToggle->text());
    scratchToggle->setCheckable(true);
    AdaptiveUi::fitButton(scratchToggle);
    scratchToggle->setCursor(Qt::PointingHandCursor);
    heroRow->addButton(scratchToggle);
    layout->addWidget(heroRow);

    // Quick scratchpad input row
    m_scratchRow = new QWidget(card);
    auto *sRow = new QHBoxLayout(m_scratchRow);
    sRow->setContentsMargins(0, 0, 0, 0);
    sRow->setSpacing(6);
    m_scratchEdit = new QLineEdit(m_scratchRow);
    m_scratchEdit->setObjectName(QStringLiteral("clipScratchInput"));
    m_scratchEdit->setPlaceholderText(UiLanguage::text("速记"));
    m_scratchEdit->setToolTip(UiLanguage::text("随手记一句并固定在顶部…"));
    m_scratchEdit->setAccessibleDescription(m_scratchEdit->toolTip());
    m_scratchEdit->setMinimumWidth(0);
    m_scratchEdit->setMinimumHeight(AdaptiveUi::minControlHeight(m_scratchEdit->font(), 20));
    auto *addScratchBtn = new QToolButton(m_scratchRow);
    addScratchBtn->setObjectName(QStringLiteral("saveScratchBtn"));
    addScratchBtn->setText(UiLanguage::text("固定"));
    addScratchBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    addScratchBtn->setAccessibleName(addScratchBtn->text());
    AdaptiveUi::fitButton(addScratchBtn);
    sRow->addWidget(m_scratchEdit, 1);
    sRow->addWidget(addScratchBtn);
    m_scratchRow->hide();
    layout->addWidget(m_scratchRow);

    connect(scratchToggle, &QToolButton::toggled, this, [this](bool open) {
        m_scratchRow->setVisible(open);
        if (open) {
            enableKeyboardMode(m_scratchEdit);
        }
    });
    connect(addScratchBtn, &QToolButton::clicked, this, &ClipboardBubble::addQuickScratch);
    connect(m_scratchEdit, &QLineEdit::returnPressed, this, &ClipboardBubble::addQuickScratch);

    m_filterEdit = new QLineEdit(card);
    m_filterEdit->setObjectName(QStringLiteral("clipFilterEdit"));
    m_filterEdit->setPlaceholderText(UiLanguage::text("筛选记录"));
    m_filterEdit->setToolTip(UiLanguage::text("筛选历史记录…"));
    m_filterEdit->setAccessibleDescription(m_filterEdit->toolTip());
    m_filterEdit->setMinimumWidth(0);
    m_filterEdit->setMinimumHeight(AdaptiveUi::minControlHeight(m_filterEdit->font(), 20));
    layout->addWidget(m_filterEdit);

    m_list = new QListWidget(card);
    m_list->setObjectName(QStringLiteral("clipHistoryList"));
    m_list->setAccessibleName(UiLanguage::text("剪贴板历史"));
    m_list->setIconSize(QSize(56, 40));
    m_list->setMinimumHeight(m_list->fontMetrics().height() * 5);
    m_list->setMinimumWidth(0);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->setItemDelegate(new ClipboardPreviewDelegate(m_list));
    m_list->setResizeMode(QListView::Adjust);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    if (auto *ts = TouchScrollController::install(m_list)) {
        ts->onHorizontalSwipe = [this](int delta) {
            if (delta < 0) togglePinSelected();
            else removeSelected();
        };
    }
    layout->addWidget(m_list, 1);

    // Bottom touch action bar
    auto *bottomRow = new AdaptiveUi::AdaptiveOverflowBar(card, UiLanguage::text("更多操作"));
    auto makeBtn = [card](const QString &label, const char *name) {
        auto *b = new QToolButton(card);
        b->setObjectName(QLatin1String(name));
        b->setText(label);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setAccessibleName(label);
        AdaptiveUi::fitButton(b);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };
    auto *copyBtn = makeBtn(UiLanguage::text("仅复制"), "clipCopyBtn");
    auto *pinBtn = makeBtn(UiLanguage::text("★ 置顶"), "clipPinBtn");
    auto *delBtn = makeBtn(UiLanguage::text("删除"), "clipDeleteBtn");
    auto *clearBtn = makeBtn(UiLanguage::text("清空未置顶"), "clipClearBtn");
    for (QToolButton *b : {copyBtn, pinBtn, delBtn, clearBtn}) bottomRow->addButton(b);
    layout->addWidget(bottomRow);

    m_status = new QLabel(UiLanguage::text("上下滑动浏览 · 轻点复制 · 双击复制并收起 · 右划置顶 / 左划删除"), card);
    m_status->setObjectName(QStringLiteral("clipStatus"));
    AdaptiveUi::configureWrapLabel(m_status);
    layout->addWidget(m_status);

    connect(m_pasteNowBtn, &QToolButton::clicked, this, [this] {
        if (m_list->currentItem()) {
            copySelected(true);
        } else {
            m_status->setText(UiLanguage::text("请先选择历史条目"));
        }
    });
    connect(copyBtn, &QToolButton::clicked, this, [this] { copySelected(false); });
    connect(pinBtn, &QToolButton::clicked, this, &ClipboardBubble::togglePinSelected);
    connect(delBtn, &QToolButton::clicked, this, &ClipboardBubble::removeSelected);
    connect(clearBtn, &QToolButton::clicked, this, &ClipboardBubble::clearUnpinned);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &ClipboardBubble::refreshList);
    connect(m_list, &QListWidget::itemClicked, this, [this] { copySelected(false); });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] { copySelected(true); });

    connect(m_recordToggle, &QCheckBox::toggled, this, [this](bool enabled) {
        clipSettings().setValue("clipboard/enabled", enabled);
        if (!enabled) {
            m_reader->cancel();
            m_items.clear();
            refreshList();
            m_status->setText(UiLanguage::text("已暂停收录并清空内存历史"));
        } else {
            observeSystemClipboard();
            m_status->setText(UiLanguage::text("已开启剪贴板收录（仅保存在内存）"));
        }
    });

    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (m_recordToggle->isChecked() && !m_internalCopy) observeSystemClipboard();
    });

    if (m_recordToggle->isChecked()) observeSystemClipboard();

    FloatingWindow::prepare(this, false);
    qApp->installEventFilter(this);
    PanelKeyboard::install(this, [this] { hide(); });
    PanelKeyboard::setActivation(m_list, [this] { copySelected(true); });
}

bool ClipboardBubble::isRecordingEnabled() const
{
    return m_recordToggle && m_recordToggle->isChecked();
}

void ClipboardBubble::setRecordingEnabled(bool enabled)
{
    if (m_recordToggle) m_recordToggle->setChecked(enabled);
}

void ClipboardBubble::reveal(const QPoint &anchor, bool toggle, ForegroundAction::Target foreground)
{
    if (isVisible()) {
        if (toggle) hide();
        else raise();
        return;
    }
    m_target = std::move(foreground);
    const QString action = m_target.canPaste() ? UiLanguage::text("粘贴到目标窗口") : UiLanguage::text("复制并收起");
    m_pasteNowBtn->setText(action);
    m_pasteNowBtn->setAccessibleName(action);
    AdaptiveUi::fitButton(m_pasteNowBtn);
    m_status->setText(m_target.canPaste() ? UiLanguage::text("轻点复制 · 双击粘贴到目标窗口")
                                          : UiLanguage::text("轻点复制 · 双击收起后在目标窗口粘贴"));
    if (m_recordToggle->isChecked()) observeSystemClipboard();
    refreshList();

    QScreen *screen = QGuiApplication::screenAt(anchor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    QPoint target = anchor + QPoint(24, -height() / 2);
    if (screen) {
        setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
        const QRect bounds = screen->availableGeometry();
        const int w = qMin(qMax(372, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 28),
                           qMax(1, bounds.width() - 12));
        auto *scroll = findChild<QScrollArea *>(QStringLiteral("adaptiveContentScroll"));
        QLayout *content = scroll->widget()->layout();
        content->invalidate();
        const int h = content->hasHeightForWidth() ? content->totalHeightForWidth(qMax(1, w - 36))
                                                  : content->sizeHint().height();
        resize(w, qMin(qMax(444, h + 20), qMax(1, bounds.height() - 12)));
        if (anchor.x() > bounds.center().x())
            target.setX(anchor.x() - width() - 24);
        else
            target.setX(anchor.x() + 28);
        target.setX(qBound(bounds.left() + 6, target.x(), qMax(bounds.left() + 6, bounds.right() - width() - 5)));
        target.setY(qBound(bounds.top() + 6, anchor.y() - height() / 2, qMax(bounds.top() + 6, bounds.bottom() - height() - 5)));
    }
    move(MotionPreferences::reduced() ? target : target + QPoint(0, 10));
    show();
    raise();
    if (MotionPreferences::reduced()) return;
    auto *anim = new QPropertyAnimation(this, "pos", this);
    anim->setDuration(180);
    anim->setStartValue(pos());
    anim->setEndValue(target);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

bool ClipboardBubble::recordText(const QString &text, bool pinned)
{
    if (text.size() > 1024 * 1024) return false;
    const QString cleaned = text.trimmed();
    if (cleaned.isEmpty()) return false;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].image.isNull() && m_items[i].text == cleaned) {
            Item item = m_items.takeAt(i);
            item.pinned = item.pinned || pinned;
            m_items.prepend(item);
            refreshList();
            return true;
        }
    }
    while (m_items.size() >= 50) {
        int victim = -1;
        for (int i = m_items.size() - 1; i >= 0; --i) {
            if (!m_items[i].pinned) { victim = i; break; }
        }
        if (victim < 0) return false;
        m_items.removeAt(victim);
    }
    m_items.prepend({cleaned, {}, pinned, ++m_nextItemId});
    refreshList();
    return true;
}

void ClipboardBubble::observeSystemClipboard()
{
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime || !isRecordingEnabled()) {
        m_reader->cancel();
        return;
    }
    const bool local = QApplication::clipboard()->ownsClipboard() ||
                       QGuiApplication::platformName() == QStringLiteral("offscreen");
    if (!local || typeid(*mime) != typeid(QMimeData)) {
        // Query only the offer's formats here. A native or lazy provider may
        // materialize an unbounded payload in response to text()/imageData().
        const QStringList formats = mime->formats();
        const bool image = formats.contains(QStringLiteral("application/x-qt-image")) ||
            std::any_of(formats.cbegin(), formats.cend(), [](const QString &f) {
                return f.startsWith(QLatin1String("image/"));
            });
        if (image || mime->hasText()) {
            m_reader->request(image, [this](ClipboardRead::Item item) {
                if (isRecordingEnabled()) admitItem({std::move(item.text), std::move(item.image)});
            });
        } else {
            m_reader->cancel();
        }
        return;
    }
    m_reader->cancel();
    Item item;
    if (mime->hasImage()) {
        item.image = qvariant_cast<QImage>(mime->imageData());
        if (item.image.isNull() || item.image.sizeInBytes() > 8 * 1024 * 1024) return;
    } else if (mime->hasText()) {
        item.text = mime->text();
        if (item.text.size() > 1024 * 1024 || item.text.trimmed().isEmpty()) return;
    } else {
        return;
    }
    admitItem(std::move(item));
}

bool ClipboardBubble::admitItem(Item item)
{
    if (item.image.sizeInBytes() > 8 * 1024 * 1024 || item.text.size() > 1024 * 1024) return false;
    if (!m_items.isEmpty() && m_items.first().text == item.text && m_items.first().image == item.image)
        return true;

    // Work on a cheap implicitly-shared copy; rejection leaves rows and history intact.
    QList<Item> admitted = m_items;
    auto totalImageBytes = [&admitted]() {
        qint64 sum = 0;
        for (const auto &c : admitted) sum += c.image.sizeInBytes();
        return sum;
    };
    while (admitted.size() >= 50 || totalImageBytes() + item.image.sizeInBytes() > 32 * 1024 * 1024) {
        int victim = -1;
        for (int i = admitted.size() - 1; i >= 0; --i) {
            if (!admitted[i].pinned) { victim = i; break; }
        }
        if (victim < 0) return false;
        admitted.removeAt(victim);
    }
    item.id = ++m_nextItemId;
    admitted.prepend(item);
    m_items = std::move(admitted);
    refreshList();
    return true;
}

void ClipboardBubble::refreshList()
{
    const auto *selected = m_list->currentItem();
    const quint64 selectedId = selected ? selected->data(Qt::UserRole + 1).toULongLong() : 0;
    m_list->clear();
    const QString filter = m_filterEdit->text().trimmed();
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < m_items.size(); ++i) {
            const auto &c = m_items[i];
            if (c.pinned != (pass == 0)) continue;
            if (!filter.isEmpty() && !c.text.contains(filter, Qt::CaseInsensitive)) continue;
            const QString plain = c.text.simplified();
            const QString summary = c.image.isNull()
                ? (plain.size() > 110 ? plain.left(110) + QStringLiteral("…") : plain)
                : UiLanguage::text("图片 · %1 × %2 px").arg(c.image.width()).arg(c.image.height());
            auto *row = new QListWidgetItem((c.pinned ? QStringLiteral("★ ") : QString()) + summary, m_list);
            row->setToolTip(QStringLiteral("<qt><pre>%1</pre></qt>").arg(
                (c.image.isNull() ? c.text : summary).toHtmlEscaped()));
            row->setData(Qt::AccessibleTextRole, c.image.isNull() ? c.text : summary);
            row->setData(Qt::AccessibleDescriptionRole, c.pinned ? UiLanguage::text("已置顶") : UiLanguage::text("未置顶"));
            row->setData(Qt::UserRole, i);
            row->setData(Qt::UserRole + 1, QVariant::fromValue(c.id));
            if (selectedId != 0 && c.id == selectedId) m_list->setCurrentItem(row);
            if (!c.image.isNull()) {
                row->setIcon(QPixmap::fromImage(
                    c.image.scaled(112, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            }
        }
    }
    // Never silently choose a replacement for an evicted or filtered selection.
}

void ClipboardBubble::copySelected(bool pasteIntoWindow)
{
    auto *row = m_list->currentItem();
    if (!row) return;
    const int idx = row->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_items.size()) return;
    const Item item = m_items.at(idx);

    m_reader->cancel();
    m_internalCopy = true;
    if (item.image.isNull()) {
        QApplication::clipboard()->setText(item.text);
    } else {
        QApplication::clipboard()->setImage(item.image);
    }
    m_internalCopy = false;

    if (pasteIntoWindow) {
        const auto target = m_target;
        const bool keyboardMode = PanelKeyboard::active(this);
        const QPoint center = geometry().center();
        hide();
        if (target.canPaste() && !keyboardMode) {
            const auto result = ForegroundAction::paste(target);
            if (!result.ok) DesktopActions::showToast(result.message, center);
        }
    } else {
        m_status->setText(UiLanguage::text("✓ 已复制，请在目标窗口粘贴"));
    }
}

void ClipboardBubble::togglePinSelected()
{
    auto *row = m_list->currentItem();
    if (!row) return;
    const int idx = row->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_items.size()) return;
    m_items[idx].pinned = !m_items[idx].pinned;
    refreshList();
}

void ClipboardBubble::removeSelected()
{
    auto *row = m_list->currentItem();
    if (!row) return;
    const int idx = row->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_items.size()) return;
    m_items.removeAt(idx);
    refreshList();
}

void ClipboardBubble::clearUnpinned()
{
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
                                 [](const Item &c) { return !c.pinned; }),
                  m_items.end());
    refreshList();
    m_status->setText(UiLanguage::text("✓ 已清空未置顶条目"));
}

void ClipboardBubble::addQuickScratch()
{
    const QString text = m_scratchEdit->text().trimmed();
    if (text.isEmpty()) return;
    if (!recordText(text, true)) {
        m_status->setText(UiLanguage::text("无法保存速记，请先取消固定部分条目"));
        return;
    }
    m_reader->cancel();
    m_internalCopy = true;
    QApplication::clipboard()->setText(text);
    m_internalCopy = false;
    m_scratchEdit->clear();
    m_status->setText(UiLanguage::text("✓ 已固定速记并复制到剪贴板"));
}

void ClipboardBubble::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    FloatingWindow::paintLiquidGlass(p, rect(), 10.0, 24.0);
}
