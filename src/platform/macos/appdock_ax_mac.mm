#include "appdock.h"
#include "appdock_security_p.h"

#include <QStringList>
#include <QElapsedTimer>


#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreFoundation/CoreFoundation.h>

extern "C" AXError _AXUIElementGetWindow(AXUIElementRef element, CGWindowID *outWindowID) __attribute__((weak_import));

namespace AppDockMac {

namespace {

bool parseWindowIdToken(const QString &token, pid_t *pidOut, CGWindowID *widOut)
{
    qint32 pid = 0;
    quint32 wid = 0;
    if (!AppDockInternal::parseMacWindowToken(token, &pid, &wid)) return false;
    if (pidOut) *pidOut = static_cast<pid_t>(pid);
    if (widOut) *widOut = static_cast<CGWindowID>(wid);
    return true;
}

AXUIElementRef findAxWindow(pid_t pid, CGWindowID targetWid)
{
    if (pid <= 0 || targetWid == 0 || !_AXUIElementGetWindow || !AXIsProcessTrusted()) return nullptr;
    QElapsedTimer deadline;
    deadline.start();
    AXUIElementRef appEl = AXUIElementCreateApplication(pid);
    if (!appEl) return nullptr;
    AXUIElementSetMessagingTimeout(appEl, 0.06f);
    CFTypeRef winsRef = nullptr;
    AXUIElementRef matched = nullptr;
    if (AXUIElementCopyAttributeValue(appEl, kAXWindowsAttribute, &winsRef) == kAXErrorSuccess && winsRef) {
        if (CFGetTypeID(winsRef) == CFArrayGetTypeID()) {
            const CFIndex count = qMin<CFIndex>(CFArrayGetCount((CFArrayRef)winsRef), 256);
            for (CFIndex i = 0; i < count && deadline.elapsed() < 240; ++i) {
                CFTypeRef value = CFArrayGetValueAtIndex((CFArrayRef)winsRef, i);
                if (!value || CFGetTypeID(value) != AXUIElementGetTypeID()) continue;
                AXUIElementRef w = (AXUIElementRef)value;
                AXUIElementSetMessagingTimeout(w, 0.06f);
                CGWindowID wid = 0;
                if (_AXUIElementGetWindow(w, &wid) == kAXErrorSuccess && wid == targetWid) {
                    matched = (AXUIElementRef)CFRetain(w);
                    break;
                }
            }
        }
        CFRelease(winsRef);
    }
    CFRelease(appEl);
    return matched;
}

} // namespace

bool activateWindow(const DockAppEntry &entry, DesktopActions::Outcome *out)
{
    pid_t pid = 0;
    CGWindowID wid = 0;
    if (!parseWindowIdToken(entry.windowId, &pid, &wid)) {
        if (out) *out = {false, QStringLiteral("无效的窗口标识")};
        return !entry.windowId.isEmpty();
    }
    @autoreleasepool {
        NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if (!app || app.isTerminated) {
            if (out) *out = {false, QStringLiteral("目标应用已退出")};
            return true;
        }
        // App-level activation remains available when the window AX API is unavailable.
        if (!AXIsProcessTrusted() || !_AXUIElementGetWindow) return false;
        AXUIElementRef win = findAxWindow(pid, wid);
        if (win) {
            [app unhide];
            const AXError unminimized = AXUIElementSetAttributeValue(win, kAXMinimizedAttribute, kCFBooleanFalse);
            AXUIElementSetAttributeValue(win, kAXMainAttribute, kCFBooleanTrue);
            const AXError raised = AXUIElementPerformAction(win, kAXRaiseAction);
            CFRelease(win);
            BOOL activated = NO;
            if (@available(macOS 14.0, *)) {
                activated = [app activateWithOptions:0];
            } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                activated = [app activateWithOptions:NSApplicationActivateIgnoringOtherApps];
#pragma clang diagnostic pop
            }
            if (!activated || unminimized != kAXErrorSuccess || raised != kAXErrorSuccess) {
                if (out) *out = {false, QStringLiteral("无法切换到指定窗口")};
                return true;
            }
            if (out) *out = {true, QStringLiteral("✓ 已切换到 ") + (!entry.caption.isEmpty() ? entry.caption : entry.name)};
            return true;
        }
    }
    if (out) *out = {false, QStringLiteral("找不到指定窗口")};
    return true;
}

bool minimizeWindow(const DockAppEntry &entry, DesktopActions::Outcome *out)
{
    pid_t pid = 0;
    CGWindowID wid = 0;
    if (!parseWindowIdToken(entry.windowId, &pid, &wid)) {
        if (out) *out = {false, QStringLiteral("无效的窗口标识")};
        return !entry.windowId.isEmpty();
    }
    AXUIElementRef win = findAxWindow(pid, wid);
    if (!win) {
        if (out) *out = {false, QStringLiteral("找不到指定窗口")};
        return true;
    }
    const AXError err = AXUIElementSetAttributeValue(win, kAXMinimizedAttribute, kCFBooleanTrue);
    CFRelease(win);
    if (err == kAXErrorSuccess) {
        if (out) *out = {true, QStringLiteral("✓ 已最小化 ") + entry.name};
        return true;
    }
    if (out) *out = {false, QStringLiteral("无法最小化指定窗口")};
    return true;
}

bool closeWindow(const DockAppEntry &entry, DesktopActions::Outcome *out)
{
    pid_t pid = 0;
    CGWindowID wid = 0;
    if (!parseWindowIdToken(entry.windowId, &pid, &wid)) {
        if (out) *out = {false, QStringLiteral("无效的窗口标识")};
        return !entry.windowId.isEmpty();
    }
    if (!AXIsProcessTrusted()) {
        // Never fall through to quitApp ([app terminate]) when closing a single window without Accessibility.
        NSDictionary *opts = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES};
        AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)opts);
        if (out) *out = {false, QStringLiteral("请在系统设置 → 辅助功能中允许 FloatingBall 关闭窗口")};
        return true;
    }
    AXUIElementRef win = findAxWindow(pid, wid);
    if (win) {
        CFTypeRef closeBtnRef = nullptr;
        bool closed = false;
        if (AXUIElementCopyAttributeValue(win, kAXCloseButtonAttribute, &closeBtnRef) == kAXErrorSuccess && closeBtnRef) {
            if (CFGetTypeID(closeBtnRef) == AXUIElementGetTypeID()) {
                AXUIElementSetMessagingTimeout((AXUIElementRef)closeBtnRef, 0.06f);
                closed = (AXUIElementPerformAction((AXUIElementRef)closeBtnRef, kAXPressAction) == kAXErrorSuccess);
            }
            CFRelease(closeBtnRef);
        }
        CFRelease(win);
        if (closed) {
            if (out) *out = {true, QStringLiteral("✓ 已关闭 ") + (!entry.caption.isEmpty() ? entry.caption : entry.name)};
            return true;
        }
    }
    if (out) *out = {false, QStringLiteral("无法关闭窗口：") + (!entry.caption.isEmpty() ? entry.caption : entry.name)};
    return true;
}

} // namespace AppDockMac
