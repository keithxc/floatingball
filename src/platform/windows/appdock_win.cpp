#include "appdock_win_p.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <knownfolders.h>
#include <propsys.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cstring>

#include "uiicons.h"
#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

namespace AppDockWin {
namespace {

struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

static constexpr PROPERTYKEY kPkeyAppUserModelId = {
    {0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}},
    5
};

QImage imageFromHBitmap(HBITMAP hBmp)
{
    if (!hBmp) return {};
    BITMAP bm{};
    if (!GetObjectW(hBmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0)
        return {};
    const int w = bm.bmWidth;
    const int h = bm.bmHeight;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // top-down DIB
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    HDC hdc = GetDC(nullptr);
    const int got = hdc ? GetDIBits(hdc, hBmp, 0, UINT(h), img.bits(), &bi, DIB_RGB_COLORS) : 0;
    if (hdc) ReleaseDC(nullptr, hdc);
    if (!got) return {};

    // Legacy 24-bit/non-alpha bitmaps leave alpha channel 0 for all pixels;
    // detect all-zero alpha and mark non-black pixels opaque.
    bool anyAlpha = false;
    const int total = w * h;
    const auto *px = reinterpret_cast<const QRgb *>(img.constBits());
    for (int i = 0; i < total; ++i) {
        if (qAlpha(px[i]) != 0) { anyAlpha = true; break; }
    }
    if (!anyAlpha) {
        auto *mut = reinterpret_cast<QRgb *>(img.bits());
        for (int i = 0; i < total; ++i) {
            mut[i] = qRgba(qRed(mut[i]), qGreen(mut[i]), qBlue(mut[i]), 255);
        }
    }
    return img;
}

QIcon iconFromHBitmap(HBITMAP hBmp)
{
    const QImage img = imageFromHBitmap(hBmp);
    return img.isNull() ? QIcon() : QIcon(QPixmap::fromImage(img));
}

QIcon iconFromHIcon(HICON hIcon)
{
    if (!hIcon) return {};
    ICONINFO ii{};
    if (!GetIconInfo(hIcon, &ii)) return {};
    QImage img;
    if (ii.hbmColor) {
        img = imageFromHBitmap(ii.hbmColor);
    } else if (ii.hbmMask) {
        img = imageFromHBitmap(ii.hbmMask);
    }
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return img.isNull() ? QIcon() : QIcon(QPixmap::fromImage(img));
}

QIcon iconForFilePath(const QString &path)
{
    static QHash<QString, QIcon> cache;
    const QString key = path.toLower();
    auto it = cache.constFind(key);
    if (it != cache.constEnd()) return *it;

    SHFILEINFOW sfi{};
    const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
    QIcon icon;
    if (SHGetFileInfoW(wpath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
        icon = iconFromHIcon(sfi.hIcon);
        DestroyIcon(sfi.hIcon);
    }
    if (cache.size() > 512) cache.clear();
    cache.insert(key, icon);
    return icon;
}

QString processImagePath(DWORD pid)
{
    if (!pid) return {};
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    wchar_t buf[MAX_PATH * 4]{};
    DWORD len = static_cast<DWORD>(std::size(buf));
    QString out;
    if (QueryFullProcessImageNameW(hProc, 0, buf, &len) && len > 0) {
        out = QString::fromWCharArray(buf, int(len));
    }
    CloseHandle(hProc);
    return out;
}

struct ChildPidProbe {
    DWORD hostPid = 0;
    DWORD childPid = 0;
};

BOOL CALLBACK findUwpChildPidProc(HWND child, LPARAM lp)
{
    auto *probe = reinterpret_cast<ChildPidProbe *>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(child, &pid);
    if (pid && pid != probe->hostPid) {
        probe->childPid = pid;
        return FALSE;
    }
    return TRUE;
}

QIcon iconForHwnd(HWND hwnd, const QString &exePath)
{
    HICON hIcon = nullptr;
    DWORD_PTR res = 0;
    if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 60, &res) && res)
        hIcon = reinterpret_cast<HICON>(res);
    if (!hIcon && SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 60, &res) && res)
        hIcon = reinterpret_cast<HICON>(res);
    if (!hIcon) hIcon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
    if (!hIcon) hIcon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICONSM));
    if (hIcon) {
        QIcon icon = iconFromHIcon(hIcon);
        if (!icon.isNull()) return icon;
    }
    if (!exePath.isEmpty()) {
        QIcon icon = iconForFilePath(exePath);
        if (!icon.isNull()) return icon;
    }
    return FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
}

