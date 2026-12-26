#include "uilanguage.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QResource>
#include <QScopedValueRollback>
#include <QThread>
#include <QTranslator>

// Keep the resource initializer in the global namespace: the catalogs live in
// a static library and otherwise might not be pulled into the final executable.
static void initializeUiCatalogs()
{
    static const bool initialized = [] {
        Q_INIT_RESOURCE(floatingball_ui_catalogs);
        return true;
    }();
    Q_UNUSED(initialized);
}

namespace {

struct TranslationContext : QObject {
    explicit TranslationContext(QCoreApplication *app) : QObject(app) {}

    // QTranslator removes itself from the application when destroyed. Neither
    // it nor its owner survives the QApplication that installed it.
    QTranslator translator;
    bool installing = false;
};

QString catalogName(const QLocale &locale)
{
    switch (locale.language()) {
    case QLocale::Chinese:
        if (locale.script() == QLocale::TraditionalHanScript
            || locale.territory() == QLocale::Taiwan
            || locale.territory() == QLocale::HongKong
            || locale.territory() == QLocale::Macau)
            return QStringLiteral("zh_TW");
        return QStringLiteral("zh_CN");
    case QLocale::German: return QStringLiteral("de");
    case QLocale::Japanese: return QStringLiteral("ja");
    case QLocale::Korean: return QStringLiteral("ko");
    default: return QStringLiteral("en");
    }
}

} // namespace

namespace UiLanguage {

QString text(const char *source)
{
    return QCoreApplication::translate("FloatingBallUi", source);
}

bool install(const QLocale &locale)
{
    auto *app = QCoreApplication::instance();
    if (!app || QThread::currentThread() != app->thread()) return false;

    // Only the weak reference is static. A subsequent application in the same
    // process gets a fresh context after the previous application's teardown.
    static QPointer<TranslationContext> context;
    if (!context) context = new TranslationContext(app);
    if (context->installing) return false;
    QScopedValueRollback<bool> installing(context->installing, true);

    const QString name = catalogName(locale);
    QLocale effectiveLocale = locale;
    if (locale.language() == QLocale::Chinese)
        effectiveLocale = QLocale(name);
    else if (locale.language() != QLocale::English && name == QStringLiteral("en"))
        effectiveLocale = QLocale(QLocale::English);
    QLocale::setDefault(effectiveLocale);

    initializeUiCatalogs();
    QCoreApplication::removeTranslator(&context->translator);
    // All six locales, including source Chinese, load an embedded catalog. A
    // later load() replaces the previous catalog before it is reinstalled.
    if (!context->translator.load(QStringLiteral(":/i18n/floatingball_%1.qm").arg(name)))
        return false;
    return QCoreApplication::installTranslator(&context->translator);
}

} // namespace UiLanguage
