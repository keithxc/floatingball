#pragma once

#include "tailscale_logic.h"
#include <QWidget>
#include <functional>

class IosToggleSwitch;
class QLabel;
class QPushButton;
class QToolButton;
class QVBoxLayout;
namespace Tailscale { class Service; }

namespace TailscaleUi {
QString stateText(Tailscale::State state);
QString targetFor(const Tailscale::Node &node);
bool isNodeSelected(const Tailscale::Status &status, const Tailscale::Node &node);
QString exitName(const Tailscale::Status &status);
QLabel *makeLabel(QWidget *parent, const QString &text, const char *name = "rowSub");
} // namespace TailscaleUi

// Internal page implementation; the popover owns routing and the outer scroll area.
class TailscalePage final : public QWidget
{
public:
    explicit TailscalePage(QWidget *parent,
                           std::function<void(const Tailscale::Status &)> onStatus,
                           std::function<bool()> canRefresh,
                           std::function<void(const QString &, bool)> onFeedback = {});
    void refresh();
    void invalidate();
    void setRunnerForTest(Tailscale::Runner runner);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class ViewTab { Exits = 0, Peers = 1 };

    void query(bool preserveFocus);
    void runMutation(const QString &progressText,
                     const QString &successText,
                     const std::function<void(std::function<void(bool, QString)>)> &start);
    void select(const QString &target, std::optional<bool> allowLan,
                bool disableAdvertise = false, const QString &label = {});
    void setActiveTab(ViewTab tab);
    void render();
    void rebuildNodes();
    void rebuildPeers();
    void updateQuickToggles();
    void updateActions();
    void rememberFocus();
    void restoreFocus();
    QString currentTarget() const;
    bool hasExit() const;

    Tailscale::Service *m_service;
    Tailscale::Status m_status;
    std::function<void(const Tailscale::Status &)> m_onStatus;
    std::function<bool()> m_canRefresh;
    std::function<void(const QString &, bool)> m_onFeedback;
    ViewTab m_activeTab = ViewTab::Exits;
    QLabel *m_pill = nullptr;
    IosToggleSwitch *m_powerToggle = nullptr;
    QLabel *m_host = nullptr;
    QLabel *m_ip = nullptr;
    QLabel *m_tailnet = nullptr;
    QLabel *m_exit = nullptr;
    QLabel *m_message = nullptr;
    QWidget *m_quickBar = nullptr;
    QToolButton *m_advExitBtn = nullptr;
    QToolButton *m_acceptRoutesBtn = nullptr;
    QToolButton *m_shieldsUpBtn = nullptr;
    QWidget *m_tabsHost = nullptr;
    QToolButton *m_exitTabBtn = nullptr;
    QToolButton *m_peersTabBtn = nullptr;
    QWidget *m_exitsView = nullptr;
    QWidget *m_peersView = nullptr;
    QLabel *m_lanHint = nullptr;
    QLabel *m_lanTitle = nullptr;
    QPushButton *m_direct = nullptr;
    QLabel *m_directTitle = nullptr;
    IosToggleSwitch *m_lan = nullptr;
    QVBoxLayout *m_nodes = nullptr;
    QLabel *m_peersSummary = nullptr;
    QVBoxLayout *m_peersLayout = nullptr;
    quint64 m_generation = 0;
    quint64 m_operation = 0;
    bool m_loaded = false;
    bool m_querying = false;
    bool m_mutating = false;
    bool m_internalFocus = false;
    bool m_focusMoved = false;
    QString m_focusKey;
    QString m_actionError;
};
