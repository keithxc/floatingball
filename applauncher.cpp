#include "applauncher.h"
#include "panelkeyboard.h"
#include "motionpreferences.h"
#include "applauncher_tile_p.h"
#include "systempopover_ui.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include "desktopactions.h"
#include "floatingwindow.h"
#include "panelbackdrop.h"
#include "touchscroll.h"
#include "uiicons.h"

#include <QApplication>
#include <QEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

class LauncherDragBar final : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            m_offset = e->globalPosition().toPoint() - window()->pos();
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            window()->move(e->globalPosition().toPoint() - m_offset);
    }

private:
    QPoint m_offset;
};

// Smooth anti-aliased search capsule with vector Lucide search glyph and focus highlight.
class SmoothSearchBar final : public QWidget
{
public:
    explicit SmoothSearchBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
    }

    void watchEdit(QLineEdit *edit)
    {
        m_edit = edit;
        if (m_edit) m_edit->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *e) override
    {
        if (watched == m_edit && (e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut))
            update();
        return QWidget::eventFilter(watched, e);
    }

    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave) update();
        return QWidget::event(e);
    }

    void paintEvent(QPaintEvent *) override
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

private:
    QPointer<QLineEdit> m_edit;
};

// Crisp native-vector Lucide icon widget (zero 2x raster downscale blur).
class VectorIconGlyph final : public QWidget
{
public:
    VectorIconGlyph(FloatingIcons::Icon icon, const QColor &color, int px, QWidget *parent = nullptr)
        : QWidget(parent), m_icon(icon), m_color(color), m_px(px)
    {
        setFixedSize(px, px);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        FloatingIcons::draw(p, m_icon, QRectF(0.0, 0.0, width(), height()), m_color);
    }

private:
    FloatingIcons::Icon m_icon;
    QColor m_color;
    int m_px = 16;
};

// Smooth anti-aliased category capsule pill with native Lucide category icon.
class SmoothCategoryPill final : public QToolButton
{
public:
    SmoothCategoryPill(FloatingIcons::Icon icon, QWidget *parent = nullptr)
        : QToolButton(parent), m_icon(icon)
    {
        setObjectName(QStringLiteral("catPill"));
        setAttribute(Qt::WA_Hover, true);
        setAttribute(Qt::WA_MacShowFocusRect, false);
        setAutoFillBackground(false);
        setProperty("panelKeyboardFocusStyle", true);
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setIconSize(QSize(13, 13));
        setIcon(FloatingIcons::make(icon, QColor(QStringLiteral("#cbd5e1")), 13));
    }

protected:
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
            p.setPen(QPen(QColor(124, 200, 255, 220), 1.35));
            p.drawPath(path);
        }

        const QColor fg = active ? QColor(QStringLiteral("#ffffff"))
                                 : (hovered ? QColor(QStringLiteral("#f8fafc")) : QColor(QStringLiteral("#cbd5e1")));
        const QColor iconInk = active ? QColor(QStringLiteral("#ffffff"))
                                      : (hovered ? QColor(QStringLiteral("#e2e8f0")) : QColor(QStringLiteral("#94a3b8")));

        p.setFont(font());
        p.setPen(fg);
        const QString label = text();
        const QFontMetricsF fm(font(), this);
        const qreal iconSide = qMin(13.0, qMax(10.0, r.height() - 12.0));
        const qreal gap = label.isEmpty() ? 0.0 : 4.0;
        const qreal textW = label.isEmpty() ? 0.0 : fm.horizontalAdvance(label);
        const qreal totalW = iconSide + gap + textW;
        const qreal startX = qMax(r.left() + 6.0, r.center().x() - totalW * 0.5);
        const bool rtl = layoutDirection() == Qt::RightToLeft;

        const qreal ix = rtl ? (startX + textW + gap) : startX;
        FloatingIcons::draw(p, m_icon,
                            QRectF(ix, r.center().y() - iconSide * 0.5, iconSide, iconSide),
                            iconInk, 1.9);
        if (!label.isEmpty()) {
            const qreal tx = rtl ? startX : (startX + iconSide + gap);
            const QRectF textRect(tx, r.top(), qMax(1.0, r.right() - tx - 6.0), r.height());
            p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, label);
        }
    }

