#include "panelbackdrop.h"
#ifdef Q_OS_WIN
#include "windowssurface_qt.h"
#endif
#include <QGuiApplication>
#include <QPointer>
#include <QThread>
#include <QVariant>
#include <QWidget>

#if !defined(__APPLE__)

#if defined(Q_OS_LINUX) && defined(FLOATINGBALL_WAYLAND_CLIENT) && defined(FLOATINGBALL_QT_GUI_PRIVATE)
#include <QEvent>
#include <QGuiApplication>
#include <QPlatformSurfaceEvent>
#include <QTimer>
#include <atomic>
#include <QWindow>
#include <cmath>
#include <cstring>
#include <wayland-client.h>
#include <qpa/qplatformnativeinterface.h>

namespace {

// ----------------------------------------------------------------------------
// 1. Standard Wayland ext_background_effect_v1 (KDE Plasma 6.6+ / KWin 6.8+)
// ----------------------------------------------------------------------------
static const wl_interface *kEmptyTypes[] = {nullptr};
static const wl_interface *kRegionTypes[] = {&wl_region_interface};

static const wl_message kExtBgSurfaceRequests[] = {
    {"destroy", "", kEmptyTypes},
    {"set_blur_region", "?o", kRegionTypes},
};
static const wl_interface kExtBgSurfaceInterface = {
    "ext_background_effect_surface_v1", 1, 2, kExtBgSurfaceRequests, 0, nullptr
};

static const wl_interface *kExtBgGetTypes[] = {&kExtBgSurfaceInterface, &wl_surface_interface};
static const wl_message kExtBgManagerRequests[] = {
    {"destroy", "", kEmptyTypes},
    {"get_background_effect", "no", kExtBgGetTypes},
};
static const wl_message kExtBgManagerEvents[] = {
    {"capabilities", "u", kEmptyTypes},
};
static const wl_interface kExtBgManagerInterface = {
    "ext_background_effect_manager_v1", 1, 2, kExtBgManagerRequests, 1, kExtBgManagerEvents
};

// ----------------------------------------------------------------------------
// 2. Legacy org_kde_kwin_blur_manager (KDE Plasma 6.0–6.5 fallback)
// ----------------------------------------------------------------------------
static const wl_message kKwinBlurRequests[] = {
    {"commit", "", kEmptyTypes},
    {"set_region", "?o", kRegionTypes},
    {"release", "", kEmptyTypes},
};
static const wl_interface kKwinBlurInterface = {
    "org_kde_kwin_blur", 1, 3, kKwinBlurRequests, 0, nullptr
};

static const wl_interface *kKwinBlurCreateTypes[] = {&kKwinBlurInterface, &wl_surface_interface};
static const wl_interface *kKwinBlurUnsetTypes[] = {&wl_surface_interface};
static const wl_message kKwinBlurManagerRequests[] = {
    {"create", "no", kKwinBlurCreateTypes},
    {"unset", "o", kKwinBlurUnsetTypes},
};
static const wl_interface kKwinBlurManagerInterface = {
    "org_kde_kwin_blur_manager", 1, 2, kKwinBlurManagerRequests, 0, nullptr
};

struct BlurGlobalState : public QObject {
    Q_OBJECT
public:
    wl_display *display = nullptr;
    wl_proxy *extManager = nullptr;
    wl_proxy *kwinManager = nullptr;
    std::atomic<uint32_t> extCapabilities{0};
    bool probed = false;
signals:
    void capabilitiesChanged();
};

BlurGlobalState &blurGlobal()
{
    static BlurGlobalState s;
    return s;
}

struct ExtBgManagerListener {
    void (*capabilities)(void *data, wl_proxy *manager, uint32_t flags);
};

static const ExtBgManagerListener kExtBgListener = {
    [](void *data, wl_proxy *, uint32_t flags) {
        auto *state = static_cast<BlurGlobalState *>(data);
        if (state->extCapabilities.exchange(flags) != flags)
            emit state->capabilitiesChanged();
    }
};

bool ensureBlurBackend(wl_display *display)
{
    if (!display) return false;
    auto &st = blurGlobal();
    if (st.probed && st.display == display)
        return (st.extManager && (st.extCapabilities & 1u)) || st.kwinManager != nullptr;

    st.display = display;
    st.extManager = nullptr;
    st.kwinManager = nullptr;
    st.extCapabilities = 0;
    st.probed = false;

    wl_event_queue *queue = wl_display_create_queue(display);
    if (!queue) return false;
    auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    if (!wrapper) {
        wl_event_queue_destroy(queue);
        return false;
    }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wl_registry *registry = wl_display_get_registry(wrapper);
    if (!registry) {
        wl_proxy_wrapper_destroy(wrapper);
        wl_event_queue_destroy(queue);
        return false;
    }
    static const wl_registry_listener kRegListener = {
        [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
            auto *g = static_cast<BlurGlobalState *>(data);
            if (!g->extManager && std::strcmp(iface, "ext_background_effect_manager_v1") == 0) {
                g->extManager = static_cast<wl_proxy *>(
                    wl_registry_bind(reg, name, &kExtBgManagerInterface, ver >= 1 ? 1 : ver));
                if (g->extManager) {
                    wl_proxy_add_listener(
                        g->extManager,
                        reinterpret_cast<void (**)(void)>(const_cast<ExtBgManagerListener *>(&kExtBgListener)),
                        g);
                }
            } else if (!g->kwinManager && std::strcmp(iface, "org_kde_kwin_blur_manager") == 0) {
                g->kwinManager = static_cast<wl_proxy *>(
                    wl_registry_bind(reg, name, &kKwinBlurManagerInterface, ver >= 1 ? 1 : ver));
            }
        },
        [](void *, wl_registry *, uint32_t) {}
    };
    wl_registry_add_listener(registry, &kRegListener, &st);
    bool ready = wl_display_roundtrip_queue(display, queue) >= 0;
    // Second roundtrip delivers initial ext_background_effect_manager_v1.capabilities event
    if (st.extManager) {
        ready = ready && wl_display_roundtrip_queue(display, queue) >= 0;
        // Move manager back to default queue so future capability updates are harmlessly dispatched
        wl_proxy_set_queue(st.extManager, nullptr);
    }
    if (st.kwinManager) {
        wl_proxy_set_queue(st.kwinManager, nullptr);
    }
    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapper);
    wl_event_queue_destroy(queue);
    if (!ready) {
        if (st.extManager) wl_proxy_destroy(st.extManager);
        if (st.kwinManager) wl_proxy_destroy(st.kwinManager);
        st.extManager = st.kwinManager = nullptr;
        return false;
    }
    st.probed = true;
    return (st.extManager && (st.extCapabilities & 1u)) || st.kwinManager != nullptr;
}

