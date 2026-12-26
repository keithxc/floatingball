#include "applauncher.h"
#include "adaptive_flow_layout.h"
#include "adaptive_ui.h"
#include "applauncher_chrome_p.h"
#include "desktopactions.h"
#include "floatingwindow.h"
#include "motionpreferences.h"
#include "panelbackdrop.h"
#include "panelkeyboard.h"
#include "systempopover_ui.h"
#include "touchscroll.h"
#include "uiicons.h"
#include "uikit_widgets.h"
#include "uilanguage.h"

#include <QApplication>
#include <QBoxLayout>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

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
    resize(444, 640);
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
    m_rootLayout->setContentsMargins(4, 10, 4, 8);
    m_rootLayout->setSpacing(6);

    // ---- Top Search & Drag Bar ----
    m_topBar = new AppLauncherChrome::LauncherDragBar(m_card);
    auto *topRow = new QHBoxLayout(m_topBar);
    topRow->setContentsMargins(8, 0, 8, 0);
    topRow->setSpacing(6);

    auto *searchWrap = new AppLauncherChrome::SmoothSearchBar(m_topBar);
    searchWrap->setObjectName(QStringLiteral("searchWrap"));
    auto *swRow = new QHBoxLayout(searchWrap);
    swRow->setContentsMargins(11, 2, 5, 2);
    swRow->setSpacing(7);

    auto *searchIco = new AppLauncherChrome::VectorIconGlyph(FloatingIcons::Search, QColor("#94a3b8"), 15, searchWrap);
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
        clearScrubSelection(true);
        setScrollBarValueProgrammatically(0);
        applyFilter();
    });
    swRow->addWidget(m_searchEdit, 1);

    auto *clearBtn = new UiKit::SmoothCircleButton(searchWrap);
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

    auto *closeBtn = new UiKit::SmoothCircleButton(m_topBar);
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
    m_catLayout->setContentsMargins(8, 0, 8, 0);
    m_catLayout->setSpacing(4);
    m_rootLayout->addWidget(m_catHost);

    // ---- Main Content Area: High-Density List + 4-Edge KeyDeck A-Z Wave Rail ----
    m_listHost = new QWidget(m_card);
    m_listHost->setObjectName(QStringLiteral("launcherListHost"));
    m_listLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_listHost);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(4);

    m_gridScroll = new AppLauncherChrome::LauncherListScrollArea(m_listHost);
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
        ts->onInteractionStart = [this]() {
            if (m_scrollSpringTimer && m_scrollSpringTimer->isActive()) {
                m_scrollSpringTimer->stop();
            }
        };
    }

    m_waveRail = new AppLauncherWave::AlphabetWaveRail(m_listHost);
    m_waveRail->setOverlayHost(m_listHost);
    m_waveRail->onScrubUpdate = [this](QChar letter, const QList<DockAppEntry> &bucketApps,
                                       int appIndex, bool locked, bool cancelled) {
        if (!m_scrubbing) {
            m_scrubbing = true;
            m_scrubCancelled = false;
            m_preScrubScrollValue = (m_gridScroll && m_gridScroll->verticalScrollBar())
                ? m_gridScroll->verticalScrollBar()->value()
                : 0;
            if (auto *ts = TouchScrollController::install(m_gridScroll)) {
                ts->stopMomentum();
            }
        }
        if (cancelled) {
            m_scrubCancelled = true;
            setScrubSelectedApp(QString());
            if (m_waveRail) m_waveRail->setHighlightedLetter(QChar());
            if (m_footerLbl) m_footerLbl->setText(UiLanguage::text("松手返回全部"));
            return;
        }
        const QString appId = (appIndex >= 0 && appIndex < bucketApps.size())
            ? bucketApps.at(appIndex).id
            : QString();
        const bool wasCancelled = m_scrubCancelled;
        const bool sectionChanged = wasCancelled || (m_scrubLetter != letter);
        const bool appChanged = sectionChanged || (m_scrubSelectedAppId != appId);
        m_scrubCancelled = false;
        m_scrubLetter = letter;
        if (appChanged) {
            setScrubSelectedApp(appId);
            if (m_waveRail) m_waveRail->setHighlightedLetter(letter);
            scrollToSectionAndApp(letter, appId, sectionChanged || appIndex == 0);
        }
        if (m_footerLbl) {
            const int count = int(bucketApps.size());
            const int displayIdx = qBound(1, appIndex + 1, qMax(1, count));
            m_footerLbl->setText(locked
                ? UiLanguage::text("已锁定 %1 · %2/%3 · 松手定位")
                      .arg(QString(letter)).arg(displayIdx).arg(count)
                : UiLanguage::text("%1 · %2/%3 · 松手定位 · 内拉精挑")
                      .arg(QString(letter)).arg(displayIdx).arg(count));
        }
    };
    m_waveRail->onScrubSelect = [this](QChar letter, const QList<DockAppEntry> &bucketApps, int appIndex) {
        const bool sectionChanged = m_scrubCancelled || (m_scrubLetter != letter);
        m_scrubbing = false;
        m_scrubCancelled = false;
        m_scrubLetter = QChar();
        const QString appId = (appIndex >= 0 && appIndex < bucketApps.size())
            ? bucketApps.at(appIndex).id
            : QString();
        setScrubSelectedApp(appId);
        if (m_waveRail) m_waveRail->setHighlightedLetter(letter);
        scrollToSectionAndApp(letter, appId, sectionChanged || appIndex == 0);
        m_landedScrollValue = currentTargetScrollValue();
        if (m_footerLbl) {
            m_footerLbl->setText(UiLanguage::text("已定位 %1（%2 个）· 点按应用打开 · 划动切换")
                                     .arg(QString(letter))
                                     .arg(bucketApps.size()));
        }
    };
    m_waveRail->onScrubQuickTap = [this](QChar letter, const QList<DockAppEntry> &bucketApps) {
        m_scrubbing = false;
        m_scrubCancelled = false;
        m_scrubLetter = QChar();
        const QString appId = bucketApps.isEmpty() ? QString() : bucketApps.first().id;
        setScrubSelectedApp(appId);
        if (m_waveRail) m_waveRail->setHighlightedLetter(letter);
        scrollToSectionAndApp(letter, appId, true);
        m_landedScrollValue = currentTargetScrollValue();
        if (m_footerLbl) {
            m_footerLbl->setText(UiLanguage::text("已定位 %1（%2 个）· 点按应用打开 · 划动切换")
                                     .arg(QString(letter))
                                     .arg(bucketApps.size()));
        }
    };
    m_waveRail->onScrubCancel = [this]() {
        const bool wasScrubbing = m_scrubbing;
        m_scrubbing = false;
        m_scrubCancelled = false;
        m_scrubLetter = QChar();
        clearScrubSelection(true);
        if (wasScrubbing) {
            scrollToValueSmooth(m_preScrubScrollValue);
        }
    };

    m_listLayout->addWidget(m_gridScroll, 1);
    m_listLayout->addWidget(m_waveRail, 0);
    m_rootLayout->addWidget(m_listHost, 1);

    // ---- Subtle Footer Hint ----
    m_footerLbl = new QLabel(m_card);
    m_footerLbl->setObjectName(QStringLiteral("footInfo"));
    m_footerLbl->setContentsMargins(8, 0, 8, 0);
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
        QScrollBar *sb = m_gridScroll->verticalScrollBar();
        connect(sb, &QScrollBar::sliderPressed, this, [this] {
            if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        });
        connect(sb, &QScrollBar::actionTriggered, this, [this] {
            if (m_scrollSpringTimer) m_scrollSpringTimer->stop();
        });
        connect(sb, &QScrollBar::valueChanged, this, [this](int value) {
            if (m_programmaticScroll || m_rebuildingContent || m_scrubbing) return;
            handleManualScroll(value);
        });
    }
    connect(MotionPreferences::instance(), &MotionPreferences::changed, this, [this] {
        if (MotionPreferences::reduced()) stopMotionSprings();
    });

    FloatingWindow::prepare(this, true);
    PanelKeyboard::install(this, [this] {
        if (!m_searchEdit->text().isEmpty()) m_searchEdit->clear();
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
    if (m_liveRefreshTimer) m_liveRefreshTimer->stop();
    if (m_waveRail) m_waveRail->cancelActiveScrub();
    stopMotionSprings();
    m_edgeForwarding = false;
    m_scrubbing = false;
    m_scrubCancelled = false;
    m_scrubLetter = QChar();
    clearScrubSelection(true);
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
    clearScrubSelection(true);
    setScrollBarValueProgrammatically(0);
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
    AppLauncherChrome::clearLayout(m_catLayout);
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
        auto *pill = new AppLauncherChrome::SmoothCategoryPill(cd.icon, this);
        pill->setText(UiLanguage::text(cd.label));
        SystemPopoverUi::applyFontScale(pill, 0.84, QFont::DemiBold);
        pill->setMinimumHeight(qMax(24, AdaptiveUi::minControlHeight(pill->font(), 6)));
        pill->setAccessibleName(pill->text());
        AdaptiveUi::fitButton(pill);
        pill->setProperty("active", key == m_activeCategory);
        pill->setCursor(Qt::PointingHandCursor);
        connect(pill, &QToolButton::clicked, this, [this, key] {
            if (m_activeCategory == key) return;
            m_activeCategory = key;
            clearScrubSelection(true);
            setScrollBarValueProgrammatically(0);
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
    clearScrubSelection(true);
    setScrollBarValueProgrammatically(0);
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
