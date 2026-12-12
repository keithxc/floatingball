#include "foregroundaction.h"
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#include <unistd.h>

extern "C" AXError _AXUIElementGetWindow(AXUIElementRef element, CGWindowID *window) __attribute__((weak_import));

namespace ForegroundAction {

Target capture(AppDockModel *)
{
    @autoreleasepool {
        Target result;
        const pid_t pid = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
        if (pid <= 0 || pid == getpid() || !_AXUIElementGetWindow || !AXIsProcessTrusted()) return result;
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        if (!app) return result;
        AXUIElementSetMessagingTimeout(app, 0.08f);
        CFTypeRef value = nullptr;
        if (AXUIElementCopyAttributeValue(app, kAXFocusedWindowAttribute, &value) == kAXErrorSuccess
            && value && CFGetTypeID(value) == AXUIElementGetTypeID()) {
            AXUIElementRef window = (AXUIElementRef)value;
            AXUIElementSetMessagingTimeout(window, 0.08f);
            CGWindowID identifier = kCGNullWindowID;
            if (_AXUIElementGetWindow(window, &identifier) == kAXErrorSuccess && identifier) {
                result.pid = pid;
                result.window = identifier;
            }
        }
        if (value) CFRelease(value);
        CFRelease(app);
        return result;
    }
}

static DesktopActions::Outcome sendShortcut(const Target &target, CGKeyCode key)
{
    if (!DesktopActions::accessibilityTrusted(true))
        return {false, QStringLiteral("请在系统设置 → 辅助功能中允许 FloatingBall 控制按键")};
    const Target current = capture();
    if (!target.canPaste() || target.pid != current.pid || target.window != current.window)
        return {false, QStringLiteral("无法确认目标窗口或焦点已切换")};
    CGEventRef down = CGEventCreateKeyboardEvent(nullptr, key, true);
    CGEventRef up = CGEventCreateKeyboardEvent(nullptr, key, false);
    if (down && up) {
        CGEventSetFlags(down, kCGEventFlagMaskCommand);
        CGEventSetFlags(up, kCGEventFlagMaskCommand);
        CGEventPostToPid(static_cast<pid_t>(target.pid), down);
        CGEventPostToPid(static_cast<pid_t>(target.pid), up);
    }
    const bool sent = down && up;
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    return {sent, sent ? QStringLiteral("已向目标窗口发送请求") : QStringLiteral("无法创建快捷键事件")};
}

DesktopActions::Outcome close(const Target &target)
{
    return sendShortcut(target, 0x0D); // Command-W
}

DesktopActions::Outcome paste(const Target &target)
{
    return sendShortcut(target, 0x09); // Command-V
}

} // namespace ForegroundAction
