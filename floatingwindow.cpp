#include "floatingwindow.h"
#include "panelbackdrop.h"
#include <QAction>
#include <QApplication>
#include <QDynamicPropertyChangeEvent>
#include <QEventLoop>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QRadialGradient>
#include <QRectF>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QWidget>

namespace {
struct PanelAppearanceState {
    bool previewActive = false;
    double previewOpacity = 0.58;
    bool previewBlur = true;
    bool refreshing = false;
    bool stylesPending = false;
    bool blurPending = false;
};

PanelAppearanceState &panelAppearanceState()
{
    static PanelAppearanceState state;
    return state;
}

void refreshPanelStyle(QPointer<QWidget> widget)
{
    if (!widget) return;
    const auto source = widget->property("panelStyleTemplate").toString();
    if (source.isEmpty()) return;
    const bool reduced = widget->window()->property("panelBackdropReduceTransparency").toBool();
    const int alpha = reduced ? 245 : qRound(FloatingWindow::panelOpacity() * 255);
    QString style = source;
    style.replace(QStringLiteral("@panelTint@"), QStringLiteral("rgba(14,16,22,%1)").arg(alpha));
    if (widget->styleSheet() == style) return;
    widget->setStyleSheet(style);
    if (widget) widget->ensurePolished();
    if (widget) widget->setAttribute(Qt::WA_StyledBackground, true);
    if (widget) widget->update();
}

QList<QPointer<QWidget>> guardedWidgets(const QList<QWidget *> &widgets)
{
    QList<QPointer<QWidget>> live;
    for (auto *w : widgets) live.append(w);
    return live;
}

void refreshPanelAppearance(bool styles, bool blur)
{
    auto &state = panelAppearanceState();
    state.stylesPending |= styles;
    state.blurPending |= blur;
    if (state.refreshing) return;
    state.refreshing = true;
    while (state.stylesPending || state.blurPending) {
        const bool refreshBlur = state.blurPending;
        state.blurPending = false;
        if (refreshBlur) {
            for (const auto &w : guardedWidgets(QApplication::topLevelWidgets())) {
                if (w && w->property("panelOpacityManaged").toBool())
                    PanelBackdrop::setEnabled(w, FloatingWindow::panelBlurEnabled());
            }
        }
        // Native blur can synchronously change reduced-transparency properties
        // or invoke another preview. Settle the latest backdrop before styling.
        if (state.blurPending) continue;
        const bool refreshStyles = state.stylesPending;
        state.stylesPending = false;
        if (!refreshStyles) continue;
        for (const auto &w : guardedWidgets(QApplication::topLevelWidgets())) {
            if (!w) continue;
            if (w->property("panelOpacityManaged").toBool() &&
                !QGuiApplication::platformName().startsWith(QStringLiteral("wayland")))
                w->setWindowOpacity(1.0);
            refreshPanelStyle(w);
            if (w) {
                for (const auto &child : guardedWidgets(w->findChildren<QWidget *>()))
                    refreshPanelStyle(child);
            }
        }
    }
    state.refreshing = false;
}

class PanelAppearanceFilter final : public QObject {
public:
    explicit PanelAppearanceFilter(QWidget *widget) : QObject(widget) { widget->installEventFilter(this); }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::DynamicPropertyChange &&
            static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "panelBackdropReduceTransparency") {
            QPointer<QWidget> widget = static_cast<QWidget *>(watched);
            refreshPanelAppearance(true, false);
            return widget.isNull();
        }
        return false;
    }
};
} // namespace

#ifdef FLOATINGBALL_LAYER_SHELL
#include <LayerShellQt/Window>
#include <QEvent>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QScreen>
#include <QScopeGuard>
#include <QTimer>
#include <QWindow>
#include <climits>