private:
    FloatingIcons::Icon m_icon;
};

// Scroll area whose vertical sizeHint stays compact so the launcher footer stays visible at normal sizes
// while preserving Expanding policy so outer scroll can grow cleanly at extreme font scales (1.5x / 360px).
class GridScrollArea final : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;
    QSize sizeHint() const override
    {
        return QSize(480, qMax(minimumHeight(), 220));
    }
};

// Responsive uniform-column grid: divides available width evenly so zero dead space appears on the right.
class UniformAppGridLayout final : public QLayout
{
public:
    explicit UniformAppGridLayout(QWidget *parent = nullptr, int hSpacing = 8, int vSpacing = 8)
        : QLayout(parent), m_hGap(hSpacing), m_vGap(vSpacing)
    {
        setContentsMargins(0, 0, 0, 0);
    }

    ~UniformAppGridLayout() override
    {
        while (auto *it = takeAt(0)) delete it;
    }

    void addItem(QLayoutItem *item) override { m_items.append(item); invalidate(); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int i) const override { return m_items.value(i); }
    QLayoutItem *takeAt(int i) override
    {
        if (i < 0 || i >= count()) return nullptr;
        auto *it = m_items.takeAt(i);
        invalidate();
        return it;
    }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, qMax(0, width), 0), false); }
    QSize minimumSize() const override
    {
        const auto m = contentsMargins();
        QSize s(0, 0);
        for (auto *it : m_items) {
            if (!it->isEmpty()) s = s.expandedTo(it->minimumSize());
        }
        return QSize(s.width() + m.left() + m.right(), s.height() + m.top() + m.bottom());
    }
    QSize sizeHint() const override
    {
        const auto m = contentsMargins();
        int maxW = 96;
        int maxH = 92;
        for (auto *it : m_items) {
            if (!it->isEmpty()) {
                const QSize sh = it->sizeHint().expandedTo(it->minimumSize());
                maxW = qMax(maxW, sh.width());
                maxH = qMax(maxH, sh.height());
            }
        }
        const int cols = qBound(1, count(), 5);
        const int w = cols * maxW + qMax(0, cols - 1) * m_hGap + m.left() + m.right();
        const int twoRowsH = 2 * maxH + m_vGap + m.top() + m.bottom();
        return QSize(w, qMin(heightForWidth(w), twoRowsH));
    }
    void setGeometry(const QRect &rect) override
    {
        QLayout::setGeometry(rect);
        arrange(rect, true);
    }

private:
    int arrange(const QRect &rect, bool apply) const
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

        // Single empty-state label spans full available width centered.
        if (visible.size() == 1 && qobject_cast<QLabel *>(visible.first()->widget())) {
            auto *it = visible.first();
            const int h = it->hasHeightForWidth() ? it->heightForWidth(avail) : it->sizeHint().height();
            if (apply) it->setGeometry(QRect(areaX, areaY, avail, h));
            return m.top() + h + m.bottom();
        }

        int minCellW = 92;
        int cellH = 88;
        for (auto *it : visible) {
            const QSize sh = it->sizeHint().expandedTo(it->minimumSize());
            minCellW = qMax(minCellW, sh.width());
            cellH = qMax(cellH, sh.height());
        }

        const int cols = qMax(1, (avail + m_hGap) / (minCellW + m_hGap));
        const int cellW = qMax(minCellW, (avail - (cols - 1) * m_hGap) / cols);
        const int totalRowW = cols * cellW + (cols - 1) * m_hGap;
        const int startOffset = qMax(0, (avail - totalRowW) / 2);

        int rows = (int(visible.size()) + cols - 1) / cols;
        if (apply) {
            for (int i = 0; i < visible.size(); ++i) {
                const int r = i / cols;
                const int c = i % cols;
                const int lx = startOffset + c * (cellW + m_hGap);
                const int ly = r * (cellH + m_vGap);
                const QRect rowRect(areaX, areaY + ly, avail, cellH);
                const QRect logical(areaX + lx, areaY + ly, cellW, cellH);
                visible[i]->setGeometry(QStyle::visualRect(dir, rowRect, logical));
            }
        }
        return m.top() + rows * cellH + qMax(0, rows - 1) * m_vGap + m.bottom();
    }

    int m_hGap = 8;
    int m_vGap = 8;
    QList<QLayoutItem *> m_items;
};

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *it = layout->takeAt(0)) {
        if (QWidget *w = it->widget()) { w->hide(); w->deleteLater(); }
        delete it;
    }
}