class WaylandBlurFilter final : public QObject
{
public:
    explicit WaylandBlurFilter(QWidget *w)
        : QObject(w), m_widget(w)
    {
        w->installEventFilter(this);
        watchWindow();
        connect(&blurGlobal(), &BlurGlobalState::capabilitiesChanged, this,
                &WaylandBlurFilter::scheduleApply, Qt::QueuedConnection);
    }

    ~WaylandBlurFilter() override
    {
        releaseBlur(false);
    }

    void setBlurEnabled(bool enabled)
    {
        m_enabled = enabled;
        if (!m_enabled) {
            releaseBlur(true);
            publish(false, QStringLiteral("disabled"));
            return;
        }
        scheduleApply();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *ev) override
    {
        if (watched == m_window && ev->type() == QEvent::PlatformSurface) {
            if (static_cast<QPlatformSurfaceEvent *>(ev)->surfaceEventType() ==
                QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
                releaseBlur(false);
                return false;
            }
            scheduleApply();
        } else if (watched == m_widget) {
            switch (ev->type()) {
            case QEvent::WinIdChange:
            case QEvent::Show:
            case QEvent::Resize:
                watchWindow();
                scheduleApply();
                break;
            case QEvent::Hide: {
                const QPointer<QWidget> live = m_widget;
                releaseBlur(false);
                if (m_enabled) publish(false, QStringLiteral("hidden"));
                return live.isNull();
            }
            default:
                break;
            }
        }
        return false;
    }

private:
    void watchWindow()
    {
        auto *window = m_widget->windowHandle();
        if (window == m_window) return;
        releaseBlur(false);
        if (m_window) m_window->removeEventFilter(this);
        m_window = window;
        if (m_window) m_window->installEventFilter(this);
    }

    wl_surface *currentSurface() const
    {
        if (!m_window || !m_window->handle() || !QGuiApplication::platformNativeInterface())
            return nullptr;
        return static_cast<wl_surface *>(
            QGuiApplication::platformNativeInterface()->nativeResourceForWindow(
                QByteArrayLiteral("surface"), m_window));
    }

