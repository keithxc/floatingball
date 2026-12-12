#pragma once

#include "appdock.h"
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QWidget>

namespace AdaptiveUi { class AdaptiveFlowLayout; }
class QLabel;
class QLineEdit;
class QScrollArea;
class QTimer;
class QToolButton;

// macOS Tahoe-style centered floating App Launcher popover.
// Reads the live XDG .desktop catalog & KWin running window state directly
// from AppDockModel (zero duplicated database), offers instant keyboard search,
// category filter pills, wrapping touch icon grid with running indicator dots,
// launch-frequency ranking, and click-outside / Esc auto-dismiss on Wayland.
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
    void positionCenteredOnScreen(const QPoint &anchorGlobal);
    void reloadCatalog();
    void rebuildCategoryBar();
    void stepCategory(int delta);
    void applyFilter();
    void rebuildGrid();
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
    QScrollArea *m_gridScroll = nullptr;
    AdaptiveUi::AdaptiveFlowLayout *m_gridLayout = nullptr;
    QLabel *m_footerLbl = nullptr;

    QString m_activeCategory = QStringLiteral("all");
    QStringList m_visibleCategories;
    QList<DockAppEntry> m_allApps;
    QList<DockAppEntry> m_filteredApps;
    QHash<QString, int> m_launchCounts;
};
