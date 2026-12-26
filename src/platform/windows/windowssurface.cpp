#include "windowsnative.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shobjidl.h>
#include <atomic>
#include <limits>

namespace WindowsNative {
namespace {
constexpr wchar_t kOrigWndProcProp[] = L"FloatingBallOrigWndProc";
constexpr wchar_t kNonActivatingProp[] = L"FloatingBallNonActivating";
constexpr UINT kWmPointerDown = 0x0246;
constexpr UINT kPtTouch = 0x00000002;
constexpr UINT kPtPen = 0x00000003;
// MICROSOFT_TABLETPENSERVICE_PROPERTY flags:
// TABLET_DISABLE_PRESSANDHOLD (0x01) | TABLET_DISABLE_PENTAPFEEDBACK (0x08) |
// TABLET_DISABLE_PENBARRELFEEDBACK (0x10) | TABLET_DISABLE_FLICKS (0x10000)
constexpr ULONG_PTR kDisableTabletGestures = 0x00000001u | 0x00000008u | 0x00000010u | 0x00010000u;

std::atomic<int> g_lastPointerKind{static_cast<int>(PointerKind::Mouse)};

template<class T> T systemFunction(HMODULE module, const char *name)
{
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}
struct SystemFunctions {
    const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const HMODULE user32 = LoadLibraryExW(L"user32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using GetAttribute = HRESULT (WINAPI *)(HWND, DWORD, PVOID, DWORD);
    using SetAttribute = HRESULT (WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    using GetScale = HRESULT (WINAPI *)(HMONITOR, DEVICE_SCALE_FACTOR *);
    using SetContext = DPI_AWARENESS_CONTEXT (WINAPI *)(DPI_AWARENESS_CONTEXT);
    using GetPointerTypeFn = BOOL (WINAPI *)(UINT32, UINT32 *);
    using GetAutoRotationFn = BOOL (WINAPI *)(DWORD *);
    const GetAttribute getAttribute = systemFunction<GetAttribute>(dwm, "DwmGetWindowAttribute");
    const SetAttribute setAttribute = systemFunction<SetAttribute>(dwm, "DwmSetWindowAttribute");
    const GetScale getScale = systemFunction<GetScale>(shcore, "GetScaleFactorForMonitor");
    const SetContext setContext = systemFunction<SetContext>(user32, "SetThreadDpiAwarenessContext");
    const GetPointerTypeFn getPointerType = systemFunction<GetPointerTypeFn>(user32, "GetPointerType");
    const GetAutoRotationFn getAutoRotation = systemFunction<GetAutoRotationFn>(user32, "GetAutoRotationState");
};
const SystemFunctions &systemFunctions()
{
    static const SystemFunctions functions;
    return functions;
}

LRESULT CALLBACK surfaceWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == kWmPointerDown) {
        const auto getPtrType = systemFunctions().getPointerType;
        UINT32 ptrType = 0;
        if (getPtrType && getPtrType(LOWORD(wParam), &ptrType)) {
            if (ptrType == kPtTouch)
                g_lastPointerKind.store(static_cast<int>(PointerKind::Touch), std::memory_order_relaxed);
            else if (ptrType == kPtPen)
                g_lastPointerKind.store(static_cast<int>(PointerKind::Pen), std::memory_order_relaxed);
            else
                g_lastPointerKind.store(static_cast<int>(PointerKind::Mouse), std::memory_order_relaxed);
        }
    } else if (message == WM_LBUTTONDOWN) {
        const LPARAM extra = GetMessageExtraInfo();
        const bool fromTouchOrPen = (extra & 0xFFFFFF00LL) == 0xFF515700LL;
        if (!fromTouchOrPen)
            g_lastPointerKind.store(static_cast<int>(PointerKind::Mouse), std::memory_order_relaxed);
    }
    const bool noActivate = GetPropW(hwnd, kNonActivatingProp) != nullptr;
    if (const auto reply = nonActivatingReply(message, noActivate)) return reply;
    auto orig = reinterpret_cast<WNDPROC>(GetPropW(hwnd, kOrigWndProcProp));
    if (message == WM_NCDESTROY) {
        RemovePropW(hwnd, kNonActivatingProp);
        RemovePropW(hwnd, kOrigWndProcProp);
        if (orig && orig != surfaceWndProc)
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
    }
    return (orig && orig != surfaceWndProc)
        ? CallWindowProcW(orig, hwnd, message, wParam, lParam)
        : DefWindowProcW(hwnd, message, wParam, lParam);
}

bool ensureSurfaceHook(HWND hwnd)
{
    if (GetPropW(hwnd, kOrigWndProcProp)) return true;
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR prev = SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(surfaceWndProc));
    if (!prev && GetLastError() != ERROR_SUCCESS) return false;
    if (reinterpret_cast<WNDPROC>(prev) != surfaceWndProc) {
        SetPropW(hwnd, kOrigWndProcProp, reinterpret_cast<HANDLE>(prev));
    }
    return true;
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

// COM ITipInvocation interface for Windows 10/11 native Touch Keyboard (Surface).
struct DECLSPEC_UUID("37c994e7-432b-4834-a2f7-dce1f13b834b") ITipInvocation : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Toggle(HWND wnd) = 0;
};
} // namespace