    void publish(bool active, const QString &status)
    {
        const QPointer<QWidget> widget = m_widget;
        if (!widget) return;
        widget->setProperty("panelBackdropBlurActive", active);
        if (widget) widget->setProperty("panelBackdropBlurStatus", status);
    }

    void scheduleApply()
    {
        if (m_pending || !m_enabled || !m_widget) return;
        m_pending = true;
        QPointer<WaylandBlurFilter> self(this);
        QTimer::singleShot(0, this, [self] {
            if (!self) return;
            self->m_pending = false;
            self->applyNow();
        });
    }

    void releaseBlur(bool clearOnSurface)
    {
        const bool clear = clearOnSurface && m_lastSurface && m_lastSurface == currentSurface();
        if (m_extSurface) {
            if (clear) {
                wl_proxy_marshal_flags(m_extSurface, 1 /*set_blur_region*/, nullptr, 1, 0, nullptr);
            }
            wl_proxy_marshal_flags(m_extSurface, 0 /*destroy*/, nullptr, 1, WL_MARSHAL_FLAG_DESTROY);
            m_extSurface = nullptr;
        }
        if (m_kwinBlur) {
            wl_proxy_marshal_flags(m_kwinBlur, 2 /*release*/, nullptr, 1, WL_MARSHAL_FLAG_DESTROY);
            m_kwinBlur = nullptr;
            if (clear && blurGlobal().kwinManager) {
                wl_proxy_marshal_flags(blurGlobal().kwinManager, 1 /*unset*/, nullptr, 1, 0, m_lastSurface);
            }
        }
        m_lastSurface = nullptr;
        if (clear && m_widget) m_widget->update();
    }

    wl_region *buildRoundedRegion(wl_compositor *compositor) const
    {
        const int requestedInset = m_widget->property("panelBlurInset").isValid()
            ? m_widget->property("panelBlurInset").toInt()
            : 6;
        const int radius = m_widget->property("panelBlurRadius").isValid()
            ? m_widget->property("panelBlurRadius").toInt()
            : 22;
        const int inset = qBound(0, requestedInset, qMin(m_widget->width(), m_widget->height()) / 2);
        const QRect box = m_widget->rect().adjusted(inset, inset, -inset, -inset);
        if (box.width() <= 2 || box.height() <= 2) return nullptr;

        wl_region *region = wl_compositor_create_region(compositor);
        if (!region) return nullptr;
        const int r = qBound(0, radius, qMin(256, qMin(box.width(), box.height()) / 2));
        if (r <= 1) {
            wl_region_add(region, box.x(), box.y(), box.width(), box.height());
        } else {
            if (box.height() > 2 * r) {
                wl_region_add(region, box.x(), box.y() + r, box.width(), box.height() - 2 * r);
            }
            for (int dy = 0; dy < r; ++dy) {
                const double cy = double(r - dy) - 0.5;
                const int dx = static_cast<int>(std::ceil(double(r) - std::sqrt(qMax(0.0, (double(r) * r) - cy * cy))));
                const int rowW = box.width() - 2 * dx;
                if (rowW > 0) {
                    wl_region_add(region, box.x() + dx, box.y() + dy, rowW, 1);
                    wl_region_add(region, box.x() + dx, box.bottom() - dy, rowW, 1);
                }
            }
        }
        return region;
    }

    void applyNow()
    {
        if (!m_enabled || !m_widget || !m_widget->isVisible()) return;
        if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) return;
        auto *wlApp = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
        if (!wlApp || !wlApp->display() || !wlApp->compositor()) return;
        watchWindow();
        auto *surface = currentSurface();
        if (!surface) {
            releaseBlur(false);
            return;
        }

        if (!ensureBlurBackend(wlApp->display())) {
            releaseBlur(true);
            publish(false, QStringLiteral("no-wayland-blur-protocol"));
            return;
        }

