#include "panelbackdrop.h"
#include <QCursor>
#include <QEvent>
#include <QGuiApplication>
#include <QPointer>
#include <QScopeGuard>
#include <QThread>
#include <QTimer>
#include <QVariant>
#include <QWidget>
#include <cmath>
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>

// A decorative sibling cannot take clicks, keyboard focus or accessibility
// focus away from the Qt content view above it.
@interface FloatingPanelVisualEffectView : NSVisualEffectView
@end
@implementation FloatingPanelVisualEffectView
- (NSView *)hitTest:(NSPoint)point { Q_UNUSED(point); return nil; }
- (BOOL)acceptsFirstResponder { return NO; }
- (BOOL)isAccessibilityElement { return NO; }
- (NSArray *)accessibilityChildren { return @[]; }
@end

namespace {

// Runtime non-hit-testing subclass of macOS 26/27+ NSGlassEffectView so we get
// true hardware-accelerated Apple Liquid Glass (with macOS 27 interactive glass)
// while remaining binary- and source-compatible with macOS 14/15 SDKs.
static id glassHitTestNil(id, SEL, NSPoint) { return nil; }
static BOOL glassReturnNo(id, SEL) { return NO; }
static id glassReturnEmptyArray(id, SEL) { return @[]; }

Class floatingPanelGlassEffectClass()
{
    static Class cached = Nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Class base = NSClassFromString(@"NSGlassEffectView");
        if (!base) return;
        Class existing = objc_lookUpClass("FloatingPanelGlassEffectView");
        if (existing) {
            cached = existing;
            return;
        }
        Class cls = objc_allocateClassPair(base, "FloatingPanelGlassEffectView", 0);
        if (!cls) return;
        class_addMethod(cls, @selector(hitTest:), (IMP)glassHitTestNil, "@@:{CGPoint=dd}");
        class_addMethod(cls, @selector(acceptsFirstResponder), (IMP)glassReturnNo, "B@:");
        class_addMethod(cls, @selector(isAccessibilityElement), (IMP)glassReturnNo, "B@:");
        class_addMethod(cls, @selector(accessibilityChildren), (IMP)glassReturnEmptyArray, "@@:");
        objc_registerClassPair(cls);
        cached = cls;
    });
    return cached;
}

void configureGlassEffectView(NSView *view, CGFloat cornerRadius, bool interactive)
{
    if (!view) return;
    SEL selRadius = NSSelectorFromString(@"setCornerRadius:");
    if ([view respondsToSelector:selRadius]) {
        ((void (*)(id, SEL, CGFloat))objc_msgSend)(view, selRadius, cornerRadius);
    }
    // NSGlassEffectViewStyleRegular = 0 (balanced dark/light adaptive optical refraction)
    SEL selStyle = NSSelectorFromString(@"setStyle:");
    if ([view respondsToSelector:selStyle]) {
        ((void (*)(id, SEL, NSInteger))objc_msgSend)(view, selStyle, 0);
    }
    SEL selTint = NSSelectorFromString(@"setTintColor:");
    if ([view respondsToSelector:selTint]) {
        // Neutral Obsidian Frosted Glass tint (matches FloatingBall sphere & unified palette)
        NSColor *tint = [NSColor colorWithSRGBRed:0.08 green:0.09 blue:0.11 alpha:0.34];
        ((void (*)(id, SEL, NSColor *))objc_msgSend)(view, selTint, tint);
    }
    // macOS 27.0+ native interactive Liquid Glass optical feedback
    SEL selInteractive = NSSelectorFromString(@"setEffectIsInteractive:");
    if ([view respondsToSelector:selInteractive]) {
        ((void (*)(id, SEL, BOOL))objc_msgSend)(view, selInteractive, interactive ? YES : NO);
    }
    view.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
}