QString knownFolderPath(REFKNOWNFOLDERID id)
{
    PWSTR raw = nullptr;
    QString out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw) {
        out = QDir::fromNativeSeparators(QString::fromWCharArray(raw));
        CoTaskMemFree(raw);
    }
    return out;
}

QString formatHwndId(HWND hwnd)
{
    return QStringLiteral("win:%1").arg(reinterpret_cast<quintptr>(hwnd), 0, 16);
}

HWND parseHwndId(const QString &windowId)
{
    if (!windowId.startsWith(QLatin1String("win:"))) return nullptr;
    bool ok = false;
    const quintptr val = windowId.mid(4).toULongLong(&ok, 16);
    if (!ok || !val) return nullptr;
    HWND hwnd = reinterpret_cast<HWND>(val);
    return IsWindow(hwnd) ? hwnd : nullptr;
}

bool isSkipShortcutName(const QString &name)
{
    const QString lo = name.toLower();
    return lo.contains(QLatin1String("uninstall"))
        || lo.contains(QLatin1String("卸载"))
        || lo.contains(QLatin1String("readme"))
        || lo.contains(QLatin1String("help"))
        || lo.contains(QLatin1String("manual"))
        || lo.contains(QLatin1String("license"));
}

QString resolveShortcutTarget(const QString &lnkPath)
{
    IShellLinkW *link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&link))) || !link)
        return {};
    IPersistFile *pf = nullptr;
    QString target;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf))) && pf) {
        const std::wstring wpath = QDir::toNativeSeparators(lnkPath).toStdWString();
        if (SUCCEEDED(pf->Load(wpath.c_str(), STGM_READ))) {
            wchar_t buf[MAX_PATH * 2]{};
            if (SUCCEEDED(link->GetPath(buf, int(std::size(buf)), nullptr, SLGP_RAWPATH))) {
                target = QDir::fromNativeSeparators(QString::fromWCharArray(buf));
            }
        }
        pf->Release();
    }
    link->Release();
    return target;
}

struct WindowEnumCtx {
    DWORD ownPid = GetCurrentProcessId();
    HWND fgHwnd = GetForegroundWindow();
    IVirtualDesktopManager *vdm = nullptr;
    QSet<QString> pinnedLower;
    QList<DockAppEntry> results;
};

BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM lp)
{
    auto *ctx = reinterpret_cast<WindowEnumCtx *>(lp);
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TOOLWINDOW) return TRUE;
    if (exStyle & WS_EX_NOACTIVATE) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid || pid == ctx->ownPid) return TRUE;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0)
        return TRUE;

    if (ctx->vdm) {
        BOOL onCurrent = TRUE;
        if (SUCCEEDED(ctx->vdm->IsWindowOnCurrentVirtualDesktop(hwnd, &onCurrent)) && !onCurrent)
            return TRUE;
    }

    wchar_t titleBuf[512]{};
    const int titleLen = GetWindowTextW(hwnd, titleBuf, int(std::size(titleBuf)));
    if (titleLen <= 0) return TRUE;
    const QString title = QString::fromWCharArray(titleBuf, titleLen).trimmed();
    if (title.isEmpty()) return TRUE;

    wchar_t classBuf[128]{};
    const int clsLen = GetClassNameW(hwnd, classBuf, int(std::size(classBuf)));
    const QString cls = clsLen > 0 ? QString::fromWCharArray(classBuf, clsLen) : QString();
    if (cls == QLatin1String("Progman") || cls == QLatin1String("WorkerW") ||
        cls == QLatin1String("Shell_TrayWnd") || cls == QLatin1String("Shell_SecondaryTrayWnd") ||
        cls == QLatin1String("Windows.UI.Core.CoreWindow"))
        return TRUE;

    QString exePath = processImagePath(pid);
    QFileInfo exeInfo(exePath);
    if (exeInfo.fileName().compare(QLatin1String("ApplicationFrameHost.exe"), Qt::CaseInsensitive) == 0) {
        ChildPidProbe probe{pid, 0};
        EnumChildWindows(hwnd, findUwpChildPidProc, reinterpret_cast<LPARAM>(&probe));
        if (probe.childPid) {
            const QString realExe = processImagePath(probe.childPid);
            if (!realExe.isEmpty()) {
                exePath = realExe;
                exeInfo = QFileInfo(exePath);
            }
        }
    }

    QString appName = exeInfo.completeBaseName();
    if (appName.isEmpty()) appName = title;
    // Polish common Windows process names
    if (appName.compare(QLatin1String("explorer"), Qt::CaseInsensitive) == 0) appName = QStringLiteral("File Explorer");
    else if (appName.compare(QLatin1String("msedge"), Qt::CaseInsensitive) == 0) appName = QStringLiteral("Edge");
    else if (appName.compare(QLatin1String("WindowsTerminal"), Qt::CaseInsensitive) == 0) appName = QStringLiteral("Terminal");
    else if (appName.compare(QLatin1String("SystemSettings"), Qt::CaseInsensitive) == 0) appName = QStringLiteral("Settings");

    DockAppEntry entry;
    entry.windowId = formatHwndId(hwnd);
    entry.id = appName.toLower();
    entry.appKey = (!exePath.isEmpty() ? exeInfo.fileName().toLower() : entry.id);
    entry.name = appName;
    entry.caption = title;
    entry.launchTarget = QDir::fromNativeSeparators(exePath);
    entry.icon = iconForHwnd(hwnd, exePath);
    entry.running = true;
    entry.active = (hwnd == ctx->fgHwnd);
    entry.minimized = (IsIconic(hwnd) != FALSE);
    entry.pinned = !entry.launchTarget.isEmpty() && ctx->pinnedLower.contains(entry.launchTarget.toLower());
    ctx->results.append(entry);
    return TRUE;
}

struct WinCatalogCache {
    bool loaded = false;
    QString fingerprint;
    QList<AppCatalogBackend::RawCatalogEntry> entries;
};

WinCatalogCache &catalogCache()
{
    static WinCatalogCache cache;
    return cache;
}