struct CatDef {
    const char *key;
    const char *label;
    FloatingIcons::Icon icon;
};

static const CatDef kCategories[]{
    {"all",     "全部", FloatingIcons::Overview},
    {"top",     "常用", FloatingIcons::Star},
    {"dev",     "开发", FloatingIcons::Code},
    {"net",     "网络", FloatingIcons::Globe},
    {"media",   "影音", FloatingIcons::Film},
    {"office",  "办公", FloatingIcons::Briefcase},
    {"util",    "工具", FloatingIcons::Wrench},
    {"game",    "游戏", FloatingIcons::Gamepad},
    {"system",  "系统", FloatingIcons::SystemHub}
};

} // namespace

AppLauncherPopover::AppLauncherPopover(AppDockModel *dockModel, QWidget *parent)
    : QWidget(parent)
    , m_dockModel(dockModel)
{
    setObjectName(QStringLiteral("appLauncherPopover"));
    setProperty("floatingballSurface", true);
    setWindowTitle(UiLanguage::text("FloatingBall · 应用启动器"));
    // Topmost LayerShellQt overlay with soft on-demand activation so keyboard
    // search works immediately and clicking outside auto-dismisses cleanly.
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_TranslucentBackground);
    resize(640, 504);
    setProperty("panelBlurInset", 10);
    setProperty("panelBlurRadius", 26);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);

    auto *card = new QWidget(this);
    card->setObjectName(QStringLiteral("launcherCard"));

    auto *contentScroll = new QScrollArea(this);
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
        "QWidget#launcherCard { background:transparent; border:none; }"
        "QLineEdit#searchInput { background:transparent; color:#f8fafc; border:none; padding:3px 2px; }"
        "QToolButton#catPill { background:transparent; color:#cbd5e1; border:none; padding:3px 8px; font-weight:600; }"
        "QLabel#appTileCaption { background:transparent; color:#e2e8f0; font-weight:500; }"
        "QToolButton#appTile:hover QLabel#appTileCaption,"
        "QToolButton#appTile[firstMatch=\"true\"] QLabel#appTileCaption { color:#ffffff; }"
        "QLabel#footInfo { color:rgba(203,213,225,165); background:transparent; }");

    auto *root = new QVBoxLayout(card);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(10);

    // ---- Top Search & Drag Bar ----
    auto *topBar = new LauncherDragBar(card);
    auto *topRow = new QHBoxLayout(topBar);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);

    auto *searchWrap = new SmoothSearchBar(topBar);
    searchWrap->setObjectName(QStringLiteral("searchWrap"));
    auto *swRow = new QHBoxLayout(searchWrap);
    swRow->setContentsMargins(13, 2, 6, 2);
    swRow->setSpacing(8);

    auto *searchIco = new VectorIconGlyph(FloatingIcons::Search, QColor("#94a3b8"), 16, searchWrap);
    swRow->addWidget(searchIco);

    m_searchEdit = new QLineEdit(searchWrap);
    m_searchEdit->setAttribute(Qt::WA_LayoutUsesWidgetRect);
    m_searchEdit->setObjectName(QStringLiteral("searchInput"));
    m_searchEdit->setMinimumWidth(0);
    // Include QSS vertical padding and the line edit's internal text margins.
    m_searchEdit->setMinimumHeight(AdaptiveUi::minControlHeight(m_searchEdit->font(), 12));
    m_searchEdit->setAccessibleName(UiLanguage::text("搜索应用"));
    m_searchEdit->setPlaceholderText(UiLanguage::text("搜索应用"));
    m_searchEdit->setToolTip(UiLanguage::text("搜索应用（中英文 / 关键词），回车即开…"));
    m_searchEdit->setAccessibleDescription(m_searchEdit->toolTip());
    m_searchEdit->installEventFilter(this);
    searchWrap->watchEdit(m_searchEdit);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_clearBtn->setVisible(!t.isEmpty());
        applyFilter();
    });
    swRow->addWidget(m_searchEdit, 1);

    auto *clearBtn = new SystemPopoverUi::SmoothCircleButton(searchWrap);
    clearBtn->setObjectName(QStringLiteral("hdrBtn"));
    clearBtn->setCircleColors(QColor(255, 255, 255, 16), QColor(255, 255, 255, 28),
                              QColor(255, 255, 255, 34), QColor(255, 255, 255, 56));
    clearBtn->setVectorIcon(FloatingIcons::Close, QColor("#cbd5e1"), 12);
    clearBtn->setAccessibleName(UiLanguage::text("清空搜索"));
    clearBtn->setMinimumSize(26, 26);
    AdaptiveUi::fitButton(clearBtn);
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->hide();
    connect(clearBtn, &QToolButton::clicked, m_searchEdit, &QLineEdit::clear);
    m_clearBtn = clearBtn;
    swRow->addWidget(m_clearBtn);
    topRow->addWidget(searchWrap, 1);

    auto *closeBtn = new SystemPopoverUi::SmoothCircleButton(topBar);
    closeBtn->setObjectName(QStringLiteral("hdrBtn"));
    closeBtn->setCircleColors(QColor(255, 255, 255, 13), QColor(255, 255, 255, 26),
                              QColor(255, 255, 255, 28), QColor(255, 255, 255, 52));
    closeBtn->setVectorIcon(FloatingIcons::Close, QColor("#cbd5e1"), 15);
    closeBtn->setAccessibleName(UiLanguage::text("关闭应用启动器"));
    const int closeDim = qMax(34, AdaptiveUi::minControlHeight(closeBtn->font(), 10));
    closeBtn->setMinimumSize(closeDim, closeDim);
    AdaptiveUi::fitButton(closeBtn);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    topRow->addWidget(closeBtn);
    root->addWidget(topBar);

    // ---- Category Filter Pill Strip ----
    auto *catHost = new QWidget(card);
    m_catLayout = new AdaptiveUi::AdaptiveFlowLayout(catHost);
    m_catLayout->setContentsMargins(0, 0, 0, 0);
    m_catLayout->setSpacing(5);
    root->addWidget(catHost);

    // Responsive uniform-column grid: balanced edge-to-edge symmetry with zero dead gap.
    m_gridScroll = new GridScrollArea(card);
    m_gridScroll->setWidgetResizable(true);
    m_gridScroll->viewport()->setAutoFillBackground(false);
    m_gridScroll->viewport()->installEventFilter(this);
    m_gridScroll->setFrameShape(QFrame::NoFrame);
    m_gridScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_gridScroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 5px; background: transparent; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,46); border-radius: 2px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"));

    auto *gridContainer = new QWidget(m_gridScroll);
    gridContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    m_gridLayout = new UniformAppGridLayout(gridContainer, 8, 8);
    m_gridLayout->setContentsMargins(0, 2, 6, 4);
    m_gridScroll->setMinimumHeight(2 * (fontMetrics().height() + 84));
    m_gridScroll->setWidget(gridContainer);
    if (auto *ts = TouchScrollController::install(m_gridScroll)) {
        ts->onHorizontalSwipe = [this](int delta) { stepCategory(delta); };
    }
    root->addWidget(m_gridScroll, 1);

    // ---- Subtle Footer Hint ----
    m_footerLbl = new QLabel(card);
    m_footerLbl->setObjectName(QStringLiteral("footInfo"));
    SystemPopoverUi::applyFontScale(m_footerLbl, 0.85, QFont::Normal);
    AdaptiveUi::configureWrapLabel(m_footerLbl);
    root->addWidget(m_footerLbl);

    loadLaunchCounts();

    m_liveRefreshTimer = new QTimer(this);
    m_liveRefreshTimer->setInterval(2000);
    connect(m_liveRefreshTimer, &QTimer::timeout, this, [this] {
        if (isVisible() && m_dockModel) {
            m_dockModel->refreshInstalledCatalog(true);
        }
    });

    if (m_dockModel) {
        connect(m_dockModel, &QObject::destroyed, this, [this] {
            m_liveRefreshTimer->stop();
            setEnabled(false);
            hide();
        });
        connect(m_dockModel, &AppDockModel::catalogChanged, this, [this] {
            if (isVisible()) reloadCatalog();
        });
    }

    FloatingWindow::prepare(this, true);
    PanelKeyboard::install(this, [this] {
        if (!m_searchEdit->text().isEmpty()) m_searchEdit->clear(); else hide();
    });
}