bool configureTouchSurface(std::uintptr_t window)
{
    const HWND hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return false;
    DWORD process = 0;
    const DWORD thread = GetWindowThreadProcessId(hwnd, &process);
    if (!canConfigureSurface(process, GetCurrentProcessId(), thread, GetCurrentThreadId())) return false;
    SetPropW(hwnd, L"MicrosoftTabletPenServiceProperty", reinterpret_cast<HANDLE>(kDisableTabletGestures));
    return true;
}

bool applyAcrylicBackdrop(std::uintptr_t window, bool enabled)
{
    const HWND hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return false;
    const auto setAttr = systemFunctions().setAttribute;
    if (!setAttr) return false;
    // DWMWA_USE_IMMERSIVE_DARK_MODE (20)
    const BOOL dark = TRUE;
    setAttr(hwnd, 20, &dark, sizeof(dark));
    // Per-pixel translucent layered windows (WA_TranslucentBackground) paint their
    // own smooth rounded obsidian glass + drop shadow via paintLiquidGlass().
    // Setting DWMWA_SYSTEMBACKDROP_TYPE on WS_EX_LAYERED paints a rectangular DWM
    // backdrop across the transparent shadow inset outside the rounded card.
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_LAYERED) {
        const DWORD none = 1u; // DWMSBT_NONE
        setAttr(hwnd, 38, &none, sizeof(none));
        return false;
    }
    // Standard framed windows (e.g. Settings dialog) get Win11 dark rounded chrome.
    const DWORD corner = enabled ? 2u : 0u;
    setAttr(hwnd, 33, &corner, sizeof(corner));
    const DWORD backdrop = enabled ? 3u : 1u;
    return SUCCEEDED(setAttr(hwnd, 38, &backdrop, sizeof(backdrop)));
}

TabletPosture queryTabletPosture()
{
    TabletPosture posture;
    // SM_CONVERTIBLESLATEMODE (0x2003): 0 means slate/tablet mode (Surface keyboard detached).
    posture.slateMode = (GetSystemMetrics(0x2003) == 0);
    const auto getRot = systemFunctions().getAutoRotation;
    DWORD rotState = 0;
    if (getRot && getRot(&rotState)) {
        // AR_ENABLED == 0; non-zero bits indicate disabled/locked/not-supported.
        posture.autoRotateEnabled = (rotState == 0);
    }
    posture.lastPointer = static_cast<PointerKind>(g_lastPointerKind.load(std::memory_order_relaxed));
    return posture;
}

bool toggleTouchKeyboard()
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    static const CLSID clsidTip = {0x4ce576fa, 0x83dc, 0x4f88, {0x95, 0x1c, 0x9d, 0x07, 0x82, 0xb4, 0xe3, 0x76}};
    static const IID iidTip = {0x37c994e7, 0x432b, 0x4834, {0xa2, 0xf7, 0xdc, 0xe1, 0xf1, 0x3b, 0x83, 0x4b}};
    ITipInvocation *tip = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(clsidTip, nullptr, CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
                                   iidTip, reinterpret_cast<void **>(&tip))) && tip) {
        ok = SUCCEEDED(tip->Toggle(GetDesktopWindow()));
        tip->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    if (ok) return true;
    // Fallback: launch TabTip.exe directly (standard Windows Touch Keyboard host).
    const HINSTANCE res = ShellExecuteW(
        nullptr, L"open",
        L"C:\\Program Files\\Common Files\\microsoft shared\\ink\\TabTip.exe",
        nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<std::intptr_t>(res) > 32;
}

bool setNonActivating(std::uintptr_t window, bool enabled)
{
    const HWND hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return false;
    DWORD process = 0;
    const DWORD thread = GetWindowThreadProcessId(hwnd, &process);
    if (!canConfigureSurface(process, GetCurrentProcessId(), thread, GetCurrentThreadId())) return false;
    // Always disable Windows press-and-hold square & flicks on Surface touchscreens.
    SetPropW(hwnd, L"MicrosoftTabletPenServiceProperty", reinterpret_cast<HANDLE>(kDisableTabletGestures));

    SetLastError(ERROR_SUCCESS);
    const LONG_PTR oldStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!oldStyle && GetLastError() != ERROR_SUCCESS) return false;
    const LONG_PTR style = enabled ? oldStyle | WS_EX_NOACTIVATE : oldStyle & ~LONG_PTR(WS_EX_NOACTIVATE);
    const bool prevNoActivate = GetPropW(hwnd, kNonActivatingProp) != nullptr;
    if (!ensureSurfaceHook(hwnd)) return false;
    if (enabled) SetPropW(hwnd, kNonActivatingProp, reinterpret_cast<HANDLE>(std::uintptr_t{1}));
    else RemovePropW(hwnd, kNonActivatingProp);

    const auto rollback = [&] {
        if (prevNoActivate) SetPropW(hwnd, kNonActivatingProp, reinterpret_cast<HANDLE>(std::uintptr_t{1}));
        else RemovePropW(hwnd, kNonActivatingProp);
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
        const auto dpi = (std::uint64_t(scale) * 96 + 50) / 100;
        if (!dpi || dpi > std::numeric_limits<std::uint32_t>::max()) return sample;
        sample.frame = rect(frame);
        sample.monitor = rect(info.rcMonitor);
        sample.effectiveDpi = static_cast<std::uint32_t>(dpi);
        sample.geometryKnown = true;
    }
    target.foreground = reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    if (!fullscreenCandidate(sample)) return sample;
    target.desktop = currentDesktop(window);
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
