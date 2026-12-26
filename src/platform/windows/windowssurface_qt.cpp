#include "windowssurface_qt.h"
#include "windowsnative.h"
#include <QEvent>
#include <QGuiApplication>
#include <QMetaObject>
#include <QPointer>
#include <QScreen>
#include <QThread>
#include <QWidget>
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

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
        if (self && m_widget) m_widget->winId();
        if (self) apply();
    }
    void setBackdrop(bool enabled)
    {
        m_backdropEnabled = enabled;
        m_backdropTouched = true;
        apply();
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
        const auto handle = static_cast<std::uintptr_t>(m_widget->internalWinId());
        setNonActivating(handle, m_nonActivating);
        configureTouchSurface(handle);
        if (m_backdropEnabled) {
            const bool active = applyAcrylicBackdrop(handle, true);
            if (self && m_widget) {
                m_widget->setProperty("panelBackdropBlurActive", active);
                m_widget->setProperty("panelBackdropBlurStatus",
                    active ? QStringLiteral("windows-dwm-acrylic") : QStringLiteral("windows-dwm-unavailable"));
            }
        } else if (m_backdropTouched) {
            applyAcrylicBackdrop(handle, false);
            if (self && m_widget) {
                m_widget->setProperty("panelBackdropBlurActive", false);
                m_widget->setProperty("panelBackdropBlurStatus", QStringLiteral("disabled"));
            }
        }
        if (self) m_applying = false;
    }
    QPointer<QWidget> m_widget;
    bool m_nonActivating = true;
    bool m_backdropEnabled = false;
    bool m_backdropTouched = false;
    bool m_applying = false;
};

SurfaceFilter *ensureFilter(QWidget *widget)
{
    for (auto *child : widget->children()) {
        if (auto *f = dynamic_cast<SurfaceFilter *>(child)) return f;
    }
    return new SurfaceFilter(widget);
}

#ifdef Q_OS_WIN
struct GlobalMouseMonitor {
    QPointer<QObject> owner;
    std::function<void(const QPoint &)> callback;
};

HHOOK g_mouseHook = nullptr;
QList<GlobalMouseMonitor *> g_mouseMonitors;

LRESULT CALLBACK lowLevelMouseProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION && !g_mouseMonitors.isEmpty() &&
        (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN)) {
        const auto *ms = reinterpret_cast<const MSLLHOOKSTRUCT *>(lParam);
        const QPoint physPt(ms->pt.x, ms->pt.y);
        for (GlobalMouseMonitor *m : g_mouseMonitors) {
            if (!m || !m->owner || !m->callback) continue;
            QPointer<QObject> owner = m->owner;
            auto cb = m->callback;
            QMetaObject::invokeMethod(owner, [owner, cb, physPt] {
                if (!owner) return;
                // Convert physical Win32 point to Qt logical screen coordinates.
                QPoint logicalPt = physPt;
                for (QScreen *scr : QGuiApplication::screens()) {
                    const qreal dpr = scr->devicePixelRatio();
                    const QRect g = scr->geometry();
                    const QRect phys(qRound(g.x() * dpr), qRound(g.y() * dpr),
                                     qRound(g.width() * dpr), qRound(g.height() * dpr));
                    if (phys.contains(physPt)) {
                        logicalPt = QPoint(g.x() + qRound((physPt.x() - phys.x()) / dpr),
                                           g.y() + qRound((physPt.y() - phys.y()) / dpr));
                        break;
                    }
                }
                cb(logicalPt);
            }, Qt::QueuedConnection);
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}
#endif
} // namespace

void configureSurface(QWidget *widget, bool activateOnShow)
{
    if (!widget || !QThread::isMainThread()) return;
    if (QGuiApplication::platformName() != QStringLiteral("windows")) {
        widget->setAttribute(Qt::WA_ShowWithoutActivating, !activateOnShow);
        return;
    }
    ensureFilter(widget)->configure(activateOnShow);
}

bool setAcrylicBackdrop(QWidget *widget, bool enabled)
{
    if (!widget || !QThread::isMainThread()) return false;
    if (QGuiApplication::platformName() != QStringLiteral("windows")) return false;
    ensureFilter(widget)->setBackdrop(enabled);
    return true;
}

void *installGlobalPointerDownMonitor(QObject *owner, std::function<void(const QPoint &globalPos)> callback)
{
#ifdef Q_OS_WIN
    if (!owner || !callback || QGuiApplication::platformName() != QStringLiteral("windows"))
        return nullptr;
    if (!g_mouseHook) {
        g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, lowLevelMouseProc, GetModuleHandleW(nullptr), 0);
        if (!g_mouseHook) return nullptr;
    }
    auto *m = new GlobalMouseMonitor();
    m->owner = owner;
    m->callback = std::move(callback);
    g_mouseMonitors.append(m);
    return m;
#else
    Q_UNUSED(owner);
    Q_UNUSED(callback);
    return nullptr;
#endif
}

void removeGlobalPointerDownMonitor(void *token)
{
#ifdef Q_OS_WIN
    auto *m = static_cast<GlobalMouseMonitor *>(token);
    if (!m) return;
    g_mouseMonitors.removeAll(m);
    delete m;
    if (g_mouseMonitors.isEmpty() && g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
#else
    Q_UNUSED(token);
#endif
}
} // namespace WindowsNative
