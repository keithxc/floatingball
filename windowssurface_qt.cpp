#include "windowssurface_qt.h"
#include "windowsnative.h"
#include <QEvent>
#include <QGuiApplication>
#include <QPointer>
#include <QThread>
#include <QWidget>

namespace WindowsNative {
namespace {
class SurfaceFilter final : public QObject {
public:
    explicit SurfaceFilter(QWidget *widget) : QObject(widget), m_widget(widget)
    {
        widget->installEventFilter(this);
    }
    void configure(bool activateOnShow)
    {
        m_nonActivating = !activateOnShow;
        const QPointer<SurfaceFilter> self(this);
        m_widget->setAttribute(Qt::WA_ShowWithoutActivating, m_nonActivating);
        // Create the native surface before its first Show; WinIdChange also
        // reapplies the policy when Qt recreates the HWND after flag changes.
        if (self && m_widget) m_widget->winId();
        if (self) apply();
    }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QPointer<QObject> live(watched);
        if (event->type() == QEvent::WinIdChange || event->type() == QEvent::Show)
            apply();
        return live.isNull();
    }
private:
    void apply()
    {
        if (m_applying || !m_widget || !m_widget->isWindow() || !m_widget->internalWinId()) return;
        m_applying = true;
        const QPointer<SurfaceFilter> self(this);
        setNonActivating(static_cast<std::uintptr_t>(m_widget->internalWinId()), m_nonActivating);
        if (self) m_applying = false;
    }
    QPointer<QWidget> m_widget;
    bool m_nonActivating = true;
    bool m_applying = false;
};
}
void configureSurface(QWidget *widget, bool activateOnShow)
{
    if (!widget || !QThread::isMainThread()) return;
    if (QGuiApplication::platformName() != QStringLiteral("windows")) {
        widget->setAttribute(Qt::WA_ShowWithoutActivating, !activateOnShow);
        return;
    }
    SurfaceFilter *filter = nullptr;
    for (auto *child : widget->children()) {
        filter = dynamic_cast<SurfaceFilter *>(child);
        if (filter) break;
    }
    if (!filter) filter = new SurfaceFilter(widget);
    filter->configure(activateOnShow);
}
} // namespace WindowsNative
