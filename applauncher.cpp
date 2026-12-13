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
#include <QBoxLayout>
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

class VectorIconGlyph final : public QWidget
{
public:
    VectorIconGlyph(FloatingIcons::Icon icon, const QColor &color, int px, QWidget *parent = nullptr)
        : QWidget(parent), m_icon(icon), m_color(color)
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
};

// Compact smooth anti-aliased category capsule pill with Lucide category icon.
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
        setIconSize(QSize(12, 12));
        setIcon(FloatingIcons::make(icon, QColor(QStringLiteral("#cbd5e1")), 12));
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
        const qreal iconSide = qMin(12.0, qMax(9.0, r.height() - 10.0));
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
            const QRectF textRect(tx, r.top(), qMax(1.0, r.right() - tx - 5.0), r.height());
            p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, label);
        }
    }

private:
    FloatingIcons::Icon m_icon;
};

// Compact scroll area so footer stays pinned at normal sizes while allowing outer scroll at 1.5x font.
class LauncherListScrollArea final : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;
    QSize sizeHint() const override
    {
        return QSize(320, qMax(minimumHeight(), 220));
    }
};

// Compact 4-5 column uniform mini-grid for the top Pinned Favorites section.
class UniformMiniGridLayout final : public QLayout
{
public:
    explicit UniformMiniGridLayout(QWidget *parent = nullptr, int gap = 5)
        : QLayout(parent), m_gap(gap)
    {
        setContentsMargins(0, 0, 0, 0);
    }

    ~UniformMiniGridLayout() override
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
        QSize s(0, 0);
        for (auto *it : m_items) {
            if (!it->isEmpty()) s = s.expandedTo(it->minimumSize());
        }
        return s;
    }
    QSize sizeHint() const override
    {
        const int w = 340;
        return QSize(w, heightForWidth(w));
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

        int minCellW = 66;
        int cellH = 66;
        for (auto *it : visible) {
            const QSize sh = it->sizeHint().expandedTo(it->minimumSize());
            minCellW = qMax(minCellW, sh.width());
            cellH = qMax(cellH, sh.height());
        }

        const int cols = qBound(1, (avail + m_gap) / (minCellW + m_gap), 5);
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

    int m_gap = 5;
    QList<QLayoutItem *> m_items;
};

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *it = layout->takeAt(0)) {
        if (QLayout *childLayout = it->layout()) clearLayout(childLayout);
        if (QWidget *w = it->widget()) { w->hide(); w->deleteLater(); }
        delete it;
    }
}

