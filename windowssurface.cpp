#include "windowsnative.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <shobjidl.h>

namespace WindowsNative {
namespace {
constexpr UINT_PTR SurfaceSubclassId = 0x46425346;
LRESULT CALLBACK surfaceProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                             UINT_PTR, DWORD_PTR enabled)
{
    if (const auto reply = nonActivatingReply(message, enabled != 0)) return reply;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId);
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

template<class T> T systemFunction(HMODULE module, const char *name)
{
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}
struct SystemFunctions {
    // Acquire each module once, from System32 only, without new link dependencies.
    const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const HMODULE user32 = LoadLibraryExW(L"user32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using GetAttribute = HRESULT (WINAPI *)(HWND, DWORD, PVOID, DWORD);
    using GetScale = HRESULT (WINAPI *)(HMONITOR, DEVICE_SCALE_FACTOR *);
    using SetContext = DPI_AWARENESS_CONTEXT (WINAPI *)(DPI_AWARENESS_CONTEXT);
    const GetAttribute getAttribute = systemFunction<GetAttribute>(dwm, "DwmGetWindowAttribute");
    const GetScale getScale = systemFunction<GetScale>(shcore, "GetScaleFactorForMonitor");
    const SetContext setContext = systemFunction<SetContext>(user32, "SetThreadDpiAwarenessContext");
};
const SystemFunctions &systemFunctions()
{
    // Threadpool callbacks can still use this cache during C++ static destruction.
    // Keep it trivially destructible and intentionally hold module references
    // until OS process cleanup; FreeLibrary here could invalidate cached functions.
    static const SystemFunctions functions;
    return functions;
}
struct NativeCoordinates {
    const SystemFunctions::SetContext setContext;
    DPI_AWARENESS_CONTEXT previous = nullptr;
    explicit NativeCoordinates(SystemFunctions::SetContext function) : setContext(function)
    {
        if (!setContext) return;
        previous = setContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (!previous) previous = setContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);
    }
    ~NativeCoordinates() { if (previous) setContext(previous); }
    NativeCoordinates(const NativeCoordinates &) = delete;
    NativeCoordinates &operator=(const NativeCoordinates &) = delete;
};
struct DesktopQuery {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IVirtualDesktopManager *manager = nullptr;
    DesktopQuery() = default;
    ~DesktopQuery()
    {
        if (manager) manager->Release();
        if (SUCCEEDED(initialized)) CoUninitialize();
    }
    DesktopQuery(const DesktopQuery &) = delete;
    DesktopQuery &operator=(const DesktopQuery &) = delete;
};
DesktopMembership currentDesktop(HWND window)
{
    DesktopQuery query;
    if (FAILED(query.initialized) && query.initialized != RPC_E_CHANGED_MODE)
        return DesktopMembership::Unknown;
    BOOL current = FALSE;
    if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&query.manager))) || !query.manager ||
        FAILED(query.manager->IsWindowOnCurrentVirtualDesktop(window, &current)))
        return DesktopMembership::Unknown;
    return current ? DesktopMembership::Current : DesktopMembership::Other;
}
NativeRect rect(const RECT &r)
{
    return {static_cast<std::int32_t>(r.left), static_cast<std::int32_t>(r.top),
            static_cast<std::int32_t>(r.right), static_cast<std::int32_t>(r.bottom)};
}
}

bool setNonActivating(std::uintptr_t window, bool enabled)
{
    const HWND hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return false;
    DWORD process = 0;
    const DWORD thread = GetWindowThreadProcessId(hwnd, &process);
    // SetWindowSubclass is restricted to the owning thread; never alter a
    // foreign HWND's styles even when an accidentally supplied handle is valid.
    if (!canConfigureSurface(process, GetCurrentProcessId(), thread, GetCurrentThreadId())) return false;
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR oldStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!oldStyle && GetLastError() != ERROR_SUCCESS) return false;
    const LONG_PTR style = enabled ? oldStyle | WS_EX_NOACTIVATE : oldStyle & ~LONG_PTR(WS_EX_NOACTIVATE);
    DWORD_PTR previousData = 0;
    const bool hadSubclass = GetWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId, &previousData) != FALSE;
    if (enabled && !SetWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId, 1)) return false;
    const auto rollback = [&] {
        if (hadSubclass) SetWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId, previousData);
        else if (enabled) RemoveWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId);
    };
    constexpr UINT flags = SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED;
    if (style != oldStyle) {
        SetLastError(ERROR_SUCCESS);
        if (!SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style) && GetLastError() != ERROR_SUCCESS) {
            rollback();
            return false;
        }
        if (!SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, flags)) {
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, oldStyle);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, flags);
            rollback();
            return false;
        }
    }
    if (!enabled && hadSubclass && !RemoveWindowSubclass(hwnd, surfaceProc, SurfaceSubclassId)) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, oldStyle);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, flags);
        return false;
    }
    return true;
}