void applyNativeFloatingPolicy(QWidget *widget, bool activateOnShow)
{
    if (!widget || QGuiApplication::platformName() != QStringLiteral("cocoa") || !widget->isWindow()) return;
    NSView *qtView = reinterpret_cast<NSView *>(widget->winId());
    if (!qtView || !qtView.window) return;
    NSWindow *window = qtView.window;
    window.hidesOnDeactivate = NO;
    // Translucent custom-painted overlays (FloatingBall, RadialFanOverlay, Toast)
    // paint their own anti-aliased soft shadows; macOS window shadows on sparse
    // alpha surfaces create jagged dark rings around arcs and tethers.
    if (widget->testAttribute(Qt::WA_TranslucentBackground) &&
        !widget->property("panelOpacityManaged").toBool()) {
        window.hasShadow = NO;
    } else if (widget->property("panelOpacityManaged").toBool() &&
               widget->property("panelBlurInset").toDouble() > 0.0 &&
               floatingPanelGlassEffectClass() != Nil) {
        // Native NSGlassEffectView renders its own concentric macOS 27 glass shadow/refraction.
        window.hasShadow = NO;
    }
    NSWindowCollectionBehavior behavior = window.collectionBehavior;
    behavior &= ~NSWindowCollectionBehaviorMoveToActiveSpace;
    behavior |= NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    window.collectionBehavior = behavior;
    // Under LSUIElement (accessory activation policy), keyboard-accepting panels
    // (AppLauncher search, Control Center Wi-Fi prompt) need explicit app activation
    // on show so typing and Escape work immediately without appearing in the Dock.
    if (activateOnShow && widget->isVisible()) {
        if (@available(macOS 14.0, *)) {
            [NSApp activate];
        } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
        }
        [window makeKeyAndOrderFront:nil];
    }
}

class MacFloatingSurfaceFilter final : public QObject {
public:
    MacFloatingSurfaceFilter(QWidget *widget, bool activateOnShow)
        : QObject(widget), m_widget(widget), m_activateOnShow(activateOnShow)
    {
        widget->installEventFilter(this);
        schedule();
    }
    void setActivateOnShow(bool activate)
    {
        m_activateOnShow = activate;
        schedule();
    }
protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::WinIdChange) {
            schedule();
        }
        return false;
    }
private:
    void schedule()
    {
        if (m_queued || !m_widget) return;
        m_queued = true;
        QTimer::singleShot(0, this, [this] {
            m_queued = false;
            if (m_widget && m_widget->testAttribute(Qt::WA_WState_Created)) {
                applyNativeFloatingPolicy(m_widget, m_activateOnShow);
            }
        });
    }
    QPointer<QWidget> m_widget;
    bool m_activateOnShow = false;
    bool m_queued = false;
};

class MacPanelBackdrop final : public QObject {
public:
    explicit MacPanelBackdrop(QWidget *widget) : QObject(widget), m_widget(widget)
    {
        widget->installEventFilter(this);
        const QPointer<MacPanelBackdrop> owner(this);
        m_accessibilityObserver = [[[NSWorkspace sharedWorkspace].notificationCenter
            addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                        object:nil
                         queue:[NSOperationQueue mainQueue]
                    usingBlock:^(NSNotification *) {
                        if (owner) owner->scheduleSync();
                    }] retain];
    }
    ~MacPanelBackdrop() override
    {
        if (m_widget) m_widget->removeEventFilter(this);
        if (m_accessibilityObserver) {
            [[NSWorkspace sharedWorkspace].notificationCenter removeObserver:m_accessibilityObserver];
            [m_accessibilityObserver release];
        }
        clear();
    }
    bool setEnabled(bool enabled)
    {
        const QPointer<MacPanelBackdrop> self(this);
        m_enabled = enabled;
        if (m_widget) m_widget->setProperty("panelBackdropBlurEnabled", enabled);
        if (!self) return false;
        sync();
        if (!self) return false;
        scheduleSync();
        return m_widget && m_widget->property("panelBackdropBlurActive").toBool();
    }
    void setTransientTransform(const QPointF &offset, qreal scale, const QPointF &anchor, qreal opacity)
    {
        const bool identity = std::abs(offset.x()) <= 0.1 && std::abs(offset.y()) <= 0.1
            && std::abs(scale - 1.0) <= 0.001 && std::abs(opacity - 1.0) <= 0.002;
        m_hasTransient = !identity;
        m_transientOffset = offset;
        m_transientScale = qBound(0.5, scale, 1.5);
        m_transientAnchor = anchor;
        m_transientOpacity = qBound(0.0, opacity, 1.0);
        if (!m_effect || !m_widget || !m_widget->testAttribute(Qt::WA_WState_Created)) return;
        NSView *qtView = reinterpret_cast<NSView *>(m_widget->winId());
        NSView *parent = qtView ? qtView.superview : nil;
        if (!qtView || !parent) return;
        const QVariant insetVar = m_widget->property("panelBlurInset");
        const CGFloat inset = insetVar.isValid() ? static_cast<CGFloat>(qMax(0.0, insetVar.toDouble())) : 0.0;
        const NSRect frame = computeEffectFrame(qtView, parent, inset);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        m_effect.frame = frame;
        m_effect.alphaValue = 1.0;
        if (qtView.window)
            qtView.window.alphaValue = m_hasTransient ? static_cast<CGFloat>(m_transientOpacity) : 1.0;
        [CATransaction commit];
    }
protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (m_syncing) return false;
        const QPointer<QWidget> watched = m_widget;
        switch (event->type()) {
        case QEvent::Show:
        case QEvent::Resize:
        case QEvent::ParentChange:
            scheduleSync();
            break;
        case QEvent::WinIdChange:
            clear();
            scheduleSync();
            publish(false, QStringLiteral("awaiting-native-view"));
            break;
        case QEvent::Hide:
            m_hasTransient = false;
            if (m_effect) {
                m_effect.alphaValue = 1.0;
                m_effect.hidden = YES;
                if (m_effect.window) m_effect.window.alphaValue = 1.0;
            }
            publish(false, QStringLiteral("hidden"));
            break;
        case QEvent::Destroy:
            clear();
            m_widget = nullptr;
            break;
        default:
            break;
        }
        return watched.isNull();
    }
