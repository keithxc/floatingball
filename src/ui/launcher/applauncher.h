#pragma once

#include "appdock.h"
#include "applauncher_wave.h"
#include <QChar>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPair>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QWidget>
#include <optional>

namespace AdaptiveUi { class AdaptiveFlowLayout; }
class QBoxLayout;
class QLabel;
class QLineEdit;
class QMouseEvent;
class QScrollArea;
class QTimer;
class QToolButton;
class QVBoxLayout;

// Four-edge touch-first App Launcher that docks flush to the FloatingBall's screen edge
// (Left, Right, Top, or Bottom), aligning a KeyDeck-style Gaussian wave scrubber rail
// right along the screen bezel so the user can slide along the edge to pick and tap once to open.
class AppLauncherPopover : public QWidget
{
    Q_OBJECT
public:
    explicit AppLauncherPopover(AppDockModel *dockModel, QWidget *parent = nullptr);
    ~AppLauncherPopover() override;

    void reveal(const QPoint &anchorGlobal, bool toggle = true,
                std::optional<AppLauncherWave::RailEdge> preferredEdge = std::nullopt);
    void setAutoDismissEnabled(bool enabled) { m_autoDismissEnabled = enabled; }
    AppLauncherWave::RailEdge dockEdge() const { return m_dockEdge; }
    int visibleAppCount() const { return m_filteredApps.size(); }
    QStringList visibleAppIds() const;

signals:
    void dismissed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class UxSecurityTest;
    friend class AdaptiveUiGuardTest;
    friend class PanelKeyboardTest;
    friend struct LauncherScrubContractTest;
    void positionNear(const QPoint &anchorGlobal, std::optional<AppLauncherWave::RailEdge> preferredEdge);
    void applyDockEdge(AppLauncherWave::RailEdge dockEdge, AppLauncherWave::RailEdge railSide);
    bool isInDockedBezelZone(const QPointF &windowPos) const;
    bool tryForwardBezelEvent(QWidget *source, QMouseEvent *event);
    void reloadCatalog();
    void rebuildCategoryBar();
    void stepCategory(int delta);
    void applyFilter();
    void rebuildContent();
    void setScrubSelectedApp(const QString &appId);
    void clearScrubSelection(bool clearRailHighlight = true);
    void updateFooterNormal();
    void handleManualScroll(int value);
    void syncWaveRailLetterToScroll(int scrollValue);
    void startOpenSpring();
    void stepOpenSpring();
    void applyOpenSpringOffset();
    QPointF currentOpenSlideOffset() const;
    void scrollToSectionAndApp(QChar letter, const QString &appId,
                               bool preferSectionTop, bool animate = true);
    void scrollToValueSmooth(int desired, bool animate = true);
    void setScrollBarValueProgrammatically(int value);
    int currentTargetScrollValue() const;
    void stepScrollSpring();
    void stopMotionSprings();
    void activateApp(DockAppEntry entry, bool forceNewWindow = false);
    void showTileContextMenu(const DockAppEntry &entry, const QPoint &globalPos);

    void loadLaunchCounts();
    void bumpLaunchCount(const QString &key);
    int launchCountFor(const DockAppEntry &entry) const;
    static QString categoryBucketFor(const DockAppEntry &entry);

    QPointer<AppDockModel> m_dockModel;
    bool m_autoDismissEnabled = true;
    bool m_menuOpen = false;
    bool m_edgeForwarding = false;
    AppLauncherWave::RailEdge m_dockEdge = AppLauncherWave::RailEdge::Right;
    AppLauncherWave::RailEdge m_railSide = AppLauncherWave::RailEdge::Right;
    QElapsedTimer m_openedTimer;
    void *m_outsideClickMonitor = nullptr;
    QTimer *m_liveRefreshTimer = nullptr;

    QWidget *m_card = nullptr;
    QScrollArea *m_contentScroll = nullptr;
    QVBoxLayout *m_rootLayout = nullptr;
    QWidget *m_topBar = nullptr;
    QWidget *m_catHost = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QToolButton *m_clearBtn = nullptr;
    AdaptiveUi::AdaptiveFlowLayout *m_catLayout = nullptr;
    QWidget *m_listHost = nullptr;
    QBoxLayout *m_listLayout = nullptr;
    QScrollArea *m_gridScroll = nullptr;
    QVBoxLayout *m_contentLayout = nullptr;
    AppLauncherWave::AlphabetWaveRail *m_waveRail = nullptr;
    QLabel *m_footerLbl = nullptr;

    QString m_activeCategory = QStringLiteral("all");
    QStringList m_visibleCategories;
    QList<DockAppEntry> m_allApps;
    QList<DockAppEntry> m_filteredApps;
    QHash<QString, int> m_launchCounts;

    // Full-list section anchors & KeyDeck wave scrubber selection state
    QHash<QChar, QPointer<QWidget>> m_sectionHeaders;
    QList<QPair<QChar, QPointer<QWidget>>> m_sectionOrder;
    QHash<QString, QPointer<QToolButton>> m_appWidgets;
    QPointer<QToolButton> m_scrubSelectedWidget;
    QString m_scrubSelectedAppId;
    QChar m_scrubLetter;
    bool m_scrubbing = false;
    bool m_scrubCancelled = false;
    bool m_programmaticScroll = false;
    bool m_rebuildingContent = false;
    int m_preScrubScrollValue = 0;
    int m_landedScrollValue = 0;

    // Silky damped-spring motion state (edge drawer pop-out & smooth list auto-scroll)
    AppLauncherWave::Spring1D m_openSpring{1.0, 0.0, 1.0, 440.0, 24.5};
    QTimer *m_openSpringTimer = nullptr;
    QElapsedTimer m_openClock;
    AppLauncherWave::Spring1D m_scrollSpring{0.0, 0.0, 0.0, 380.0, 36.0};
    QTimer *m_scrollSpringTimer = nullptr;
    QElapsedTimer m_scrollClock;
};