AppLauncherPopover::~AppLauncherPopover()
{
    if (m_outsideClickMonitor) {
        PanelBackdrop::removeGlobalPointerDownMonitor(m_outsideClickMonitor);
        m_outsideClickMonitor = nullptr;
    }
}

void AppLauncherPopover::hideEvent(QHideEvent *event)
{
    if (m_liveRefreshTimer) m_liveRefreshTimer->stop();
    if (m_outsideClickMonitor) {
        PanelBackdrop::removeGlobalPointerDownMonitor(m_outsideClickMonitor);
        m_outsideClickMonitor = nullptr;
    }
    QWidget::hideEvent(event);
}

void AppLauncherPopover::reveal(const QPoint &anchorGlobal, bool toggle)
{
    if (!m_dockModel) return;
    if (isVisible() && toggle) {
        hide();
        return;
    }

    m_openedTimer.restart();
    m_searchEdit->clear();
    m_activeCategory = QStringLiteral("all");
    reloadCatalog();
    positionCenteredOnScreen(anchorGlobal);
    show();
    raise();
    activateWindow();
    if (m_liveRefreshTimer && QGuiApplication::platformName() != QLatin1String("offscreen")) {
        m_liveRefreshTimer->start();
    }

    if (!m_outsideClickMonitor) {
        QPointer<AppLauncherPopover> self(this);
        m_outsideClickMonitor = PanelBackdrop::installGlobalPointerDownMonitor(this, [self](const QPoint &globalPos) {
            if (!self || !self->isVisible() || !self->m_autoDismissEnabled || self->m_menuOpen) return;
            if (self->m_openedTimer.isValid() && self->m_openedTimer.elapsed() < 180) return;
            if (QApplication::activePopupWidget() || QApplication::activeModalWidget()) return;
            if (self->geometry().adjusted(-4, -4, 4, 4).contains(globalPos)) return;
            self->hide();
        });
    }

    // Avoid auto-popping touch virtual keyboards; physical typing is captured
    // seamlessly in keyPressEvent() and forwarded into m_searchEdit.
    setFocus(Qt::ActiveWindowFocusReason);
}

