#include "panelkeyboard.h"
#include "floatingwindow.h"
#include "uilanguage.h"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QDynamicPropertyChangeEvent>
#include <QFocusFrame>
#include <QGroupBox>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QSet>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTextDocument>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QWindow>
#include <algorithm>
#include <utility>
#ifdef FLOATINGBALL_LAYER_SHELL
#include <LayerShellQt/Window>
#endif

namespace {
QString plain(QString value)
{
    if (Qt::mightBeRichText(value)) {
        QTextDocument doc;
        doc.setHtml(value);
        value = doc.toPlainText();
    }
    value.replace("&&", QString(QChar(0xe000)));
    value.remove('&');
    return value.replace(QChar(0xe000), '&').trimmed();
}
QString caption(QWidget *w, const QString &buddy)
{
    if (auto *b = qobject_cast<QAbstractButton *>(w)) {
        if (!b->text().isEmpty()) return plain(b->text());
        QStringList parts;
        for (auto *label : b->findChildren<QLabel *>()) {
            const QString part = label->accessibleName().isEmpty() ? plain(label->text()) : label->accessibleName();
            if (!part.isEmpty()) parts.append(part);
        }
        if (!parts.isEmpty()) return parts.join(QStringLiteral(" · "));
    }
    // Use a real label/buddy association before placeholders or group context.
    if (!buddy.isEmpty()) return plain(buddy);
    if (auto *edit = qobject_cast<QLineEdit *>(w))
        if (!edit->placeholderText().isEmpty()) return edit->placeholderText();
    if (auto *group = qobject_cast<QGroupBox *>(w)) return plain(group->title());
    return plain(w->toolTip());
}
bool interactive(QWidget *w)
{
    return qobject_cast<QAbstractButton *>(w) || qobject_cast<QLineEdit *>(w) ||
        qobject_cast<QComboBox *>(w) || qobject_cast<QAbstractSpinBox *>(w) ||
        qobject_cast<QSlider *>(w) || qobject_cast<QAbstractItemView *>(w) ||
        qobject_cast<QTextEdit *>(w) || qobject_cast<QPlainTextEdit *>(w) ||
        w->property("panelKeyboardControl").toBool();
}
void metadata(QWidget *w, const QString &name)
{
    const QPointer<QWidget> live(w);
    if (!interactive(w) || qobject_cast<QScrollBar *>(w)) return;
    // Combo/spin editors are represented by their parent accessibility control.
    if (w->parentWidget() && (qobject_cast<QComboBox *>(w->parentWidget()) ||
                             qobject_cast<QAbstractSpinBox *>(w->parentWidget()))) return;
    if (qobject_cast<QAbstractButton *>(w)) {
        if (w->focusPolicy() != Qt::StrongFocus) w->setFocusPolicy(Qt::StrongFocus);
        if (!live) return;
        if (!w->property("panelKeyboardFocusStyle").toBool()) {
            w->setProperty("panelKeyboardFocusStyle", true);
            if (!live) return;
            w->setStyleSheet(w->styleSheet() + QStringLiteral("\nQAbstractButton:focus { border:1px solid #7cc8ff; }"));
            if (!live) return;
        }
    }
    const QString generated = w->property("panelKeyboardGeneratedName").toString();
    if (w->accessibleName().isEmpty() || (!generated.isEmpty() && w->accessibleName() == generated)) {
        if (w->accessibleName() != name) w->setAccessibleName(name);
        if (!live) return;
        if (generated != name) w->setProperty("panelKeyboardGeneratedName", name);
        if (!live) return;
    }
    const QString previous = w->property("panelKeyboardGeneratedDescription").toString();
    if (!w->accessibleDescription().isEmpty() && (previous.isEmpty() || w->accessibleDescription() != previous)) return;
    QString description = plain(w->toolTip());
    if (description.isEmpty()) {
        if (qobject_cast<QAbstractButton *>(w) || w->property("panelKeyboardRole").toString() == "toggle") description = UiLanguage::text("按 Enter 或空格激活");
        else if (qobject_cast<QSlider *>(w) || w->property("panelKeyboardRole").toString() == "slider") description = UiLanguage::text("使用方向键调节，Home 和 End 跳到两端");
        else if (qobject_cast<QAbstractItemView *>(w)) description = UiLanguage::text("使用方向键选择，按 Enter 或空格激活");
        else if (qobject_cast<QComboBox *>(w)) description = UiLanguage::text("使用方向键选择选项");
        else description = w->accessibleName();
    }
    for (auto *p = w->parentWidget(); p; p = p->parentWidget()) {
        if (auto *g = qobject_cast<QGroupBox *>(p)) {
            const QString group = g->title().isEmpty() ? g->accessibleName() : plain(g->title());
            if (!group.isEmpty()) description = group + QStringLiteral(" · ") + description;
            break;
        }
    }
    if (w->accessibleDescription() != description) w->setAccessibleDescription(description);
    if (!live) return;
    if (previous != description) w->setProperty("panelKeyboardGeneratedDescription", description);
}
int focusIndex(const QList<QWidget *> &order, QWidget *target)
{
    if (!target) return -1;
    for (int i = 0; i < order.size(); ++i) {
        auto *candidate = order[i];
        if (candidate == target || candidate->isAncestorOf(target)) return i;
        QSet<QWidget *> proxies;
        while (candidate && !proxies.contains(candidate)) {
            if (candidate == target) return i;
            proxies.insert(candidate);
            candidate = candidate->focusProxy();
        }
    }
    return -1;
}
void revealFocus(QWidget *w)
{
    const QPointer<QWidget> live(w);
    QList<QPointer<QScrollArea>> ancestors;
    for (auto *p = w->parentWidget(); p; p = p->parentWidget())
        if (auto *scroll = qobject_cast<QScrollArea *>(p)) ancestors.append(scroll);
    for (const auto &scroll : ancestors) {
        if (!live || !live->isVisible()) return;
        if (scroll && scroll->isAncestorOf(live)) scroll->ensureWidgetVisible(live, 8, 8);
    }
    if (live) live->update();
}
class Controller final : public QObject {
public:
    explicit Controller(QWidget *panel) : QObject(panel), panel(panel),
        showWithoutActivating(panel->testAttribute(Qt::WA_ShowWithoutActivating)),
        noFocus(panel->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus)),
        touchOnly(showWithoutActivating || noFocus)
    {
        setObjectName(QStringLiteral("panelKeyboardController"));
        qApp->installEventFilter(this);
        panel->setAccessibleName(panel->windowTitle());
        panel->setAccessibleDescription(UiLanguage::text("按 Tab 或 Shift+Tab 移动焦点，按 Esc 返回或关闭"));
    }
    QPointer<QWidget> panel;
    QHash<QWidget *, std::function<void()>> activations;
    QHash<QWidget *, QStringList> metadataInputs;
    QList<QPointer<QWidget>> tabOrder;
    std::function<void()> dismiss;
    bool showWithoutActivating = false;
    bool noFocus = false;
    bool touchOnly = false;
    bool keyboard = false;
    bool queued = false;
    bool switching = false;
    bool nativeChanged = false;
    bool refreshing = false;
    bool refreshPending = false;
    QPointer<QWidget> requestedFocus;
    quint64 focusRequest = 0;
    struct Suspension { QPointer<QWidget> control; QString description; };
    QList<Suspension> suspended;
    void focus(QWidget *target, Qt::FocusReason reason)
    {
        const QPointer<Controller> self(this);
        const QPointer<QWidget> live(target);
        if (!panel || !target || !keyboard || !panel->isVisible()) return;
        target->setFocus(reason);
        // FocusIn/FocusOut callbacks may delete the target, hide the panel,
        // or even delete the controller synchronously.
        if (self && panel && live && keyboard && panel->isVisible() &&
            live->window() == panel && live->isVisibleTo(panel)) revealFocus(live);
    }
    void schedule(bool refresh = true)
    {
        refreshPending |= refresh;
        if (queued) return;
        queued = true;
        QTimer::singleShot(0, this, [this] {
            queued = false;
            const QPointer<Controller> self(this);
            if (!panel) return;
            // QWidget::setWindowFlag can hide/recreate a window. Never do
            // that inside its Hide event, or for an untouched touch panel.
            if (!keyboard && nativeChanged) nativeMode(false);
            if (!self || !panel) return;
            const bool refresh = refreshPending;
            refreshPending = false;
            if (refresh) PanelKeyboard::refresh(panel);
            if (!self || !panel || !keyboard || !panel->isVisible()) return;
            if (requestedFocus) {
                const auto order = PanelKeyboard::focusOrder(panel);
                QPointer<QWidget> target = requestedFocus;
                if (focusIndex(order, target) < 0) target = order.isEmpty() ? panel.data() : order.first();
                // The show/native activation events must settle before the
                // explicit initial control wins, including on every reopen.
                const auto request = focusRequest;
                if (QApplication::activeWindow() != panel) panel->activateWindow();
                if (self && panel && target && request == focusRequest) focus(target, Qt::TabFocusReason);
                if (self && panel && target && request == focusRequest &&
                    focusIndex({target.data()}, QApplication::focusWidget()) >= 0) requestedFocus.clear();
            }
        });
    }
    void nativeMode(bool enabled)
    {
        if (!panel || !touchOnly || nativeChanged == enabled) return;
        const QPointer<Controller> self(this);
        const bool visible = panel->isVisible();
        const bool wasSwitching = switching;
        switching = true;
        nativeChanged = enabled;
        panel->setAttribute(Qt::WA_ShowWithoutActivating, enabled ? false : showWithoutActivating);
        const bool flag = enabled ? false : noFocus;
        if (panel->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus) != flag)
            panel->setWindowFlag(Qt::WindowDoesNotAcceptFocus, flag);
        if (!self || !panel) return;
        FloatingWindow::prepare(panel, enabled);
        if (!self || !panel) return;
        // prepare() sets this attribute too; retain the original touch policy.
        panel->setAttribute(Qt::WA_ShowWithoutActivating, enabled ? false : showWithoutActivating);
#ifdef FLOATINGBALL_LAYER_SHELL
        if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland")) && panel->windowHandle()) {
            auto *surface = LayerShellQt::Window::get(panel->windowHandle());
            surface->setKeyboardInteractivity(enabled ? LayerShellQt::Window::KeyboardInteractivityOnDemand
                                                     : LayerShellQt::Window::KeyboardInteractivityNone);
            surface->setActivateOnShow(enabled);
        }
