#include "display_brightness_win_p.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wbemidl.h>
#include <oleauto.h>
#include <objidl.h>
#include <QElapsedTimer>
#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

namespace DisplayBrightnessWin {
namespace {
constexpr LONG waitMs = 2500;
template<class T> struct ComPtr {
    T *p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    ComPtr(ComPtr &&other) noexcept : p(std::exchange(other.p, nullptr)) {}
    ~ComPtr() { if (p) p->Release(); }
};
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
struct Bstr {
    BSTR p;
    explicit Bstr(const wchar_t *s) : p(SysAllocString(s)) {}
    explicit Bstr(const QString &s)
        : p(SysAllocStringLen(reinterpret_cast<const OLECHAR *>(s.utf16()), UINT(s.size()))) {}
    ~Bstr() { SysFreeString(p); }
};
struct Variant {
    VARIANT v;
    Variant() { VariantInit(&v); }
    ~Variant() { VariantClear(&v); }
};
bool secure(IUnknown *proxy)
{
    if (!proxy) return false;
    // Local WMI uses the current user's token; never set process-wide COM security.
    if (FAILED(CoSetProxyBlanket(proxy, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE,
                                nullptr, EOAC_NONE))) return false;
    ComPtr<IRpcOptions> options;
    if (SUCCEEDED(proxy->QueryInterface(IID_IRpcOptions, reinterpret_cast<void **>(&options.p))))
        // This property uses RPC's finite timeout scale (0..9), not milliseconds.
        options.p->Set(proxy, COMBND_RPCTIMEOUT, RPC_C_BINDING_MIN_TIMEOUT);
    return true;
}
QString stringProperty(IWbemClassObject *object, const wchar_t *key)
{
    Variant value;
    if (FAILED(object->Get(key, 0, &value.v, nullptr, nullptr)) || value.v.vt != VT_BSTR)
        return {};
    return QString::fromWCharArray(value.v.bstrVal, int(SysStringLen(value.v.bstrVal)));
}
int integerProperty(IWbemClassObject *object, const wchar_t *key)
{
    Variant value, number;
    if (FAILED(object->Get(key, 0, &value.v, nullptr, nullptr))) return -1;
    if (value.v.vt != VT_UI1 && value.v.vt != VT_UI2 && value.v.vt != VT_UI4
        && value.v.vt != VT_I1 && value.v.vt != VT_I2 && value.v.vt != VT_I4) return -1;
    if (FAILED(VariantChangeType(&number.v, &value.v, 0, VT_I4))) return -1;
    return number.v.lVal;
}
bool active(IWbemClassObject *object)
{
    Variant value;
    return SUCCEEDED(object->Get(L"Active", 0, &value.v, nullptr, nullptr))
        && value.v.vt == VT_BOOL && value.v.boolVal == VARIANT_TRUE;
}
QVector<int> brightnessLevels(IWbemClassObject *object)
{
    Variant value;
    QVector<int> result;
    if (FAILED(object->Get(L"Level", 0, &value.v, nullptr, nullptr))
        || value.v.vt != (VT_ARRAY | VT_UI1) || !value.v.parray
        || SafeArrayGetDim(value.v.parray) != 1) return result;
    LONG low = 0, high = -1;
    if (FAILED(SafeArrayGetLBound(value.v.parray, 1, &low))
        || FAILED(SafeArrayGetUBound(value.v.parray, 1, &high))
        || high < low || qint64(high) - low > 255) return result;
    for (qint64 cursor = low; cursor <= high; ++cursor) {
        LONG i = LONG(cursor);
        BYTE level = 0;
        if (FAILED(SafeArrayGetElement(value.v.parray, &i, &level))) return {};
        if (level > 100) return {};
        result.append(level);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}
struct Wmi {
    Apartment apartment; // Must outlive all interfaces.
    ComPtr<IWbemLocator> locator;
    ComPtr<IWbemServices> services;
    Wmi()
    {
        if (FAILED(apartment.result)) return;
        if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_IWbemLocator, reinterpret_cast<void **>(&locator.p)))) return;
        Bstr space(L"ROOT\\WMI");
        // ConnectServer's documented maximum-wait flag bounds connection to 120s.
        if (!space.p) return;
        HRESULT connected = locator.p->ConnectServer(space.p, nullptr, nullptr, nullptr,
                            WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr, &services.p);
        if (FAILED(connected) || !secure(services.p)) {
            if (services.p) services.p->Release();
            services.p = nullptr;
        }
    }
    std::vector<ComPtr<IWbemClassObject>> rows(const wchar_t *query, bool &complete)
    {
        complete = false;
        std::vector<ComPtr<IWbemClassObject>> result;
        if (!services.p) return result;
        Bstr language(L"WQL"), text(query);
        ComPtr<IEnumWbemClassObject> enumerator;
        if (!language.p || !text.p || FAILED(services.p->ExecQuery(language.p, text.p,
            WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &enumerator.p))
            || !secure(enumerator.p)) return result;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < waitMs && result.size() < 256) {
            ComPtr<IWbemClassObject> object;
            ULONG count = 0;
            HRESULT hr = enumerator.p->Next(200, 1, &object.p, &count);
            if (FAILED(hr)) break;
            if (count && object.p) result.push_back(std::move(object));
            if (hr == WBEM_S_FALSE) { complete = true; break; }
        }
        return result;
    }
};
QString wmiDevicePath(QString instance)
{
    // WMI appends a numeric logical instance suffix to the PnP instance ID.
    int pos = instance.lastIndexOf(QLatin1Char('_'));
    if (pos >= 0) {
        bool number = false;
        instance.mid(pos + 1).toUInt(&number);
        if (number) instance.truncate(pos);
    }
    return normalizedDevicePath(instance);
}
QList<WmiPanel> panels(Wmi &wmi)
{
    bool readsComplete = false, methodsComplete = false;
    auto reads = wmi.rows(L"SELECT * FROM WmiMonitorBrightness WHERE Active = TRUE", readsComplete);
    if (reads.empty()) return {};
    auto methods = wmi.rows(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active = TRUE",
                            methodsComplete);
    QList<WmiPanel> result;
    for (const auto &row : reads) {
        if (!active(row.p)) continue;
        WmiPanel panel;
        panel.instance = stringProperty(row.p, L"InstanceName");
        if (panel.instance.isEmpty()) continue;
        panel.devicePath = wmiDevicePath(panel.instance);
        int brightness = integerProperty(row.p, L"CurrentBrightness");
        if (brightness >= 0 && brightness <= 100) panel.percent = brightness;
        panel.levels = brightnessLevels(row.p);
        int matches = 0;
        for (const auto &method : methods)
            if (active(method.p) && panel.instance.compare(stringProperty(method.p, L"InstanceName"),
                Qt::CaseInsensitive) == 0 && !stringProperty(method.p, L"__PATH").isEmpty()) ++matches;
        panel.writable = readsComplete && methodsComplete && matches == 1
            && panel.percent >= 0 && panel.levels.size() > 1;
        result.append(panel);
    }
    for (auto &panel : result) {
        int instances = 0;
        for (const auto &other : result)
            if (panel.instance.compare(other.instance, Qt::CaseInsensitive) == 0) ++instances;
        if (instances != 1) panel.writable = false;
    }
    return result;
}
} // namespace