QList<AppCatalogBackend::RawCatalogEntry> scanWindowsApps()
{
    ComScope com;
    QList<AppCatalogBackend::RawCatalogEntry> out;
    QSet<QString> seenKeys;

    // 1. Modern UWP / MSIX + Start Menu entries via FOLDERID_AppsFolder (Windows 10/11 canonical catalog)
    IShellItem *appsFolder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
                                       IID_PPV_ARGS(&appsFolder))) && appsFolder) {
        IEnumShellItems *enumItems = nullptr;
        if (SUCCEEDED(appsFolder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&enumItems))) && enumItems) {
            IShellItem *item = nullptr;
            while (enumItems->Next(1, &item, nullptr) == S_OK && item) {
                PWSTR nameRaw = nullptr;
                QString displayName;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &nameRaw)) && nameRaw) {
                    displayName = QString::fromWCharArray(nameRaw).trimmed();
                    CoTaskMemFree(nameRaw);
                }
                QString aumid;
                IShellItem2 *item2 = nullptr;
                if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&item2))) && item2) {
                    PWSTR idRaw = nullptr;
                    if (item2->GetString(kPkeyAppUserModelId, &idRaw) == S_OK && idRaw) {
                        aumid = QString::fromWCharArray(idRaw).trimmed();
                        CoTaskMemFree(idRaw);
                    }
                    item2->Release();
                }
                if (!displayName.isEmpty() && !aumid.isEmpty() && !isSkipShortcutName(displayName)) {
                    const QString key = displayName.toLower();
                    if (!seenKeys.contains(key)) {
                        seenKeys.insert(key);
                        QIcon icon;
                        IShellItemImageFactory *imgFactory = nullptr;
                        if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&imgFactory))) && imgFactory) {
                            HBITMAP hBmp = nullptr;
                            const SIZE sz{64, 64};
                            if (SUCCEEDED(imgFactory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hBmp)) && hBmp) {
                                icon = iconFromHBitmap(hBmp);
                                DeleteObject(hBmp);
                            }
                            imgFactory->Release();
                        }
                        if (icon.isNull()) icon = FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);

                        AppCatalogBackend::RawCatalogEntry raw;
                        raw.entry.id = aumid;
                        raw.entry.appKey = aumid.toLower();
                        raw.entry.name = displayName;
                        raw.entry.launchTarget = QStringLiteral("shell:AppsFolder\\") + aumid;
                        raw.entry.icon = icon;
                        raw.entry.categories = {QStringLiteral("Applications")};
                        raw.dedupKey = key;
                        raw.secondaryDedupKey = aumid.toLower();
                        out.append(raw);
                    }
                }
                item->Release();
            }
            enumItems->Release();
        }
        appsFolder->Release();
    }

    // 2. Classic Start Menu .lnk shortcuts (catches portable / MSYS2 / dev tools absent from AppsFolder)
    for (const QString &dirPath : startMenuWatchDirs()) {
        QDirIterator it(dirPath, {QStringLiteral("*.lnk")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString lnk = it.next();
            const QFileInfo fi(lnk);
            const QString name = fi.completeBaseName().trimmed();
            if (name.isEmpty() || isSkipShortcutName(name)) continue;
            const QString key = name.toLower();
            if (seenKeys.contains(key)) continue;
            const QString target = resolveShortcutTarget(lnk);
            if (!target.isEmpty() && !target.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) continue;
            seenKeys.insert(key);

            AppCatalogBackend::RawCatalogEntry raw;
            raw.entry.id = key;
            raw.entry.appKey = !target.isEmpty() ? QFileInfo(target).fileName().toLower() : key;
            raw.entry.name = name;
            raw.entry.launchTarget = QDir::fromNativeSeparators(lnk);
            raw.entry.icon = iconForFilePath(!target.isEmpty() ? target : lnk);
            if (raw.entry.icon.isNull()) raw.entry.icon = FloatingIcons::make(FloatingIcons::Orb, QColor("#dce8f8"), 32);
            raw.entry.categories = {QStringLiteral("Applications")};
            raw.canonicalTarget = !target.isEmpty() ? target : raw.entry.launchTarget;
            raw.dedupKey = key;
            out.append(raw);
        }
    }

    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(out.begin(), out.end(), [&](const auto &a, const auto &b) {
        return collator.compare(a.entry.name, b.entry.name) < 0;
    });
    return out;
}

} // namespace

QList<DockAppEntry> queryOpenWindows(const QStringList &pinnedTargets)
{
    ComScope com;
    WindowEnumCtx ctx;
    for (const QString &p : pinnedTargets) ctx.pinnedLower.insert(p.toLower());
    CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ctx.vdm));
    EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.vdm) ctx.vdm->Release();
    return ctx.results;
}

bool activateWindowById(const QString &windowId, bool allowMinimizeIfActive, DesktopActions::Outcome *out)
{
    HWND hwnd = parseHwndId(windowId);
    if (!hwnd) return false;
    HWND fg = GetForegroundWindow();
    if (allowMinimizeIfActive && hwnd == fg && !IsIconic(hwnd)) {
        ShowWindowAsync(hwnd, SW_MINIMIZE);
        if (out) *out = {true, QStringLiteral("已最小化窗口")};
        return true;
    }
    if (IsIconic(hwnd)) ShowWindowAsync(hwnd, SW_RESTORE);
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD curThread = GetCurrentThreadId();
    const bool attached = (fgThread && fgThread != curThread) && AttachThreadInput(curThread, fgThread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached) AttachThreadInput(curThread, fgThread, FALSE);
    if (out) *out = {true, QStringLiteral("已切换窗口")};
    return true;
}

bool closeWindowById(const QString &windowId, DesktopActions::Outcome *out)
{
    HWND hwnd = parseHwndId(windowId);
    if (!hwnd) return false;
    const bool ok = PostMessageW(hwnd, WM_CLOSE, 0, 0) != FALSE;
    if (out) *out = {ok, ok ? QStringLiteral("已请求关闭窗口") : QStringLiteral("无法关闭窗口")};
    return ok;
}

