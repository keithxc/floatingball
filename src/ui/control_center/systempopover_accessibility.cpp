#include "systempopover_widgets.h"
#include <QAccessibleWidget>

namespace {
class AccessibleCapsule final : public QAccessibleWidget, public QAccessibleValueInterface {
public:
    explicit AccessibleCapsule(CapsuleSlider *control) : QAccessibleWidget(control, QAccessible::Slider) {}
    CapsuleSlider *control() const { return static_cast<CapsuleSlider *>(object()); }
    void *interface_cast(QAccessible::InterfaceType type) override
    {
        if (type == QAccessible::ValueInterface) return static_cast<QAccessibleValueInterface *>(this);
        return QAccessibleWidget::interface_cast(type);
    }
    QVariant currentValue() const override { return control()->value(); }
    QVariant maximumValue() const override { return control()->maximum(); }
    QVariant minimumValue() const override { return control()->minimum(); }
    QVariant minimumStepSize() const override { return 1; }
    void setCurrentValue(const QVariant &value) override
    {
        bool valid = false;
        const int number = value.toInt(&valid);
        if (valid) control()->setUserValue(number);
    }
    QStringList actionNames() const override
    {
        QStringList actions{increaseAction(), decreaseAction(), setFocusAction()};
        if (control()->onIconTapped) actions.append(pressAction());
        return actions;
    }
    void doAction(const QString &action) override
    {
        if (!control()->isEnabled()) return;
        if (action == increaseAction()) control()->setUserValue(control()->value()+1);
        else if (action == decreaseAction()) control()->setUserValue(control()->value()-1);
        else if (action == pressAction()) control()->activateIcon();
        else QAccessibleWidget::doAction(action);
    }
    QStringList keyBindingsForAction(const QString &action) const override
    {
        if (action == increaseAction()) return {QStringLiteral("Up"), QStringLiteral("Right")};
        if (action == decreaseAction()) return {QStringLiteral("Down"), QStringLiteral("Left")};
        if (action == pressAction()) return {QStringLiteral("Enter"), QStringLiteral("Space")};
        return {};
    }
};
class AccessibleToggle final : public QAccessibleWidget {
public:
    explicit AccessibleToggle(IosToggleSwitch *control) : QAccessibleWidget(control, QAccessible::CheckBox) {}
    IosToggleSwitch *control() const { return static_cast<IosToggleSwitch *>(object()); }
    QAccessible::State state() const override
    {
        auto result = QAccessibleWidget::state();
        result.checkable = true;
        result.checked = control()->isChecked();
        return result;
    }
    QStringList actionNames() const override { return {toggleAction(), pressAction(), setFocusAction()}; }
    void doAction(const QString &action) override
    {
        if (!control()->isEnabled()) return;
        if (action == toggleAction() || action == pressAction()) control()->toggle();
        else QAccessibleWidget::doAction(action);
    }
    QStringList keyBindingsForAction(const QString &action) const override
    {
        if (action == toggleAction() || action == pressAction())
            return {QStringLiteral("Enter"), QStringLiteral("Space")};
        return {};
    }
};
QAccessibleInterface *factory(const QString &, QObject *object)
{
    if (auto *slider = dynamic_cast<CapsuleSlider *>(object)) return new AccessibleCapsule(slider);
    if (auto *toggle = dynamic_cast<IosToggleSwitch *>(object)) return new AccessibleToggle(toggle);
    return nullptr;
}
}
void installSystemPopoverAccessibility()
{
    static const bool installed = [] { QAccessible::installFactory(factory); return true; }();
    Q_UNUSED(installed);
}