        auto &st = blurGlobal();
        const bool useExt = st.extManager && (st.extCapabilities & 1u);
        wl_region *region = buildRoundedRegion(wlApp->compositor());
        if (!region) {
            releaseBlur(true);
            publish(false, QStringLiteral("no-blur-region"));
            return;
        }
        if (m_lastSurface != surface || (useExt ? !m_extSurface : !m_kwinBlur)) {
            releaseBlur(m_lastSurface == surface);
            if (useExt) {
                m_extSurface = wl_proxy_marshal_flags(st.extManager, 1 /* get_background_effect */,
                    &kExtBgSurfaceInterface, 1, 0, nullptr, surface);
            } else {
                m_kwinBlur = wl_proxy_marshal_flags(st.kwinManager, 0 /* create */,
                    &kKwinBlurInterface, 1, 0, nullptr, surface);
            }
            if (m_extSurface || m_kwinBlur) m_lastSurface = surface;
        }
        if (m_extSurface) {
            wl_proxy_marshal_flags(m_extSurface, 1 /* set_blur_region */, nullptr, 1, 0, region);
        } else if (m_kwinBlur) {
            wl_proxy_marshal_flags(m_kwinBlur, 1 /* set_region */, nullptr, 1, 0, region);
            wl_proxy_marshal_flags(m_kwinBlur, 0 /* commit blur */, nullptr, 1, 0);
        }
        wl_region_destroy(region);
        // Qt owns the wl_surface commit, including all other pending surface state.
        m_widget->update();
        if (!m_lastSurface) publish(false, QStringLiteral("effect-unavailable"));
        else publish(true, useExt ? QStringLiteral("wayland-ext-background-effect-v1")
                                  : QStringLiteral("wayland-kwin-blur"));
    }

    QPointer<QWindow> m_window;
    QPointer<QWidget> m_widget;
    wl_proxy *m_extSurface = nullptr;
    wl_proxy *m_kwinBlur = nullptr;
    wl_surface *m_lastSurface = nullptr;
    bool m_enabled = false;
    bool m_pending = false;
};

} // namespace
#include "panelbackdrop.moc"
#endif // Q_OS_LINUX && FLOATINGBALL_WAYLAND_CLIENT && FLOATINGBALL_QT_GUI_PRIVATE

bool PanelBackdrop::supported()
{
    if (!QThread::isMainThread()) return false;
#if defined(Q_OS_LINUX) && defined(FLOATINGBALL_WAYLAND_CLIENT) && defined(FLOATINGBALL_QT_GUI_PRIVATE)
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (auto *wlApp = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr) {
            return ensureBlurBackend(wlApp->display());
        }
    }
#elif defined(Q_OS_WIN)
    return QGuiApplication::platformName() == QLatin1String("windows");
#endif
    return false;
}

bool PanelBackdrop::setEnabled(QWidget *widget, bool enabled)
{
    if (!QThread::isMainThread() || !widget) return false;
    const QPointer<QWidget> live(widget);
    widget->setProperty("panelBackdropBlurEnabled", enabled);
    if (!live) return false;
#if defined(Q_OS_LINUX) && defined(FLOATINGBALL_WAYLAND_CLIENT) && defined(FLOATINGBALL_QT_GUI_PRIVATE)
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        WaylandBlurFilter *filter = nullptr;
        for (QObject *child : widget->children()) {
            filter = dynamic_cast<WaylandBlurFilter *>(child);
            if (filter) break;
        }
        if (!filter && enabled) {
            filter = new WaylandBlurFilter(widget);
        }
        if (filter) {
            filter->setBlurEnabled(enabled);
            return true;
        }
    }
#elif defined(Q_OS_WIN)
    if (WindowsNative::setAcrylicBackdrop(widget, enabled)) return true;
#endif
    widget->setProperty("panelBackdropBlurActive", false);
    if (live) widget->setProperty("panelBackdropBlurStatus", QStringLiteral("unsupported-platform"));
    return false;
}

void PanelBackdrop::setTransientTransform(QWidget *, const QPointF &, qreal, const QPointF &, qreal) {}

void PanelBackdrop::configureAccessoryApp() {}

void PanelBackdrop::configureFloatingSurface(QWidget *widget, bool activateOnShow)
{
    if (!widget) return;
#ifdef Q_OS_WIN
    WindowsNative::configureSurface(widget, activateOnShow);
#else
    if (!activateOnShow) {
        widget->setAttribute(Qt::WA_ShowWithoutActivating, true);
    }
#endif
}

void *PanelBackdrop::installGlobalPointerDownMonitor(QObject *owner, std::function<void(const QPoint &)> callback)
{
#ifdef Q_OS_WIN
    return WindowsNative::installGlobalPointerDownMonitor(owner, std::move(callback));
#else
    Q_UNUSED(owner);
    Q_UNUSED(callback);
    return nullptr;
#endif
}

void PanelBackdrop::removeGlobalPointerDownMonitor(void *token)
{
#ifdef Q_OS_WIN
    WindowsNative::removeGlobalPointerDownMonitor(token);
#else
    Q_UNUSED(token);
#endif
}

#endif
