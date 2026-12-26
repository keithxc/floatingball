#pragma once

#include "capturecommands.h"
#include <QJsonObject>

namespace ProfileValidation {
inline constexpr int maxScreens = 128;
struct CaptureAction {
    const char *name;
    CaptureCommands::Action action;
};
inline constexpr CaptureAction captureActions[] = {
    {"screenshot", CaptureCommands::Action::Screenshot},
    {"recording", CaptureCommands::Action::Recording}
};
enum class CommandPolicy { Imported, LocalEdit };

QString text(const char *source);
bool fail(QString *error, const QString &message);
void clearError(QString *error);
QString settingsKeyIdentity(const QString &key);
QJsonObject commandJson(const CaptureCommands::Command &command);
// Structure and size checks only; callers must enforce policy and filesystem
// validity before trusting or persisting the result.
bool parseCommand(const QJsonValue &value, CaptureCommands::Command *command);
bool validateProfile(const QJsonObject &profile, CommandPolicy policy,
                     const QJsonObject &trustedCapture, QString *error);
// Call only after validateProfile; approval never relaxes imported policy.
bool checkApprovals(const QJsonObject &capture, const QJsonObject &trusted,
                    const QJsonObject &approved, QString *error);
} // namespace ProfileValidation
