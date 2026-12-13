#pragma once

#include "appdock.h"
#include "applauncher_wave.h"
#include <QChar>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QWidget>

namespace AdaptiveUi { class AdaptiveFlowLayout; }
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QScrollArea;
class QTimer;
class QToolButton;
class QVBoxLayout;

// Touch-first near-orb App Launcher combining a compact category strip,
// top pinned mini-grid, high-density A-Z list, and a KeyDeck/Niagara-style
// Gaussian wave scrubber rail on the edge closest to the FloatingBall.
class AppLauncherPopover : public QWidget
{
    Q_OBJECT
public:
    explicit AppLauncherPopover(AppDockModel *dockModel, QWidget *parent = nullptr);
    ~AppLauncherPopover() override;

    void reveal(const QPoint &anchorGlobal, bool toggle = true);
    void setAutoDismissEnabled(bool enabled) { m_autoDismissEnabled = enabled; }
    int visibleAppCount() const { return m_filteredApps.size(); }
    QStringList visibleAppIds() const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class UxSecurityTest;
    friend class AdaptiveUiGuardTest;
    friend class PanelKeyboardTest;
    void positionNear(const QPoint &anchorGlobal);
    void setWaveRailSide(bool leftEdge);
    void reloadCatalog();
    void rebuildCategoryBar();
    void stepCategory(int delta);
    void applyFilter();
    void rebuildContent();
    void renderScrubBucket(QChar letter, const QList<DockAppEntry> &bucketApps,
                           int appIndex, bool locked, bool cancelled);
    void updateScrubSelectionInPlace(QChar letter, int count, int appIndex, bool locked, bool cancelled);
    void clearLetterFilter();
    void activateApp(DockAppEntry entry, bool forceNewWindow = false);
    void showTileContextMenu(const DockAppEntry &entry, const QPoint &globalPos);

    void loadLaunchCounts();
    void bumpLaunchCount(const QString &key);
    int launchCountFor(const DockAppEntry &entry) const;
    static QString categoryBucketFor(const DockAppEntry &entry);

    QPointer<AppDockModel> m_dockModel;
    bool m_autoDismissEnabled = true;
    bool m_menuOpen = false;
    QElapsedTimer m_openedTimer;
    void *m_outsideClickMonitor = nullptr;
    QTimer *m_liveRefreshTimer = nullptr;

    QLineEdit *m_searchEdit = nullptr;
    QToolButton *m_clearBtn = nullptr;
    AdaptiveUi::AdaptiveFlowLayout *m_catLayout = nullptr;
    QWidget *m_listHost = nullptr;
    QHBoxLayout *m_listRow = nullptr;
    QScrollArea *m_gridScroll = nullptr;
    QVBoxLayout *m_contentLayout = nullptr;
    AppLauncherWave::AlphabetWaveRail *m_waveRail = nullptr;
    QLabel *m_footerLbl = nullptr;

    QString m_activeCategory = QStringLiteral("all");
    QStringList m_visibleCategories;
    QList<DockAppEntry> m_allApps;
    QList<DockAppEntry> m_filteredApps;
    QHash<QString, int> m_launchCounts;

    // KeyDeck wave scrubber / quick-tap letter filter state
    bool m_scrubbing = false;
    QChar m_scrubLetter;
    QChar m_activeLetterFilter;
    QList<DockAppEntry> m_activeLetterApps;
    QPointer<QLabel> m_scrubHeaderMeta;
    QList<QPointer<QToolButton>> m_scrubRowWidgets;
};
