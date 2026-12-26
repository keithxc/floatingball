#pragma once
#include "capturecommands.h"
#include <QWidget>
#include <QJsonObject>
class QLineEdit;
class QPlainTextEdit;
class QLabel;
class QCheckBox;

class CaptureSettings : public QWidget {
public:
    explicit CaptureSettings(QSettings &settings, QWidget *parent = nullptr);
    void resetDefaults();
    // Validate both rows before writing either one. Dialog Cancel never writes.
    bool saveTo(QSettings &settings);
    // Once imported, later local edits keep requiring exact-command review.
    void setProfile(const QJsonObject &capture, bool imported = true);
    // Approvals contain only validated, action-specific executable/argv pairs.
    bool profile(QJsonObject *capture, bool requireReview = false,
                 QJsonObject *approvedCapture = nullptr);
private:
    struct Row {
        QLineEdit *path = nullptr;
        QPlainTextEdit *arguments = nullptr;
        QLabel *error = nullptr;
        QCheckBox *review = nullptr;
        QString actionKey;
    };
    Row addRow(CaptureCommands::Action action, QSettings &settings);
    static void resetRow(const Row &row);
    bool readRow(const Row &row, CaptureCommands::Command *command);
    void updateReview(const Row &row);
    QJsonObject m_trustedCommands;
    bool m_imported = false;
    Row m_screenshot;
    Row m_recording;
};