namespace {
class WaylandFloatingSurface : public QObject {
public:
    WaylandFloatingSurface(QWidget *widget, bool activateOnShow)
        : QObject(widget), widget(widget), activateOnShow(activateOnShow)
    {
        widget->winId();
        surface = LayerShellQt::Window::get(widget->windowHandle());
        // Use KWin's recognized "utility" layer-shell scope (WindowType::Utility, not
        // WindowType::Normal) so KWin tiling scripts such as Krohnkite 0.9.11+ never
        // adopt and center floatingball layer surfaces, and KWin's normal-window
        // scale/fade effects skip them without triggering fadingpopups' slow close fade.
        surface->setScope(FloatingWindow::waylandLayerScope());
        surface->setLayer(LayerShellQt::Window::LayerOverlay);
        surface->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                            LayerShellQt::Window::AnchorLeft);
        surface->setExclusiveZone(-1);
        surface->setKeyboardInteractivity(
            activateOnShow ? LayerShellQt::Window::KeyboardInteractivityOnDemand
                           : LayerShellQt::Window::KeyboardInteractivityNone);
        surface->setActivateOnShow(activateOnShow);
        widget->installEventFilter(this);
        if (QWindow *win = widget->windowHandle()) {
            // Installed after LayerShellQt::Window::get so our filter runs first (LIFO)
            // on QWindow::Show / SurfaceCreated, syncing the widget's final size, margins,
            // and screen BEFORE QPlatformWindow::setVisible creates zwlr_layer_surface_v1.
            win->installEventFilter(this);
        }
        sync(false, false);
    }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QPointer<QObject> live(watched);
        if (!widget || !surface) return false;
        if (watched == widget->windowHandle()) {
            if (event->type() == QEvent::Show) {
                sync(true, false);
            } else if (event->type() == QEvent::PlatformSurface) {
                if (static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
                    QPlatformSurfaceEvent::SurfaceCreated) {
                    sync(true, false);
                }
            } else if (event->type() == QEvent::Move || event->type() == QEvent::Resize) {
                sync(false, widget->isVisible());
            }
            return live.isNull();
        }
        const bool isBall = (QByteArray(widget->metaObject()->className()) == "FloatingBall");
        if (!isBall && event->type() == QEvent::WindowBlocked) {
            surface->setLayer(LayerShellQt::Window::LayerBottom);
            if (widget->isVisible() && widget->windowHandle()) {
                widget->update();
                widget->windowHandle()->requestUpdate();
            }
        } else if (!isBall && event->type() == QEvent::WindowUnblocked) {
            surface->setLayer(LayerShellQt::Window::LayerOverlay);
            if (widget->isVisible() && widget->windowHandle()) {
                widget->update();
                widget->windowHandle()->requestUpdate();
            }
        }
        if (event->type() == QEvent::Close) {
            surfaceClosed = true;
        } else if (event->type() == QEvent::Hide) {
            // Hiding destroys the native zwlr_layer_surface_v1; the next show() will
            // map cleanly on the current screen without a redundant second remap.
            surfaceClosed = false;
        }
        if (event->type() == QEvent::Move || event->type() == QEvent::Resize)
            sync(false);
        else if (event->type() == QEvent::Show)
            sync(true);
        else if (event->type() == QEvent::DynamicPropertyChange &&
                 static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "floatingballAssignedScreen")
            sync(true);
        return live.isNull();
    }
