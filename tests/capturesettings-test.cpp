#include "capturesettings.h"
#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QTextStream>

using namespace CaptureCommands;
namespace {
QVariantMap snapshot(QSettings &settings)
{
    QVariantMap values;
    for (const QString &key : settings.allKeys()) values.insert(key, settings.value(key));
    return values;
}
void badStoredConfigTests(const QString &directory, const QString &executable,
                         const std::function<void(bool, const char *)> &check)
{
    QSettings settings(directory + QStringLiteral("/bad-config.ini"), QSettings::IniFormat);
    for (Action action : {Action::Screenshot, Action::Recording}) {
        const QString id = action == Action::Screenshot ? QStringLiteral("screenshot") : QStringLiteral("recording");
        const QString prefix = QStringLiteral("capture/") + id + QLatin1Char('/');
        const auto seed = [&] {
            save(settings, Action::Screenshot, {executable, {QStringLiteral("--shot")}});
            save(settings, Action::Recording, {executable, {QStringLiteral("--record")}});
        };
        const auto rejectWithoutChanges = [&] {
            const auto before = snapshot(settings);
            CaptureSettings panel(settings);
            auto *error = panel.findChild<QLabel *>(id + QStringLiteral("Error"));
            check(error && !error->text().isEmpty(), "bad stored row initially reports an error");
            check(!panel.saveTo(settings), "bad stored row blocks Save for either action");
            check(snapshot(settings) == before, "bad stored row never partially saves either action");
            auto *reset = panel.findChild<QPushButton *>(id + QStringLiteral("Reset"));
            check(reset != nullptr, "invalid stored row has explicit reset");
            if (reset) reset->click();
            check(snapshot(settings) == before, "resetting bad stored row waits for Save");
            check(panel.saveTo(settings), "explicit reset repairs malformed stored row");
            bool valid = false;
            check(load(settings, action, &valid).executable.isEmpty() && valid,
                  "explicit reset restores valid native defaults");
            const Action other = action == Action::Screenshot ? Action::Recording : Action::Screenshot;
            check(load(settings, other).executable == executable, "repair preserves the other capture command");
        };
        for (const QVariant &invalid : {QVariant(7), QVariant(true), QVariant(QStringList{executable})}) {
            seed();
            settings.setValue(prefix + QStringLiteral("executable"), invalid);
            rejectWithoutChanges();
        }
        for (const QVariant &invalid : {QVariant(7), QVariant(QStringLiteral("[\"ok\",false]")),
                 QVariant(QStringLiteral("[\"\\u0000\"]")), QVariant(QStringLiteral("{broken"))}) {
            seed();
            settings.setValue(prefix + QStringLiteral("arguments"), invalid);
            rejectWithoutChanges();
        }
        seed();
        settings.remove(prefix + QStringLiteral("arguments"));
        rejectWithoutChanges();
        seed();
        settings.remove(prefix + QStringLiteral("executable"));
        rejectWithoutChanges();
    }
}
} // namespace
int main(int argc, char **argv)
{
    // Use an offscreen viewport so validation can exercise keyboard focus and scrolling.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    int failures = 0;
    auto check = [&](bool ok, const char *message) {
        if (!ok) { QTextStream(stderr) << "FAIL: " << message << '\n'; ++failures; }
    };
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary settings available");
    QSettings settings(temporary.filePath(QStringLiteral("capture.ini")), QSettings::IniFormat);
    const QString self = temporary.filePath(QStringLiteral("private capture fixture.exe"));
    QFile fixture(self);
    check(fixture.open(QIODevice::WriteOnly), "create private executable metadata fixture");
    fixture.write("fixture only; never executed\n");
    fixture.close();
    check(fixture.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner),
          "mark private fixture executable");
    badStoredConfigTests(temporary.path(), self, check);
    save(settings, Action::Screenshot, {self, {QStringLiteral("--shot")}});
    save(settings, Action::Recording, {self, {QStringLiteral("--record")}});
    {
        CaptureSettings cancelled(settings);
        cancelled.resetDefaults();
    }
    check(load(settings, Action::Screenshot).arguments == QStringList{QStringLiteral("--shot")} &&
          load(settings, Action::Recording).arguments == QStringList{QStringLiteral("--record")},
          "closing after global defaults preserves both saved commands");
    QScrollArea scroll;
    CaptureSettings panel(settings);
    scroll.setWidget(&panel);
    scroll.resize(580, 200);
    scroll.show();
    app.processEvents();
    auto *shot = panel.findChild<QLineEdit *>(QStringLiteral("screenshotExecutable"));
    auto *record = panel.findChild<QLineEdit *>(QStringLiteral("recordingExecutable"));
    auto *shotArgs = panel.findChild<QPlainTextEdit *>(QStringLiteral("screenshotArguments"));
    auto *recordArgs = panel.findChild<QPlainTextEdit *>(QStringLiteral("recordingArguments"));
    check(shot && record && shotArgs && recordArgs, "independent accessible editors exist");
    if (!shot || !record || !shotArgs || !recordArgs) return 1;
    shotArgs->setPlainText(QStringLiteral("[\"changed\"]"));
    record->setText(QStringLiteral("relative-program"));
    check(!panel.saveTo(settings), "invalid recording blocks save");
    check(panel.focusWidget() == record, "path error focuses the invalid executable");
    check(load(settings, Action::Screenshot).arguments == QStringList{QStringLiteral("--shot")},
          "invalid second row does not partially save first row");
    record->setText(self);
    recordArgs->setPlainText(QStringLiteral("[7]"));
    check(!panel.saveTo(settings), "non string argv blocks save");
    check(panel.focusWidget() == recordArgs, "invalid JSON focuses the argument editor");
    check(scroll.viewport()->rect().contains(recordArgs->mapTo(scroll.viewport(), recordArgs->rect().center())),
          "the invalid argument editor is visible in the scrolled settings");
    recordArgs->setPlainText(QStringLiteral("[]"));
    const QStringList literals{QString(), QStringLiteral("two words"), QStringLiteral("$HOME; literal"),
        QStringLiteral("\"quoted\""), QStringLiteral("C:\\trailing slash\\"),
        QStringLiteral("line\nbreak"), QStringLiteral("繁體中文 😀")};
    const QStringList recordingLiterals{QStringLiteral("--record"), QString(),
        temporary.filePath(QStringLiteral("record path with spaces 'quote' $literal.mp4")),
        QStringLiteral("\\\"literal\\"), QStringLiteral("\t\r\n")};
    shotArgs->setPlainText(formatArguments(literals));
    recordArgs->setPlainText(formatArguments(recordingLiterals));
    check(panel.saveTo(settings) && load(settings, Action::Screenshot).arguments == literals
          && load(settings, Action::Recording).arguments == recordingLiterals,
          "UI saves exact literal screenshot and recording argv");
    settings.sync();
    {
        QSettings reloaded(settings.fileName(), QSettings::IniFormat);
        CaptureSettings reopened(reloaded);
        for (const QString &id : {QStringLiteral("screenshot"), QStringLiteral("recording")}) {
            auto *args = reopened.findChild<QPlainTextEdit *>(id + QStringLiteral("Arguments"));
            QStringList decoded;
            check(args && parseArguments(args->toPlainText(), &decoded)
                  && decoded == (id == QStringLiteral("screenshot") ? literals : recordingLiterals),
                  "reopened UI preserves literal argv including record paths");
        }
    }
    panel.findChild<QPushButton *>(QStringLiteral("screenshotReset"))->click();
    check(shot->text().isEmpty() && !shotArgs->isEnabled(), "screenshot reset disables argv");
    check(record->text() == self, "screenshot reset preserves recording editor");
    check(load(settings, Action::Screenshot).executable == self, "reset waits for Save");
    check(panel.saveTo(settings) && load(settings, Action::Screenshot).executable.isEmpty()
          && load(settings, Action::Recording).executable == self, "reset persists independently");
    shot->setText(self);
    shotArgs->setPlainText(QStringLiteral("[]"));
    panel.findChild<QPushButton *>(QStringLiteral("recordingReset"))->click();
    check(panel.saveTo(settings) && load(settings, Action::Screenshot).executable == self
          && load(settings, Action::Recording).executable.isEmpty(), "recording reset preserves screenshot");
    record->setText(self);
    check(panel.saveTo(settings), "configure both actions");
    recordArgs->setPlainText(QStringLiteral("not JSON"));
    panel.resetDefaults();
    check(shot->text().isEmpty() && record->text().isEmpty() &&
          shotArgs->toPlainText() == QStringLiteral("[]") && recordArgs->toPlainText() == QStringLiteral("[]"),
          "global defaults clear both editors including invalid edits");
    check(panel.saveTo(settings) && load(settings, Action::Screenshot).executable.isEmpty() &&
          load(settings, Action::Recording).executable.isEmpty(), "saving global defaults restores native capture");
    return failures ? 1 : 0;
}
