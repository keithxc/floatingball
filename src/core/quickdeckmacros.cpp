#include "quickdeckmacros.h"
#include "adaptive_ui.h"
#include "panelkeyboard.h"
#include "uilanguage.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>

namespace {
using namespace QuickDeckMacros;
const auto settingsKey = QStringLiteral("quickDeck/macros");

QString actionLabel(const QString &id)
{
    if (id == QLatin1String("back")) return UiLanguage::text("返回");
    if (id == QLatin1String("forward")) return UiLanguage::text("前进");
    if (id == QLatin1String("nextTab")) return UiLanguage::text("切换标签页");
    if (id == QLatin1String("copy")) return UiLanguage::text("复制");
    return {};
}

bool readMacros(QJsonArray *out)
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setFallbacksEnabled(false);
    settings.sync();
    if (settings.status() != QSettings::NoError) return false;
    if (!settings.contains(settingsKey)) { *out = {}; return true; }
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(settings.value(settingsKey).toByteArray(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray() || !validate(doc.array())) return false;
    *out = doc.array();
    return true;
}

bool writeMacros(const QJsonArray &macros)
{
    if (!validate(macros)) return false;
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setFallbacksEnabled(false);
    settings.setValue(settingsKey, QString::fromUtf8(QJsonDocument(macros).toJson(QJsonDocument::Compact)));
    settings.sync();
    return settings.status() == QSettings::NoError;
}

void errorMessage(QWidget *parent, const QString &message)
{
    QMessageBox::warning(parent, UiLanguage::text("快捷动作"), message);
}

void editMacros(QWidget *parent)
{
    QJsonArray macros;
    if (!readMacros(&macros)) {
        errorMessage(parent, UiLanguage::text("快捷动作数据无效或无法读取。"));
        return;
    }
    QDialog dialog(parent, Qt::Dialog);
    dialog.setObjectName(QStringLiteral("macroEditor"));
    dialog.setProperty("floatingballSurface", true);
    dialog.setWindowTitle(UiLanguage::text("管理快捷动作"));
    auto *outer = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(scroll);
    auto *layout = new QVBoxLayout(body);
    auto *existingLabel = new QLabel(UiLanguage::text("已保存的动作"), body);
    auto *existing = new QListWidget(body);
    existing->setObjectName(QStringLiteral("macroList"));
    existing->setAccessibleName(existingLabel->text());
    existingLabel->setBuddy(existing);
    existing->setMinimumHeight(90);
    layout->addWidget(existingLabel);
    layout->addWidget(existing);
    auto *newButton = new QPushButton(UiLanguage::text("新建"), body);
    newButton->setObjectName(QStringLiteral("macroNew"));
    layout->addWidget(newButton);
    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *name = new QLineEdit(body);
    name->setObjectName(QStringLiteral("macroName"));
    name->setMaxLength(64);
    name->setAccessibleName(UiLanguage::text("动作名称"));
    form->addRow(UiLanguage::text("动作名称"), name);
    auto *choice = new QComboBox(body);
    choice->setObjectName(QStringLiteral("macroActionChoice"));
    choice->setAccessibleName(UiLanguage::text("选择步骤"));
    for (const auto &id : {QStringLiteral("back"), QStringLiteral("forward"), QStringLiteral("nextTab"), QStringLiteral("copy")})
        choice->addItem(actionLabel(id), id);
    form->addRow(UiLanguage::text("选择步骤"), choice);
    layout->addLayout(form);
    auto *add = new QPushButton(UiLanguage::text("添加步骤"), body);
    add->setObjectName(QStringLiteral("macroAddStep"));
    layout->addWidget(add);
    auto *stepsLabel = new QLabel(UiLanguage::text("步骤顺序"), body);
    auto *steps = new QListWidget(body);
    steps->setObjectName(QStringLiteral("macroSteps"));
    steps->setAccessibleName(stepsLabel->text());
    stepsLabel->setBuddy(steps);
    steps->setMinimumHeight(90);
    layout->addWidget(stepsLabel);
    layout->addWidget(steps);
    auto *removeStep = new QPushButton(UiLanguage::text("移除所选步骤"), body);
    layout->addWidget(removeStep);
    auto *save = new QPushButton(UiLanguage::text("保存动作"), body);
    auto *remove = new QPushButton(UiLanguage::text("删除所选动作"), body);
    save->setObjectName(QStringLiteral("macroSave"));
    remove->setObjectName(QStringLiteral("macroDelete"));
    layout->addWidget(save);
    layout->addWidget(remove);
    auto *hint = new QLabel(UiLanguage::text("保存后，回到快捷甲板选择动作运行；动作作用于运行时的当前窗口。"), body);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    scroll->setWidget(body);
    outer->addWidget(scroll);
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    close->button(QDialogButtonBox::Close)->setText(UiLanguage::text("关闭"));
    outer->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    PanelKeyboard::install(&dialog);
    const auto reset = [=] { existing->clearSelection(); existing->setCurrentRow(-1); name->clear(); steps->clear(); };
    const auto populate = [&] {
        existing->clear();
        for (const auto &entry : macros) existing->addItem(entry.toObject().value(QStringLiteral("name")).toString());
    };
    populate();
    QObject::connect(newButton, &QPushButton::clicked, &dialog, reset);
    QObject::connect(existing, &QListWidget::currentRowChanged, &dialog, [&](int row) {
        if (row < 0 || row >= macros.size()) return;
        const auto obj = macros.at(row).toObject();
        name->setText(obj.value(QStringLiteral("name")).toString());
        steps->clear();
        for (const auto &v : obj.value(QStringLiteral("actions")).toArray()) {
            auto *item = new QListWidgetItem(actionLabel(v.toString()), steps);
            item->setData(Qt::UserRole, v.toString());
        }
    });
    QObject::connect(add, &QPushButton::clicked, &dialog, [=] {
        if (steps->count() >= 8) return;
        auto *item = new QListWidgetItem(choice->currentText(), steps);
        item->setData(Qt::UserRole, choice->currentData());
        steps->setCurrentItem(item);
    });
    QObject::connect(removeStep, &QPushButton::clicked, &dialog, [=] { delete steps->takeItem(steps->currentRow()); });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        // Do not overwrite profile imports or edits made while this dialog was open.
        QJsonArray current;
        if (!readMacros(&current) || current != macros) {
            errorMessage(&dialog, UiLanguage::text("快捷动作已在其他位置更改，请关闭后重新打开。")); return;
        }
        QJsonArray actionIds;
        for (int i = 0; i < steps->count(); ++i) actionIds.append(steps->item(i)->data(Qt::UserRole).toString());
        QJsonObject entry{{QStringLiteral("name"), name->text().trimmed()}, {QStringLiteral("actions"), actionIds}};
        auto updated = macros;
        const int row = existing->currentRow();
        if (row >= 0 && row < updated.size()) updated.replace(row, entry); else updated.append(entry);
        if (!validate(updated)) {
            errorMessage(&dialog, UiLanguage::text("请填写不重复的名称并添加 1 至 8 个步骤，最多保存 16 个动作。")); return;
        }
        if (!writeMacros(updated)) { errorMessage(&dialog, UiLanguage::text("无法保存快捷动作。")); return; }
        macros = updated; populate(); reset();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int row = existing->currentRow();
        if (row < 0 || row >= macros.size()) return;
        QJsonArray current;
        if (!readMacros(&current) || current != macros) {
            errorMessage(&dialog, UiLanguage::text("快捷动作已在其他位置更改，请关闭后重新打开。")); return;
        }
        auto updated = macros; updated.removeAt(row);
        if (!writeMacros(updated)) { errorMessage(&dialog, UiLanguage::text("无法保存快捷动作。")); return; }
        macros = updated; populate(); reset();
    });
    if (auto *screen = parent && parent->windowHandle() ? parent->windowHandle()->screen() : QGuiApplication::primaryScreen()) {
        const QSize available = screen->availableGeometry().size();
        dialog.resize(qMin(420, available.width()), qMin(660, available.height()));
    }
    dialog.exec();
}
} // namespace