private:
    void sync(bool force = false, bool allowRemap = true)
    {
        if (syncing || !widget || !surface) return;
        const QPointer<WaylandFloatingSurface> self(this);
        syncing = true;
        const auto guard = qScopeGuard([self] { if (self) self->syncing = false; });
        QScreen *screen = nullptr;
        const QVariant pinnedVar = widget->property("floatingballAssignedScreen");
        if (pinnedVar.isValid()) {
            auto *pinned = qvariant_cast<QScreen *>(pinnedVar);
            if (pinned && QGuiApplication::screens().contains(pinned))
                screen = pinned;
        }
        if (!screen) screen = QGuiApplication::screenAt(widget->geometry().center());
        if (!screen) screen = widget->screen();
        if (!FloatingWindow::isValidScreen(screen)) {
            // Wayland emits a transient QPlaceholderScreen (empty name/geometry) when
            // all wl_outputs vanish during DPMS off / lid-close / eGPU hotplug. Never
            // bind zwlr_layer_surface_v1 to the placeholder; mark closed so it remaps
            // cleanly as soon as a real output returns.
            surfaceClosed = true;
            return;
        }
        const QPoint offset = widget->pos() - screen->geometry().topLeft();
        const QSize currentSize = widget->size();
        const QString screenName = screen->name();
        const bool outputChanged = surfaceClosed ||
            (!lastScreenName.isEmpty() && (lastScreen == nullptr || lastScreen != screen || lastScreenName != screenName));
        if (!force && !outputChanged && screen == lastScreen && offset == lastOffset && currentSize == lastSize)
            return;
        lastScreen = screen;
        lastScreenName = screenName;
        lastOffset = offset;
        lastSize = currentSize;
        surface->setScreen(screen);
        if (!self || !widget || !widget->windowHandle()) return;
        if (widget->windowHandle()->screen() != screen)
            widget->windowHandle()->setScreen(screen);
        if (!self || !widget || !widget->windowHandle()) return;
        if (!widget->isVisible() && widget->windowHandle()->size() != currentSize)
            widget->windowHandle()->resize(currentSize);
        if (!self || !surface) return;
        surface->setDesiredSize(currentSize);
        if (!self || !surface) return;
        surface->setMargins(QMargins(offset.x(), offset.y(), 0, 0));
        if (!self || !widget) return;
        if (allowRemap && outputChanged && widget->isVisible() && !remapping) {
            // zwlr_layer_surface_v1 binds wl_output immutably at map time and dies permanently
            // on output removal (clamshell lid-close); hide+show recreates a live layer surface!
            surfaceClosed = false;
            remapping = true;
            QPointer<QWidget> wPtr(widget);
            QPointer<QScreen> sPtr(screen);
            QTimer::singleShot(0, this, [this, wPtr, sPtr] {
                remapping = false;
                if (!wPtr || !sPtr || !QGuiApplication::screens().contains(sPtr) ||
                    !FloatingWindow::isValidScreen(sPtr)) return;
                if (!wPtr->isVisible()) return;
                if (auto *menu = qobject_cast<QMenu *>(wPtr.data())) {
                    menu->close();
                    return;
                }
                const QPointer<WaylandFloatingSurface> self(this);
                wPtr->hide();
                if (!self || !wPtr || !sPtr || !surface) return;
                surface->setScreen(sPtr);
                if (wPtr && wPtr->windowHandle()) wPtr->windowHandle()->setScreen(sPtr);
                if (wPtr) wPtr->show();
            });
            return;
        }
        surfaceClosed = false;
        if (widget->isVisible() && widget->windowHandle()) {
            widget->update();
            widget->windowHandle()->requestUpdate();
        }
    }
    QPointer<QWidget> widget;
    QPointer<LayerShellQt::Window> surface;
    QPointer<QScreen> lastScreen;
    QString lastScreenName;
    QPoint lastOffset{INT_MIN, INT_MIN};
    QSize lastSize;
    bool activateOnShow = false;
    bool syncing = false;
    bool remapping = false;
    bool surfaceClosed = false;
};