#endif
        switching = wasSwitching;
        if (visible && !panel->isVisible()) panel->show();
    }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *w = qobject_cast<QWidget *>(watched);
        if (!panel || !w || w->window() != panel) return false;
        // Floating Liquid Glass panels paint shape-matched rounded/circular focus rings directly;
        // suppress external OS rectangular QFocusFrame overlays (e.g. KDE Breeze / macOS).
        if (auto *ff = qobject_cast<QFocusFrame *>(w)) {
            if (event->type() == QEvent::Show || event->type() == QEvent::Paint
                || event->type() == QEvent::Resize || event->type() == QEvent::Move) {
                ff->hide();
                return true;
            }
        }
        const QPointer<QWidget> live(w);
        const QPointer<Controller> self(this);
        if (watched == panel && event->type() == QEvent::WindowActivate && keyboard && requestedFocus)
            schedule(false);
        if (!refreshing && (event->type() == QEvent::Show || event->type() == QEvent::LanguageChange ||
                           event->type() == QEvent::ToolTipChange || event->type() == QEvent::ChildPolished)) schedule();
        if (!refreshing && event->type() == QEvent::DynamicPropertyChange) {
            const auto name = static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName();
            if (name == "panelKeyboardControl" || name == "panelKeyboardRole") schedule();
        }
        if (watched == panel && event->type() == QEvent::Hide && !switching) {
            keyboard = false;
            requestedFocus.clear();
            const auto request = ++focusRequest;
            panel->setProperty("panelKeyboardMode", false);
            if (!self || !panel || !live) return true;
            // Take the list before enabling: EnabledChange may reenter us.
            const auto restore = std::exchange(suspended, {});
            for (const auto &entry : restore) if (entry.control) {
                if (entry.control) entry.control->setAccessibleDescription(entry.description);
                if (entry.control) entry.control->setEnabled(true);
                if (!self || !live) return true;
                if (request != focusRequest) return false;
            }
            if (!self || !live) return true;
            if (nativeChanged) schedule(false);
        }
        if (event->type() == QEvent::FocusOut) w->update();
        if (event->type() == QEvent::FocusIn) {
            if (!touchOnly || keyboard) {
                keyboard = true;
                panel->setProperty("panelKeyboardMode", true);
                if (!self || !live) return true;
                revealFocus(w);
                if (!self || !live) return true;
            }
        }
        if (event->type() != QEvent::KeyPress || !panel->isVisible()) return false;
        auto *key = static_cast<QKeyEvent *>(event);
        if (touchOnly && !keyboard) return false;
        if (key->key() == Qt::Key_Escape) {
            key->accept();
            const auto fn = dismiss;
            if (fn) fn(); else panel->close();
            return true;
        }
        const auto mods = key->modifiers();
        if (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            const auto order = PanelKeyboard::focusOrder(panel);
            if (order.isEmpty()) return false;
            const bool backwards = key->key() == Qt::Key_Backtab || mods.testFlag(Qt::ShiftModifier);
            auto *focused = QApplication::focusWidget();
            int index = focused && focused->window() == panel ? focusIndex(order, focused) : -1;
            if (index < 0) index = focusIndex(order, w);
            index = index < 0 ? (backwards ? order.size()-1 : 0)
                             : (index + order.size() + (backwards ? -1 : 1)) % order.size();
            const QPointer<QWidget> target(order[index]);
            keyboard = true;
            requestedFocus.clear();
            panel->setProperty("panelKeyboardMode", true);
            if (!self || !live) return true;
            if (target) focus(target, backwards ? Qt::BacktabFocusReason : Qt::TabFocusReason);
            return true;
        }
        if (key->key() != Qt::Key_Return && key->key() != Qt::Key_Enter && key->key() != Qt::Key_Space) return false;
        // An editor can ignore Return and Qt then forwards that same key to
        // its ancestors. Preserve QDialog's default Save-button handling.
        auto *focused = QApplication::focusWidget();
        if (focused && focused != w && focused->window() == panel && w->isAncestorOf(focused) &&
            (qobject_cast<QLineEdit *>(focused) || qobject_cast<QTextEdit *>(focused) ||
             qobject_cast<QPlainTextEdit *>(focused) || qobject_cast<QAbstractSpinBox *>(focused) ||
             qobject_cast<QComboBox *>(focused))) return false;
        // Never steal editor input, including a spin box's internal line edit.
        if (qobject_cast<QLineEdit *>(w) || qobject_cast<QTextEdit *>(w) ||
            qobject_cast<QPlainTextEdit *>(w) || qobject_cast<QAbstractSpinBox *>(w) ||
            qobject_cast<QComboBox *>(w)) return false;
        if (auto *button = qobject_cast<QAbstractButton *>(w)) {
            if (key->isAutoRepeat()) return true;
            if (auto *tool = qobject_cast<QToolButton *>(button); tool && tool->menu() &&
                tool->popupMode() == QToolButton::InstantPopup) tool->showMenu();
            else if (auto *push = qobject_cast<QPushButton *>(button); push && push->menu()) push->showMenu();
            else button->click();
            return true;
        }
        if (!w->isEnabled()) return false;
        const auto fn = activations.value(w);
        if (fn) {
            if (!key->isAutoRepeat()) fn();
            return true;
        }
        return false;
    }
};
Controller *controller(QWidget *panel)
{
    if (!panel) return nullptr;
    for (auto *child : panel->children())
        if (auto *c = dynamic_cast<Controller *>(child)) return c;
    return nullptr;
}
}

