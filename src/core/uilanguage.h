#pragma once

#include <QLocale>
#include <QString>

namespace UiLanguage {

QString text(const char *source);

// Call on the application thread before constructing controls. Also sets the
// default locale used by feature-local strings. Simplified Chinese uses source
// text and succeeds without a catalog; other languages require a loaded catalog.
// Replaces our previous translator, which is owned by the current application.
bool install(const QLocale &locale);

} // namespace UiLanguage
