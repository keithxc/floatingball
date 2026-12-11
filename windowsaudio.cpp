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
        VolumeState state;
        if (!volume.value) return state;
        float scalar = 0;
        BOOL muted = FALSE;
        if (FAILED(volume.value->GetMasterVolumeLevelScalar(&scalar)) ||
            FAILED(volume.value->GetMute(&muted)) || !volumePercent(scalar, &state.percent)) return state;
        state.muted = muted != FALSE;
        state.available = true;
        return state;
    }
};
}
VolumeState queryVolume() { return Endpoint().read(); }
bool setVolume(int percent)
{
    Endpoint endpoint;
    if (!endpoint.volume.value) return false;
    if (FAILED(endpoint.volume.value->SetMasterVolumeLevelScalar(volumeScalar(percent), nullptr))) return false;
    return SUCCEEDED(endpoint.volume.value->SetMute(percent <= 0, nullptr));
}
VolumeState toggleMute()
{
    Endpoint endpoint;
    const auto before = endpoint.read();
    if (!before.available || FAILED(endpoint.volume.value->SetMute(!before.muted, nullptr))) return {};
    return endpoint.read();
}
} // namespace WindowsNative