DesktopActions::Outcome launchTarget(const QString &launchTarget, const QString &displayName)
{
    const QString target = launchTarget.trimmed();
    if (target.isEmpty()) return {false, QStringLiteral("无效的启动目标")};
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = L"open";
    std::wstring wFile;
    if (target.startsWith(QLatin1String("shell:"), Qt::CaseInsensitive)) {
        wFile = target.toStdWString();
    } else {
        wFile = QDir::toNativeSeparators(target).toStdWString();
    }
    sei.lpFile = wFile.c_str();
    sei.nShow = SW_SHOWNORMAL;
    const bool ok = ShellExecuteExW(&sei) != FALSE;
    const QString name = displayName.isEmpty() ? QFileInfo(target).completeBaseName() : displayName;
    return {ok, ok ? (QStringLiteral("✓ 已启动 ") + name) : (QStringLiteral("无法启动 ") + name)};
}

DesktopActions::Outcome minimizeAllWindows()
{
    const QList<DockAppEntry> wins = queryOpenWindows({});
    for (const DockAppEntry &w : wins) {
        if (HWND hwnd = parseHwndId(w.windowId)) {
            if (!IsIconic(hwnd)) ShowWindowAsync(hwnd, SW_MINIMIZE);
        }
    }
    return {true, QStringLiteral("已最小化所有窗口")};
}

QStringList startMenuWatchDirs()
{
    QStringList dirs;
    const QString common = knownFolderPath(FOLDERID_CommonPrograms);
    const QString user = knownFolderPath(FOLDERID_Programs);
    if (!common.isEmpty() && QDir(common).exists()) dirs.append(common);
    if (!user.isEmpty() && QDir(user).exists() && !dirs.contains(user)) dirs.append(user);
    return dirs;
}

bool refreshCatalog(bool forceCheck)
{
    auto &cache = catalogCache();
    if (cache.loaded && !forceCheck) return false;
    QList<AppCatalogBackend::RawCatalogEntry> fresh = scanWindowsApps();
    QStringList keys;
    keys.reserve(fresh.size());
    for (const auto &e : fresh) keys.append(e.entry.name + QLatin1Char('|') + e.entry.launchTarget);
    const QString fp = keys.join(QLatin1Char('\n'));
    const bool changed = !cache.loaded || fp != cache.fingerprint;
    cache.loaded = true;
    cache.fingerprint = fp;
    cache.entries = std::move(fresh);
    return changed;
}

QList<AppCatalogBackend::RawCatalogEntry> rawInstalledApps(int maxCount)
{
    auto &cache = catalogCache();
    if (!cache.loaded) refreshCatalog(true);
    if (maxCount <= 0 || cache.entries.size() <= maxCount) return cache.entries;
    return cache.entries.mid(0, maxCount);
}

std::optional<AppCatalogBackend::RawCatalogEntry> resolvePinnedTarget(const QString &launchTarget)
{
    const QString clean = launchTarget.trimmed();
    if (clean.isEmpty()) return std::nullopt;
    for (const auto &e : rawInstalledApps(500)) {
        if (e.entry.launchTarget.compare(clean, Qt::CaseInsensitive) == 0 ||
            e.canonicalTarget.compare(clean, Qt::CaseInsensitive) == 0) {
            return e;
        }
    }
    const QFileInfo fi(clean);
    if (!fi.exists()) return std::nullopt;
    AppCatalogBackend::RawCatalogEntry raw;
    raw.entry.id = fi.completeBaseName().toLower();
    raw.entry.appKey = fi.fileName().toLower();
    raw.entry.name = fi.completeBaseName();
    raw.entry.launchTarget = QDir::fromNativeSeparators(clean);
    raw.entry.icon = iconForFilePath(clean);
    raw.canonicalTarget = raw.entry.launchTarget;
    raw.dedupKey = raw.entry.id;
    return raw;
}

QStringList systemDefaultPinnedTargets()
{
    QStringList out;
    const QString appData = knownFolderPath(FOLDERID_RoamingAppData);
    if (!appData.isEmpty()) {
        const QString taskbarDir = appData + QStringLiteral("/Microsoft/Internet Explorer/Quick Launch/User Pinned/TaskBar");
        QDir d(taskbarDir);
        if (d.exists()) {
            for (const QFileInfo &fi : d.entryInfoList({QStringLiteral("*.lnk")}, QDir::Files, QDir::Name)) {
                out.append(QDir::fromNativeSeparators(fi.absoluteFilePath()));
            }
        }
    }
    return out;
}

} // namespace AppDockWin
#endif
