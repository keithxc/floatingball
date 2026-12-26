#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

class QSettings;

namespace Profile {
constexpr qsizetype maxBytes = 256 * 1024;
constexpr double minPanelTintOpacity = 0.10;
constexpr double maxPanelTintOpacity = 0.88;
constexpr double defaultPanelTintOpacity = 0.58;
constexpr bool defaultPanelBlurEnabled = true;
// JSON v1: updates and its autoCheckUpdates member are optional. Older profiles
// restore automatic checks to this default; explicit values must be booleans.
constexpr bool defaultAutoCheckUpdates = true;

bool read(QSettings &settings, QJsonObject *profile, QString *error);
bool decode(const QByteArray &bytes, QJsonObject *profile, QString *error);
// Imported commands are checked strictly. A novel nonempty command requires an
// exact, action-specific approval from the local UI in approvedCapture. Existing
// valid local commands may be preserved unchanged for the same action only.
// Neither validation nor persistence launches a command.
bool apply(QSettings &settings, const QJsonObject &profile, QString *error,
           const QJsonObject &approvedCapture = {});

// For Settings authoring only, never for imported data. This retains the existing
// CaptureCommands literal-argv contract (including locally entered newlines).
// An import session must continue using decode()/apply(), with explicit consent.
bool validateLocalEdit(const QJsonObject &profile, QString *error);
bool applyLocalEdit(QSettings &settings, const QJsonObject &profile, QString *error);
}