private:
    void publish(bool active, const QString &status)
    {
        const QPointer<QWidget> root = m_widget;
        if (!root) return;
        const bool changed = root->property("panelBackdropBlurActive").toBool() != active ||
                             root->property("panelBackdropBlurStatus").toString() != status;
        root->setProperty("panelBackdropBlurActive", active);
        if (!root) return;
        root->setProperty("panelBackdropBlurStatus", status);
        if (!root || !changed) return;
        QList<QPointer<QWidget>> children;
        for (auto child : root->findChildren<QWidget *>()) children.append(child);
        const auto sheet = root->styleSheet();
        if (sheet.isEmpty()) root->setStyleSheet(QStringLiteral("/* native backdrop state refresh */"));
        if (root) root->setStyleSheet(sheet);
        for (const auto &child : children) {
            if (child && !child->styleSheet().isEmpty()) child->setStyleSheet(child->styleSheet());
        }
        if (root) root->update();
    }
    void clear()
    {
        if (m_effect) {
            [m_effect removeFromSuperview];
            [m_effect release];
            m_effect = nil;
        }
        m_usingLiquidGlass = false;
    }
    void scheduleSync()
    {
        if (m_queued || !m_widget) return;
        m_queued = true;
        QTimer::singleShot(0, this, [this] { m_queued = false; sync(); });
    }
    NSRect computeEffectFrame(NSView *qtView, NSView *parent, CGFloat inset) const
    {
        const NSRect qf = qtView.frame;
        const bool canInset = inset > 0.5 && qf.size.width > inset * 2.0 && qf.size.height > inset * 2.0;
        if (!m_hasTransient) {
            return canInset ? NSInsetRect(qf, inset, inset) : qf;
        }
        const qreal bi = canInset ? qreal(inset) : 0.0;
        const qreal bw = qMax(1.0, qreal(qf.size.width) - 2.0 * bi);
        const qreal bh = qMax(1.0, qreal(qf.size.height) - 2.0 * bi);
        const qreal leftQt = m_transientOffset.x() + m_transientAnchor.x() + (bi - m_transientAnchor.x()) * m_transientScale;
        const qreal topQt = m_transientOffset.y() + m_transientAnchor.y() + (bi - m_transientAnchor.y()) * m_transientScale;
        const qreal rw = bw * m_transientScale;
        const qreal rh = bh * m_transientScale;
        const CGFloat x = qf.origin.x + static_cast<CGFloat>(leftQt);
        const CGFloat y = parent.isFlipped
            ? (qf.origin.y + static_cast<CGFloat>(topQt))
            : (qf.origin.y + qf.size.height - static_cast<CGFloat>(topQt + rh));
        return NSMakeRect(x, y, static_cast<CGFloat>(rw), static_cast<CGFloat>(rh));
    }
    void sync()
    {
        if (m_syncing || !m_widget) return;
        const QPointer<MacPanelBackdrop> self(this);
        m_syncing = true;
        const auto guard = qScopeGuard([self] { if (self) self->m_syncing = false; });
        const bool reduced = [NSWorkspace sharedWorkspace].accessibilityDisplayShouldReduceTransparency;
        m_widget->setProperty("panelBackdropReduceTransparency", reduced);
        if (!self || !m_widget) return;
        if (!m_enabled || reduced || !m_widget->isWindow()) {
            clear();
            publish(false, !m_enabled ? QStringLiteral("disabled")
                         : reduced ? QStringLiteral("reduced-transparency")
                                   : QStringLiteral("not-top-level"));
            return;
        }
        if (!PanelBackdrop::supported()) {
            clear();
            publish(false, QStringLiteral("unsupported-platform"));
            return;
        }
        NSView *qtView = reinterpret_cast<NSView *>(m_widget->winId());
        if (!self || !m_widget) return;
        NSView *parent = qtView.superview;
        if (!qtView || !parent || !qtView.window) {
            clear();
            publish(false, QStringLiteral("awaiting-native-view"));
            return;
        }

        const QVariant insetVar = m_widget->property("panelBlurInset");
        const CGFloat inset = insetVar.isValid() ? static_cast<CGFloat>(qMax(0.0, insetVar.toDouble())) : 0.0;
        const QVariant radiusVar = m_widget->property("panelBlurRadius");
        const CGFloat radius = radiusVar.isValid() ? static_cast<CGFloat>(qMax(0.0, radiusVar.toDouble())) : 18.0;
        const NSRect targetFrame = computeEffectFrame(qtView, parent, inset);

        if (!m_effect) {
            Class glassCls = floatingPanelGlassEffectClass();
            if (glassCls) {
                m_effect = [[glassCls alloc] initWithFrame:targetFrame];
                configureGlassEffectView(m_effect, radius, true);
                m_usingLiquidGlass = true;
            } else {
                FloatingPanelVisualEffectView *vfx = [[FloatingPanelVisualEffectView alloc] initWithFrame:targetFrame];
                vfx.material = NSVisualEffectMaterialUnderWindowBackground;
                vfx.blendingMode = NSVisualEffectBlendingModeBehindWindow;
                vfx.state = NSVisualEffectStateActive;
                vfx.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
                vfx.emphasized = NO;
                vfx.alphaValue = 1.0;
                vfx.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
                vfx.wantsLayer = YES;
                vfx.layer.cornerRadius = radius;
                vfx.layer.masksToBounds = YES;
                m_effect = vfx;
                m_usingLiquidGlass = false;
            }
        } else if (m_usingLiquidGlass) {
            configureGlassEffectView(m_effect, radius, true);
        } else if (m_effect.layer) {
            m_effect.layer.cornerRadius = radius;
        }

        if (m_effect.superview != parent) {
            [m_effect removeFromSuperview];
            [parent addSubview:m_effect positioned:NSWindowBelow relativeTo:qtView];
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        m_effect.frame = targetFrame;
        m_effect.alphaValue = 1.0;
        if (qtView.window)
            qtView.window.alphaValue = m_hasTransient ? static_cast<CGFloat>(m_transientOpacity) : 1.0;
        m_effect.hidden = !m_widget->isVisible();
        [CATransaction commit];
        const bool active = !m_effect.hidden && m_effect.superview == parent;
        publish(active,
                !active ? QStringLiteral("hidden")
                        : (m_usingLiquidGlass ? QStringLiteral("macos-liquid-glass")
                                              : QStringLiteral("active")));
    }
    QPointer<QWidget> m_widget;
    NSView *m_effect = nil;
    id m_accessibilityObserver = nil;
    bool m_usingLiquidGlass = false;
    bool m_enabled = false, m_syncing = false, m_queued = false;
    bool m_hasTransient = false;
    QPointF m_transientOffset;
    qreal m_transientScale = 1.0;
    QPointF m_transientAnchor;
    qreal m_transientOpacity = 1.0;
};

