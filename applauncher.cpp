#include "applauncher.h"
#include "applauncher_tile_p.h"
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
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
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

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *it = layout->takeAt(0)) {
        if (QWidget *w = it->widget()) { w->hide(); w->deleteLater(); }
        delete it;
    }
}

void repolish(QWidget *w)
{
    if (!w || !w->style()) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
}

struct CatDef {
    const char *key;
    const char *label;
};

static const CatDef kCategories[]{
    {"all",     "全部"},
    {"top",     "常用"},
    {"dev",     "开发"},
    {"net",     "网络"},
    {"media",   "影音"},
    {"office",  "办公"},
    {"util",    "工具"},
    {"game",    "游戏"},
    {"system",  "系统"}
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
    resize(604, 468);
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
    contentScroll->setStyleSheet(QStringLiteral("QScrollArea { background:transparent; border:none; }"));
    contentScroll->setWidget(card);
    outer->addWidget(contentScroll);

    FloatingWindow::setPanelStyleSheet(
        card,
        "QWidget#launcherCard { background:transparent; border:none; }"
        "QWidget#searchWrap { background:rgba(255,255,255,18); border:1px solid rgba(255,255,255,28); border-radius:15px; }"
        "QLineEdit#searchInput { background:transparent; color:#f8fafc; border:none; padding:3px 2px; }"
        "QToolButton#hdrBtn { background:rgba(255,255,255,16); color:#cbd5e1; border:1px solid rgba(255,255,255,22); border-radius:14px; }"
        "QToolButton#hdrBtn:hover { background:rgba(255,255,255,30); color:#ffffff; }"
        "QToolButton#catPill { background:rgba(255,255,255,12); color:#cbd5e1; border:1px solid rgba(255,255,255,18);"
        "                      border-radius:12px; padding:4px 10px; font-weight:600; }"
        "QToolButton#catPill:hover { background:rgba(255,255,255,24); color:#ffffff; }"
        "QToolButton#catPill[active=\"true\"] { background:rgba(59,130,246,175); color:#ffffff; border:1px solid rgba(147,197,253,195); }"
        "QToolButton#appTile { background:transparent; color:#e2e8f0; border:1px solid transparent;"
        "                      border-radius:14px; padding:5px 2px 7px 2px; font-weight:500; }"
        "QToolButton#appTile:hover { background:rgba(255,255,255,20); border:1px solid rgba(255,255,255,30); color:#ffffff; }"
        "QToolButton#appTile:pressed { background:rgba(255,255,255,32); }"
        "QLabel#appTileCaption { background:transparent; color:#e2e8f0; font-weight:500; }"
        "QToolButton#appTile:hover QLabel#appTileCaption,"
        "QToolButton#appTile[firstMatch=\"true\"] QLabel#appTileCaption { color:#ffffff; }"
        "QToolButton#appTile[firstMatch=\"true\"] { background:rgba(56,189,248,34); border:1px solid rgba(125,211,252,125); color:#ffffff; }"
        "QLabel#footInfo { color:rgba(226,232,240,175); background:transparent; }");

    auto *root = new QVBoxLayout(card);
    root->setContentsMargins(14, 12, 14, 10);
    root->setSpacing(8);

    // ---- Top Search & Drag Bar ----
    auto *topBar = new LauncherDragBar(card);
    auto *topRow = new QHBoxLayout(topBar);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);

    auto *searchWrap = new QWidget(topBar);
    searchWrap->setObjectName(QStringLiteral("searchWrap"));
    auto *swRow = new QHBoxLayout(searchWrap);
    swRow->setContentsMargins(12, 2, 8, 2);
    swRow->setSpacing(8);

    auto *searchIco = new QLabel(searchWrap);
    searchIco->setPixmap(FloatingIcons::make(FloatingIcons::Search, QColor("#94a3b8"), 16).pixmap(16, 16));
    searchIco->setAttribute(Qt::WA_TransparentForMouseEvents);
    swRow->addWidget(searchIco);

    m_searchEdit = new QLineEdit(searchWrap);
    m_searchEdit->setAttribute(Qt::WA_LayoutUsesWidgetRect);
    m_searchEdit->setObjectName(QStringLiteral("searchInput"));
    m_searchEdit->setMinimumWidth(0);
    // Include QSS vertical padding and the line edit's internal text margins.
    m_searchEdit->setMinimumHeight(AdaptiveUi::minControlHeight(m_searchEdit->font(), 12));
    m_searchEdit->setPlaceholderText(UiLanguage::text("搜索应用"));
    m_searchEdit->setToolTip(UiLanguage::text("搜索应用（中英文 / 关键词），回车即开…"));
    m_searchEdit->setAccessibleDescription(m_searchEdit->toolTip());
    m_searchEdit->installEventFilter(this);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_clearBtn->setVisible(!t.isEmpty());
        applyFilter();
    });
    swRow->addWidget(m_searchEdit, 1);

    m_clearBtn = new QToolButton(searchWrap);
    m_clearBtn->setObjectName(QStringLiteral("hdrBtn"));
    m_clearBtn->setIcon(FloatingIcons::make(FloatingIcons::Close, QColor("#cbd5e1"), 12));
    m_clearBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_clearBtn->setAccessibleName(UiLanguage::text("清空搜索"));
    AdaptiveUi::fitButton(m_clearBtn);
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    m_clearBtn->hide();
    connect(m_clearBtn, &QToolButton::clicked, m_searchEdit, &QLineEdit::clear);
    swRow->addWidget(m_clearBtn);
    topRow->addWidget(searchWrap, 1);

    auto *closeBtn = new QToolButton(topBar);
    closeBtn->setObjectName(QStringLiteral("hdrBtn"));
    closeBtn->setIcon(FloatingIcons::make(FloatingIcons::Close, QColor("#cbd5e1"), 14));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    closeBtn->setAccessibleName(UiLanguage::text("关闭应用启动器"));
    AdaptiveUi::fitButton(closeBtn);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    topRow->addWidget(closeBtn);
    root->addWidget(topBar);

    // ---- Category Filter Pill Strip ----
    auto *catHost = new QWidget(card);
    m_catLayout = new AdaptiveUi::AdaptiveFlowLayout(catHost);
    m_catLayout->setContentsMargins(0, 0, 0, 0);
    m_catLayout->setSpacing(6);
    root->addWidget(catHost);

    // App tiles wrap to the available width.
    m_gridScroll = new QScrollArea(card);
    m_gridScroll->setWidgetResizable(true);
    m_gridScroll->viewport()->setAutoFillBackground(false);
    m_gridScroll->viewport()->installEventFilter(this);
    m_gridScroll->setFrameShape(QFrame::NoFrame);
    m_gridScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_gridScroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 6px; background: transparent; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,46); border-radius: 3px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"));

    auto *gridContainer = new QWidget(m_gridScroll);
    gridContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    m_gridLayout = new AdaptiveUi::AdaptiveFlowLayout(gridContainer);
    m_gridLayout->setContentsMargins(2, 2, 4, 4);
    m_gridLayout->setSpacing(4);
    m_gridScroll->setMinimumHeight(2 * (fontMetrics().height() + 64));
    m_gridLayout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_gridScroll->setWidget(gridContainer);
    if (auto *ts = TouchScrollController::install(m_gridScroll)) {
        ts->onHorizontalSwipe = [this](int delta) { stepCategory(delta); };
    }
    root->addWidget(m_gridScroll, 1);

    // ---- Subtle Footer Hint ----
    m_footerLbl = new QLabel(card);
    m_footerLbl->setObjectName(QStringLiteral("footInfo"));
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
    resize(qMin(qMax(604, fontMetrics().horizontalAdvance(QStringLiteral("M")) * 42), qMax(1, b.width() - 16)),
           qMin(qMax(468, fontMetrics().height() * 24), qMax(1, b.height() - 16)));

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

