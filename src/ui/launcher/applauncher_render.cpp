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
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

void AppLauncherPopover::rebuildContent()
{
    struct RebuildGuard {
        bool &flag;
        explicit RebuildGuard(bool &f) : flag(f) { flag = true; }
        ~RebuildGuard() { flag = false; }
    } guard(m_rebuildingContent);

    const int prevScroll = (m_gridScroll && m_gridScroll->verticalScrollBar())
        ? m_gridScroll->verticalScrollBar()->value()
        : 0;

    QString focusedApp;
    if (auto *focus = QApplication::focusWidget(); focus && focus->window() == this)
        focusedApp = focus->property("launcherAppId").toString();

    m_sectionHeaders.clear();
    m_sectionOrder.clear();
    m_appWidgets.clear();
    m_scrubSelectedWidget = nullptr;
    AppLauncherChrome::clearLayout(m_contentLayout);

    const bool searching = m_searchEdit && !m_searchEdit->text().trimmed().isEmpty();
    const bool showPinnedSection = !searching && (m_activeCategory == QLatin1String("all")
                                                  || m_activeCategory == QLatin1String("top"));
    auto *touchScroll = TouchScrollController::install(m_gridScroll);

    auto wireTile = [&](QToolButton *tile, const DockAppEntry &entry, bool firstMatch) {
        tile->setProperty("launcherAppId", entry.id);
        if (!m_appWidgets.contains(entry.id)) {
            m_appWidgets.insert(entry.id, tile);
        }
        if (touchScroll) touchScroll->attachWidget(tile);
        if (firstMatch) {
            tile->setProperty("firstMatch", true);
            tile->update();
        }
        if (!searching && !m_scrubSelectedAppId.isEmpty() && entry.id == m_scrubSelectedAppId) {
            tile->setProperty("scrubSelected", true);
            tile->update();
            m_scrubSelectedWidget = tile;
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
            m_waveRail->setHighlightedLetter(QChar());
        } else {
            const auto bucketMode = showPinnedSection
                ? AppLauncherWave::BucketMode::SeparatePinnedSection
                : AppLauncherWave::BucketMode::AlphaOnly;
            m_waveRail->setBuckets(AppLauncherWave::buildBuckets(m_filteredApps, bucketMode));
            if (prevScroll <= 0 && m_scrubSelectedAppId.isEmpty()) {
                m_waveRail->setHighlightedLetter(QChar());
            }
        }
    }

    if (m_filteredApps.isEmpty()) {
        m_scrubSelectedAppId.clear();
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

    // Search results: flat high-density ranked list with first match highlighted
    if (searching) {
        m_scrubSelectedAppId.clear();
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
    QList<DockAppEntry> pinnedApps;
    QList<DockAppEntry> listApps;
    for (const DockAppEntry &e : m_filteredApps) {
        if (showPinnedSection && e.pinned) pinnedApps.append(e);
        else listApps.append(e);
    }

    if (!pinnedApps.isEmpty()) {
        auto *pinHdr = AppLauncherChrome::makeSectionHeader(
            QString(AppLauncherWave::kSectionPinned) + QLatin1Char(' ') + UiLanguage::text("置顶常用"),
            m_gridScroll->widget(), true);
        m_sectionHeaders.insert(AppLauncherWave::kSectionPinned, pinHdr);
        m_sectionOrder.append({AppLauncherWave::kSectionPinned, pinHdr});
        m_contentLayout->addWidget(pinHdr);

        auto *pinHost = new QWidget(m_gridScroll->widget());
        if (touchScroll) touchScroll->attachWidget(pinHost);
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
                    auto *secHdr = AppLauncherChrome::makeSectionHeader(
                        QString(sec), m_gridScroll->widget(), false);
                    if (!m_sectionHeaders.contains(sec)) {
                        m_sectionHeaders.insert(sec, secHdr);
                        m_sectionOrder.append({sec, secHdr});
                    }
                    m_contentLayout->addWidget(secHdr);
                }
            }
            auto *row = new AppLauncherPrivate::AppListRow(entry, m_gridScroll->widget());
            wireTile(row, entry, false);
            m_contentLayout->addWidget(row);
        }
    }

    if (!m_scrubSelectedWidget) {
        m_scrubSelectedAppId.clear();
    }

    m_contentLayout->addStretch(1);
    updateFooterNormal();

    if (prevScroll > 0 && m_gridScroll && m_gridScroll->widget()) {
        QApplication::sendPostedEvents(m_gridScroll, QEvent::LayoutRequest);
        QApplication::sendPostedEvents(m_gridScroll->widget(), QEvent::LayoutRequest);
        m_contentLayout->activate();
        setScrollBarValueProgrammatically(prevScroll);
    }
}

