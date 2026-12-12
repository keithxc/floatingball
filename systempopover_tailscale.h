#pragma once

#include "tailscale_logic.h"
#include <QWidget>
#include <functional>

class IosToggleSwitch;
class QLabel;
class QPushButton;
class QVBoxLayout;
namespace Tailscale { class Service; }

// Internal page implementation; the popover owns routing and the outer scroll area.
class TailscalePage final : public QWidget
{
public:
    explicit TailscalePage(QWidget *parent,
                          std::function<void(const Tailscale::Status &)> onStatus,
                          std::function<bool()> canRefresh);
    void refresh();
    void invalidate();
    void setRunnerForTest(Tailscale::Runner runner);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void query(bool preserveFocus);
    void select(const QString &target, std::optional<bool> allowLan);
    void render();
    void rebuildNodes();
    void updateActions();
    void rememberFocus();
    void restoreFocus();
    QString currentTarget() const;
    bool hasExit() const;

    Tailscale::Service *m_service;
    Tailscale::Status m_status;
    std::function<void(const Tailscale::Status &)> m_onStatus;
    std::function<bool()> m_canRefresh;
    QLabel *m_pill;
    QLabel *m_host;
    QLabel *m_ip;
    QLabel *m_tailnet;
    QLabel *m_exit;
    QLabel *m_message;
    QLabel *m_lanHint;
    QPushButton *m_direct;
    IosToggleSwitch *m_lan = nullptr;
    QVBoxLayout *m_nodes;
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