void AppLauncherPopover::positionCenteredOnScreen(const QPoint &anchorGlobal)
{
    QScreen *screen = QGuiApplication::screenAt(anchorGlobal);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;

    setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
    const QRect b = screen->availableGeometry();
    resize(qMin(qMax(640, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 44), qMax(1, b.width() - 16)),
           qMin(qMax(504, fontMetrics().height() * 26), qMax(1, b.height() - 16)));

    const int x = b.left() + (b.width() - width()) / 2;
    const int y = b.top() + (b.height() - height()) / 2;
    move(qBound(b.left() + 8, x, qMax(b.left() + 8, b.right() - width() - 8)),
         qBound(b.top() + 8, y, qMax(b.top() + 8, b.bottom() - height() - 8)));
}

void AppLauncherPopover::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    FloatingWindow::paintLiquidGlass(p, rect(), 10.0, 26.0);
}

void AppLauncherPopover::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::ActivationChange && !isActiveWindow()) {
        if (isVisible() && m_autoDismissEnabled && !m_menuOpen &&
            QGuiApplication::platformName() != QLatin1String("offscreen") &&
            m_openedTimer.isValid() && m_openedTimer.elapsed() > 260 &&
            !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) {
            hide();
        }
    }
    QWidget::changeEvent(event);
}

