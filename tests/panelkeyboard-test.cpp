// Isolated offscreen keyboard behavior. No system actions, launches, clipboard
// writes, volume changes, backend queries, or wall-clock sleeps.
#include "panelkeyboard.h"
#include "applauncher.h"
#include "applauncher_tile_p.h"
#include "clipboardbubble.h"
#include "quickdeck.h"
#include "systempopover.h"
#include "systemstatus.h"
#include "systempopover_widgets.h"
#include "uilanguage.h"
#include <QAccessible>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QNetworkReply>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <cstdio>

namespace {
int failures = 0;
void check(bool result, const char *message)
{
    if (!result) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}
void drain()
{
    for (int i = 0; i < 6; ++i) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QApplication::processEvents();
    }
}
void key(QWidget *w, int value, QString text = {}, Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    QPointer<QWidget> live(w);
    if (!live) { check(false, "key event has a live recipient"); return; }
    QKeyEvent press(QEvent::KeyPress, value, mods, text);
    QApplication::sendEvent(live, &press);
    QKeyEvent release(QEvent::KeyRelease, value, mods, text);
    if (live) QApplication::sendEvent(live, &release);
    drain();
}
void focusedKey(QWidget *panel, int value, QString text = {}, Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    auto *recipient = QApplication::focusWidget();
    check(recipient && recipient->window() == panel, "actual keyboard recipient belongs to panel");
    key(recipient ? recipient : panel, value, text, mods);
}
class EventHook final : public QObject {
public:
    std::function<void(QObject *, QEvent *)> callback;
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QPointer<QObject> live(watched);
        if (callback) callback(watched, event);
        return live.isNull();
    }
};
void noBackends(QWidget *panel)
{
    check(panel->findChildren<QProcess *>().isEmpty(), "no external processes");
    check(panel->findChildren<QNetworkReply *>().isEmpty(), "no network requests");
}
}

