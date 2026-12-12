#include "motionpreferences.h"
#include "adaptive_ui.h"
#include "uilanguage.h"

#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QPointer>
#include <QSettings>
#include <QStyle>
#include <QStyleHints>
#include <QTimer>

#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
#include <QAccessibilityHints>
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef Q_OS_MACOS
bool floatingballNativeReducedMotion();
#endif

namespace {
QString validToken(const QString &token)
{
    if (token == QLatin1String("reduced") || token == QLatin1String("full")) return token;
    return QStringLiteral("system");
}

bool systemReduced()
{
    // Offscreen tests only use the in-process style; never inspect native hosts.
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        if (const auto *hints = QGuiApplication::styleHints()->accessibility())
            return hints->motionPreference() == Qt::MotionPreference::ReducedMotion;
#endif
#ifdef Q_OS_MACOS
        return floatingballNativeReducedMotion();
#elif defined(Q_OS_WIN)
        BOOL enabled = TRUE;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
            return !enabled;
#endif
    }
    const auto *style = QApplication::style();
    return style && (!style->styleHint(QStyle::SH_Widget_Animate)
                     || style->styleHint(QStyle::SH_Widget_Animation_Duration) == 0);
}

class MotionPicker final : public QComboBox
{
public:
    explicit MotionPicker(QWidget *parent) : QComboBox(parent)
    {
        setObjectName(QStringLiteral("motionPreference"));
        addItem(QString(), QStringLiteral("system"));
        addItem(QString(), QStringLiteral("reduced"));
        addItem(QString(), QStringLiteral("full"));
        retranslate();
        AdaptiveUi::fitComboBox(this);
    }
protected:
    void changeEvent(QEvent *event) override
    {
        QComboBox::changeEvent(event);
        if (event->type() == QEvent::LanguageChange) retranslate();
    }
private:
    void retranslate()
    {
        setItemText(0, UiLanguage::text("跟随系统"));
        setItemText(1, UiLanguage::text("减少动态效果"));
        setItemText(2, UiLanguage::text("完整动态效果"));
        setAccessibleName(UiLanguage::text("动态效果"));
        const QString description = UiLanguage::text("选择跟随系统、减少动态效果或完整动态效果。减少动态效果会关闭装饰动画，但保留长按与停留计时。");
        setAccessibleDescription(description);
        setToolTip(description);
    }
};
} // namespace

MotionPreferences *MotionPreferences::instance()
{
    static QPointer<MotionPreferences> preferences;
    if (!preferences) preferences = new MotionPreferences(qApp);
    return preferences;
}

MotionPreferences::MotionPreferences(QObject *parent) : QObject(parent)
{
    readSaved();
    refreshSystem();
    qApp->installEventFilter(this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
    if (const auto *hints = QGuiApplication::styleHints()->accessibility())
        connect(hints, &QAccessibilityHints::motionPreferenceChanged,
                this, [this] { refreshSystem(); });
#endif
    // Older Qt/platform APIs have no portable change signal. Poll only the
    // read-only OS/style hint, never QSettings or disk on animation/paint paths.
    auto *poll = new QTimer(this);
    poll->setInterval(1000);
    connect(poll, &QTimer::timeout, this, &MotionPreferences::refreshSystem);
    poll->start();
}

bool MotionPreferences::reduced()
{
    return instance()->m_reduced;
}

QComboBox *MotionPreferences::createPicker(QWidget *parent)
{
    auto *preferences = instance();
    preferences->readSaved();
    auto *picker = new MotionPicker(parent);
    const QString token = preferences->m_preview.isEmpty() ? preferences->m_saved : preferences->m_preview;
    picker->setCurrentIndex(picker->findData(token));
    return picker;
}

void MotionPreferences::setPreview(const QString &token)
{
    auto *preferences = instance();
    preferences->m_preview = validToken(token);
    preferences->resolve();
}

void MotionPreferences::clearPreview()
{
    auto *preferences = instance();
    preferences->m_preview.clear();
    preferences->readSaved();
    preferences->refreshSystem();
}

void MotionPreferences::readSaved()
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setFallbacksEnabled(false);
    m_saved = validToken(settings.value(QStringLiteral("accessibility/motion")).toString());
    resolve();
}

void MotionPreferences::refreshSystem()
{
    m_systemReduced = systemReduced();
    resolve();
}

void MotionPreferences::resolve()
{
    const QString token = m_preview.isEmpty() ? m_saved : m_preview;
    const bool next = token == QLatin1String("reduced")
        || (token == QLatin1String("system") && m_systemReduced);
    if (next == m_reduced) return;
    m_reduced = next;
    emit changed();
}

bool MotionPreferences::eventFilter(QObject *object, QEvent *event)
{
    if ((object == qApp && event->type() == QEvent::ApplicationStateChange)
        || event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange)
        refreshSystem();
    return QObject::eventFilter(object, event);
}
