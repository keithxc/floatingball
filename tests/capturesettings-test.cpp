#include "capturesettings.h"
#include <QApplication>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QTextStream>

using namespace CaptureCommands;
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
    const QString self = QCoreApplication::applicationFilePath();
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
    const QStringList literals{QString(), QStringLiteral("two words"), QStringLiteral("$HOME; echo no"),
                               QStringLiteral("\"quoted\"")};
    shotArgs->setPlainText(formatArguments(literals));
    check(panel.saveTo(settings) && load(settings, Action::Screenshot).arguments == literals,
          "UI saves exact literal argv");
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