QLabel *makeSectionHeader(const QString &text, QWidget *parent, bool accentTeal = false)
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
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_MacAlwaysShowToolWindow);
    setAttribute(Qt::WA_TranslucentBackground);
    resize(428, 620);
    setProperty("panelBlurInset", 6);
    setProperty("panelBlurRadius", 22);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(6, 6, 6, 6);

    m_card = new QWidget(this);
    m_card->setObjectName(QStringLiteral("launcherCard"));
    m_card->installEventFilter(this);

    m_contentScroll = new QScrollArea(this);
    m_contentScroll->setWidgetResizable(true);
    m_contentScroll->viewport()->setAutoFillBackground(false);
    m_contentScroll->setFrameShape(QFrame::NoFrame);
    m_contentScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_contentScroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background:transparent; border:none; }"
        "QScrollBar:vertical { width:4px; background:transparent; margin:2px 0; }"
        "QScrollBar::handle:vertical { background:rgba(255,255,255,42); border-radius:2px; min-height:24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }"));
    m_contentScroll->setWidget(m_card);
    outer->addWidget(m_contentScroll);

    FloatingWindow::setPanelStyleSheet(
        m_card,
        "QWidget#launcherCard { background:transparent; border:none; }"
        "QLineEdit#searchInput { background:transparent; color:#f8fafc; border:none; padding:2px 2px; }"
        "QToolButton#catPill { background:transparent; color:#cbd5e1; border:none; padding:2px 7px; font-weight:600; }"
        "QLabel#appTileCaption { background:transparent; color:#e2e8f0; font-weight:500; }"
        "QToolButton#appTile:hover QLabel#appTileCaption,"
        "QToolButton#appTile[firstMatch=\"true\"] QLabel#appTileCaption,"
        "QToolButton#appTile[scrubSelected=\"true\"] QLabel#appTileCaption { color:#ffffff; }"
        "QLabel#footInfo { color:rgba(196,206,220,160); background:transparent; }");

    m_rootLayout = new QVBoxLayout(m_card);
    m_rootLayout->setContentsMargins(12, 10, 4, 8);
    m_rootLayout->setSpacing(6);

    // ---- Top Search & Drag Bar ----
    m_topBar = new LauncherDragBar(m_card);
    auto *topRow = new QHBoxLayout(m_topBar);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(6);

    auto *searchWrap = new SmoothSearchBar(m_topBar);
    searchWrap->setObjectName(QStringLiteral("searchWrap"));
    auto *swRow = new QHBoxLayout(searchWrap);
    swRow->setContentsMargins(11, 2, 5, 2);
    swRow->setSpacing(7);

    auto *searchIco = new VectorIconGlyph(FloatingIcons::Search, QColor("#94a3b8"), 15, searchWrap);
    swRow->addWidget(searchIco);

    m_searchEdit = new QLineEdit(searchWrap);
    m_searchEdit->setAttribute(Qt::WA_LayoutUsesWidgetRect);
    m_searchEdit->setObjectName(QStringLiteral("searchInput"));
    m_searchEdit->setMinimumWidth(0);
    m_searchEdit->setMinimumHeight(AdaptiveUi::minControlHeight(m_searchEdit->font(), 10));
    m_searchEdit->setAccessibleName(UiLanguage::text("搜索应用"));
    m_searchEdit->setPlaceholderText(UiLanguage::text("搜索应用"));
    m_searchEdit->setToolTip(UiLanguage::text("搜索应用（中英文 / 关键词），回车即开…"));
    m_searchEdit->setAccessibleDescription(m_searchEdit->toolTip());
    m_searchEdit->installEventFilter(this);
    searchWrap->watchEdit(m_searchEdit);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_clearBtn->setVisible(!t.isEmpty());
        if (!t.isEmpty()) clearLetterFilter();
        applyFilter();
    });
    swRow->addWidget(m_searchEdit, 1);

    auto *clearBtn = new SystemPopoverUi::SmoothCircleButton(searchWrap);
    clearBtn->setObjectName(QStringLiteral("hdrBtn"));
    clearBtn->setCircleColors(QColor(255, 255, 255, 16), QColor(255, 255, 255, 28),
                              QColor(255, 255, 255, 34), QColor(255, 255, 255, 56));
    clearBtn->setVectorIcon(FloatingIcons::Close, QColor("#cbd5e1"), 11);
    clearBtn->setAccessibleName(UiLanguage::text("清空搜索"));
    clearBtn->setMinimumSize(24, 24);
    AdaptiveUi::fitButton(clearBtn);
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->hide();
    connect(clearBtn, &QToolButton::clicked, m_searchEdit, &QLineEdit::clear);
    m_clearBtn = clearBtn;
    swRow->addWidget(m_clearBtn);
    topRow->addWidget(searchWrap, 1);

    auto *closeBtn = new SystemPopoverUi::SmoothCircleButton(m_topBar);
    closeBtn->setObjectName(QStringLiteral("hdrBtn"));
    closeBtn->setCircleColors(QColor(255, 255, 255, 13), QColor(255, 255, 255, 26),
                              QColor(255, 255, 255, 28), QColor(255, 255, 255, 52));
    closeBtn->setVectorIcon(FloatingIcons::Close, QColor("#cbd5e1"), 15);
    closeBtn->setAccessibleName(UiLanguage::text("关闭应用启动器"));
    const int closeDim = qMax(32, AdaptiveUi::minControlHeight(closeBtn->font(), 8));
    closeBtn->setMinimumSize(closeDim, closeDim);
    AdaptiveUi::fitButton(closeBtn);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    topRow->addWidget(closeBtn);
    m_rootLayout->addWidget(m_topBar);

    // ---- Compact Category Filter Pill Strip ----
    m_catHost = new QWidget(m_card);
    m_catLayout = new AdaptiveUi::AdaptiveFlowLayout(m_catHost);
    m_catLayout->setContentsMargins(0, 0, 0, 0);
    m_catLayout->setSpacing(4);
    m_rootLayout->addWidget(m_catHost);

    // ---- Main Content Area: High-Density List + 4-Edge KeyDeck A-Z Wave Rail ----
    m_listHost = new QWidget(m_card);
    m_listHost->setObjectName(QStringLiteral("launcherListHost"));
    m_listLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_listHost);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(4);

    m_gridScroll = new LauncherListScrollArea(m_listHost);
    m_gridScroll->setWidgetResizable(true);
    m_gridScroll->viewport()->setAutoFillBackground(false);
    m_gridScroll->viewport()->installEventFilter(this);
    m_gridScroll->setFrameShape(QFrame::NoFrame);
    m_gridScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_gridScroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 4px; background: transparent; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,40); border-radius: 2px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"));

    auto *listContainer = new QWidget(m_gridScroll);
    listContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    m_contentLayout = new QVBoxLayout(listContainer);
    m_contentLayout->setContentsMargins(0, 2, 4, 4);
    m_contentLayout->setSpacing(4);
    m_contentLayout->setSizeConstraint(QLayout::SetMinimumSize);
    m_gridScroll->setMinimumHeight(qMax(140, 2 * (fontMetrics().height() + 50)));
    m_gridScroll->setWidget(listContainer);
    if (auto *ts = TouchScrollController::install(m_gridScroll)) {
        ts->onHorizontalSwipe = [this](int delta) { stepCategory(delta); };
    }

    m_waveRail = new AppLauncherWave::AlphabetWaveRail(m_listHost);
    m_waveRail->setOverlayHost(m_listHost);
    m_waveRail->onScrubUpdate = [this](QChar letter, const QList<DockAppEntry> &bucketApps,
                                       int appIndex, bool locked, bool cancelled) {
        if (!m_scrubbing || m_scrubLetter != letter || m_scrubRowWidgets.size() != bucketApps.size()) {
            renderScrubBucket(letter, bucketApps, appIndex, locked, cancelled);
        } else {
            updateScrubSelectionInPlace(letter, bucketApps.size(), appIndex, locked, cancelled);
        }
    };
    m_waveRail->onScrubSelect = [this](QChar letter, const QList<DockAppEntry> &bucketApps, int appIndex) {
        m_scrubbing = false;
        m_scrubLetter = QChar();
        m_scrubRowWidgets.clear();
        m_scrubHeaderMeta = nullptr;
        m_activeLetterFilter = letter;
        m_activeLetterApps = bucketApps;
        m_activeLetterSelectedId = (appIndex >= 0 && appIndex < bucketApps.size())
            ? bucketApps.at(appIndex).id : QString();
        if (m_waveRail) m_waveRail->setHighlightedLetter(letter);
        rebuildContent();
    };
    m_waveRail->onScrubQuickTap = [this](QChar letter, const QList<DockAppEntry> &bucketApps) {
        m_scrubbing = false;
        m_scrubLetter = QChar();
        m_scrubRowWidgets.clear();
        m_scrubHeaderMeta = nullptr;
        if (m_activeLetterFilter == letter) {
            clearLetterFilter();
        } else {
            m_activeLetterFilter = letter;
            m_activeLetterApps = bucketApps;
            m_activeLetterSelectedId = bucketApps.isEmpty() ? QString() : bucketApps.first().id;
            if (m_waveRail) m_waveRail->setHighlightedLetter(letter);
        }
        rebuildContent();
    };
    m_waveRail->onScrubCancel = [this]() {
        m_scrubbing = false;
        m_scrubLetter = QChar();
        m_scrubRowWidgets.clear();
        m_scrubHeaderMeta = nullptr;
        clearLetterFilter();
        rebuildContent();
    };

    m_listLayout->addWidget(m_gridScroll, 1);
    m_listLayout->addWidget(m_waveRail, 0);
    m_rootLayout->addWidget(m_listHost, 1);

    // ---- Subtle Footer Hint ----
    m_footerLbl = new QLabel(m_card);
    m_footerLbl->setObjectName(QStringLiteral("footInfo"));
    SystemPopoverUi::applyFontScale(m_footerLbl, 0.82, QFont::Normal);
    AdaptiveUi::configureWrapLabel(m_footerLbl);
    m_rootLayout->addWidget(m_footerLbl);

    loadLaunchCounts();

    m_liveRefreshTimer = new QTimer(this);
    m_liveRefreshTimer->setInterval(2000);
    connect(m_liveRefreshTimer, &QTimer::timeout, this, [this] {
        if (isVisible() && m_dockModel && !m_scrubbing) {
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
            if (isVisible() && !m_scrubbing) reloadCatalog();
        });
    }

    m_openSpringTimer = new QTimer(this);
    m_openSpringTimer->setTimerType(Qt::PreciseTimer);
    m_openSpringTimer->setInterval(8); // ~120Hz silky edge pop-out spring
    connect(m_openSpringTimer, &QTimer::timeout, this, &AppLauncherPopover::stepOpenSpring);

    m_scrollSpringTimer = new QTimer(this);
    m_scrollSpringTimer->setTimerType(Qt::PreciseTimer);
    m_scrollSpringTimer->setInterval(8); // ~120Hz smooth scrub auto-scroll spring
    connect(m_scrollSpringTimer, &QTimer::timeout, this, &AppLauncherPopover::stepScrollSpring);
    if (m_gridScroll && m_gridScroll->verticalScrollBar()) {
        connect(m_gridScroll->verticalScrollBar(), &QScrollBar::sliderPressed, this, [this] {
            if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        });
    }
    connect(MotionPreferences::instance(), &MotionPreferences::changed, this, [this] {
        if (MotionPreferences::reduced()) stopMotionSprings();
    });

    FloatingWindow::prepare(this, true);
    PanelKeyboard::install(this, [this] {
        if (!m_searchEdit->text().isEmpty()) m_searchEdit->clear();
        else if (!m_activeLetterFilter.isNull()) { clearLetterFilter(); rebuildContent(); }
        else hide();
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
    stopMotionSprings();
    if (m_liveRefreshTimer) m_liveRefreshTimer->stop();
    if (m_waveRail) m_waveRail->cancelActiveScrub();
    m_edgeForwarding = false;
    m_scrubbing = false;
    m_scrubLetter = QChar();
    m_scrubRowWidgets.clear();
    m_scrubHeaderMeta = nullptr;
    if (m_outsideClickMonitor) {
        PanelBackdrop::removeGlobalPointerDownMonitor(m_outsideClickMonitor);
        m_outsideClickMonitor = nullptr;
    }
    QWidget::hideEvent(event);
    emit dismissed();
}

void AppLauncherPopover::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_openSpringTimer && m_openSpringTimer->isActive()) {
        applyOpenSpringOffset();
    }
}