void AppLauncherPopover::rebuildCategoryBar()
{
    const bool restoreFocus = QApplication::focusWidget() &&
        QApplication::focusWidget()->objectName() == QLatin1String("catPill") &&
        QApplication::focusWidget()->window() == this;
    clearLayout(m_catLayout);
    m_visibleCategories.clear();

    QHash<QString, int> counts;
    int topCount = 0;
    for (const DockAppEntry &e : m_allApps) {
        counts[categoryBucketFor(e)] += 1;
        if (e.pinned || e.running || launchCountFor(e) > 0) ++topCount;
    }

    for (const CatDef &cd : kCategories) {
        const QString key = QString::fromLatin1(cd.key);
        if (key == QLatin1String("top") && topCount == 0) continue;
        if (key != QLatin1String("all") && key != QLatin1String("top") && counts.value(key) == 0)
            continue;
        m_visibleCategories.append(key);
    }

    if (!m_visibleCategories.contains(m_activeCategory)) {
        m_activeCategory = QStringLiteral("all");
    }

    for (const CatDef &cd : kCategories) {
        const QString key = QString::fromLatin1(cd.key);
        if (!m_visibleCategories.contains(key)) continue;
        auto *pill = new SmoothCategoryPill(cd.icon, this);
        pill->setText(UiLanguage::text(cd.label));
        SystemPopoverUi::applyFontScale(pill, 0.90, QFont::DemiBold);
        pill->setMinimumHeight(qMax(28, AdaptiveUi::minControlHeight(pill->font(), 8)));
        pill->setAccessibleName(pill->text());
        AdaptiveUi::fitButton(pill);
        pill->setProperty("active", key == m_activeCategory);
        pill->setCursor(Qt::PointingHandCursor);
        connect(pill, &QToolButton::clicked, this, [this, key] {
            if (m_activeCategory == key) return;
            m_activeCategory = key;
            if (m_gridScroll && m_gridScroll->verticalScrollBar())
                m_gridScroll->verticalScrollBar()->setValue(0);
            rebuildCategoryBar();
            applyFilter();
        });
        m_catLayout->addWidget(pill);
        if (restoreFocus && key == m_activeCategory) pill->setFocus(Qt::TabFocusReason);
    }
}

void AppLauncherPopover::stepCategory(int delta)
{
    if (m_visibleCategories.size() <= 1 || delta == 0) return;
    if (m_searchEdit && !m_searchEdit->text().trimmed().isEmpty()) return;

    int idx = m_visibleCategories.indexOf(m_activeCategory);
    if (idx < 0) idx = 0;

    const int next = qBound(0, idx + delta, m_visibleCategories.size() - 1);
    if (next == idx) return;

    m_activeCategory = m_visibleCategories.at(next);
    if (m_gridScroll && m_gridScroll->verticalScrollBar())
        m_gridScroll->verticalScrollBar()->setValue(0);
    rebuildCategoryBar();
    applyFilter();

    if (!MotionPreferences::reduced() && m_gridScroll && m_gridScroll->widget()) {
        QWidget *content = m_gridScroll->widget();
        const QPoint targetPos = content->pos();
        const QPoint startPos(targetPos.x() + (delta > 0 ? 28 : -28), targetPos.y());
        auto *slide = new QPropertyAnimation(content, "pos", this);
        slide->setDuration(145);
        slide->setStartValue(startPos);
        slide->setEndValue(targetPos);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    }
}

