#include "capturesettings.h"
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

using namespace CaptureCommands;

CaptureSettings::CaptureSettings(QSettings &settings, QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("captureSettings"));
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    auto *heading = new QLabel(text("title"), this);
    box->addWidget(heading);
    auto *hint = new QLabel(text("hint"), this);
    hint->setWordWrap(true);
    box->addWidget(hint);
    m_screenshot = addRow(Action::Screenshot, settings);
    m_recording = addRow(Action::Recording, settings);
}

CaptureSettings::Row CaptureSettings::addRow(Action action, QSettings &settings)
{
    const QString id = action == Action::Screenshot ? QStringLiteral("screenshot")
                                                   : QStringLiteral("recording");
    auto *group = new QGroupBox(text(action == Action::Screenshot ? "screenshot" : "recording"), this);
    auto *form = new QFormLayout(group);
    Row row;
    row.path = new QLineEdit(group);
    row.path->setObjectName(id + QStringLiteral("Executable"));
    row.path->setPlaceholderText(text("native"));
    auto *pathRow = new QHBoxLayout;
    pathRow->addWidget(row.path);
    auto *browse = new QPushButton(text("browse"), group);
    pathRow->addWidget(browse);
    form->addRow(text("executable"), pathRow);
    row.arguments = new QPlainTextEdit(group);
    row.arguments->setObjectName(id + QStringLiteral("Arguments"));
    row.arguments->setMaximumHeight(65);
    row.arguments->setTabChangesFocus(true);
    row.arguments->setAccessibleName(text("arguments"));
    form->addRow(text("arguments"), row.arguments);
    row.error = new QLabel(group);
    row.error->setObjectName(id + QStringLiteral("Error"));
    row.error->setWordWrap(true);
    form->addRow(row.error);
    auto *reset = new QPushButton(text("reset"), group);
    reset->setObjectName(id + QStringLiteral("Reset"));
    form->addRow(reset);
    bool validArguments = false;
    const Command command = load(settings, action, &validArguments);
    row.path->setText(command.executable);
    if (validArguments) row.arguments->setPlainText(formatArguments(command.arguments));
    else row.error->setText(text("invalidArgs"));
    row.arguments->setEnabled(!command.executable.isEmpty());
    connect(row.path, &QLineEdit::textChanged, this, [row](const QString &path) {
        row.arguments->setEnabled(!path.isEmpty());
        row.error->clear();
    });
    connect(row.arguments, &QPlainTextEdit::textChanged, this, [row] { row.error->clear(); });
    connect(browse, &QPushButton::clicked, this, [this, row] {
        const QString file = QFileDialog::getOpenFileName(this, text("executable"), row.path->text());
        if (!file.isEmpty()) row.path->setText(file);
    });
    connect(reset, &QPushButton::clicked, this, [row] { resetRow(row); });
    layout()->addWidget(group);
    return row;
}

void CaptureSettings::resetRow(const Row &row)
{
    row.path->clear();
    row.arguments->setPlainText(QStringLiteral("[]"));
    row.error->clear();
}

void CaptureSettings::resetDefaults()
{
    resetRow(m_screenshot);
    resetRow(m_recording);
}

bool CaptureSettings::readRow(const Row &row, Command *command)
{
    command->executable = row.path->text();
    command->arguments.clear();
    QString error;
    QWidget *editor = row.path;
    if (!command->executable.isEmpty()) {
        if (!parseArguments(row.arguments->toPlainText(), &command->arguments)) {
            error = text("invalidArgs");
            editor = row.arguments;
        } else {
            error = validate(*command);
        }
    }
    row.error->setText(error);
    if (!error.isEmpty()) {
        editor->setFocus();
        for (auto *ancestor = parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
            if (auto *scroll = qobject_cast<QScrollArea *>(ancestor)) {
                scroll->ensureWidgetVisible(editor);
                break;
            }
        }
    }
    return error.isEmpty();
}

bool CaptureSettings::saveTo(QSettings &settings)
{
    Command screenshot, recording;
    if (!readRow(m_screenshot, &screenshot) || !readRow(m_recording, &recording)) return false;
    save(settings, Action::Screenshot, screenshot);
    save(settings, Action::Recording, recording);
    return true;
}