namespace QuickDeckMacros {
bool validate(const QJsonArray &macros)
{
    if (macros.size() > 16) return false;
    QSet<QString> names;
    for (const auto &value : macros) {
        if (!value.isObject()) return false;
        const auto obj = value.toObject();
        if (obj.size() != 2 || !obj.value(QStringLiteral("name")).isString() || !obj.value(QStringLiteral("actions")).isArray()) return false;
        const QString name = obj.value(QStringLiteral("name")).toString();
        if (name.isEmpty() || name.size() > 64 || name != name.trimmed()) return false;
        for (const QChar c : name) {
            const ushort u = c.unicode();
            // Reject directional overrides/isolates and invisible direction marks,
            // while retaining joiners and variation selectors used by emoji.
            if (c.category() == QChar::Other_Control || u == 0x061c || u == 0x200e ||
                u == 0x200f || (u >= 0x202a && u <= 0x202e) ||
                (u >= 0x2066 && u <= 0x2069)) return false;
        }
        const QString key = name.toCaseFolded();
        if (names.contains(key)) return false;
        names.insert(key);
        const auto steps = obj.value(QStringLiteral("actions")).toArray();
        if (steps.isEmpty() || steps.size() > 8) return false;
        for (const auto &step : steps) {
            if (!step.isString()) return false;
            const QString id = step.toString();
            if (id != QLatin1String("back") && id != QLatin1String("forward") &&
                id != QLatin1String("nextTab") && id != QLatin1String("copy")) return false;
        }
    }
    return true;
}

DesktopActions::Outcome run(const QJsonArray &macros, int index, const Actions &actions)
{
    if (!validate(macros) || index < 0 || index >= macros.size())
        return {false, UiLanguage::text("快捷动作数据无效。")};
    const auto steps = macros.at(index).toObject().value(QStringLiteral("actions")).toArray();
    for (const auto &step : steps) {
        const auto id = step.toString();
        const Action *fn = id == QLatin1String("back") ? &actions.back :
                           id == QLatin1String("forward") ? &actions.forward :
                           id == QLatin1String("nextTab") ? &actions.nextTab : &actions.copy;
        if (!*fn) return {false, UiLanguage::text("快捷动作不可用。")};
        const auto result = (*fn)();
        if (!result.ok) return result;
    }
    return {true, UiLanguage::text("快捷动作已执行。")};
}

QWidget *createWidget(QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(QStringLiteral("quickDeckMacros"));
    button->setText(UiLanguage::text("快捷动作"));
    button->setAccessibleName(button->text());
    button->setMinimumHeight(44);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    AdaptiveUi::fitButton(button);
    QObject::connect(button, &QToolButton::clicked, button, [button] {
        QJsonArray macros;
        if (!readMacros(&macros)) {
            errorMessage(button, UiLanguage::text("快捷动作数据无效或无法读取。")); return;
        }
        QMenu menu(button);
        menu.setProperty("floatingballSurface", true);
        const bool keyboardMode = PanelKeyboard::active(button->window());
        if (!keyboardMode) {
            menu.setWindowFlag(Qt::WindowDoesNotAcceptFocus);
            menu.setAttribute(Qt::WA_ShowWithoutActivating);
        }
        auto *manage = menu.addAction(UiLanguage::text("管理快捷动作…"));
        if (!macros.isEmpty()) menu.addSeparator();
        for (const auto &entry : macros) {
            QString name = entry.toObject().value(QStringLiteral("name")).toString();
            name.replace(QLatin1Char('&'), QStringLiteral("&&"));
            auto *action = menu.addAction(UiLanguage::text("运行：%1").arg(
                QString(QChar(0x2068)) + name + QChar(0x2069)));
            action->setEnabled(!keyboardMode);
        }
        QAction *chosen = menu.exec(button->mapToGlobal(QPoint(0, button->height())));
        if (!chosen) return;
        if (chosen == manage) { editMacros(button); return; }
        const auto items = menu.actions();
        const int index = items.indexOf(chosen) - 2;
        QJsonArray current;
        if (!readMacros(&current) || current != macros) {
            DesktopActions::showToast(UiLanguage::text("快捷动作已更改，请重新选择。")); return;
        }
        // Never send shortcuts into one of our own windows if the editor or
        // another FloatingBall surface has retained activation.
        if (PanelKeyboard::active(button->window()) || QApplication::activeWindow()) {
            DesktopActions::showToast(UiLanguage::text("请先切换到目标窗口，再打开快捷甲板运行。")); return;
        }
        const Actions actions{DesktopActions::navigateBack, DesktopActions::navigateForward,
                              DesktopActions::nextTab, DesktopActions::copySelection};
        const auto result = run(current, index, actions);
        DesktopActions::showToast(result.message);
    });
    return button;
}
} // namespace QuickDeckMacros