// Sleek click-through LayerShellQt tooltip pill used on Wayland in place of
// Qt's QTipLabel (which attempts xdg_popup attachment onto zwlr_layer_surface_v1
// and fails with "Cannot attach popup of unknown type").
class WaylandTooltipPill final : public QWidget {
public:
    WaylandTooltipPill()
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint |
                           Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput)
    {
        setObjectName(QStringLiteral("floatingballHoverLabel"));
        setProperty("floatingballSurface", true);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedSize(120, 32);
        m_hideTimer = new QTimer(this);
        m_hideTimer->setSingleShot(true);
        connect(m_hideTimer, &QTimer::timeout, this, &QWidget::hide);
    }

    void showText(const QString &text, const QPoint &globalPos, const QWidget *anchorWidget)
    {
        const QString clean = text.trimmed();
        if (clean.isEmpty()) {
            hide();
            return;
        }
        m_text = clean;
        QFont f = font();
        f.setPointSize(11);
        f.setWeight(QFont::Medium);
        setFont(f);
        const QFontMetrics fm(f);
        const int maxW = 420;
        const QRect textRect = fm.boundingRect(QRect(0, 0, maxW - 24, 240), Qt::TextWordWrap, m_text);
        const int w = qBound(72, textRect.width() + 26, maxW);
        const int h = qMax(30, textRect.height() + 14);
        setFixedSize(w, h);

        QScreen *scr = QGuiApplication::screenAt(globalPos);
        if (!FloatingWindow::isValidScreen(scr) && anchorWidget)
            scr = anchorWidget->screen();
        if (!FloatingWindow::isValidScreen(scr)) {
            for (QScreen *cand : QGuiApplication::screens()) {
                if (FloatingWindow::isValidScreen(cand)) { scr = cand; break; }
            }
        }
        if (!FloatingWindow::isValidScreen(scr)) return;
        const QRect b = scr->availableGeometry();
        int x = globalPos.x() - w / 2;
        int y = globalPos.y() - h - 18;
        if (y < b.top() + 8) y = globalPos.y() + 22;
        x = qBound(b.left() + 8, x, qMax(b.left() + 8, b.right() - w - 8));
        y = qBound(b.top() + 8, y, qMax(b.top() + 8, b.bottom() - h - 8));
        move(x, y);
        setProperty("floatingballAssignedScreen", QVariant::fromValue(scr));
        FloatingWindow::prepare(this, false);
        if (!isVisible()) show();
        update();
        m_hideTimer->start(5200);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        p.setPen(QPen(QColor(255, 255, 255, 56), 1.0));
        p.setBrush(QColor(18, 22, 32, 236));
        p.drawRoundedRect(r, 12.0, 12.0);
        p.setPen(QColor("#f4f7fc"));
        p.setFont(font());
        p.drawText(rect().adjusted(12, 6, -12, -6), Qt::AlignCenter | Qt::TextWordWrap, m_text);
    }

private:
    QString m_text;
    QTimer *m_hideTimer = nullptr;
};

class WaylandTooltipInterceptor final : public QObject {
public:
    explicit WaylandTooltipInterceptor(QObject *parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *w = qobject_cast<QWidget *>(watched);
        if (!w) return false;
        QWidget *top = w->window();
        if (!top || !top->property("floatingballLayerShell").toBool()) return false;
        if (top->objectName() == QLatin1String("floatingballHoverLabel")) return false;

        switch (event->type()) {
        case QEvent::ToolTip: {
            auto *help = static_cast<QHelpEvent *>(event);
            QString tip;
            for (const QWidget *cur = w; cur; cur = cur->parentWidget()) {
                tip = cur->toolTip();
                if (!tip.isEmpty()) break;
            }
            if (tip.isEmpty()) {
                if (m_pill) m_pill->hide();
            } else {
                if (!m_pill) m_pill = new WaylandTooltipPill();
                m_ownerWidget = w;
                m_ownerTop = top;
                m_pill->showText(tip, help->globalPos(), w);
            }
            return true; // Always consume so Qt never creates an xdg_popup QTipLabel!
        }
        case QEvent::Leave:
        case QEvent::MouseButtonPress:
        case QEvent::Wheel:
        case QEvent::Hide:
        case QEvent::Close:
        case QEvent::WindowDeactivate:
            if (m_pill && m_pill->isVisible() && (w == m_ownerWidget || top == m_ownerTop)) {
                m_pill->hide();
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    QPointer<WaylandTooltipPill> m_pill;
    QPointer<QWidget> m_ownerWidget;
    QPointer<QWidget> m_ownerTop;
};

void ensureWaylandTooltipInterceptor()
{
    static bool installed = false;
    if (installed || !qApp) return;
    installed = true;
    qApp->installEventFilter(new WaylandTooltipInterceptor(qApp));
}

} // namespace
#endif

bool FloatingWindow::isValidScreen(const QScreen *screen)
{
    if (!screen || screen->geometry().isEmpty() || screen->availableGeometry().isEmpty())
        return false;
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland")) &&
        screen->name().trimmed().isEmpty())
        return false;
    return true;
}

QString FloatingWindow::waylandLayerScope()
{
    return QStringLiteral("utility");
}

void FloatingWindow::prepare(QWidget *widget, bool activateOnShow)
{
    if (!widget) return;
    const QPointer<QWidget> live(widget);
    PanelBackdrop::configureFloatingSurface(widget, activateOnShow);
    if (!live) return;

    // Painted circular/overlay surfaces handle their own per-pixel alpha.
    const QByteArray cls(widget->metaObject()->className());
    const bool painted = cls == "FloatingBall" ||
                         cls == "RadialFanOverlay" ||
                         widget->objectName() == QLatin1String("floatingballHoverLabel") ||
                         widget->objectName() == QLatin1String("floatingballToast");
    if (!painted) {
        widget->setProperty("panelOpacityManaged", true);
        if (!live) return;
        if (!widget->property("panelAppearanceFilterInstalled").toBool()) {
            new PanelAppearanceFilter(widget);
            widget->setProperty("panelAppearanceFilterInstalled", true);
            if (!live) return;
        }
        if (!QGuiApplication::platformName().startsWith(QStringLiteral("wayland")))
            widget->setWindowOpacity(1.0);
        if (live) PanelBackdrop::setEnabled(live, panelBlurEnabled());
        if (!live) return;
    }
#ifdef FLOATINGBALL_LAYER_SHELL
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        if (!widget->property("floatingballLayerShell").toBool()) {
            widget->setProperty("floatingballLayerShell", true);
            if (!live) return;
            new WaylandFloatingSurface(widget, activateOnShow);
        }
        ensureWaylandTooltipInterceptor();
    }
#endif
}

