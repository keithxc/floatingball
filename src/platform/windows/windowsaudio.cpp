#include "windowsnative.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

namespace WindowsNative {
namespace {
template<class T> struct ComPtr {
    ComPtr() = default;
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    T *value = nullptr;
    ~ComPtr() { if (value) value->Release(); }
};
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    bool usable() const { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
};
struct Endpoint {
    // Destruction order releases interfaces before balancing CoInitializeEx.
    Apartment apartment;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> volume;
    Endpoint()
    {
        if (!apartment.usable()) return;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                    __uuidof(IMMDeviceEnumerator),
                                    reinterpret_cast<void **>(&enumerator.value)))) return;
        if (FAILED(enumerator.value->GetDefaultAudioEndpoint(eRender, eMultimedia, &device.value))) return;
        device.value->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                               reinterpret_cast<void **>(&volume.value));
    }
    VolumeState read() const
    {
        if (!volume.value) return {};
        float scalar = 0;
        BOOL muted = FALSE;
        const bool scalarRead = SUCCEEDED(volume.value->GetMasterVolumeLevelScalar(&scalar));
        const bool muteRead = SUCCEEDED(volume.value->GetMute(&muted));
        return endpointState(scalarRead, scalar, muteRead, muted != FALSE);
    }
};
}
VolumeState queryVolume() { return Endpoint().read(); }
bool setVolume(int percent)
{
    Endpoint endpoint;
    if (!endpoint.volume.value) return false;
    const auto level = endpointLevel(percent);
    if (FAILED(endpoint.volume.value->SetMasterVolumeLevelScalar(level.scalar, nullptr))) return false;
    return SUCCEEDED(endpoint.volume.value->SetMute(level.muted, nullptr));
}
VolumeState toggleMute()
{
    Endpoint endpoint;
    const auto before = endpoint.read();
    if (!before.available || FAILED(endpoint.volume.value->SetMute(!before.muted, nullptr))) return {};
    return endpoint.read();
}
} // namespace WindowsNative
