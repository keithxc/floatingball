#pragma once
#include "capturecommands.h"
#include <QWidget>
class QLineEdit;
class QPlainTextEdit;
class QLabel;

class CaptureSettings : public QWidget {
public:
    explicit CaptureSettings(QSettings &settings, QWidget *parent = nullptr);
    void resetDefaults();
    // Validate both rows before writing either one. Dialog Cancel never writes.
    bool saveTo(QSettings &settings);
private:
    struct Row {
        QLineEdit *path = nullptr;
        QPlainTextEdit *arguments = nullptr;
        QLabel *error = nullptr;
    };
    Row addRow(CaptureCommands::Action action, QSettings &settings);
    static void resetRow(const Row &row);
    bool readRow(const Row &row, CaptureCommands::Command *command);
    Row m_screenshot;
    Row m_recording;
};
