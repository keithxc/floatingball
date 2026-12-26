#pragma once

#include <QByteArray>
#include <QString>

// CLI names and IPC tokens are a closed, case-sensitive protocol.
namespace KeyboardPanelCommand {
enum class Panel { None, Deck, Clipboard, ControlCenter, Launcher, Settings };
struct Entry {
    Panel panel;
    const char *name;
    const char *token;
};
inline constexpr Entry entries[] = {
    {Panel::Deck, "deck", "keyboard-panel-deck"},
    {Panel::Clipboard, "clipboard", "keyboard-panel-clipboard"},
    {Panel::ControlCenter, "control-center", "keyboard-panel-control-center"},
    {Panel::Launcher, "launcher", "keyboard-panel-launcher"},
    {Panel::Settings, "settings", "keyboard-panel-settings"},
};
inline QByteArray commandForName(const QString &name)
{
    for (const auto &entry : entries)
        if (name == QLatin1String(entry.name)) return QByteArray(entry.token);
    return {};
}
inline Panel panelForCommand(const QByteArray &command)
{
    for (const auto &entry : entries)
        if (command == entry.token) return entry.panel;
    return Panel::None;
}
} // namespace KeyboardPanelCommand
