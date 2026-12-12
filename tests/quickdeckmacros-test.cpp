#include "quickdeckmacros.h"
#include "panelkeyboard.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QFont>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <cstdio>
#include <cstdlib>

namespace {
void check(bool value, const char *description)
{
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", description); std::exit(1); }
}
QJsonObject macro(const QString &name, const QJsonArray &actions)
{
    return {{QStringLiteral("name"), name}, {QStringLiteral("actions"), actions}};
}

template <typename T> T *control(QWidget *parent, const char *name)
{
    auto *result = parent->findChild<T *>(QString::fromLatin1(name));
    check(result, name);
    return result;
}

void openEditor(QToolButton *button, const std::function<void(QDialog *)> &exercise)
{
    QTimer::singleShot(0, button, [button, exercise] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        check(menu && !menu->actions().isEmpty(), "macro menu opened");
        check(menu->actions().first()->isEnabled(), "manage enabled");
        QTimer::singleShot(0, button, [exercise] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            check(dialog && dialog->objectName() == QLatin1String("macroEditor"), "editor opened");
            exercise(dialog);
            dialog->reject();
        });
        menu->setActiveAction(menu->actions().first());
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(menu, &key);
    });
    button->click();
}
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    using namespace QuickDeckMacros;
    const QJsonArray sequence{QStringLiteral("back"), QStringLiteral("forward"),
                              QStringLiteral("nextTab"), QStringLiteral("copy")};
    const QJsonArray valid{macro(QStringLiteral("Navigation"), sequence)};
    check(validate({}) && validate(valid), "empty and valid collections");
    check(!validate({42}), "non-object rejected");
    auto extra = macro(QStringLiteral("name"), sequence);
    extra.insert(QStringLiteral("shell"), QStringLiteral("ignored"));
    check(!validate({extra}), "unknown field rejected");
    check(!validate({macro(QStringLiteral(" name"), sequence)}), "untrimmed name rejected");
    check(!validate({macro(QStringLiteral("bad\nname"), sequence)}), "control character rejected");
    check(!validate({macro(QStringLiteral("bad\u202ename"), sequence)}), "bidi override rejected");
    check(!validate({macro(QStringLiteral("bad\u2066name"), sequence)}), "bidi isolate rejected");
    check(validate({macro(QString::fromUtf8("👩‍💻 中文"), sequence)}), "emoji and Unicode accepted");
    check(!validate({macro(QString(65, QLatin1Char('a')), sequence)}), "long name rejected");
    check(!validate({macro(QStringLiteral("Name"), sequence), macro(QStringLiteral("name"), sequence)}), "duplicate name rejected");
    check(!validate({macro(QStringLiteral("empty"), {})}), "empty sequence rejected");
    check(!validate({macro(QStringLiteral("bad"), {QStringLiteral("close")})}), "unsupported action rejected");
    check(!validate({macro(QStringLiteral("bad"), {QStringLiteral("shell")})}), "shell action rejected");
    QJsonArray manySteps; for (int i = 0; i < 9; ++i) manySteps.append(QStringLiteral("copy"));
    check(!validate({macro(QStringLiteral("many"), manySteps)}), "more than eight steps rejected");
    QJsonArray manyMacros; for (int i = 0; i < 17; ++i) manyMacros.append(macro(QString::number(i), sequence));
    check(!validate(manyMacros), "more than sixteen macros rejected");

    QStringList called;
    Actions actions{
        [&] { called << QStringLiteral("back"); return DesktopActions::Outcome{true, {}}; },
        [&] { called << QStringLiteral("forward"); return DesktopActions::Outcome{true, {}}; },
        [&] { called << QStringLiteral("nextTab"); return DesktopActions::Outcome{false, QStringLiteral("failure")}; },
        [&] { called << QStringLiteral("copy"); return DesktopActions::Outcome{true, {}}; }
    };
    const auto result = run(valid, 0, actions);
    check(!result.ok && result.message == QStringLiteral("failure"), "failure returned");
    check(called == QStringList({QStringLiteral("back"), QStringLiteral("forward"), QStringLiteral("nextTab")}), "stop on failure in sequence order");
    called.clear();
    check(!run({extra}, 0, actions).ok && called.isEmpty(), "invalid collection never dispatched");
    check(!run(valid, -1, actions).ok && called.isEmpty(), "invalid index never dispatched");
    actions.nextTab = [&] { called << QStringLiteral("nextTab"); return DesktopActions::Outcome{true, {}}; };
    check(run(valid, 0, actions).ok && called == QStringList({QStringLiteral("back"), QStringLiteral("forward"), QStringLiteral("nextTab"), QStringLiteral("copy")}), "successful sequence order");

    QWidget panel;
    panel.resize(360, 700);
    auto *button = qobject_cast<QToolButton *>(createWidget(&panel));
    check(button, "macro button created");
    panel.show();
    openEditor(button, [](QDialog *dialog) {
        QFont large = dialog->font();
        large.setPointSizeF(large.pointSizeF() * 1.5);
        dialog->setFont(large);
        dialog->resize(360, 600);
        auto *name = control<QLineEdit>(dialog, "macroName");
        auto *form = qobject_cast<QFormLayout *>(name->parentWidget()->layout()->itemAt(3)->layout());
        check(form && form->rowWrapPolicy() == QFormLayout::WrapAllRows, "form wraps at narrow width");
        auto *label = qobject_cast<QLabel *>(form->labelForField(name));
        check(label && label->buddy() == name && !name->accessibleName().isEmpty(), "name label and accessibility");
        name->setText(QString::fromUtf8("👩‍💻 & 中文"));
        control<QPushButton>(dialog, "macroAddStep")->click();
        control<QPushButton>(dialog, "macroSave")->click();
        check(control<QListWidget>(dialog, "macroList")->count() == 1, "saved in editor");
    });
    QSettings stored(QSettings::defaultFormat(), QSettings::UserScope,
                     QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    stored.setFallbacksEnabled(false);
    stored.sync();
    check(QJsonDocument::fromJson(stored.value(QStringLiteral("quickDeck/macros")).toByteArray()).array().size() == 1,
          "saved in isolated user settings");
    PanelKeyboard::begin(&panel, button);
    QTimer::singleShot(0, button, [] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        check(menu && menu->actions().size() == 3, "saved macro in menu");
        check(menu->actions().first()->isEnabled() && !menu->actions().last()->isEnabled(), "keyboard menu protects foreground");
        check(!menu->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus), "keyboard menu accepts focus");
        menu->close();
    });
    button->click();
    openEditor(button, [](QDialog *dialog) {
        auto *list = control<QListWidget>(dialog, "macroList");
        check(list->count() == 1 && list->item(0)->text() == QString::fromUtf8("👩‍💻 & 中文"), "reopened saved name");
        list->setCurrentRow(0);
        control<QLineEdit>(dialog, "macroName")->setText(QStringLiteral("unsaved"));
    });
    openEditor(button, [](QDialog *dialog) {
        auto *list = control<QListWidget>(dialog, "macroList");
        check(list->item(0)->text() == QString::fromUtf8("👩‍💻 & 中文"), "cancel leaves saved name");
        list->setCurrentRow(0);
        control<QPushButton>(dialog, "macroDelete")->click();
        check(list->count() == 0, "deleted in editor");
    });
    stored.sync();
    check(QJsonDocument::fromJson(stored.value(QStringLiteral("quickDeck/macros")).toByteArray()).array().isEmpty(),
          "deletion persisted");
    return 0;
}