double FloatingWindow::panelOpacity()
{
    const auto &state = panelAppearanceState();
    if (state.previewActive) return state.previewOpacity;
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    return qBound(0.10, s.value("appearance/panelTintOpacity", 0.58).toDouble(), 0.88);
}

void FloatingWindow::setPanelOpacity(double opacity)
{
    const double previous = panelOpacity();
    opacity = qBound(0.10, opacity, 0.88);
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue("appearance/panelTintOpacity", opacity);
    // Standalone setters retain their reapply behavior; unchanged nested calls
    // must not continually enqueue another refresh from style/backend events.
    if (!panelAppearanceState().refreshing || previous != panelOpacity())
        refreshPanelAppearance(true, false);
}

void FloatingWindow::setPanelStyleSheet(QWidget *widget, const QString &styleTemplate)
{
    if (!widget) return;
    const QPointer<QWidget> live(widget);
    widget->setProperty("panelStyleTemplate", styleTemplate);
    refreshPanelStyle(live);
}

bool FloatingWindow::panelBlurEnabled()
{
    const auto &state = panelAppearanceState();
    if (state.previewActive) return state.previewBlur;
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    return s.value("appearance/panelBlurEnabled", true).toBool();
}

bool FloatingWindow::panelBlurSupported() { return PanelBackdrop::supported(); }

void FloatingWindow::setPanelBlurEnabled(bool enabled)
{
    const bool previous = panelBlurEnabled();
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    s.setValue("appearance/panelBlurEnabled", enabled);
    if (!panelAppearanceState().refreshing || previous != panelBlurEnabled())
        refreshPanelAppearance(false, true);
}

void FloatingWindow::previewPanelAppearance(double tintOpacity, bool blurEnabled)
{
    const double opacity = qBound(0.10, tintOpacity, 0.88);
    const bool stylesChanged = panelOpacity() != opacity;
    const bool blurChanged = panelBlurEnabled() != blurEnabled;
    auto &state = panelAppearanceState();
    state.previewActive = true;
    state.previewOpacity = opacity;
    state.previewBlur = blurEnabled;
    if (stylesChanged || blurChanged) refreshPanelAppearance(stylesChanged, blurChanged);
}

void FloatingWindow::clearPanelAppearancePreview()
{
    auto &state = panelAppearanceState();
    if (!state.previewActive) return;
    const double opacity = state.previewOpacity;
    const bool blur = state.previewBlur;
    state.previewActive = false;
    // Read settings now, so preferences committed during preview are respected.
    const bool stylesChanged = panelOpacity() != opacity;
    const bool blurChanged = panelBlurEnabled() != blur;
    if (stylesChanged || blurChanged) refreshPanelAppearance(stylesChanged, blurChanged);
}