void AppLauncherPopover::rebuildGrid()
{
    QString focusedApp;
    if (auto *focus = QApplication::focusWidget(); focus && focus->window() == this)
        focusedApp = focus->property("launcherAppId").toString();
    clearLayout(m_gridLayout);

    if (m_filteredApps.isEmpty()) {
        auto *empty = new QLabel(UiLanguage::text("没有匹配的应用（可按 Esc 清空搜索）"), this);
        empty->setObjectName(QStringLiteral("launcherEmpty"));
        empty->setMaximumWidth(qMax(1, m_gridScroll->viewport()->width() - 12));
        empty->setStyleSheet(QStringLiteral("color:#94a3b8; padding:48px 0;"));
        empty->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(empty);
        m_gridLayout->addWidget(empty);
        m_footerLbl->setText(UiLanguage::text("0 个匹配 · 右键悬浮球「开始」可呼出 KRunner"));
        return;
    }

    const bool highlightFirst = m_searchEdit && !m_searchEdit->text().trimmed().isEmpty();
    auto *touchScroll = TouchScrollController::install(m_gridScroll);
    for (int i = 0; i < m_filteredApps.size(); ++i) {
        const DockAppEntry entry = m_filteredApps[i];
        auto *tile = new AppLauncherPrivate::AppGridTile(entry, this);
        tile->setProperty("launcherAppId", entry.id);
        if (touchScroll) touchScroll->attachWidget(tile);
        if (highlightFirst && i == 0) {
            tile->setProperty("firstMatch", true);
            tile->update();
        }
        tile->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tile, &QToolButton::clicked, this, [this, entry] { activateApp(entry, false); });
        connect(tile, &QWidget::customContextMenuRequested, this, [this, tile, entry](const QPoint &pt) {
            showTileContextMenu(entry, tile->mapToGlobal(pt));
        });
        m_gridLayout->addWidget(tile);
        if (!focusedApp.isEmpty() && focusedApp == entry.id) tile->setFocus(Qt::TabFocusReason);
    }

    const QString hint = highlightFirst
        ? UiLanguage::text("匹配 %1 个应用 · Enter 打开首项 · Shift+Enter 新建窗口").arg(m_filteredApps.size())
        : UiLanguage::text("共 %1 个应用 · 上下滑动浏览 · 左右滑动切分类 · 右键置顶").arg(m_filteredApps.size());
    m_footerLbl->setText(hint);
}

void AppLauncherPopover::activateApp(DockAppEntry entry, bool forceNewWindow)
{
    if (!m_dockModel) return;
    bumpLaunchCount(entry.id);
    const QPoint toastPos = geometry().center();
    QPointer<AppDockModel> model = m_dockModel;
    hide();
    if (!model) return;

    const auto out = forceNewWindow ? model->launchFresh(entry)
                                    : model->activateOrLaunch(entry);
    if (!out.message.isEmpty()) DesktopActions::showToast(out.message, toastPos);
}

void AppLauncherPopover::showTileContextMenu(const DockAppEntry &entry, const QPoint &globalPos)
{
    if (!m_dockModel) return;
    m_menuOpen = true;
    auto *menu = new QMenu(this);
    connect(menu, &QMenu::aboutToHide, this, [this, menu] {
        m_menuOpen = false;
        menu->deleteLater();
    });

    menu->addAction(entry.running ? UiLanguage::text("切换到 %1").arg(entry.name) : UiLanguage::text("打开 %1").arg(entry.name),
                   this, [this, entry] { activateApp(entry, false); });
    if (entry.running) {
        menu->addAction(UiLanguage::text("新建 %1 窗口").arg(entry.name),
                       this, [this, entry] { activateApp(entry, true); });
    }

    if (!entry.launchTarget.isEmpty()) {
        const bool pinned = m_dockModel->isPinned(entry.launchTarget);
        menu->addAction(pinned ? UiLanguage::text("取消置顶") : UiLanguage::text("置顶到「常用」"), this, [this, entry, pinned] {
            if (!m_dockModel) return;
            // A label from an old menu must not invert a newer pin decision.
            if (m_dockModel->isPinned(entry.launchTarget) != pinned) return;
            QPointer<AppLauncherPopover> guard(this);
            m_dockModel->togglePin(entry.launchTarget);
            if (guard) reloadCatalog();
        });
    }

    if (entry.running) {
        menu->addSeparator();
        menu->addAction(UiLanguage::text("退出 %1").arg(entry.name), this, [this, entry] {
            if (!m_dockModel) return;
            const QPoint center = geometry().center();
            QPointer<AppLauncherPopover> guard(this);
            const auto out = m_dockModel->quitApp(entry);
            if (!guard) return;
            DesktopActions::showToast(out.message, center);
            QTimer::singleShot(350, this, [this] { if (isVisible()) reloadCatalog(); });
        });
    }

    FloatingWindow::popupMenu(menu, globalPos);
}
