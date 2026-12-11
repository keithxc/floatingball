#include "capturesettings.h"
#include "adaptive_ui.h"
#include <QFontMetrics>
#include <QFileDialog>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

using namespace CaptureCommands;

namespace {
// Keep the command editor three lines tall. Its own viewport scrolls longer argv.
class ArgumentEditor final : public QPlainTextEdit {
public:
    explicit ArgumentEditor(QWidget *parent) : QPlainTextEdit(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override
    {
        const int inset = 2 * (frameWidth() + qCeil(document()->documentMargin()));
        return QSize(QPlainTextEdit::sizeHint().width(), 3 * fontMetrics().lineSpacing() + inset);
    }
};
} // namespace

CaptureSettings::CaptureSettings(QSettings &settings, QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("captureSettings"));
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    auto *heading = new QLabel(text("title"), this);
    AdaptiveUi::configureWrapLabel(heading);
    box->addWidget(heading);
    auto *hint = new QLabel(text("hint"), this);
    AdaptiveUi::configureWrapLabel(hint);
    box->addWidget(hint);
    m_screenshot = addRow(Action::Screenshot, settings);
    m_recording = addRow(Action::Recording, settings);
}

CaptureSettings::Row CaptureSettings::addRow(Action action, QSettings &settings)
{
    const QString id = action == Action::Screenshot ? QStringLiteral("screenshot")
                                                   : QStringLiteral("recording");
    const QString title = text(action == Action::Screenshot ? "screenshot" : "recording");
    auto *group = new QGroupBox(this);
    group->setAccessibleName(title);
    auto *form = new QVBoxLayout(group);
    auto *caption = new QLabel(title, group);
    QFont headingFont = caption->font();
    headingFont.setBold(true);
    caption->setFont(headingFont);
    AdaptiveUi::configureWrapLabel(caption);
    form->addWidget(caption);
    auto addFieldLabel = [&](const QString &caption, QWidget *field) {
        auto *label = new QLabel(caption, group);
        AdaptiveUi::configureWrapLabel(label);
        label->setBuddy(field);
        form->addWidget(label);
    };
    Row row;
    row.path = new QLineEdit(group);
    row.path->setObjectName(id + QStringLiteral("Executable"));
    row.path->setPlaceholderText(text("reset"));
    row.path->setAccessibleDescription(text("native"));
    row.path->setToolTip(text("native"));
    row.path->setMinimumWidth(0);
    row.path->setMinimumHeight(AdaptiveUi::minControlHeight(row.path->font()));
    row.path->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *pathRow = new QVBoxLayout;
    pathRow->addWidget(row.path);
    auto *browse = new QPushButton(text("browse"), group);
    AdaptiveUi::fitButton(browse);
    pathRow->addWidget(browse, 0, Qt::AlignRight);
    addFieldLabel(text("executable"), row.path);
    form->addLayout(pathRow);
    row.arguments = new ArgumentEditor(group);
    row.arguments->setObjectName(id + QStringLiteral("Arguments"));
    row.arguments->setMinimumWidth(0);
    row.arguments->setTabChangesFocus(true);
    row.arguments->setAccessibleName(text("arguments"));
    addFieldLabel(text("arguments"), row.arguments);
    form->addWidget(row.arguments);
    row.error = new QLabel(group);
    row.error->setObjectName(id + QStringLiteral("Error"));
    AdaptiveUi::configureWrapLabel(row.error);
    form->addWidget(row.error);
    auto *reset = new QPushButton(text("reset"), group);
    reset->setObjectName(id + QStringLiteral("Reset"));
    AdaptiveUi::fitButton(reset);
    form->addWidget(reset);
    bool validArguments = false;
    const Command command = load(settings, action, &validArguments);
    row.path->setText(command.executable);
    // An unreadable executable must not silently become a native-default row on Save.
    row.path->setProperty("invalidStoredCommand", !validArguments && command.executable.isEmpty());
    if (validArguments) row.arguments->setPlainText(formatArguments(command.arguments));
    else row.error->setText(text(command.executable.isEmpty() ? "invalidPath" : "invalidArgs"));
    row.arguments->setEnabled(!command.executable.isEmpty());
    connect(row.path, &QLineEdit::textChanged, this, [row](const QString &path) {
        row.path->setProperty("invalidStoredCommand", false);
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
    row.path->setProperty("invalidStoredCommand", false);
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
    if (row.path->property("invalidStoredCommand").toBool()) {
        error = text("invalidPath");
    } else if (!command->executable.isEmpty()) {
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
                // A text editor exposes its insertion cursor to ensureWidgetVisible().
                // Reveal the invalid field itself, including its center on short viewports.
                const QPoint center = editor->mapTo(scroll->widget(), editor->rect().center());
                const QSize available = scroll->viewport()->size();
                scroll->ensureVisible(center.x(), center.y(),
                                      qMin(editor->width(), available.width()) / 2,
                                      qMin(editor->height(), available.height()) / 2);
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