void AppLauncherPopover::setScrubSelectedApp(const QString &appId)
{
    if (m_scrubSelectedAppId == appId && m_scrubSelectedWidget
        && m_scrubSelectedWidget == m_appWidgets.value(appId)) {
        return;
    }
    if (m_scrubSelectedWidget) {
        m_scrubSelectedWidget->setProperty("scrubSelected", false);
        m_scrubSelectedWidget->update();
        m_scrubSelectedWidget = nullptr;
    }
    m_scrubSelectedAppId = appId;
    if (!appId.isEmpty()) {
        if (QToolButton *w = m_appWidgets.value(appId)) {
            w->setProperty("scrubSelected", true);
            w->update();
            m_scrubSelectedWidget = w;
        }
    }
}

void AppLauncherPopover::clearScrubSelection(bool clearRailHighlight)
{
    setScrubSelectedApp(QString());
    if (clearRailHighlight && m_waveRail) {
        m_waveRail->setHighlightedLetter(QChar());
    }
    updateFooterNormal();
}

void AppLauncherPopover::updateFooterNormal()
{
    if (!m_footerLbl) return;
    const bool searching = m_searchEdit && !m_searchEdit->text().trimmed().isEmpty();
    if (m_filteredApps.isEmpty()) {
        m_footerLbl->setText(PlatformCapabilities::emptySearchFooterHint());
    } else if (searching) {
        m_footerLbl->setText(UiLanguage::text("匹配 %1 个应用 · Enter 打开首项 · Shift+Enter 新建窗口")
                                 .arg(m_filteredApps.size()));
    } else {
        m_footerLbl->setText(UiLanguage::text("共 %1 个应用 · 沿屏边划动快选 · 点按打开")
                                 .arg(m_filteredApps.size()));
    }
}

void AppLauncherPopover::handleManualScroll(int value)
{
    if (m_scrollSpringTimer && m_scrollSpringTimer->isActive()) {
        m_scrollSpringTimer->stop();
    }
    if (!m_scrubSelectedAppId.isEmpty() && qAbs(value - m_landedScrollValue) >= 16) {
        clearScrubSelection(false);
    }
    syncWaveRailLetterToScroll(value);
}

void AppLauncherPopover::syncWaveRailLetterToScroll(int scrollValue)
{
    if (!m_waveRail || !m_waveRail->isVisible() || m_sectionOrder.isEmpty()
        || !m_gridScroll || !m_gridScroll->widget()) {
        return;
    }
    if (scrollValue <= 2 && m_scrubSelectedAppId.isEmpty()) {
        m_waveRail->setHighlightedLetter(QChar());
        return;
    }
    QWidget *content = m_gridScroll->widget();
    QChar current;
    for (const auto &entry : m_sectionOrder) {
        if (!entry.second) continue;
        const int headerY = entry.second->mapTo(content, QPoint(0, 0)).y();
        if (headerY <= scrollValue + 24) {
            current = entry.first;
        } else {
            break;
        }
    }
    if (current.isNull() && !m_sectionOrder.isEmpty()) {
        current = m_sectionOrder.first().first;
    }
    m_waveRail->setHighlightedLetter(current);
}
