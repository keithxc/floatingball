#pragma once

#include <QString>

class QWidget;

namespace AdaptiveGuard {
struct Audit;
enum class UpdateState { Idle, Current, Recommended, Critical, Ignored };

QString updateStateName(UpdateState state);
bool updateAvailable(UpdateState state);
// All production surfaces must be destroyed before changing the cached fixture.
// Uses only the application's real serializer, isolated QSettings and singleton.
void seedUpdate(Audit &audit, UpdateState state);
void auditUpdateCard(Audit &audit, QWidget *dialog, UpdateState state, bool routed);
void auditUpdateHome(Audit &audit, QWidget *home, UpdateState state);
void captureUpdate(Audit &audit, QWidget *surface, QWidget *target,
                   const QString &directory, const QString &name);
}