FullscreenSample queryForegroundFullscreen()
{
    FullscreenSample sample;
    const HWND window = GetForegroundWindow();
    auto &target = sample.target;
    target.window = target.foreground = reinterpret_cast<std::uintptr_t>(window);
    target.ownProcess = GetCurrentProcessId();
    DWORD process = 0;
    const DWORD thread = window ? GetWindowThreadProcessId(window, &process) : 0;
    target.process = process;
    target.valid = window && IsWindow(window) && thread;
    if (!externalWindow(target.window, target.valid, process, target.ownProcess)) return sample;
    target.visible = IsWindowVisible(window) != FALSE;
    target.minimized = IsIconic(window) != FALSE;
    target.shell = window == GetDesktopWindow() || window == GetShellWindow();
    if (!matchesForeground(target)) return sample;
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    sample.styleKnown = style || GetLastError() == ERROR_SUCCESS;
    sample.style = static_cast<std::uint32_t>(style);
    if (!sample.styleKnown) return sample;
    const auto &functions = systemFunctions();
    const auto getAttribute = functions.getAttribute;
    DWORD cloaked = 0;
    target.cloakKnown = getAttribute && SUCCEEDED(getAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)));
    target.cloaked = cloaked != 0;
    if (!target.cloakKnown || target.cloaked) return sample;

    // DWM visible frame bounds are physical, unlike GetWindowRect (virtualized
    // and includes invisible resize borders). Monitor info must use the same
    // native coordinate space. Restore only this thread's DPI context on exit.
    HMONITOR monitor = nullptr;
    {
        NativeCoordinates coordinates(functions.setContext);
        if (!coordinates.previous) return sample;
        monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        RECT frame{};
        const auto getScale = functions.getScale;
        DEVICE_SCALE_FACTOR scale = SCALE_100_PERCENT;
        if (!monitor || !GetMonitorInfoW(monitor, &info) ||
            FAILED(getAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) ||
            !getScale || FAILED(getScale(monitor, &scale)) || static_cast<int>(scale) <= 0) return sample;
        // Effective scaling of this monitor, never the orb's DPI or primary-screen
        // scale, nor the external app's possibly DPI-unaware GetDpiForWindow value.
        const auto dpi = (std::uint64_t(scale) * 96 + 50) / 100;
        if (!dpi || dpi > std::numeric_limits<std::uint32_t>::max()) return sample;
        sample.frame = rect(frame);
        sample.monitor = rect(info.rcMonitor); // Full monitor, not taskbar work area.
        sample.effectiveDpi = static_cast<std::uint32_t>(dpi);
        sample.geometryKnown = true;
    }
    target.foreground = reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    if (!fullscreenCandidate(sample)) return sample;
    target.desktop = currentDesktop(window);
    // COM may block or pump messages. Revalidate the original HWND/PID/thread
    // and focus AFTER the sole desktop lookup; never reuse a COM interface
    // across worker apartments.
    DWORD finalProcess = 0;
    const DWORD finalThread = GetWindowThreadProcessId(window, &finalProcess);
    target.valid = IsWindow(window) && finalProcess == process && finalThread == thread;
    target.visible = IsWindowVisible(window) != FALSE;
    target.minimized = IsIconic(window) != FALSE;
    sample.geometryKnown = MonitorFromWindow(window, MONITOR_DEFAULTTONULL) == monitor;
    target.foreground = reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    return sample;
}
} // namespace WindowsNative