MacPanelBackdrop *bridge(QWidget *widget)
{
    for (auto child : widget->children()) {
        if (auto existing = dynamic_cast<MacPanelBackdrop *>(child)) return existing;
    }
    return new MacPanelBackdrop(widget);
}

} // namespace

bool PanelBackdrop::supported()
{
    return QThread::isMainThread() && QGuiApplication::platformName() == QStringLiteral("cocoa") &&
           (NSClassFromString(@"NSGlassEffectView") != nil ||
            NSClassFromString(@"NSVisualEffectView") != nil);
}

bool PanelBackdrop::setEnabled(QWidget *widget, bool enabled)
{
    if (!QThread::isMainThread() || !widget) return false;
    if (!supported()) {
        const QPointer<QWidget> live(widget);
        widget->setProperty("panelBackdropBlurEnabled", enabled);
        if (live) live->setProperty("panelBackdropBlurActive", false);
        if (live) live->setProperty("panelBackdropBlurStatus", QStringLiteral("unsupported-platform"));
        return false;
    }
    return bridge(widget)->setEnabled(enabled);
}

void PanelBackdrop::setTransientTransform(QWidget *widget, const QPointF &offset, qreal scale,
                                          const QPointF &anchor, qreal opacity)
{
    if (!QThread::isMainThread() || !widget || !supported()) return;
    for (auto child : widget->children()) {
        if (auto existing = dynamic_cast<MacPanelBackdrop *>(child)) {
            existing->setTransientTransform(offset, scale, anchor, opacity);
            return;
        }
    }
}

