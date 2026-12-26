#import <AppKit/AppKit.h>

bool floatingballNativeReducedMotion()
{
    @autoreleasepool {
        if (@available(macOS 10.12, *))
            return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
        return false;
    }
}