void AppLauncherPopover::reveal(const QPoint &anchorGlobal, bool toggle,
                                std::optional<AppLauncherWave::RailEdge> preferredEdge)
{
    if (!m_dockModel) return;
    if (isVisible() && toggle) {
        hide();
        return;
    }

    m_openedTimer.restart();
    m_searchEdit->clear();
    m_activeCategory = QStringLiteral("all");
    clearLetterFilter();
    reloadCatalog();
    positionNear(anchorGlobal, preferredEdge);
    show();
    raise();
    activateWindow();
    startOpenSpring();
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

    setFocus(Qt::ActiveWindowFocusReason);
}

void AppLauncherPopover::applyDockEdge(AppLauncherWave::RailEdge edge)
{
    m_dockEdge = edge;
    if (!m_rootLayout || !m_listLayout || !m_gridScroll || !m_waveRail) return;

    m_waveRail->setRailEdge(edge);

    // Reorder list + wave rail so the A-Z scrubber always hugs the docked screen edge
    // and sits immediately adjacent to the app list.
    m_listLayout->removeWidget(m_gridScroll);
    m_listLayout->removeWidget(m_waveRail);
    const bool horiz = AppLauncherWave::isHorizontalEdge(edge);
    m_listLayout->setDirection(horiz ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    if (edge == AppLauncherWave::RailEdge::Left || edge == AppLauncherWave::RailEdge::Top) {
        m_listLayout->addWidget(m_waveRail, 0);
        m_listLayout->addWidget(m_gridScroll, 1);
    } else {
        m_listLayout->addWidget(m_gridScroll, 1);
        m_listLayout->addWidget(m_waveRail, 0);
    }

    // Reorder top-level card rows & tighten the docked-edge margin to 2-4px so pixel-0
    // bezel sliding reaches the wave rail immediately on all four screen edges.
    m_rootLayout->removeWidget(m_topBar);
    m_rootLayout->removeWidget(m_catHost);
    m_rootLayout->removeWidget(m_listHost);
    m_rootLayout->removeWidget(m_footerLbl);

    switch (edge) {
    case AppLauncherWave::RailEdge::Right:
        m_rootLayout->setContentsMargins(12, 10, 4, 8);
        m_rootLayout->addWidget(m_topBar);
        m_rootLayout->addWidget(m_catHost);
        m_rootLayout->addWidget(m_listHost, 1);
        m_rootLayout->addWidget(m_footerLbl);
        break;
    case AppLauncherWave::RailEdge::Left:
        m_rootLayout->setContentsMargins(4, 10, 12, 8);
        m_rootLayout->addWidget(m_topBar);
        m_rootLayout->addWidget(m_catHost);
        m_rootLayout->addWidget(m_listHost, 1);
        m_rootLayout->addWidget(m_footerLbl);
        break;
    case AppLauncherWave::RailEdge::Bottom:
        m_rootLayout->setContentsMargins(10, 10, 10, 4);
        m_rootLayout->addWidget(m_topBar);
        m_rootLayout->addWidget(m_catHost);
        m_rootLayout->addWidget(m_footerLbl);
        m_rootLayout->addWidget(m_listHost, 1);
        break;
    case AppLauncherWave::RailEdge::Top:
        m_rootLayout->setContentsMargins(10, 4, 10, 10);
        m_rootLayout->addWidget(m_listHost, 1);
        m_rootLayout->addWidget(m_footerLbl);
        m_rootLayout->addWidget(m_catHost);
        m_rootLayout->addWidget(m_topBar);
        break;
    }
}

void AppLauncherPopover::positionNear(const QPoint &anchorGlobal,
                                      std::optional<AppLauncherWave::RailEdge> preferredEdge)
{
    QScreen *screen = QGuiApplication::screenAt(anchorGlobal);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;

    setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
    const QRect b = screen->availableGeometry();
    const AppLauncherWave::RailEdge edge = preferredEdge.value_or(
        AppLauncherWave::nearestEdge(anchorGlobal, b));
    applyDockEdge(edge);

    const bool horiz = AppLauncherWave::isHorizontalEdge(edge);
    int targetW = 428;
    int targetH = 620;
    if (horiz) {
        targetW = qMin(qMax(624, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 45),
                       qMax(1, b.width() - 12));
        targetH = qMin(qMax(448, fontMetrics().height() * 26),
                       qMax(1, b.height() - 12));
    } else {
        targetW = qMin(qMax(428, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 30),
                       qMax(1, b.width() - 8));
        targetH = qMin(qMax(620, fontMetrics().height() * 36),
                       qMax(1, b.height() - 12));
    }
    resize(targetW, targetH);

    int x = b.left();
    int y = b.top();
    switch (edge) {
    case AppLauncherWave::RailEdge::Right:
        x = b.right() - width() + 1;
        y = qBound(b.top() + 4, anchorGlobal.y() - height() / 2,
                   qMax(b.top() + 4, b.bottom() - height() - 4));
        break;
    case AppLauncherWave::RailEdge::Left:
        x = b.left();
        y = qBound(b.top() + 4, anchorGlobal.y() - height() / 2,
                   qMax(b.top() + 4, b.bottom() - height() - 4));
        break;
    case AppLauncherWave::RailEdge::Top:
        y = b.top();
        x = qBound(b.left() + 4, anchorGlobal.x() - width() / 2,
                   qMax(b.left() + 4, b.right() - width() - 4));
        break;
    case AppLauncherWave::RailEdge::Bottom:
        y = b.bottom() - height() + 1;
        x = qBound(b.left() + 4, anchorGlobal.x() - width() / 2,
                   qMax(b.left() + 4, b.right() - width() - 4));
        break;
    }
    move(x, y);
}

bool AppLauncherPopover::isInDockedBezelZone(const QPointF &windowPos) const
{
    if (!m_waveRail || !m_waveRail->isVisible()) return false;
    const QRect railRect(m_waveRail->mapTo(this, QPoint(0, 0)), m_waveRail->size());
    constexpr qreal kBezelStripPx = 18.0;
    constexpr qreal kSpanPadPx = 12.0;
    switch (m_dockEdge) {
    case AppLauncherWave::RailEdge::Right:
        return windowPos.x() >= width() - kBezelStripPx
            && windowPos.y() >= railRect.top() - kSpanPadPx
            && windowPos.y() <= railRect.bottom() + kSpanPadPx;
    case AppLauncherWave::RailEdge::Left:
        return windowPos.x() <= kBezelStripPx
            && windowPos.y() >= railRect.top() - kSpanPadPx
            && windowPos.y() <= railRect.bottom() + kSpanPadPx;
    case AppLauncherWave::RailEdge::Top:
        return windowPos.y() <= kBezelStripPx
            && windowPos.x() >= railRect.left() - kSpanPadPx
            && windowPos.x() <= railRect.right() + kSpanPadPx;
    case AppLauncherWave::RailEdge::Bottom:
        return windowPos.y() >= height() - kBezelStripPx
            && windowPos.x() >= railRect.left() - kSpanPadPx
            && windowPos.x() <= railRect.right() + kSpanPadPx;
    }
    return false;
}

bool AppLauncherPopover::tryForwardBezelEvent(QWidget *source, QMouseEvent *event)
{
    if (!m_waveRail || !m_waveRail->isVisible()) return false;
    const QPointF winPos = (source == this)
        ? event->position()
        : QPointF(source->mapTo(this, event->position().toPoint()));
    const QPointF railPos = QPointF(m_waveRail->mapFrom(this, winPos.toPoint()));

    if (event->type() == QEvent::MouseButtonPress) {
        if (event->button() != Qt::LeftButton || !isInDockedBezelZone(winPos)) return false;
        m_edgeForwarding = true;
        m_waveRail->beginExternalScrub(railPos);
        event->accept();
        return true;
    }
    if (!m_edgeForwarding) return false;
    if (event->type() == QEvent::MouseMove) {
        m_waveRail->moveExternalScrub(railPos);
        event->accept();
        return true;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        m_edgeForwarding = false;
        m_waveRail->endExternalScrub(railPos);
        event->accept();
        return true;
    }
    return false;
}

void AppLauncherPopover::mousePressEvent(QMouseEvent *event)
{
    if (!tryForwardBezelEvent(this, event)) QWidget::mousePressEvent(event);
}

void AppLauncherPopover::mouseMoveEvent(QMouseEvent *event)
{
    if (!tryForwardBezelEvent(this, event)) QWidget::mouseMoveEvent(event);
}

void AppLauncherPopover::mouseReleaseEvent(QMouseEvent *event)
{
    if (!tryForwardBezelEvent(this, event)) QWidget::mouseReleaseEvent(event);
}

QPointF AppLauncherPopover::currentOpenSlideOffset() const
{
    const qreal p = m_openSpring.value;
    const qreal dist = (1.0 - p) * (AppLauncherWave::isHorizontalEdge(m_dockEdge) ? 32.0 : 40.0);
    switch (m_dockEdge) {
    case AppLauncherWave::RailEdge::Right:  return QPointF(dist, 0.0);
    case AppLauncherWave::RailEdge::Left:   return QPointF(-dist, 0.0);
    case AppLauncherWave::RailEdge::Top:    return QPointF(0.0, -dist);
    case AppLauncherWave::RailEdge::Bottom: return QPointF(0.0, dist);
    }
    return QPointF();
}

void AppLauncherPopover::applyOpenSpringOffset()
{
    if (!m_contentScroll) return;
    const QPointF off = currentOpenSlideOffset();
    m_contentScroll->move(6 + qRound(off.x()), 6 + qRound(off.y()));
}

void AppLauncherPopover::startOpenSpring()
{
    const bool animate = !MotionPreferences::reduced()
        && QGuiApplication::platformName() != QLatin1String("offscreen");
    if (!animate) {
        m_openSpring.snap(1.0);
        if (m_openSpringTimer) m_openSpringTimer->stop();
        applyOpenSpringOffset();
        update();
        return;
    }
    m_openSpring.stiffness = 440.0;
    m_openSpring.damping = 24.5;
    m_openSpring.value = 0.0;
    m_openSpring.velocity = 2.8;
    m_openSpring.target = 1.0;
    m_openClock.restart();
    applyOpenSpringOffset();
    if (m_openSpringTimer && !m_openSpringTimer->isActive()) m_openSpringTimer->start();
    update();
}

void AppLauncherPopover::stepOpenSpring()
{
    const qreal dt = m_openClock.isValid()
        ? qBound(0.001, m_openClock.restart() / 1000.0, 0.033)
        : 0.008;
    const bool moving = m_openSpring.step(dt, 0.002, 0.012);
    applyOpenSpringOffset();
    if (!moving && m_openSpringTimer) m_openSpringTimer->stop();
    update();
}

void AppLauncherPopover::scrollWidgetIntoViewSmooth(QWidget *targetWidget, int yMargin)
{
    if (!targetWidget || !m_gridScroll || !m_gridScroll->verticalScrollBar()) return;
    QScrollBar *sb = m_gridScroll->verticalScrollBar();
    const int vpH = qMax(1, m_gridScroll->viewport()->height());
    const QPoint pt = targetWidget->mapTo(m_gridScroll->widget(), QPoint(0, 0));
    const int itemTop = pt.y();
    const int itemBottom = itemTop + targetWidget->height();
    const int cur = sb->value();
    int desired = cur;
    if (itemTop - yMargin < cur) {
        desired = qMax(0, itemTop - yMargin);
    } else if (itemBottom + yMargin > cur + vpH) {
        desired = qMin(sb->maximum(), itemBottom + yMargin - vpH);
    }
    desired = qBound(sb->minimum(), desired, sb->maximum());

    const bool animate = !MotionPreferences::reduced()
        && QGuiApplication::platformName() != QLatin1String("offscreen");
    if (!animate || qAbs(desired - cur) <= 2) {
        if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        m_scrollSpring.snap(desired);
        sb->setValue(desired);
        return;
    }
    if (!m_scrollSpringTimer || !m_scrollSpringTimer->isActive()) {
        m_scrollSpring.snap(cur);
        m_scrollClock.restart();
    }
    m_scrollSpring.target = desired;
    if (m_scrollSpringTimer && !m_scrollSpringTimer->isActive()) m_scrollSpringTimer->start();
}

void AppLauncherPopover::stepScrollSpring()
{
    if (!m_gridScroll || !m_gridScroll->verticalScrollBar()) {
        if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        return;
    }
    const qreal dt = m_scrollClock.isValid()
        ? qBound(0.001, m_scrollClock.restart() / 1000.0, 0.033)
        : 0.008;
    const bool moving = m_scrollSpring.step(dt, 0.6, 2.0);
    QScrollBar *sb = m_gridScroll->verticalScrollBar();
    sb->setValue(qBound(sb->minimum(), qRound(m_scrollSpring.value), sb->maximum()));
    if (!moving && m_scrollSpringTimer) m_scrollSpringTimer->stop();
}

void AppLauncherPopover::stopMotionSprings()
{
    if (m_openSpringTimer) m_openSpringTimer->stop();
    m_openSpring.snap(1.0);
    applyOpenSpringOffset();
    if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
}

void AppLauncherPopover::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal progress = m_openSpring.value;
    if (std::abs(progress - 1.0) > 0.002) {
        p.setOpacity(qBound(0.0, progress * 1.45, 1.0));
        const QPointF off = currentOpenSlideOffset();
        p.translate(off);
        const qreal elastic = qBound(0.92, 0.94 + 0.06 * progress, 1.02);
        QPointF anchor = QRectF(rect()).center();
        switch (m_dockEdge) {
        case AppLauncherWave::RailEdge::Right:  anchor = QPointF(width() - 6.0, height() * 0.5); break;
        case AppLauncherWave::RailEdge::Left:   anchor = QPointF(6.0, height() * 0.5); break;
        case AppLauncherWave::RailEdge::Top:    anchor = QPointF(width() * 0.5, 6.0); break;
        case AppLauncherWave::RailEdge::Bottom: anchor = QPointF(width() * 0.5, height() - 6.0); break;
        }
        p.translate(anchor);
        p.scale(elastic, elastic);
        p.translate(-anchor);
    }
    FloatingWindow::paintLiquidGlass(p, rect(), 6.0, 22.0);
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

void AppLauncherPopover::clearLetterFilter()
{
    m_activeLetterFilter = QChar();
    m_activeLetterApps.clear();
    m_activeLetterSelectedId.clear();
    if (m_waveRail) m_waveRail->setHighlightedLetter(QChar());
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
        SystemPopoverUi::applyFontScale(pill, 0.84, QFont::DemiBold);
        pill->setMinimumHeight(qMax(24, AdaptiveUi::minControlHeight(pill->font(), 6)));
        pill->setAccessibleName(pill->text());
        AdaptiveUi::fitButton(pill);
        pill->setProperty("active", key == m_activeCategory);
        pill->setCursor(Qt::PointingHandCursor);
        connect(pill, &QToolButton::clicked, this, [this, key] {
            if (m_activeCategory == key && m_activeLetterFilter.isNull()) return;
            m_activeCategory = key;
            clearLetterFilter();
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
    if (m_visibleCategories.size() <= 1 || delta == 0 || m_scrubbing) return;
    if (m_searchEdit && !m_searchEdit->text().trimmed().isEmpty()) return;

    int idx = m_visibleCategories.indexOf(m_activeCategory);
    if (idx < 0) idx = 0;

    const int next = qBound(0, idx + delta, m_visibleCategories.size() - 1);
    if (next == idx) return;

    m_activeCategory = m_visibleCategories.at(next);
    clearLetterFilter();
    if (m_gridScroll && m_gridScroll->verticalScrollBar())
        m_gridScroll->verticalScrollBar()->setValue(0);
    rebuildCategoryBar();
    applyFilter();

    if (!MotionPreferences::reduced()
        && QGuiApplication::platformName() != QLatin1String("offscreen")
        && m_gridScroll && m_gridScroll->widget()) {
        QWidget *content = m_gridScroll->widget();
        const QPoint targetPos = content->pos();
        const QPoint startPos(targetPos.x() + (delta > 0 ? 28 : -28), targetPos.y());
        auto *slide = new QPropertyAnimation(content, "pos", this);
        slide->setDuration(220);
        slide->setStartValue(startPos);
        slide->setEndValue(targetPos);
        QEasingCurve curve(QEasingCurve::OutBack);
        curve.setOvershoot(1.35);
        slide->setEasingCurve(curve);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    }
}

void AppLauncherPopover::rebuildContent()
{
    QString focusedApp;
    if (auto *focus = QApplication::focusWidget(); focus && focus->window() == this)
        focusedApp = focus->property("launcherAppId").toString();

    m_scrubRowWidgets.clear();
    m_scrubHeaderMeta = nullptr;
    clearLayout(m_contentLayout);

    const bool searching = m_searchEdit && !m_searchEdit->text().trimmed().isEmpty();
    auto *touchScroll = TouchScrollController::install(m_gridScroll);

    auto wireTile = [&](QToolButton *tile, const DockAppEntry &entry, bool firstMatch) {
        tile->setProperty("launcherAppId", entry.id);
        if (touchScroll) touchScroll->attachWidget(tile);
        if (firstMatch) {
            tile->setProperty("firstMatch", true);
            tile->update();
        }
        tile->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tile, &QToolButton::clicked, this, [this, entry] { activateApp(entry, false); });
        connect(tile, &QWidget::customContextMenuRequested, this, [this, tile, entry](const QPoint &pt) {
            showTileContextMenu(entry, tile->mapToGlobal(pt));
        });
        if (!focusedApp.isEmpty() && focusedApp == entry.id) tile->setFocus(Qt::TabFocusReason);
    };

    // Keep wave rail synced to current category apps (hidden during text search so results span full width)
    if (m_waveRail) {
        if (searching || m_filteredApps.isEmpty()) {
            m_waveRail->setBuckets({});
        } else {
            m_waveRail->setBuckets(AppLauncherWave::buildBuckets(m_filteredApps));
            m_waveRail->setHighlightedLetter(m_activeLetterFilter);
        }
    }

    if (m_filteredApps.isEmpty()) {
        auto *empty = new QLabel(UiLanguage::text("没有匹配的应用（可按 Esc 清空搜索）"), m_gridScroll->widget());
        empty->setObjectName(QStringLiteral("launcherEmpty"));
        empty->setMaximumWidth(qMax(1, m_gridScroll->viewport()->width() - 12));
        empty->setStyleSheet(QStringLiteral("color:#94a3b8; padding:48px 0;"));
        empty->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(empty);
        m_contentLayout->addWidget(empty);
        m_contentLayout->addStretch(1);
        m_footerLbl->setText(UiLanguage::text("0 个匹配 · 右键悬浮球「开始」可呼出 KRunner"));
        return;
    }

    // Selected letter bucket mode (from edge wave slide or quick-tap; tap any app once to open)
    if (!searching && !m_activeLetterFilter.isNull()) {
        auto *hdrRow = new QWidget(m_gridScroll->widget());
        hdrRow->setMinimumHeight(30);
        auto *hl = new QHBoxLayout(hdrRow);
        hl->setContentsMargins(2, 2, 2, 4);
        hl->setSpacing(6);

        const QString title = (m_activeLetterFilter == AppLauncherWave::kSectionPinned)
            ? (QString(AppLauncherWave::kSectionPinned) + QLatin1Char(' ') + UiLanguage::text("置顶常用"))
            : QStringLiteral("%1  ·  %2").arg(QString(m_activeLetterFilter)).arg(m_activeLetterApps.size());
        hl->addWidget(makeSectionHeader(title, hdrRow, true), 1);

        auto *backAll = new SmoothCategoryPill(FloatingIcons::Close, hdrRow);
        backAll->setObjectName(QStringLiteral("letterClearBtn"));
        backAll->setText(UiLanguage::text("全部"));
        SystemPopoverUi::applyFontScale(backAll, 0.80, QFont::DemiBold);
        backAll->setMinimumHeight(22);
        backAll->setAccessibleName(UiLanguage::text("返回全部列表"));
        AdaptiveUi::fitButton(backAll);
        backAll->setCursor(Qt::PointingHandCursor);
        connect(backAll, &QToolButton::clicked, this, [this] {
            clearLetterFilter();
            rebuildContent();
        });
        hl->addWidget(backAll);
        m_contentLayout->addWidget(hdrRow);
        hdrRow->show();

        QWidget *selectedRow = nullptr;
        for (int i = 0; i < m_activeLetterApps.size(); ++i) {
            const DockAppEntry &entry = m_activeLetterApps.at(i);
            auto *row = new AppLauncherPrivate::AppListRow(entry, m_gridScroll->widget());
            const bool isSelected = !m_activeLetterSelectedId.isEmpty() && entry.id == m_activeLetterSelectedId;
            if (isSelected) {
                row->setProperty("scrubSelected", true);
                selectedRow = row;
            }
            wireTile(row, entry, false);
            m_contentLayout->addWidget(row);
            row->show();
        }
        m_contentLayout->addStretch(1);
        m_contentLayout->invalidate();
        m_contentLayout->activate();
        if (m_gridScroll && m_gridScroll->widget()) {
            QWidget *w = m_gridScroll->widget();
            const int vpW = qMax(1, m_gridScroll->viewport()->width());
            const int vpH = qMax(1, m_gridScroll->viewport()->height());
            const int contentH = qMax(vpH, m_contentLayout->totalMinimumSize().height());
            w->resize(vpW, contentH);
            m_contentLayout->activate();
            if (selectedRow) scrollWidgetIntoViewSmooth(selectedRow, 28);
            else m_gridScroll->verticalScrollBar()->setValue(0);
        }
        m_footerLbl->setText(UiLanguage::text("已定位 %1（%2 个）· 点按应用打开 · 划动切换")
                                 .arg(QString(m_activeLetterFilter))
                                 .arg(m_activeLetterApps.size()));
        return;
    }

    // Search results: flat high-density ranked list with first match highlighted
    if (searching) {
        for (int i = 0; i < m_filteredApps.size(); ++i) {
            const DockAppEntry &entry = m_filteredApps.at(i);
            auto *row = new AppLauncherPrivate::AppListRow(entry, m_gridScroll->widget());
            wireTile(row, entry, i == 0);
            m_contentLayout->addWidget(row);
        }
        m_contentLayout->addStretch(1);
        m_footerLbl->setText(UiLanguage::text("匹配 %1 个应用 · Enter 打开首项 · Shift+Enter 新建窗口")
                                 .arg(m_filteredApps.size()));
        return;
    }

    // Layout A: compact pinned mini-grid on top (in All / Favorites) + high-density A-Z list below.
    // Every entry in m_filteredApps renders ONCE (preserving 1:1 widget identity).
    const bool showPinnedSection = (m_activeCategory == QLatin1String("all")
                                    || m_activeCategory == QLatin1String("top"));
    QList<DockAppEntry> pinnedApps;
    QList<DockAppEntry> listApps;
    for (const DockAppEntry &e : m_filteredApps) {
        if (showPinnedSection && e.pinned) pinnedApps.append(e);
        else listApps.append(e);
    }

    if (!pinnedApps.isEmpty()) {
        m_contentLayout->addWidget(makeSectionHeader(
            QString(AppLauncherWave::kSectionPinned) + QLatin1Char(' ') + UiLanguage::text("置顶常用"),
            m_gridScroll->widget(), true));
        auto *pinHost = new QWidget(m_gridScroll->widget());
        auto *pinGrid = new UniformMiniGridLayout(pinHost, 5);
        for (const DockAppEntry &entry : pinnedApps) {
            auto *tile = new AppLauncherPrivate::AppMiniTile(entry, pinHost);
            wireTile(tile, entry, false);
            pinGrid->addWidget(tile);
        }
        m_contentLayout->addWidget(pinHost);
    }

    if (!listApps.isEmpty()) {
        const bool showAlphaHeaders = (m_activeCategory != QLatin1String("top"));
        if (!pinnedApps.isEmpty()) {
            m_contentLayout->addWidget(makeSectionHeader(
                UiLanguage::text("全部应用"), m_gridScroll->widget(), false));
        }
        QChar lastLetter;
        for (const DockAppEntry &entry : listApps) {
            if (showAlphaHeaders) {
                const QChar sec = AppLauncherWave::sectionCharFor(entry.name);
                if (sec != lastLetter) {
                    lastLetter = sec;
                    m_contentLayout->addWidget(makeSectionHeader(QString(sec), m_gridScroll->widget(), false));
                }
            }
            auto *row = new AppLauncherPrivate::AppListRow(entry, m_gridScroll->widget());
            wireTile(row, entry, false);
            m_contentLayout->addWidget(row);
        }
    }

    m_contentLayout->addStretch(1);
    m_footerLbl->setText(UiLanguage::text("共 %1 个应用 · 沿屏边划动快选 · 点按打开").arg(m_filteredApps.size()));
}

void AppLauncherPopover::renderScrubBucket(QChar letter, const QList<DockAppEntry> &bucketApps,
                                           int appIndex, bool locked, bool cancelled)
{
    m_scrubbing = true;
    m_scrubLetter = letter;
    m_scrubRowWidgets.clear();
    m_scrubHeaderMeta = nullptr;
    clearLayout(m_contentLayout);

    auto *banner = new QWidget(m_gridScroll->widget());
    banner->setMinimumHeight(30);
    auto *bl = new QHBoxLayout(banner);
    bl->setContentsMargins(4, 2, 4, 4);
    bl->setSpacing(10);

    auto *big = new QLabel(QString(letter), banner);
    big->setStyleSheet(cancelled
        ? QStringLiteral("color:#94a3b8; font-size:18px; font-weight:700; background:transparent;")
        : QStringLiteral("color:#5eead4; font-size:18px; font-weight:700; background:transparent;"));
    bl->addWidget(big);

    m_scrubHeaderMeta = new QLabel(banner);
    SystemPopoverUi::applyFontScale(m_scrubHeaderMeta, 0.80, QFont::DemiBold);
    m_scrubHeaderMeta->setStyleSheet(QStringLiteral("color:#94a3b8; background:transparent;"));
    bl->addWidget(m_scrubHeaderMeta, 1);
    m_contentLayout->addWidget(banner);
    banner->show();

    for (int i = 0; i < bucketApps.size(); ++i) {
        const DockAppEntry &entry = bucketApps.at(i);
        auto *row = new AppLauncherPrivate::AppListRow(entry, m_gridScroll->widget());
        row->setProperty("launcherAppId", entry.id);
        row->setProperty("scrubSelected", !cancelled && i == appIndex);
        connect(row, &QToolButton::clicked, this, [this, entry] { activateApp(entry, false); });
        m_contentLayout->addWidget(row);
        row->show();
        m_scrubRowWidgets.append(row);
    }
    m_contentLayout->addStretch(1);
    m_contentLayout->invalidate();
    m_contentLayout->activate();
    if (m_gridScroll && m_gridScroll->widget()) {
        QWidget *w = m_gridScroll->widget();
        const int vpW = qMax(1, m_gridScroll->viewport()->width());
        const int vpH = qMax(1, m_gridScroll->viewport()->height());
        const int contentH = qMax(vpH, m_contentLayout->totalMinimumSize().height());
        w->resize(vpW, contentH);
        m_contentLayout->activate();
    }

    updateScrubSelectionInPlace(letter, bucketApps.size(), appIndex, locked, cancelled);
}

void AppLauncherPopover::updateScrubSelectionInPlace(QChar letter, int count, int appIndex,
                                                     bool locked, bool cancelled)
{
    if (m_scrubHeaderMeta) {
        const QString hint = cancelled
            ? UiLanguage::text("松手返回全部")
            : (locked
                   ? UiLanguage::text("已锁定 %1 · %2/%3 · 松手定位")
                         .arg(QString(letter))
                         .arg(qBound(1, appIndex + 1, qMax(1, count)))
                         .arg(count)
                   : UiLanguage::text("%1 · %2/%3 · 松手定位 · 内拉精挑")
                         .arg(QString(letter))
                         .arg(qBound(1, appIndex + 1, qMax(1, count)))
                         .arg(count));
        m_scrubHeaderMeta->setText(hint);
    }
    QWidget *activeWidget = nullptr;
    for (int i = 0; i < m_scrubRowWidgets.size(); ++i) {
        QToolButton *w = m_scrubRowWidgets.at(i);
        if (!w) continue;
        const bool sel = !cancelled && (i == appIndex);
        if (w->property("scrubSelected").toBool() != sel) {
            w->setProperty("scrubSelected", sel);
            w->update();
        }
        if (sel) activeWidget = w;
    }
    if (activeWidget && m_gridScroll) {
        if (QWidget *w = m_gridScroll->widget())
            QApplication::sendPostedEvents(w, QEvent::LayoutRequest);
        scrollWidgetIntoViewSmooth(activeWidget, 28);
    }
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

    menu->popup(globalPos);
}