void PanelBackdrop::configureAccessoryApp()
{
    if (QGuiApplication::platformName() != QStringLiteral("cocoa")) return;
    @autoreleasepool {
        if (NSApp) {
            [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        }
    }
}

void PanelBackdrop::configureFloatingSurface(QWidget *widget, bool activateOnShow)
{
    if (!widget || QThread::currentThread() != widget->thread()) return;
    if (!activateOnShow) {
        widget->setAttribute(Qt::WA_ShowWithoutActivating, true);
    }
    if (QGuiApplication::platformName() != QStringLiteral("cocoa")) return;
    for (auto child : widget->children()) {
        if (auto existing = dynamic_cast<MacFloatingSurfaceFilter *>(child)) {
            existing->setActivateOnShow(activateOnShow);
            return;
        }
    }
    new MacFloatingSurfaceFilter(widget, activateOnShow);
}

namespace {
struct MacPointerMonitorPack {
    QPointer<QObject> dispatch;
    id globalMonitor = nil;
    id localMonitor = nil;
};
} // namespace

void *PanelBackdrop::installGlobalPointerDownMonitor(QObject *owner, std::function<void(const QPoint &)> callback)
{
    if (!QThread::isMainThread() || !owner || owner->thread() != QThread::currentThread() ||
        !callback || QGuiApplication::platformName() != QStringLiteral("cocoa"))
        return nullptr;
    @autoreleasepool {
        auto *pack = new MacPointerMonitorPack();
        // Both AppKit event monitor handlers run on the main thread. Destroying
        // this per-registration context cancels posts even if the owner survives.
        pack->dispatch = new QObject(owner);
        const QPointer<QObject> guard(pack->dispatch);
        const NSEventMask mask = NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown | NSEventMaskOtherMouseDown;

        pack->globalMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:mask handler:^(NSEvent *) {
            if (!guard) return;
            const QPoint pt = QCursor::pos();
            QTimer::singleShot(0, guard, [callback, pt] { callback(pt); });
        }];
        pack->localMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:mask handler:^NSEvent *(NSEvent *ev) {
            if (guard) {
                const QPoint pt = QCursor::pos();
                QTimer::singleShot(0, guard, [callback, pt] { callback(pt); });
            }
            return ev;
        }];
        return pack;
    }
}

void PanelBackdrop::removeGlobalPointerDownMonitor(void *raw)
{
    if (!raw) return;
    @autoreleasepool {
        auto *pack = static_cast<MacPointerMonitorPack *>(raw);
        if (pack->globalMonitor) [NSEvent removeMonitor:pack->globalMonitor];
        if (pack->localMonitor) [NSEvent removeMonitor:pack->localMonitor];
        delete pack->dispatch.data();
        delete pack;
    }
}