void AppLauncherPopover::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (!m_searchEdit->text().isEmpty()) {
            m_searchEdit->clear();
        } else {
            hide();
        }
        return;
    }

    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!m_filteredApps.isEmpty()) {
            activateApp(m_filteredApps.first(), (event->modifiers() & Qt::ShiftModifier) != 0);
            return;
        }
    }

    if (m_searchEdit->text().isEmpty() &&
        (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right ||
         event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab)) {
        const int delta = (event->key() == Qt::Key_Left || event->key() == Qt::Key_Backtab) ? -1 : 1;
        stepCategory(delta);
        return;
    }

    // Instant physical-keyboard search without requiring an explicit tap on the input box
    const QString txt = event->text();
    if (!txt.isEmpty() && txt.at(0).isPrint() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        m_searchEdit->setFocus(Qt::ActiveWindowFocusReason);
        m_searchEdit->insert(txt);
        return;
    }

    QWidget::keyPressEvent(event);
}

bool AppLauncherPopover::eventFilter(QObject *watched, QEvent *event)
{
    if (m_gridScroll && watched == m_gridScroll->viewport() && event->type() == QEvent::Resize) {
        if (auto *empty = m_gridScroll->widget()->findChild<QLabel *>(QStringLiteral("launcherEmpty")))
            empty->setMaximumWidth(qMax(1, m_gridScroll->viewport()->width() - 12));
    }

    if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (!m_filteredApps.isEmpty()) {
                activateApp(m_filteredApps.first(), (ke->modifiers() & Qt::ShiftModifier) != 0);
                return true;
            }
        } else if (ke->key() == Qt::Key_Escape) {
            if (!m_searchEdit->text().isEmpty()) m_searchEdit->clear();
            else hide();
            return true;
        } else if (m_searchEdit->text().isEmpty() &&
                   (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab)) {
            stepCategory(ke->key() == Qt::Key_Backtab ? -1 : 1);
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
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
        auto *pill = new QToolButton(this);
        pill->setObjectName(QStringLiteral("catPill"));
        pill->setText(UiLanguage::text(cd.label));
        pill->setToolButtonStyle(Qt::ToolButtonTextOnly);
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

    if (m_gridScroll && m_gridScroll->widget()) {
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
        if (touchScroll) touchScroll->attachWidget(tile);
        if (highlightFirst && i == 0) {
            tile->setProperty("firstMatch", true);
            repolish(tile);
        }
        tile->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tile, &QToolButton::clicked, this, [this, entry] { activateApp(entry, false); });
        connect(tile, &QWidget::customContextMenuRequested, this, [this, tile, entry](const QPoint &pt) {
            showTileContextMenu(entry, tile->mapToGlobal(pt));
        });
        m_gridLayout->addWidget(tile);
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