QString normalizedDevicePath(QString path)
{
    if (path.startsWith(QStringLiteral("\\\\?\\"))) path.remove(0, 4);
    int guid = path.indexOf(QStringLiteral("#{"));
    if (guid >= 0) path.truncate(guid);
    path.replace(QLatin1Char('#'), QLatin1Char('\\'));
    return path.toCaseFolded();
}
QList<WmiPanel> queryWmiPanels()
{
    Wmi wmi;
    return panels(wmi);
}
void setWmiPanel(const QString &instance, int percent)
{
    Wmi wmi;
    auto current = panels(wmi);
    const WmiPanel *selected = nullptr;
    for (const auto &panel : current) {
        if (panel.instance.compare(instance, Qt::CaseInsensitive) != 0) continue;
        if (selected || !panel.writable) return;
        selected = &panel;
    }
    if (!selected || !wmi.services.p) return;
    bool complete = false;
    auto methods = wmi.rows(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active = TRUE", complete);
    if (!complete) return;
    QString path;
    for (const auto &method : methods) {
        if (!active(method.p) || instance.compare(stringProperty(method.p, L"InstanceName"),
                                                Qt::CaseInsensitive) != 0) continue;
        if (!path.isEmpty()) return;
        path = stringProperty(method.p, L"__PATH");
        if (path.isEmpty()) return;
    }
    if (path.isEmpty()) return;
    percent = std::clamp(percent, 0, 100);
    int level = *std::min_element(selected->levels.begin(), selected->levels.end(),
        [percent](int a, int b) { return std::abs(a - percent) < std::abs(b - percent); });
    ComPtr<IWbemClassObject> type, signature, input;
    ComPtr<IWbemCallResult> classCall;
    Bstr className(L"WmiMonitorBrightnessMethods"), methodName(L"WmiSetBrightness"), objectPath(path);
    if (!className.p || !methodName.p || !objectPath.p
        || FAILED(wmi.services.p->GetObject(className.p, WBEM_FLAG_RETURN_IMMEDIATELY,
                                           nullptr, nullptr, &classCall.p)) || !classCall.p
        || FAILED(classCall.p->GetResultObject(waitMs, &type.p)) || !type.p
        || FAILED(type.p->GetMethod(methodName.p, 0, &signature.p, nullptr)) || !signature.p
        || FAILED(signature.p->SpawnInstance(0, &input.p))) return;
    Variant timeout, brightness;
    // WMI maps CIM uint32 to Automation VT_I4 (Numbers (WMI)).
    timeout.v.vt = VT_I4;
    timeout.v.lVal = 0;
    brightness.v.vt = VT_UI1;
    brightness.v.bVal = BYTE(level);
    if (FAILED(input.p->Put(L"Timeout", 0, &timeout.v, 0))
        || FAILED(input.p->Put(L"Brightness", 0, &brightness.v, 0))) return;
    ComPtr<IWbemCallResult> call;
    if (FAILED(wmi.services.p->ExecMethod(objectPath.p, methodName.p,
            WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, input.p, nullptr, &call.p)) || !call.p) return;
    LONG status = WBEM_S_TIMEDOUT;
    call.p->GetCallStatus(waitMs, &status);
    // The interface has no completion result; a later query reports actual hardware state.
}
} // namespace DisplayBrightnessWin