void PanelKeyboard::install(QWidget *panel, std::function<void()> dismiss)
{
    if (!panel) return;
    auto *c = controller(panel);
    const bool created = !c;
    if (!c) c = new Controller(panel);
    if (dismiss) c->dismiss = std::move(dismiss);
    if (created) refresh(panel);
}
void PanelKeyboard::refresh(QWidget *panel)
{
    if (!panel) return;
    auto *c = controller(panel);
    if (c && c->refreshing) return;
    const QPointer<QWidget> live(panel);
    const QPointer<Controller> guard(c);
    if (c) c->refreshing = true;
    QList<QPointer<QWidget>> widgets;
    QHash<QWidget *, QString> buddies;
    for (auto *w : panel->findChildren<QWidget *>()) {
        widgets.append(w);
        if (auto *label = qobject_cast<QLabel *>(w); label && label->buddy())
            buddies.insert(label->buddy(), label->text());
    }
    QHash<QWidget *, QStringList> inputs;
    for (const auto &w : widgets) {
        if (!live || (c && !guard)) return;
        if (!w || !interactive(w) || qobject_cast<QScrollBar *>(w)) continue;
        const QString name = caption(w, buddies.value(w));
        QString group;
        for (auto *p = w->parentWidget(); p; p = p->parentWidget()) {
            if (auto *g = qobject_cast<QGroupBox *>(p)) {
                group = g->title() + g->accessibleName();
                break;
            }
        }
        auto signature = [&] {
            return QStringList{name, w->toolTip(), group, w->accessibleName(), w->accessibleDescription(),
                               w->property("panelKeyboardRole").toString(), QString::number(w->focusPolicy()),
                               w->property("panelKeyboardFocusStyle").toString()};
        };
        const auto before = signature();
        if (!c || c->metadataInputs.value(w) != before) metadata(w, name);
        if (!live || (c && !guard)) return;
        if (w) inputs.insert(w, signature());
    }
    if (c) c->metadataInputs = std::move(inputs);
    const auto order = focusOrder(panel);
    QList<QPointer<QWidget>> guardedOrder;
    for (auto *w : order) guardedOrder.append(w);
    if (!c || c->tabOrder != guardedOrder) {
        for (int i = 1; i < order.size(); ++i) QWidget::setTabOrder(order[i-1], order[i]);
        if (c) c->tabOrder = guardedOrder;
    }
    if (c) c->refreshing = false;
}
QList<QWidget *> PanelKeyboard::focusOrder(QWidget *panel)
{
    QList<QWidget *> result;
    if (!panel) return result;
    QSet<QWidget *> visited;
    std::function<void(QWidget *)> visit;
    std::function<void(QLayout *)> layout;
    layout = [&](QLayout *box) {
        if (!box) return;
        for (int i = 0; i < box->count(); ++i) {
            auto *item = box->itemAt(i);
            if (auto *w = item->widget()) visit(w);
            else if (auto *nested = item->layout()) layout(nested);
        }
    };
    visit = [&](QWidget *w) {
        if (visited.contains(w) || w->window() != panel || !w->isVisibleTo(panel)) return;
        visited.insert(w);
        const bool candidate = w != panel && interactive(w) && !qobject_cast<QScrollBar *>(w);
        if (candidate && w->isEnabled() && (w->focusPolicy() & Qt::TabFocus)) result.append(w);
        // Compound editors and item views own their internal focus/proxy chain.
        if ((candidate && w->focusProxy()) || qobject_cast<QComboBox *>(w) || qobject_cast<QAbstractSpinBox *>(w) ||
            qobject_cast<QAbstractItemView *>(w) || qobject_cast<QTextEdit *>(w) ||
            qobject_cast<QPlainTextEdit *>(w)) return;
        if (auto *scroll = qobject_cast<QScrollArea *>(w)) {
            if (scroll->widget()) visit(scroll->widget());
            return;
        }
        layout(w->layout());
        // Include controls outside layouts without disturbing logical layout order.
        for (auto *child : w->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) visit(child);
    };
    visit(panel);
    return result;
}
void PanelKeyboard::begin(QWidget *panel, QWidget *initial)
{
    if (!panel) return;
    const QPointer<QWidget> live(panel);
    QPointer<QWidget> target(initial);
    install(panel);
    if (!live) return;
    auto *c = controller(panel);
    if (!c) return;
    const QPointer<Controller> self(c);
    // An explicit begin is the only operation that grants focus to a touch
    // surface. Keep its request across the native hide/show and queued Show.
    const auto request = ++c->focusRequest;
    c->keyboard = true;
    refresh(panel);
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    // Foreground-only shortcut backends cannot safely act while this panel
    // owns focus. Target-aware backends can remove this restriction later.
    QList<QPointer<QWidget>> controls;
    for (auto *w : panel->findChildren<QWidget *>()) controls.append(w);
    for (const auto &w : controls) {
        if (!self || !live || request != c->focusRequest || !c->keyboard) return;
        if (!w) continue;
        if (w->property("panelRequiresForeground").toBool() && w->isEnabled()) {
            c->suspended.append({w, w->accessibleDescription()});
            w->setEnabled(false);
            if (w) w->setAccessibleDescription(UiLanguage::text("键盘模式下不可用，请使用触控操作目标窗口"));
        }
    }
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    c->nativeMode(true);
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    panel->show();
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    panel->raise();
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    panel->activateWindow();
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    if (panel->windowHandle()) panel->windowHandle()->requestActivate();
    if (!self || !live || request != c->focusRequest || !c->keyboard) return;
    panel->setProperty("panelKeyboardMode", true);
    if (!self || !live || request != c->focusRequest || !c->keyboard || !panel->isVisible()) return;
    const auto order = focusOrder(panel);
    if (!target || focusIndex(order, target) < 0) target = order.isEmpty() ? panel : order.first();
    c->requestedFocus = target;
    c->schedule(false);
    c->focus(target, Qt::TabFocusReason);
}
void PanelKeyboard::setActivation(QWidget *control, std::function<void()> activate)
{
    if (!control) return;
    install(control->window());
    auto *c = controller(control->window());
    if (!c->activations.contains(control))
        QObject::connect(control, &QObject::destroyed, c, [c, control] { c->activations.remove(control); });
    c->activations[control] = std::move(activate);
}
bool PanelKeyboard::active(QWidget *panel)
{
    auto *c = controller(panel);
    return c && c->keyboard;
}
