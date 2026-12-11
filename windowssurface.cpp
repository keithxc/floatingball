#include "windowsnative.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>

namespace WindowsNative {
namespace {
constexpr UINT_PTR SurfaceSubclassId = 0x46425346;
LRESULT CALLBACK surfaceProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                             UINT_PTR, DWORD_PTR)
{
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    // WM_POINTERACTIVATE / PA_NOACTIVATE, also with SDKs whose default target
    // version hides the Windows 8 pointer declarations.
    if (message == 0x024b) return 3;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId);
    return DefSubclassProc(hwnd, message, wParam, lParam);
}
}

bool setNonActivating(std::uintptr_t window, bool enabled)
{
    const HWND hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return false;
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR oldStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!oldStyle && GetLastError() != ERROR_SUCCESS) return false;
    const LONG_PTR style = enabled ? oldStyle | WS_EX_NOACTIVATE : oldStyle & ~LONG_PTR(WS_EX_NOACTIVATE);
    if (enabled) {
        if (!SetWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId, 0)) return false;
    } else {
        RemoveWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId);
    }
    if (style == oldStyle) return true;
    SetLastError(ERROR_SUCCESS);
    if (!SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style) && GetLastError() != ERROR_SUCCESS) return false;
    return SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                        SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED) != FALSE;
}
} // namespace WindowsNative
