#include "applauncher.h"
#include "adaptive_ui.h"
#include "applauncher_chrome_p.h"
#include "applauncher_tile_p.h"
#include "platform_capabilities.h"
#include "systempopover_ui.h"
#include "touchscroll.h"
#include "uiicons.h"
#include "uilanguage.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>

void AppLauncherPopover::rebuildContent()
{
    QString focusedApp;
    if (auto *focus = QApplication::focusWidget(); focus && focus->window() == this)
        focusedApp = focus->property("launcherAppId").toString();

    m_scrubRowWidgets.clear();
    m_scrubHeaderMeta = nullptr;
    AppLauncherChrome::clearLayout(m_contentLayout);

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
        m_footerLbl->setText(PlatformCapabilities::emptySearchFooterHint());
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
        hl->addWidget(AppLauncherChrome::makeSectionHeader(title, hdrRow, true), 1);

        auto *backAll = new AppLauncherChrome::SmoothCategoryPill(FloatingIcons::Close, hdrRow);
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
        m_contentLayout->addWidget(AppLauncherChrome::makeSectionHeader(
            QString(AppLauncherWave::kSectionPinned) + QLatin1Char(' ') + UiLanguage::text("置顶常用"),
            m_gridScroll->widget(), true));
        auto *pinHost = new QWidget(m_gridScroll->widget());
        auto *pinGrid = new AppLauncherChrome::UniformMiniGridLayout(pinHost, 5);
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
            m_contentLayout->addWidget(AppLauncherChrome::makeSectionHeader(
                UiLanguage::text("全部应用"), m_gridScroll->widget(), false));
        }
        QChar lastLetter;
        for (const DockAppEntry &entry : listApps) {
            if (showAlphaHeaders) {
                const QChar sec = AppLauncherWave::sectionCharFor(entry.name);
                if (sec != lastLetter) {
                    lastLetter = sec;
                    m_contentLayout->addWidget(AppLauncherChrome::makeSectionHeader(
                        QString(sec), m_gridScroll->widget(), false));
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
    AppLauncherChrome::clearLayout(m_contentLayout);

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