class PanelKeyboardTest {
public:
    void generic()
    {
        QWidget previousWindow;
        QLineEdit previousFocus(&previousWindow);
        previousWindow.show();
        QWidget panel;
        panel.setWindowTitle(UiLanguage::text("悬浮球设置"));
        auto *layout = new QVBoxLayout(&panel);
        auto *label = new QLabel(UiLanguage::text("名称"), &panel);
        auto *edit = new QLineEdit(&panel);
        label->setBuddy(edit);
        auto *multiline = new QPlainTextEdit(&panel);
        multiline->setAccessibleName(UiLanguage::text("速记"));
        auto *button = new QToolButton(&panel);
        button->setText(UiLanguage::text("保存"));
        auto *hidden = new QPushButton(UiLanguage::text("删除"), &panel);
        auto *disabled = new QPushButton(UiLanguage::text("清空"), &panel);
        disabled->setEnabled(false);
        for (auto *w : QList<QWidget *>{label, edit, multiline, button, hidden, disabled}) layout->addWidget(w);
        hidden->hide();
        int clicks = 0, returns = 0, dismisses = 0;
        QObject::connect(button, &QToolButton::clicked, &panel, [&] { ++clicks; });
        QObject::connect(edit, &QLineEdit::returnPressed, &panel, [&] { ++returns; });
        PanelKeyboard::install(&panel, [&] { ++dismisses; panel.hide(); });
        for (int invocation = 0; invocation < 3; ++invocation) {
            previousWindow.activateWindow();
            previousFocus.setFocus();
            drain();
            check(QApplication::focusWidget() == &previousFocus, "another window owns focus before reopen");
            PanelKeyboard::install(&panel); // Must be idempotent.
            PanelKeyboard::begin(&panel, edit);
            drain();
            check(QApplication::focusWidget() == edit, "explicit initial focus wins on every opening");
            check(panel.findChildren<QObject *>("panelKeyboardController").size() == 1, "single filter/controller");
            const auto order = PanelKeyboard::focusOrder(&panel);
            check(order == QList<QWidget *>({edit, multiline, button}), "layout-order traversal skips hidden/disabled controls");
            check(edit->accessibleName() == label->text(), "buddy supplies actual name");
            focusedKey(&panel, Qt::Key_Space, " ");
            check(edit->text() == QString(invocation+1, ' '), "Space remains editor text");
            focusedKey(&panel, Qt::Key_Return, "\r");
            check(returns == invocation+1 && clicks == invocation*2, "Enter retains editor semantics");
            focusedKey(&panel, Qt::Key_Tab);
            check(QApplication::focusWidget() == multiline, "Tab reaches multiline editor");
            const QString before = multiline->toPlainText();
            focusedKey(&panel, Qt::Key_Return, "\r");
            check(multiline->toPlainText() == before + '\n', "multiline Enter inserts newline");
            focusedKey(&panel, Qt::Key_Tab);
            check(QApplication::focusWidget() == button, "Tab leaves editor for action");
            focusedKey(&panel, Qt::Key_Return, "\r");
            focusedKey(&panel, Qt::Key_Space, " ");
            check(clicks == (invocation+1)*2, "Enter/Space activate exactly once");
            focusedKey(&panel, Qt::Key_Tab);
            check(QApplication::focusWidget() == edit, "forward wrap");
            focusedKey(&panel, Qt::Key_Backtab, {}, Qt::ShiftModifier);
            check(QApplication::focusWidget() == button, "reverse wrap");
            focusedKey(&panel, Qt::Key_Escape);
            check(!panel.isVisible() && dismisses == invocation+1, "Escape from child dismisses once");
        }
        noBackends(&panel);
    }
    void lifecycle()
    {
        QWidget previousWindow;
        QLineEdit previousFocus(&previousWindow);
        previousWindow.show();
        // Cover each original policy, including ordinary accepting panels.
        for (int policy = 0; policy < 4; ++policy) {
            QWidget panel;
            panel.setWindowFlag(Qt::WindowDoesNotAcceptFocus, policy & 1);
            panel.setAttribute(Qt::WA_ShowWithoutActivating, policy & 2);
            auto *layout = new QVBoxLayout(&panel);
            auto *first = new QPushButton("First", &panel);
            auto *initial = new QLineEdit(&panel);
            auto *foreground = new QPushButton("Foreground action", &panel);
            foreground->setProperty("panelRequiresForeground", true);
            const QString originalDescription = QStringLiteral("Original foreground description");
            foreground->setAccessibleDescription(originalDescription);
            auto *disabled = new QPushButton("Already disabled", &panel);
            disabled->setProperty("panelRequiresForeground", true);
            disabled->setEnabled(false);
            for (auto *w : QList<QWidget *>{first, initial, foreground, disabled}) layout->addWidget(w);
            PanelKeyboard::install(&panel);
            int hides = 0, shows = 0;
            EventHook hook;
            hook.callback = [&](QObject *watched, QEvent *event) {
                if (watched == &panel) {
                    if (event->type() == QEvent::Hide) ++hides;
                    if (event->type() == QEvent::Show) ++shows;
                }
                if (watched == foreground && event->type() == QEvent::EnabledChange && foreground->isEnabled())
                    check(foreground->accessibleDescription() == originalDescription, "enable observers see restored description");
            };
            panel.installEventFilter(&hook);
            foreground->installEventFilter(&hook);
            panel.show(); drain();
            panel.hide();
            const int hiddenCount = hides, shownCount = shows;
            drain();
            check(hides == hiddenCount && shows == shownCount, "ordinary hide has no reentrant hide/show side effects");
            check(!panel.property("panelAppearanceFilterInstalled").toBool(), "ordinary hide never prepares a native keyboard surface");
            check(panel.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus) == bool(policy & 1) &&
                  panel.testAttribute(Qt::WA_ShowWithoutActivating) == bool(policy & 2), "ordinary hide preserves exact original policy");
            for (int invocation = 0; invocation < 3; ++invocation) {
                previousWindow.activateWindow(); previousFocus.setFocus(); drain();
                if (policy) {
                    panel.show(); drain();
                    check(!PanelKeyboard::active(&panel), "ordinary touch opening keeps keyboard mode disabled");
                    // Offscreen QPA does not implement the desktop window manager's
                    // non-activation policy. Model the foreground before handoff.
                    previousWindow.activateWindow(); previousFocus.setFocus(); drain();
                }
                PanelKeyboard::begin(&panel, initial);
                drain();
                check(QApplication::focusWidget() == initial, "requested control wins after native panel reopening");
                check(!foreground->isEnabled() && !disabled->isEnabled(), "foreground control is suspended without enabling disabled control");
                PanelKeyboard::begin(&panel, first);
                PanelKeyboard::begin(&panel, initial);
                drain();
                check(QApplication::focusWidget() == initial, "latest explicit request wins queued focus race");
                panel.hide();
                check(foreground->isEnabled() && foreground->accessibleDescription() == originalDescription,
                      "repeated begin preserves original suspended description");
                const int hidden = hides, shown = shows;
                drain();
                check(hides == hidden && shows == shown, "native restoration never reenters hidden panel lifecycle");
                check(!disabled->isEnabled(), "originally disabled control stays disabled");
                check(panel.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus) == bool(policy & 1) &&
                      panel.testAttribute(Qt::WA_ShowWithoutActivating) == bool(policy & 2), "keyboard hide restores exact original policy");
            }
            PanelKeyboard::begin(&panel, first);
            panel.hide(); // Reopen before queued native cleanup gets a turn.
            previousWindow.activateWindow();
            PanelKeyboard::begin(&panel, initial);
            drain();
            check(panel.focusWidget() == initial && panel.isVisible() && PanelKeyboard::active(&panel),
                  "immediate reopen preserves requested focus and cancels stale cleanup");
            panel.hide(); drain();
            check(panel.findChildren<QObject *>("panelKeyboardController").size() == 1, "native remapping never duplicates controller/filter");
            noBackends(&panel);
        }
    }
    void proxiesAndDefaultSave()
    {
        QWidget previousWindow;
        previousWindow.show();
        QDialog panel;
        auto *layout = new QVBoxLayout(&panel);
        auto *wrapper = new QWidget(&panel);
        wrapper->setProperty("panelKeyboardControl", true);
        wrapper->setFocusPolicy(Qt::StrongFocus);
        auto *wrapperLayout = new QVBoxLayout(wrapper);
        auto *edit = new QLineEdit(wrapper);
        wrapperLayout->addWidget(edit);
        wrapper->setFocusProxy(edit);
        auto *save = new QPushButton("Save", &panel);
        save->setDefault(true);
        layout->addWidget(wrapper); layout->addWidget(save);
        int wrapperActivations = 0, returns = 0, saves = 0;
        PanelKeyboard::setActivation(wrapper, [&] { ++wrapperActivations; });
        QObject::connect(edit, &QLineEdit::returnPressed, &panel, [&] { ++returns; });
        QObject::connect(save, &QPushButton::clicked, &panel, [&] { ++saves; panel.accept(); });
        for (int invocation = 0; invocation < 2; ++invocation) {
            previousWindow.activateWindow(); drain();
            edit->deselect(); edit->setCursorPosition(edit->text().size());
            PanelKeyboard::begin(&panel, wrapper); drain();
            check(QApplication::focusWidget() == edit, "focus proxy receives actual initial focus");
            check(PanelKeyboard::focusOrder(&panel) == QList<QWidget *>({wrapper, save}), "focus proxy appears once in logical order");
            focusedKey(&panel, Qt::Key_Tab);
            check(QApplication::focusWidget() == save, "Tab starts at actual proxy recipient");
            focusedKey(&panel, Qt::Key_Backtab, {}, Qt::ShiftModifier);
            check(QApplication::focusWidget() == edit, "Backtab returns through proxy");
            edit->clearFocus();
            check(QApplication::focusWidget() == nullptr, "proxy fallback fixture has no global focus");
            key(edit, Qt::Key_Tab);
            check(QApplication::focusWidget() == save, "Tab uses event target when global focus is absent");
            focusedKey(&panel, Qt::Key_Backtab, {}, Qt::ShiftModifier);
            focusedKey(&panel, Qt::Key_Space, " ");
            check(!edit->text().isEmpty() && edit->text().trimmed().isEmpty(), "proxy editor retains text input");
            focusedKey(&panel, invocation ? Qt::Key_Enter : Qt::Key_Return, "\r");
            check(returns == invocation + 1 && saves == invocation + 1 && wrapperActivations == 0 &&
                  panel.result() == QDialog::Accepted && !panel.isVisible(), "forwarded editor Enter retains default Save semantics");
        }
    }
    void callbackLifetime()
    {
        QWidget panel;
        auto *layout = new QVBoxLayout(&panel);
        auto *first = new QPushButton("First", &panel);
        QPointer<QPushButton> doomed = new QPushButton("Deleted on focus", &panel);
        auto *last = new QPushButton("Last", &panel);
        layout->addWidget(first); layout->addWidget(doomed); layout->addWidget(last);
        PanelKeyboard::begin(&panel, first); drain();
        EventHook hook;
        hook.callback = [&](QObject *watched, QEvent *event) {
            if (event->type() == QEvent::FocusIn) watched->deleteLater();
        };
        doomed->installEventFilter(&hook);
        focusedKey(&panel, Qt::Key_Tab);
        check(!doomed && panel.isVisible(), "deferred FocusIn deletion leaves no stale scroll/focus target");
        PanelKeyboard::begin(&panel, last); drain();
        check(QApplication::focusWidget() == last, "navigation recovers after focused control deletion");
        panel.hide();

        QPointer<QWidget> closing = new QWidget;
        auto *closingLayout = new QVBoxLayout(closing);
        auto *entry = new QPushButton("Delete panel on focus", closing);
        closingLayout->addWidget(entry);
        EventHook closeHook;
        closeHook.callback = [&](QObject *, QEvent *event) {
            if (event->type() == QEvent::FocusIn && closing) closing->deleteLater();
        };
        entry->installEventFilter(&closeHook);
        PanelKeyboard::begin(closing, entry); drain();
        check(!closing, "begin survives deferred deletion of the whole panel");
    }
    void customControls()
    {
        QWidget panel;
        auto *layout = new QVBoxLayout(&panel);
        auto *toggle = new IosToggleSwitch(&panel);
        toggle->setAccessibleName(UiLanguage::text("蓝牙"));
        auto *slider = new CapsuleSlider(FloatingIcons::Volume, Qt::blue, Qt::white, &panel);
        slider->setAccessibleName(UiLanguage::text("音量"));
        slider->setRange(10, 20);
        slider->setValue(15);
        layout->addWidget(toggle); layout->addWidget(slider);
        int toggles = 0, changes = 0, presses = 0;
        // Only local callbacks; production hardware setters are never connected.
        toggle->onToggled = [&] { ++toggles; toggle->setChecked(!toggle->isChecked()); };
        slider->onValueChanged = [&](int) { ++changes; };
        slider->onIconTapped = [&] { ++presses; };
        PanelKeyboard::begin(&panel, toggle); drain();
        key(toggle, Qt::Key_Space, " "); key(toggle, Qt::Key_Return, "\r");
        check(toggles == 2 && !toggle->isChecked(), "custom switch actual activation");
        auto *switchInterface = QAccessible::queryAccessibleInterface(toggle);
        check(switchInterface && switchInterface->role() == QAccessible::CheckBox && switchInterface->actionInterface(),
              "custom switch accessible action/state");
        if (switchInterface && switchInterface->actionInterface())
            switchInterface->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
        check(toggle->isChecked() && toggles == 3, "assistive toggle invokes same callback");
        key(toggle, Qt::Key_Tab);
        check(QApplication::focusWidget() == slider, "custom slider is reachable");
        key(slider, Qt::Key_Up); check(slider->value() == 16, "slider arrow");
        key(slider, Qt::Key_End); check(slider->value() == 20, "slider End");
        key(slider, Qt::Key_PageDown); check(slider->value() == 10, "slider PageDown clamps to minimum");
        key(slider, Qt::Key_Space, " "); key(slider, Qt::Key_Return, "\r");
        check(presses == 2, "slider icon keyboard activation");
        auto *iface = QAccessible::queryAccessibleInterface(slider);
        check(iface && iface->role() == QAccessible::Slider && iface->valueInterface(), "real slider value interface");
        if (iface && iface->valueInterface()) iface->valueInterface()->setCurrentValue(18);
        check(slider->value() == 18 && changes == 4, "assistive value change invokes callback");
        slider->setEnabled(false);
        if (iface && iface->valueInterface()) iface->valueInterface()->setCurrentValue(11);
        check(slider->value() == 18 && changes == 4, "disabled accessible slider cannot change");
        panel.hide();
    }
    void deck()
    {
        QWidget foreground;
        foreground.show();
        QuickDeck panel;
        int settings = 0, hardware = 0;
        QObject::connect(&panel, &QuickDeck::settingsRequested, &panel, [&] { ++settings; });
        QObject::connect(&panel, &QuickDeck::audioStateChanged, &panel, [&] { ++hardware; });
        panel.resize(900, 800);
        panel.show(); drain();
        check(panel.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus), "touch reveal preserves non-activation");
        check(!PanelKeyboard::active(&panel), "touch reveal does not choose keyboard mode");
        auto *entry = panel.findChild<QToolButton *>("deckKeyboard");
        check(entry, "explicit deck keyboard entry");
        for (int invocation = 0; invocation < 2; ++invocation) {
            panel.show(); drain();
            foreground.activateWindow();
            drain();
            if (entry) entry->click();
            drain();
            check(PanelKeyboard::active(&panel) && !panel.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus),
                  "keyboard mode removes native no-focus flag");
            const auto order = PanelKeyboard::focusOrder(&panel);
            check(!order.isEmpty() && QApplication::focusWidget() == order.first(), "deck reopen focuses actual first keyboard control");
            for (int i = 0; i < order.size(); ++i) {
                focusedKey(&panel, Qt::Key_Tab);
                check(QApplication::focusWidget() == order[(i + 1) % order.size()], "deck actual Tab recipient stays in reopened panel");
            }
            QToolButton *settingsButton = nullptr;
            for (auto *button : panel.findChildren<QToolButton *>())
                if (button->property("tileId").toString() == "deckSettings") settingsButton = button;
            check(settingsButton, "deck settings action exists");
            if (settingsButton) {
                settingsButton->setFocus();
                check(QApplication::focusWidget() == settingsButton, "safe deck action is actually focused");
                focusedKey(&panel, invocation ? Qt::Key_Space : Qt::Key_Return, invocation ? " " : "\r");
            }
            check(settings == invocation+1 && !panel.isVisible(), "deck keyboard action emits safe signal once");
            check(panel.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus), "hide restores touch window policy");
        }
        check(hardware == 0, "keyboard navigation never changes host volume");
        for (auto *timer : panel.findChildren<QTimer *>()) check(!timer->isActive(), "deck write timer remains idle");
        noBackends(&panel);
    }
    void launcher()
    {
        AppDockModel model;
        AppLauncherPopover panel(&model);
        panel.setAutoDismissEnabled(false);
        DockAppEntry alpha; alpha.id = "alpha"; alpha.name = "Alpha App"; alpha.categories = {"Development"};
        DockAppEntry beta; beta.id = "beta"; beta.name = "Beta App"; beta.categories = {"Utility"};
        panel.m_allApps = {alpha, beta};
        panel.rebuildCategoryBar(); panel.applyFilter();
        panel.show(); drain();
        PanelKeyboard::begin(&panel, panel.m_searchEdit); drain();
        key(panel.m_searchEdit, Qt::Key_Tab);
        check(QApplication::focusWidget() != panel.m_searchEdit && panel.m_activeCategory == "all", "launcher Tab navigates without changing category");
        panel.m_searchEdit->setFocus();
        key(panel.m_searchEdit, Qt::Key_Space, " ");
        check(panel.m_searchEdit->text() == " ", "launcher search retains Space");
        key(panel.m_searchEdit, Qt::Key_Escape);
        check(panel.isVisible() && panel.m_searchEdit->text().isEmpty(), "launcher first Escape clears search");
        auto tiles = panel.findChildren<QToolButton *>("appTile");
        check(!tiles.isEmpty(), "production custom tile exists");
        int safeClicks = 0;
        if (!tiles.isEmpty()) {
            auto *tile = tiles.first();
            // Disconnect the launch receiver before keyboard activation: no app launches.
            QObject::disconnect(tile, &QToolButton::clicked, &panel, nullptr);
            QObject::connect(tile, &QToolButton::clicked, &panel, [&] { ++safeClicks; });
            tile->setFocus();
            key(tile, Qt::Key_Return, "\r"); key(tile, Qt::Key_Space, " ");
            check(safeClicks == 2 && panel.m_searchEdit->text().isEmpty(), "tile activation does not start first-match search path");
        }
        key(QApplication::focusWidget() ? QApplication::focusWidget() : &panel, Qt::Key_Escape);
        check(!panel.isVisible(), "launcher Escape from tile dismisses");
        noBackends(&panel);
    }
    void clipboard()
    {
        ClipboardBubble panel;
        check(!panel.isRecordingEnabled(), "clipboard fixture recording disabled");
        panel.recordText("Alpha fixture", true); panel.recordText("Beta fixture");
        panel.show(); drain();
        check(!PanelKeyboard::active(&panel) && panel.testAttribute(Qt::WA_ShowWithoutActivating), "clipboard starts as touch-only surface");
        auto *entry = panel.findChild<QToolButton *>("clipKeyboard");
        if (entry) entry->click(); else check(false, "clipboard keyboard entry");
        drain();
        auto *filter = panel.findChild<QLineEdit *>("clipFilterEdit");
        auto *list = panel.findChild<QListWidget *>("clipHistoryList");
        check(filter && list && QApplication::focusWidget() == filter, "clipboard keyboard entry focuses filter");
        int activations = 0;
        if (list) {
            PanelKeyboard::setActivation(list, [&] { ++activations; });
            PanelKeyboard::setActivation(list, [&] { ++activations; }); // Replaces, never duplicates.
            list->setFocus(); key(list, Qt::Key_Down);
            check(list->currentRow() >= 0, "list arrows choose actual record");
            key(list, Qt::Key_Return, "\r"); key(list, Qt::Key_Space, " ");
            check(activations == 2, "list activation callback is idempotent");
            const auto *row = list->currentItem();
            check(row && !row->data(Qt::AccessibleTextRole).toString().isEmpty() &&
                  !row->data(Qt::AccessibleDescriptionRole).toString().isEmpty(), "delegate exposes record identity and state");
            key(list, Qt::Key_Escape);
        }
        check(!panel.isVisible() && panel.testAttribute(Qt::WA_ShowWithoutActivating), "clipboard Escape restores touch mode");
        noBackends(&panel);
    }
    void controlCenter()
    {
        SystemStatusMonitor monitor;
        SystemPopover panel(&monitor);
        panel.setAutoDismissEnabled(false);
        panel.showPage(SystemPopover::PageBluetooth);
        PanelKeyboard::begin(&panel); drain();
        const auto order = PanelKeyboard::focusOrder(&panel);
        check(!order.isEmpty(), "control center page has reachable controls");
        if (!order.isEmpty()) key(order.first(), Qt::Key_Escape);
        check(panel.isVisible() && panel.currentPage() == SystemPopover::PageHome, "control center Escape returns home");
        const auto home = PanelKeyboard::focusOrder(&panel);
        if (!home.isEmpty()) key(home.first(), Qt::Key_Escape);
        check(!panel.isVisible(), "home Escape closes control center");
        noBackends(&panel);
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    // The coordinator supplies a resolver-owned output directory.
    if (argc != 2 || !QDir::isAbsolutePath(QString::fromLocal8Bit(argv[1]))) return 2;
    QTemporaryDir scratch(QDir(QString::fromLocal8Bit(argv[1])).filePath("panel-keyboard-XXXXXX"));
    if (!scratch.isValid()) return 2;
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, scratch.path());
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "FloatingBall", "FloatingBall");
    settings.setValue("clipboard/enabled", false);
    settings.setValue("dock/initialized", true);
    settings.sync();
    if (settings.status() != QSettings::NoError) return 2;
    PanelKeyboardTest test;
    test.generic(); test.lifecycle(); test.proxiesAndDefaultSave(); test.callbackLifetime();
    test.customControls(); test.deck(); test.launcher(); test.clipboard(); test.controlCenter();
    return failures ? 1 : 0;
}
