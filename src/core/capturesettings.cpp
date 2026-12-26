#include "capturesettings.h"
#include "adaptive_ui.h"
#include "uilanguage.h"
#include "orbfacestudio.h"
#include <QJsonArray>
#include <QJsonDocument>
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
QJsonObject commandJson(const Command &command)
{
    return {{QStringLiteral("executable"), command.executable},
            {QStringLiteral("arguments"), QJsonArray::fromStringList(command.arguments)}};
}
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
    row.actionKey = id;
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
    if (validArguments && validate(command).isEmpty())
        m_trustedCommands.insert(id, commandJson(command));
    row.review = new OrbSettingsCheckBox(
        UiLanguage::text("我已检查此导入命令的完整路径和参数，允许保存"), group);
    row.review->setObjectName(id + QStringLiteral("ImportReview"));
    row.review->hide();
    form->addWidget(row.review);
    row.arguments->setEnabled(!command.executable.isEmpty());
    connect(row.path, &QLineEdit::textChanged, this, [row](const QString &path) {
        row.path->setProperty("invalidStoredCommand", false);
        row.arguments->setEnabled(!path.isEmpty());
        row.error->clear();
    });
    auto changed = [this, row] {
        row.error->clear();
        row.review->setChecked(false);
        updateReview(row);
    };
    connect(row.path, &QLineEdit::textChanged, this, changed);
    connect(row.arguments, &QPlainTextEdit::textChanged, this, changed);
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

void CaptureSettings::updateReview(const Row &row)
{
    Command command{row.path->text(), {}};
    const bool parsed = parseArguments(row.arguments->toPlainText(), &command.arguments);
    row.review->setVisible(m_imported && !command.executable.isEmpty()
                          && (!parsed || m_trustedCommands.value(row.actionKey) != commandJson(command)));
}

void CaptureSettings::setProfile(const QJsonObject &capture, bool imported)
{
    m_imported = m_imported || imported;
    const auto set = [this, &capture](const Row &row, const char *key) {
        const QJsonObject command = capture.value(QLatin1String(key)).toObject();
        row.path->setText(command.value(QStringLiteral("executable")).toString());
        row.path->setProperty("invalidStoredCommand", false);
        row.arguments->setPlainText(QString::fromUtf8(QJsonDocument(
            command.value(QStringLiteral("arguments")).toArray()).toJson(QJsonDocument::Indented)));
        row.arguments->setEnabled(!row.path->text().isEmpty());
        row.error->clear();
        row.review->setChecked(false);
        updateReview(row);
    };
    set(m_screenshot, "screenshot");
    set(m_recording, "recording");
}

bool CaptureSettings::profile(QJsonObject *capture, bool requireReview, QJsonObject *approvedCapture)
{
    if (approvedCapture) *approvedCapture = {};
    Command screenshot, recording;
    // Validate both rows before producing approvals or writing either action.
    const bool screenshotValid = readRow(m_screenshot, &screenshot);
    const bool recordingValid = readRow(m_recording, &recording);
    if (!screenshotValid || !recordingValid) return false;
    if (requireReview && m_imported) {
        for (const auto &entry : {qMakePair(m_screenshot, screenshot), qMakePair(m_recording, recording)}) {
            if (entry.second.executable.isEmpty()
                || m_trustedCommands.value(entry.first.actionKey) == commandJson(entry.second)) continue;
            if (!entry.first.review->isChecked()) {
                entry.first.error->setText(UiLanguage::text("请先检查路径和参数，并明确确认此导入命令。"));
                entry.first.review->setFocus();
                for (auto *ancestor = parentWidget(); ancestor; ancestor = ancestor->parentWidget()) {
                    if (auto *scroll = qobject_cast<QScrollArea *>(ancestor)) {
                        scroll->ensureWidgetVisible(entry.first.review);
                        break;
                    }
                }
                return false;
            }
        }
    }
    *capture = {{QStringLiteral("screenshot"), commandJson(screenshot)},
                {QStringLiteral("recording"), commandJson(recording)}};
    if (approvedCapture) {
        for (const auto &entry : {qMakePair(m_screenshot, screenshot), qMakePair(m_recording, recording)}) {
            if (entry.second.executable.isEmpty()) continue;
            // Normal authoring is local consent. After an import, only a checked
            // review can approve a novel command; saved same-action trust is
            // handled independently by Profile::apply().
            if (!m_imported || entry.first.review->isChecked())
                approvedCapture->insert(entry.first.actionKey, commandJson(entry.second));
        }
    }
    return true;
}

bool CaptureSettings::saveTo(QSettings &settings)
{
    QJsonObject capture;
    if (!profile(&capture, true)) return false;
    const auto command = [&capture](const char *key) {
        const auto row = capture.value(QLatin1String(key)).toObject();
        Command result{row.value(QStringLiteral("executable")).toString(), {}};
        for (const auto &argument : row.value(QStringLiteral("arguments")).toArray())
            result.arguments.append(argument.toString());
        return result;
    };
    const Command screenshot = command("screenshot");
    const Command recording = command("recording");
    save(settings, Action::Screenshot, screenshot);
    save(settings, Action::Recording, recording);
    return true;
}
