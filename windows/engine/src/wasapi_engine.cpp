#include "wasapi_engine.hpp"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <ksmedia.h>
#include <propidl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace syncsonic::win {

namespace {

// Explicit GUIDs / PROPERTYKEYs so MinGW never hits missing PKEY/CLSID symbol issues
const CLSID kClsidMMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const IID kIidIMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const IID kIidIAudioClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
const IID kIidIAudioCaptureClient = {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
const IID kIidIAudioRenderClient = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};
const IID kIidIAudioEndpointVolume = {0x5CDF2C82, 0x841E, 0x4546, {0x97, 0x22, 0x0C, 0xF7, 0x40, 0x78, 0x22, 0x9A}};

// Minimal IAudioEndpointVolume vtable helper to unmute an endpoint if Windows muted it
struct IAudioEndpointVolumeVtblMin;
struct IAudioEndpointVolumeMin { IAudioEndpointVolumeVtblMin* lpVtbl; };
struct IAudioEndpointVolumeVtblMin {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void*, REFIID, void**);
    ULONG (STDMETHODCALLTYPE *AddRef)(void*);
    ULONG (STDMETHODCALLTYPE *Release)(void*);
    HRESULT (STDMETHODCALLTYPE *RegisterControlChangeNotify)(void*, void*);
    HRESULT (STDMETHODCALLTYPE *UnregisterControlChangeNotify)(void*, void*);
    HRESULT (STDMETHODCALLTYPE *GetChannelCount)(void*, UINT*);
    HRESULT (STDMETHODCALLTYPE *SetMasterVolumeLevel)(void*, float, const GUID*);
    HRESULT (STDMETHODCALLTYPE *SetMasterVolumeLevelScalar)(void*, float, const GUID*);
    HRESULT (STDMETHODCALLTYPE *GetMasterVolumeLevel)(void*, float*);
    HRESULT (STDMETHODCALLTYPE *GetMasterVolumeLevelScalar)(void*, float*);
    HRESULT (STDMETHODCALLTYPE *SetChannelVolumeLevel)(void*, UINT, float, const GUID*);
    HRESULT (STDMETHODCALLTYPE *SetChannelVolumeLevelScalar)(void*, UINT, float, const GUID*);
    HRESULT (STDMETHODCALLTYPE *GetChannelVolumeLevel)(void*, UINT, float*);
    HRESULT (STDMETHODCALLTYPE *GetChannelVolumeLevelScalar)(void*, UINT, float*);
    HRESULT (STDMETHODCALLTYPE *SetMute)(void*, BOOL, const GUID*);
    HRESULT (STDMETHODCALLTYPE *GetMute)(void*, BOOL*);
};

void ensure_endpoint_unmuted(IMMDevice* dev) {
    if (!dev) return;
    IAudioEndpointVolumeMin* ep_vol = nullptr;
    if (SUCCEEDED(dev->Activate(kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep_vol))) && ep_vol) {
        BOOL is_muted = FALSE;
        if (SUCCEEDED(ep_vol->lpVtbl->GetMute(ep_vol, &is_muted)) && is_muted) {
            ep_vol->lpVtbl->SetMute(ep_vol, FALSE, nullptr);
        }
        float vol = 1.0f;
        if (SUCCEEDED(ep_vol->lpVtbl->GetMasterVolumeLevelScalar(ep_vol, &vol)) && vol < 0.05f) {
            ep_vol->lpVtbl->SetMasterVolumeLevelScalar(ep_vol, 0.75f, nullptr);
        }
        ep_vol->lpVtbl->Release(ep_vol);
    }
}

bool read_endpoint_volume(IMMDevice* dev, float& out_vol, bool& out_muted) {
    if (!dev) return false;
    IAudioEndpointVolumeMin* ep_vol = nullptr;
    if (FAILED(dev->Activate(kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep_vol))) || !ep_vol) {
        return false;
    }
    BOOL muted = FALSE;
    float vol = 1.0f;
    ep_vol->lpVtbl->GetMasterVolumeLevelScalar(ep_vol, &vol);
    ep_vol->lpVtbl->GetMute(ep_vol, &muted);
    ep_vol->lpVtbl->Release(ep_vol);
    out_vol = vol;
    out_muted = (muted != FALSE);
    return true;
}

void write_endpoint_volume(IMMDevice* dev, float vol_scalar, bool mute) {
    if (!dev) return;
    IAudioEndpointVolumeMin* ep_vol = nullptr;
    if (FAILED(dev->Activate(kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep_vol))) || !ep_vol) {
        return;
    }
    ep_vol->lpVtbl->SetMute(ep_vol, mute ? TRUE : FALSE, nullptr);
    ep_vol->lpVtbl->SetMasterVolumeLevelScalar(ep_vol, std::clamp(vol_scalar, 0.0f, 1.0f), nullptr);
    ep_vol->lpVtbl->Release(ep_vol);
}

const PROPERTYKEY kPkeyDeviceFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
const PROPERTYKEY kPkeyDeviceEnumeratorName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 24};
const GUID kSubFormatIeeeFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
const IID kIidIMMNotificationClient = {0x7991EEC9, 0x7E89, 0x4D85, {0x83, 0x90, 0x6C, 0x70, 0x3C, 0xEC, 0x60, 0xC0}};

class DeviceNotificationClient final : public IMMNotificationClient {
public:
    explicit DeviceNotificationClient(WasapiEngine* owner) : owner_(owner) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_count_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == kIidIMMNotificationClient) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override {
        if (owner_) owner_->mark_devices_dirty();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
        if (owner_) owner_->mark_devices_dirty();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {
        if (owner_) owner_->mark_devices_dirty();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override {
        if (owner_) owner_->mark_devices_dirty();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    std::atomic<ULONG> ref_count_{1};
    WasapiEngine* owner_ = nullptr;
};

struct ComScope {
    HRESULT hr = E_FAIL;
    ComScope() { hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    ~ComScope() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};

template <typename T>
void safe_release(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

std::string utf16_to_utf8(const wchar_t* wstr) {
    if (!wstr || !*wstr) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_utf16(const std::string& str) {
    if (str.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, out.data(), len);
    return out;
}

bool contains_icase(const std::string& haystack, const char* needle) {
    std::string h = haystack;
    std::string n = needle;
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

bool is_float_format(const WAVEFORMATEX* fmt) {
    if (!fmt) return false;
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        return std::memcmp(&ext->SubFormat, &kSubFormatIeeeFloat, sizeof(GUID)) == 0;
    }
    return false;
}

std::vector<float> decode_to_stereo_48k(
    const uint8_t* raw,
    uint32_t frames,
    const WAVEFORMATEX* fmt) {
    if (!raw || frames == 0 || !fmt) return {};
    const uint16_t src_ch = std::max<uint16_t>(1, fmt->nChannels);
    const bool is_flt = is_float_format(fmt);
    const uint16_t bits = fmt->wBitsPerSample;
    const size_t bytes_per_sample = std::max<size_t>(1, bits / 8);
    const size_t block_align = (fmt->nBlockAlign >= src_ch * bytes_per_sample)
                                   ? fmt->nBlockAlign
                                   : (static_cast<size_t>(src_ch) * bytes_per_sample);

    std::vector<float> stereo_src(static_cast<size_t>(frames) * 2, 0.0f);
    for (uint32_t f = 0; f < frames; ++f) {
        float ch_vals[2] = {0.0f, 0.0f};
        for (uint16_t c = 0; c < std::min<uint16_t>(2, src_ch); ++c) {
            const uint8_t* p = raw + static_cast<size_t>(f) * block_align + static_cast<size_t>(c) * bytes_per_sample;
            float v = 0.0f;
            if (is_flt && bits == 32) {
                std::memcpy(&v, p, sizeof(float));
            } else if (!is_flt && bits == 16) {
                int16_t s = 0;
                std::memcpy(&s, p, sizeof(int16_t));
                v = static_cast<float>(s) / 32768.0f;
            } else if (!is_flt && bits == 24) {
                int32_t s = (static_cast<int32_t>(p[0])) |
                            (static_cast<int32_t>(p[1]) << 8) |
                            (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16);
                v = static_cast<float>(s) / 8388608.0f;
            } else if (!is_flt && bits == 32) {
                int32_t s = 0;
                std::memcpy(&s, p, sizeof(int32_t));
                v = static_cast<float>(s) / 2147483648.0f;
            }
            ch_vals[c] = std::isfinite(v) ? v : 0.0f;
        }
        if (src_ch == 1) ch_vals[1] = ch_vals[0];
        stereo_src[static_cast<size_t>(f) * 2] = ch_vals[0];
        stereo_src[static_cast<size_t>(f) * 2 + 1] = ch_vals[1];
    }

    if (fmt->nSamplesPerSec == kDefaultSampleRate) {
        return stereo_src;
    }

    // Linear resample to 48000 Hz
    const double ratio = static_cast<double>(kDefaultSampleRate) / static_cast<double>(fmt->nSamplesPerSec);
    const uint32_t out_frames = std::max<uint32_t>(1, static_cast<uint32_t>(std::llround(frames * ratio)));
    std::vector<float> out(static_cast<size_t>(out_frames) * 2, 0.0f);
    for (uint32_t i = 0; i < out_frames; ++i) {
        const double src_pos = (static_cast<double>(i) / ratio);
        const size_t i0 = std::min<size_t>(static_cast<size_t>(src_pos), frames - 1);
        const size_t i1 = std::min<size_t>(i0 + 1, frames - 1);
        const float frac = static_cast<float>(src_pos - static_cast<double>(i0));
        out[i * 2] = stereo_src[i0 * 2] + frac * (stereo_src[i1 * 2] - stereo_src[i0 * 2]);
        out[i * 2 + 1] = stereo_src[i0 * 2 + 1] + frac * (stereo_src[i1 * 2 + 1] - stereo_src[i0 * 2 + 1]);
    }
    return out;
}

void encode_from_stereo_48k(
    const float* stereo_48k,
    uint32_t frames_48k,
    uint8_t* dst,
    uint32_t dst_frames,
    const WAVEFORMATEX* fmt) {
    if (!stereo_48k || !dst || frames_48k == 0 || dst_frames == 0 || !fmt) return;

    const uint16_t dst_ch = std::max<uint16_t>(1, fmt->nChannels);
    const bool is_flt = is_float_format(fmt);
    const uint16_t bits = fmt->wBitsPerSample;
    const size_t bytes_per_sample = std::max<size_t>(1, bits / 8);
    const size_t block_align = (fmt->nBlockAlign >= dst_ch * bytes_per_sample)
                                   ? fmt->nBlockAlign
                                   : (static_cast<size_t>(dst_ch) * bytes_per_sample);

    for (uint32_t f = 0; f < dst_frames; ++f) {
        double src_pos = static_cast<double>(f) * (static_cast<double>(frames_48k) / static_cast<double>(dst_frames));
        size_t i0 = std::min<size_t>(static_cast<size_t>(src_pos), frames_48k - 1);
        size_t i1 = std::min<size_t>(i0 + 1, frames_48k - 1);
        float frac = static_cast<float>(src_pos - static_cast<double>(i0));
        if (fmt->nSamplesPerSec == kDefaultSampleRate && dst_frames == frames_48k) {
            i0 = f;
            i1 = f;
            frac = 0.0f;
        }

        const float l = stereo_48k[i0 * 2] + frac * (stereo_48k[i1 * 2] - stereo_48k[i0 * 2]);
        const float r = stereo_48k[i0 * 2 + 1] + frac * (stereo_48k[i1 * 2 + 1] - stereo_48k[i0 * 2 + 1]);
        const float mono = 0.5f * (l + r);

        for (uint16_t c = 0; c < dst_ch; ++c) {
            float sample = 0.0f;
            if (dst_ch == 1) sample = mono;
            else if (c == 0) sample = l;
            else if (c == 1) sample = r;
            else sample = 0.0f;

            uint8_t* p = dst + static_cast<size_t>(f) * block_align + static_cast<size_t>(c) * bytes_per_sample;
            if (is_flt && bits == 32) {
                std::memcpy(p, &sample, sizeof(float));
            } else if (!is_flt && bits == 16) {
                int16_t s = static_cast<int16_t>(std::lrintf(std::clamp(sample, -1.0f, 1.0f) * 32767.0f));
                std::memcpy(p, &s, sizeof(int16_t));
            } else if (!is_flt && bits == 24) {
                int32_t s = static_cast<int32_t>(std::llround(std::clamp(sample, -1.0f, 1.0f) * 8388607.0f));
                p[0] = static_cast<uint8_t>(s & 0xFF);
                p[1] = static_cast<uint8_t>((s >> 8) & 0xFF);
                p[2] = static_cast<uint8_t>((s >> 16) & 0xFF);
            } else if (!is_flt && bits == 32) {
                int32_t s = static_cast<int32_t>(std::llround(std::clamp(sample, -1.0f, 1.0f) * 2147483647.0));
                std::memcpy(p, &s, sizeof(int32_t));
            }
        }
    }
}

std::string get_prop_string(IPropertyStore* store, const PROPERTYKEY& key) {
    if (!store) return {};
    PROPVARIANT var;
    PropVariantInit(&var);
    std::string res;
    if (SUCCEEDED(store->GetValue(key, &var)) && var.vt == VT_LPWSTR && var.pwszVal) {
        res = utf16_to_utf8(var.pwszVal);
    }
    PropVariantClear(&var);
    return res;
}

IMMDevice* open_device_by_id(
    IMMDeviceEnumerator* enumerator,
    const std::string& id,
    EDataFlow fallback_flow,
    bool allow_fallback = false) {
    if (!enumerator) return nullptr;
    IMMDevice* dev = nullptr;
    if (!id.empty()) {
        std::wstring wid = utf8_to_utf16(id);
        if (SUCCEEDED(enumerator->GetDevice(wid.c_str(), &dev))) {
            return dev;
        }
        if (!allow_fallback) return nullptr;
    }
    enumerator->GetDefaultAudioEndpoint(fallback_flow, eConsole, &dev);
    return dev;
}

} // namespace

WasapiEngine::WasapiEngine()
    : whisper_ring_(std::make_unique<SpscRingBuffer<float>>(kDefaultSampleRate)) {
    dispatch_mix_buf_.reserve(kDefaultFrameSamples * 4);
    dispatch_mic_buf_.reserve(kDefaultFrameSamples * 2);
    watcher_running_.store(true);
    watcher_thread_ = std::thread(&WasapiEngine::device_watcher_loop, this);
    passthrough_worker_running_.store(true);
    passthrough_worker_thread_ = std::thread(&WasapiEngine::passthrough_volume_loop, this);
}

WasapiEngine::~WasapiEngine() {
    stop();
    watcher_running_.store(false);
    passthrough_worker_running_.store(false);
    if (watcher_thread_.joinable()) watcher_thread_.join();
    if (passthrough_worker_thread_.joinable()) passthrough_worker_thread_.join();
}

void WasapiEngine::device_watcher_loop() {
    ComScope com;
    IMMDeviceEnumerator* enumerator = nullptr;
    DeviceNotificationClient* client = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                   reinterpret_cast<void**>(&enumerator))) && enumerator) {
        client = new DeviceNotificationClient(this);
        enumerator->RegisterEndpointNotificationCallback(client);
    }
    while (watcher_running_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    if (enumerator && client) {
        enumerator->UnregisterEndpointNotificationCallback(client);
    }
    safe_release(client);
    safe_release(enumerator);
}

std::vector<AudioDeviceInfo> WasapiEngine::list_devices(bool capture_devices) const {
    ComScope com;
    std::vector<AudioDeviceInfo> result;

    IMMDeviceEnumerator* enumerator = nullptr;
    if (FAILED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                reinterpret_cast<void**>(&enumerator))) || !enumerator) {
        return result;
    }

    const EDataFlow flow = capture_devices ? eCapture : eRender;

    std::string default_id;
    IMMDevice* def_dev = nullptr;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, &def_dev)) && def_dev) {
        LPWSTR wid = nullptr;
        if (SUCCEEDED(def_dev->GetId(&wid)) && wid) {
            default_id = utf16_to_utf8(wid);
            CoTaskMemFree(wid);
        }
        safe_release(def_dev);
    }

    IMMDeviceCollection* collection = nullptr;
    if (SUCCEEDED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection)) && collection) {
        UINT count = 0;
        collection->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            IMMDevice* dev = nullptr;
            if (FAILED(collection->Item(i, &dev)) || !dev) continue;

            AudioDeviceInfo info;
            info.is_capture = capture_devices;

            LPWSTR wid = nullptr;
            if (SUCCEEDED(dev->GetId(&wid)) && wid) {
                info.id = utf16_to_utf8(wid);
                CoTaskMemFree(wid);
            }
            info.is_default = (!default_id.empty() && info.id == default_id);

            IPropertyStore* props = nullptr;
            if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
                info.name = get_prop_string(props, kPkeyDeviceFriendlyName);
                std::string enum_name = get_prop_string(props, kPkeyDeviceEnumeratorName);
                info.is_bluetooth =
                    contains_icase(enum_name, "bth") ||
                    contains_icase(info.name, "bluetooth") ||
                    contains_icase(info.name, "hands-free") ||
                    contains_icase(info.name, "le audio") ||
                    contains_icase(info.name, "airpods") ||
                    contains_icase(info.name, "buds") ||
                    contains_icase(info.name, "headset");
                safe_release(props);
            }
            if (info.name.empty()) info.name = info.id;

            IAudioClient* client = nullptr;
            if (SUCCEEDED(dev->Activate(kIidIAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) && client) {
                WAVEFORMATEX* mix = nullptr;
                if (SUCCEEDED(client->GetMixFormat(&mix)) && mix) {
                    info.sample_rate = mix->nSamplesPerSec;
                    info.channels = mix->nChannels;
                    CoTaskMemFree(mix);
                }
                safe_release(client);
            }

            result.push_back(std::move(info));
            safe_release(dev);
        }
        safe_release(collection);
    }

    safe_release(enumerator);
    return result;
}

void WasapiEngine::set_source(AudioSourceMode mode, const std::string& loopback_device_id) {
    source_mode_.store(mode);
    std::lock_guard<std::mutex> lk(source_mtx_);
    loopback_device_id_ = loopback_device_id;
}

std::string WasapiEngine::source_device_id() const {
    std::lock_guard<std::mutex> lk(source_mtx_);
    return loopback_device_id_;
}

bool WasapiEngine::set_output_enabled(const std::string& device_id, bool enabled) {
    if (device_id.empty()) return false;

    std::shared_ptr<OutputWorker> worker;
    {
        std::lock_guard<std::mutex> lk(workers_mtx_);
        auto it = workers_.find(device_id);
        if (it == workers_.end()) {
            if (!enabled) return true;
            auto devices = list_devices(false);
            auto dev_it = std::find_if(devices.begin(), devices.end(), [&](const AudioDeviceInfo& d) {
                return d.id == device_id;
            });
            if (dev_it == devices.end()) return false;

            worker = std::make_shared<OutputWorker>();
            worker->id = dev_it->id;
            worker->name = dev_it->name;
            worker->is_bluetooth = dev_it->is_bluetooth;
            worker->is_default = dev_it->is_default;
            workers_[device_id] = worker;
        } else {
            worker = it->second;
        }
    }

    std::lock_guard<std::mutex> tlk(worker->thread_mtx);
    const bool was_active = worker->active.exchange(enabled);
    if (enabled && running_.load() && !was_active) {
        if (worker->thread.joinable()) worker->thread.join();
        worker->connected.store(true);
        worker->ring->clear();
        worker->thread = std::thread(&WasapiEngine::output_loop, this, worker);
    } else if (!enabled && was_active) {
        if (worker->thread.joinable()) worker->thread.join();
        worker->peak_level.store(0.0f);
    }
    return true;
}

bool WasapiEngine::update_listener_profile(const std::string& device_id, const ListenerProfile& profile) {
    std::lock_guard<std::mutex> lk(workers_mtx_);
    auto it = workers_.find(device_id);
    if (it == workers_.end()) {
        // Pre-create inactive worker entry so profile persists before enabling
        auto devices = list_devices(false);
        auto dev_it = std::find_if(devices.begin(), devices.end(), [&](const AudioDeviceInfo& d) {
            return d.id == device_id;
        });
        if (dev_it == devices.end()) return false;
        auto w = std::make_shared<OutputWorker>();
        w->id = dev_it->id;
        w->name = dev_it->name;
        w->is_bluetooth = dev_it->is_bluetooth;
        w->is_default = dev_it->is_default;
        w->profile = profile;
        w->profile_dirty.store(true);
        workers_[device_id] = w;
        return true;
    }
    {
        std::lock_guard<std::mutex> plk(it->second->profile_mtx);
        it->second->profile = profile;
    }
    it->second->profile_dirty.store(true);

    // If this device is the Direct Source loopback device, control its Windows endpoint volume/mute directly
    if (running_.load() && source_mode_.load() == AudioSourceMode::SystemLoopback) {
        std::string cap_id;
        {
            std::lock_guard<std::mutex> slk(source_mtx_);
            cap_id = active_capture_id_;
        }
        if (!cap_id.empty() && cap_id == device_id) {
            apply_passthrough_volume(device_id, profile);
        }
    }
    return true;
}

void WasapiEngine::apply_passthrough_volume(const std::string& device_id, const ListenerProfile& profile) {
    std::lock_guard<std::mutex> plk(passthrough_mtx_);
    passthrough_target_id_ = device_id;
    passthrough_target_vol_ = std::clamp(profile.volume, 0.0f, 1.0f);
    passthrough_target_mute_ = profile.muted || (profile.volume <= 0.005f);
    passthrough_dirty_ = true;
}

void WasapiEngine::passthrough_volume_loop() {
    ComScope com;
    IMMDeviceEnumerator* enumerator = nullptr;
    CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                     reinterpret_cast<void**>(&enumerator));

    std::string cached_dev_id;
    IMMDevice* cached_dev = nullptr;
    IAudioEndpointVolumeMin* cached_ep_vol = nullptr;

    while (passthrough_worker_running_.load()) {
        std::string target_id;
        float target_vol = 1.0f;
        bool target_mute = false;
        {
            std::lock_guard<std::mutex> plk(passthrough_mtx_);
            if (!passthrough_dirty_) {
                target_id.clear();
            } else {
                passthrough_dirty_ = false;
                target_id = passthrough_target_id_;
                target_vol = passthrough_target_vol_;
                target_mute = passthrough_target_mute_;
            }
        }

        if (target_id.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            continue;
        }
        if (!enumerator) continue;

        if (cached_dev_id != target_id || !cached_ep_vol) {
            if (cached_ep_vol) { cached_ep_vol->lpVtbl->Release(cached_ep_vol); cached_ep_vol = nullptr; }
            safe_release(cached_dev);
            cached_dev = open_device_by_id(enumerator, target_id, eRender, false);
            if (cached_dev && SUCCEEDED(cached_dev->Activate(kIidIAudioEndpointVolume, CLSCTX_ALL, nullptr,
                                                             reinterpret_cast<void**>(&cached_ep_vol))) && cached_ep_vol) {
                cached_dev_id = target_id;
                std::lock_guard<std::mutex> plk(passthrough_mtx_);
                if (!passthrough_vol_saved_ || saved_passthrough_device_id_ != target_id) {
                    float v = 1.0f;
                    bool m = false;
                    if (read_endpoint_volume(cached_dev, v, m)) {
                        passthrough_vol_saved_ = true;
                        saved_passthrough_device_id_ = target_id;
                        saved_passthrough_vol_ = v;
                        saved_passthrough_muted_ = m;
                    }
                }
            }
        }

        if (cached_ep_vol) {
            cached_ep_vol->lpVtbl->SetMute(cached_ep_vol, target_mute ? TRUE : FALSE, nullptr);
            cached_ep_vol->lpVtbl->SetMasterVolumeLevelScalar(cached_ep_vol, target_vol, nullptr);
        }
    }

    if (cached_ep_vol) cached_ep_vol->lpVtbl->Release(cached_ep_vol);
    safe_release(cached_dev);
    safe_release(enumerator);
}

void WasapiEngine::restore_passthrough_volume() {
    std::string cap_id;
    float vol = 1.0f;
    bool muted = false;
    {
        std::lock_guard<std::mutex> plk(passthrough_mtx_);
        passthrough_dirty_ = false;
        if (!passthrough_vol_saved_) return;
        passthrough_vol_saved_ = false;
        cap_id = std::move(saved_passthrough_device_id_);
        saved_passthrough_device_id_.clear();
        vol = saved_passthrough_vol_;
        muted = saved_passthrough_muted_;
    }
    if (cap_id.empty()) return;

    ComScope com;
    IMMDeviceEnumerator* enumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                   reinterpret_cast<void**>(&enumerator))) && enumerator) {
        IMMDevice* dev = open_device_by_id(enumerator, cap_id, eRender, false);
        if (dev) {
            write_endpoint_volume(dev, vol, muted);
            safe_release(dev);
        }
        safe_release(enumerator);
    }
}

ListenerProfile WasapiEngine::get_listener_profile(const std::string& device_id) const {
    std::lock_guard<std::mutex> lk(workers_mtx_);
    auto it = workers_.find(device_id);
    if (it == workers_.end()) return ListenerProfile{};
    std::lock_guard<std::mutex> plk(it->second->profile_mtx);
    return it->second->profile;
}

void WasapiEngine::set_whisper_mic(bool active, const std::string& capture_device_id) {
    std::lock_guard<std::mutex> wlk(whisper_thread_mtx_);
    const bool prev = whisper_active_.exchange(active);
    {
        std::lock_guard<std::mutex> lk(source_mtx_);
        if (!capture_device_id.empty()) whisper_device_id_ = capture_device_id;
    }
    if (active && !prev && running_.load()) {
        if (whisper_thread_.joinable()) whisper_thread_.join();
        whisper_ring_->clear();
        whisper_thread_ = std::thread(&WasapiEngine::whisper_capture_loop, this);
    } else if (!active && prev) {
        if (whisper_thread_.joinable()) whisper_thread_.join();
        whisper_ring_->clear();
    }
}

void WasapiEngine::set_network_audio_callback(AudioFrameCallback cb) {
    std::lock_guard<std::mutex> lk(net_cb_mtx_);
    net_cb_ = std::move(cb);
}

void WasapiEngine::push_in_app_audio(const float* pcm_48k_stereo, uint32_t frame_count) {
    if (!running_.load() || source_mode_.load() != AudioSourceMode::InAppMedia) return;
    dispatch_audio_frame(pcm_48k_stereo, frame_count);
}

bool WasapiEngine::start() {
    std::lock_guard<std::mutex> life_lk(lifecycle_mtx_);
    if (running_.load()) return true;

    // Resolve actual loopback capture ID for feedback loop prevention
    {
        auto render_devs = list_devices(false);
        std::lock_guard<std::mutex> lk(source_mtx_);
        if (source_mode_.load() == AudioSourceMode::SystemLoopback) {
            if (!loopback_device_id_.empty()) {
                active_capture_id_ = loopback_device_id_;
            } else {
                active_capture_id_.clear();
                for (const auto& d : render_devs) {
                    if (d.is_default) {
                        active_capture_id_ = d.id;
                        break;
                    }
                }
            }
        } else {
            active_capture_id_.clear();
        }
    }

    running_.store(true);

    // Start all enabled output workers
    {
        std::lock_guard<std::mutex> lk(workers_mtx_);
        for (auto& [id, w] : workers_) {
            if (w->active.load()) {
                std::lock_guard<std::mutex> tlk(w->thread_mtx);
                if (w->thread.joinable()) w->thread.join();
                w->connected.store(true);
                w->ring->clear();
                w->thread = std::thread(&WasapiEngine::output_loop, this, w);
            }
        }
    }

    {
        std::lock_guard<std::mutex> wlk(whisper_thread_mtx_);
        if (whisper_active_.load()) {
            if (whisper_thread_.joinable()) whisper_thread_.join();
            whisper_ring_->clear();
            whisper_thread_ = std::thread(&WasapiEngine::whisper_capture_loop, this);
        }
    }

    capture_thread_ = std::thread(&WasapiEngine::capture_loop, this);

    // Sync initial Direct Source hardware volume if enabled and below 100% or muted
    if (source_mode_.load() == AudioSourceMode::SystemLoopback && !active_capture_id_.empty()) {
        std::lock_guard<std::mutex> lk(workers_mtx_);
        auto it = workers_.find(active_capture_id_);
        if (it != workers_.end() && it->second->active.load()) {
            ListenerProfile p;
            {
                std::lock_guard<std::mutex> plk(it->second->profile_mtx);
                p = it->second->profile;
            }
            if (p.muted || p.volume <= 0.005f) {
                apply_passthrough_volume(active_capture_id_, p);
            }
        }
    }
    return true;
}

void WasapiEngine::stop() {
    std::lock_guard<std::mutex> life_lk(lifecycle_mtx_);
    if (!running_.exchange(false)) return;

    restore_passthrough_volume();
    if (capture_thread_.joinable()) capture_thread_.join();
    {
        std::lock_guard<std::mutex> wlk(whisper_thread_mtx_);
        if (whisper_thread_.joinable()) whisper_thread_.join();
    }

    std::vector<std::shared_ptr<OutputWorker>> snapshot;
    {
        std::lock_guard<std::mutex> lk(workers_mtx_);
        for (auto& [id, w] : workers_) snapshot.push_back(w);
    }
    for (auto& w : snapshot) {
        std::lock_guard<std::mutex> tlk(w->thread_mtx);
        if (w->thread.joinable()) w->thread.join();
        w->peak_level.store(0.0f);
    }
    capture_peak_.store(0.0f);
}

void WasapiEngine::dispatch_audio_frame(const float* pcm_48k_stereo, uint32_t frame_count) {
    if (!pcm_48k_stereo || frame_count == 0) return;

    std::lock_guard<std::mutex> dlk(dispatch_mtx_);
    const size_t total_samples = static_cast<size_t>(frame_count) * 2;
    dispatch_mix_buf_.assign(pcm_48k_stereo, pcm_48k_stereo + total_samples);

    // Consumer-side trimming on whisper_ring_ (safe in SPSC model) + Whisper Mic mix
    if (whisper_active_.load()) {
        const size_t avail_mic = whisper_ring_->available_read();
        const size_t max_mic = static_cast<size_t>(frame_count) * 4;
        if (avail_mic > max_mic) {
            whisper_ring_->discard(avail_mic - frame_count);
        }
        if (whisper_ring_->available_read() >= frame_count) {
            dispatch_mic_buf_.resize(frame_count);
            whisper_ring_->pop(dispatch_mic_buf_.data(), frame_count);
            ListenerDsp::mix_whisper_mic(dispatch_mix_buf_.data(), dispatch_mic_buf_.data(), frame_count, 2, 0.25f, 1.25f);
        }
    }

    float peak = 0.0f;
    for (float s : dispatch_mix_buf_) {
        peak = std::max(peak, std::fabs(s));
    }
    capture_peak_.store(std::min(1.0f, peak));

    // Fan out to isolated output workers.
    // Producer strictly calls push() only; each output consumer trims stale backlog itself (lock-free SPSC-safe).
    {
        std::lock_guard<std::mutex> lk(workers_mtx_);
        for (auto& [id, w] : workers_) {
            if (!w->active.load() || !w->connected.load()) continue;
            // Prevent loopback feedback if source device is also listed as output
            if (source_mode_.load() == AudioSourceMode::SystemLoopback && !active_capture_id_.empty() && id == active_capture_id_) {
                continue;
            }
            if (w->ring->available_write() >= total_samples) {
                w->ring->push(dispatch_mix_buf_.data(), total_samples);
            }
        }
    }

    // Fan out to network broadcaster
    AudioFrameCallback cb;
    {
        std::lock_guard<std::mutex> lk(net_cb_mtx_);
        cb = net_cb_;
    }
    if (cb) {
        cb(dispatch_mix_buf_.data(), frame_count);
    }
}

void WasapiEngine::capture_loop() {
    ComScope com;
    DWORD task_idx = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    const std::vector<float> silent_10ms(kDefaultFrameSamples * 2, 0.0f);

    while (running_.load()) {
        const AudioSourceMode mode = source_mode_.load();
        if (mode == AudioSourceMode::InAppMedia) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        if (mode == AudioSourceMode::TestTone) {
            double phase_l = 0.0;
            double phase_r = 0.0;
            const double inc_l = 2.0 * 3.14159265358979323846 * 440.0 / kDefaultSampleRate;
            const double inc_r = 2.0 * 3.14159265358979323846 * 554.365 / kDefaultSampleRate;
            std::vector<float> buf(kDefaultFrameSamples * 2);

            auto next_tick = std::chrono::steady_clock::now();
            while (running_.load() && source_mode_.load() == AudioSourceMode::TestTone) {
                for (uint32_t f = 0; f < kDefaultFrameSamples; ++f) {
                    buf[f * 2] = 0.22f * static_cast<float>(std::sin(phase_l));
                    buf[f * 2 + 1] = 0.22f * static_cast<float>(std::sin(phase_r));
                    phase_l += inc_l;
                    phase_r += inc_r;
                }
                dispatch_audio_frame(buf.data(), kDefaultFrameSamples);
                next_tick += std::chrono::milliseconds(kFrameDurationMs);
                auto now = std::chrono::steady_clock::now();
                if (now - next_tick > std::chrono::milliseconds(40)) {
                    next_tick = now;
                }
                std::this_thread::sleep_until(next_tick);
            }
            continue;
        }

        // System Loopback Capture via WASAPI (low-latency 20 ms buffer)
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* dev = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* cap_client = nullptr;
        WAVEFORMATEX* mix_fmt = nullptr;

        if (SUCCEEDED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                       reinterpret_cast<void**>(&enumerator))) && enumerator) {
            std::string target_id;
            {
                std::lock_guard<std::mutex> lk(source_mtx_);
                target_id = loopback_device_id_;
            }
            dev = open_device_by_id(enumerator, target_id, eRender, target_id.empty());
            if (dev && SUCCEEDED(dev->Activate(kIidIAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) && client) {
                if (SUCCEEDED(client->GetMixFormat(&mix_fmt)) && mix_fmt) {
                    constexpr REFERENCE_TIME hns_buf = 200000; // 20ms low-latency gaming capture
                    if (SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                                     hns_buf, 0, mix_fmt, nullptr))) {
                        if (SUCCEEDED(client->GetService(kIidIAudioCaptureClient, reinterpret_cast<void**>(&cap_client))) && cap_client) {
                            client->Start();
                        }
                    }
                }
            }
        }

        std::vector<float> accum_48k;
        auto last_dispatch = std::chrono::steady_clock::now();

        while (running_.load() && source_mode_.load() == AudioSourceMode::SystemLoopback) {
            if (!cap_client) {
                // Fallback: pump silence so network clock sync never freezes if no render device exists
                dispatch_audio_frame(silent_10ms.data(), kDefaultFrameSamples);
                std::this_thread::sleep_for(std::chrono::milliseconds(kFrameDurationMs));
                continue;
            }

            UINT32 packet_frames = 0;
            HRESULT hr = cap_client->GetNextPacketSize(&packet_frames);
            if (FAILED(hr)) {
                mark_devices_dirty();
                break;
            }

            bool got_data = false;
            while (packet_frames > 0 && running_.load()) {
                BYTE* data = nullptr;
                UINT32 num_frames = 0;
                DWORD flags = 0;
                hr = cap_client->GetBuffer(&data, &num_frames, &flags, nullptr, nullptr);
                if (FAILED(hr)) break;

                if (num_frames > 0) {
                    got_data = true;
                    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                        const uint32_t equiv_48k = static_cast<uint32_t>(std::llround(
                            static_cast<double>(num_frames) * kDefaultSampleRate / mix_fmt->nSamplesPerSec));
                        accum_48k.insert(accum_48k.end(), static_cast<size_t>(equiv_48k) * 2, 0.0f);
                    } else {
                        auto pcm = decode_to_stereo_48k(data, num_frames, mix_fmt);
                        accum_48k.insert(accum_48k.end(), pcm.begin(), pcm.end());
                    }
                }
                cap_client->ReleaseBuffer(num_frames);

                while (accum_48k.size() >= static_cast<size_t>(kDefaultFrameSamples) * 2) {
                    dispatch_audio_frame(accum_48k.data(), kDefaultFrameSamples);
                    accum_48k.erase(accum_48k.begin(), accum_48k.begin() + static_cast<size_t>(kDefaultFrameSamples) * 2);
                    last_dispatch = std::chrono::steady_clock::now();
                }

                if (FAILED(cap_client->GetNextPacketSize(&packet_frames))) break;
            }

            if (!got_data) {
                auto now = std::chrono::steady_clock::now();
                if (now - last_dispatch >= std::chrono::milliseconds(6)) {
                    dispatch_audio_frame(silent_10ms.data(), kDefaultFrameSamples);
                    last_dispatch = now;
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        }

        if (client) client->Stop();
        if (mix_fmt) CoTaskMemFree(mix_fmt);
        safe_release(cap_client);
        safe_release(client);
        safe_release(dev);
        safe_release(enumerator);
        if (running_.load() && source_mode_.load() == AudioSourceMode::SystemLoopback) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
}

void WasapiEngine::whisper_capture_loop() {
    ComScope com;
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* dev = nullptr;
    IAudioClient* client = nullptr;
    IAudioCaptureClient* cap_client = nullptr;
    WAVEFORMATEX* mix_fmt = nullptr;

    if (SUCCEEDED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                   reinterpret_cast<void**>(&enumerator))) && enumerator) {
        std::string target_id;
        {
            std::lock_guard<std::mutex> lk(source_mtx_);
            target_id = whisper_device_id_;
        }
        dev = open_device_by_id(enumerator, target_id, eCapture, target_id.empty());
        if (dev && SUCCEEDED(dev->Activate(kIidIAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) && client) {
            if (SUCCEEDED(client->GetMixFormat(&mix_fmt)) && mix_fmt) {
                if (SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 200000, 0, mix_fmt, nullptr))) {
                    if (SUCCEEDED(client->GetService(kIidIAudioCaptureClient, reinterpret_cast<void**>(&cap_client))) && cap_client) {
                        client->Start();
                    }
                }
            }
        }
    }

    while (running_.load() && whisper_active_.load() && cap_client) {
        UINT32 packet_frames = 0;
        if (FAILED(cap_client->GetNextPacketSize(&packet_frames))) {
            mark_devices_dirty();
            break;
        }
        while (packet_frames > 0 && running_.load() && whisper_active_.load()) {
            BYTE* data = nullptr;
            UINT32 num_frames = 0;
            DWORD flags = 0;
            if (FAILED(cap_client->GetBuffer(&data, &num_frames, &flags, nullptr, nullptr))) break;
            if (num_frames > 0 && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                auto stereo = decode_to_stereo_48k(data, num_frames, mix_fmt);
                const size_t mono_count = stereo.size() / 2;
                std::vector<float> mono(mono_count);
                for (size_t i = 0; i < mono_count; ++i) {
                    mono[i] = 0.5f * (stereo[i * 2] + stereo[i * 2 + 1]);
                }
                if (whisper_ring_->available_write() >= mono_count) {
                    whisper_ring_->push(mono.data(), mono_count);
                }
            }
            cap_client->ReleaseBuffer(num_frames);
            if (FAILED(cap_client->GetNextPacketSize(&packet_frames))) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    if (client) client->Stop();
    if (mix_fmt) CoTaskMemFree(mix_fmt);
    safe_release(cap_client);
    safe_release(client);
    safe_release(dev);
    safe_release(enumerator);
}

void WasapiEngine::output_loop(std::shared_ptr<OutputWorker> worker) {
    ComScope com;
    DWORD task_idx = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* dev = nullptr;
    IAudioClient* client = nullptr;
    IAudioRenderClient* render_client = nullptr;
    WAVEFORMATEX* mix_fmt = nullptr;
    UINT32 buffer_frames = 0;

    bool init_ok = false;
    if (SUCCEEDED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                   reinterpret_cast<void**>(&enumerator))) && enumerator) {
        dev = open_device_by_id(enumerator, worker->id, eRender, false);
        bool skip_unmute = false;
        {
            std::lock_guard<std::mutex> plk(worker->profile_mtx);
            skip_unmute = worker->profile.muted || (worker->profile.volume <= 0.005f);
        }
        if (dev && !skip_unmute) {
            ensure_endpoint_unmuted(dev);
        }
        if (dev && SUCCEEDED(dev->Activate(kIidIAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) && client) {
            if (SUCCEEDED(client->GetMixFormat(&mix_fmt)) && mix_fmt) {
                constexpr REFERENCE_TIME hns_buf = 150000; // 15ms buffer for ultra-low-latency real-time gaming sync
                if (SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, hns_buf, 0, mix_fmt, nullptr))) {
                    if (SUCCEEDED(client->GetBufferSize(&buffer_frames)) &&
                        SUCCEEDED(client->GetService(kIidIAudioRenderClient, reinterpret_cast<void**>(&render_client))) &&
                        render_client) {
                        if (SUCCEEDED(client->Start())) {
                            init_ok = true;
                        }
                    }
                }
            }
        }
    }

    if (!init_ok) {
        worker->connected.store(false);
    }

    ListenerDsp dsp(kDefaultSampleRate, kDefaultChannels);
    std::vector<float> dry_48k;
    std::vector<float> wet_48k;

    while (running_.load() && worker->active.load() && init_ok) {
        if (worker->profile_dirty.exchange(false)) {
            ListenerProfile p;
            {
                std::lock_guard<std::mutex> plk(worker->profile_mtx);
                p = worker->profile;
            }
            dsp.update_profile(p);
        }

        UINT32 padding = 0;
        HRESULT hr = client->GetCurrentPadding(&padding);
        if (FAILED(hr)) {
            worker->connected.store(false);
            break;
        }

        const UINT32 avail_dst_frames = (buffer_frames > padding) ? (buffer_frames - padding) : 0;
        if (avail_dst_frames == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        // Convert requested endpoint frames to 48kHz stereo frame count
        const uint32_t req_48k_frames = std::max<uint32_t>(
            1,
            static_cast<uint32_t>(std::llround(
                static_cast<double>(avail_dst_frames) * kDefaultSampleRate / mix_fmt->nSamplesPerSec)));

        // Consumer-side backlog trim: keeps all enabled outputs tightly aligned to live gaming audio (SPSC-safe).
        const size_t max_ring_frames = std::max<size_t>(static_cast<size_t>(req_48k_frames) * 2, kDefaultFrameSamples * 2);
        size_t avail_ring_frames = worker->ring->available_read() / 2;
        if (avail_ring_frames > max_ring_frames) {
            const size_t drop_frames = avail_ring_frames - static_cast<size_t>(req_48k_frames);
            worker->ring->discard(drop_frames * 2);
            avail_ring_frames = worker->ring->available_read() / 2;
        }
        if (avail_ring_frames == 0) {
            worker->underruns.fetch_add(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        const uint32_t take_48k = std::min<uint32_t>(req_48k_frames, static_cast<uint32_t>(avail_ring_frames));
        const UINT32 write_dst_frames = std::min<UINT32>(
            avail_dst_frames,
            std::max<UINT32>(1, static_cast<UINT32>(std::llround(
                static_cast<double>(take_48k) * mix_fmt->nSamplesPerSec / kDefaultSampleRate))));

        dry_48k.resize(static_cast<size_t>(take_48k) * 2);
        wet_48k.resize(static_cast<size_t>(take_48k) * 2);
        worker->ring->pop(dry_48k.data(), dry_48k.size());

        const float peak = dsp.process(dry_48k.data(), wet_48k.data(), take_48k);
        worker->peak_level.store(peak);

        BYTE* out_buf = nullptr;
        hr = render_client->GetBuffer(write_dst_frames, &out_buf);
        if (FAILED(hr)) {
            worker->connected.store(false);
            break;
        }

        encode_from_stereo_48k(wet_48k.data(), take_48k, out_buf, write_dst_frames, mix_fmt);
        hr = render_client->ReleaseBuffer(write_dst_frames, 0);
        if (FAILED(hr)) {
            worker->connected.store(false);
            break;
        }

        worker->frames_written.fetch_add(write_dst_frames);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    if (client) client->Stop();
    if (mix_fmt) CoTaskMemFree(mix_fmt);
    safe_release(render_client);
    safe_release(client);
    safe_release(dev);
    safe_release(enumerator);
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
}

CalibrationResult WasapiEngine::calibrate_endpoint(const std::string& device_id) {
    ComScope com;
    CalibrationResult res;

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* render_dev = nullptr;
    IMMDevice* cap_dev = nullptr;
    IAudioClient* render_client_ac = nullptr;
    IAudioClient* cap_client_ac = nullptr;
    IAudioRenderClient* render_svc = nullptr;
    IAudioCaptureClient* cap_svc = nullptr;
    WAVEFORMATEX* render_fmt = nullptr;
    WAVEFORMATEX* cap_fmt = nullptr;

    auto cleanup = [&]() {
        if (render_client_ac) render_client_ac->Stop();
        if (cap_client_ac) cap_client_ac->Stop();
        if (render_fmt) CoTaskMemFree(render_fmt);
        if (cap_fmt) CoTaskMemFree(cap_fmt);
        safe_release(render_svc);
        safe_release(cap_svc);
        safe_release(render_client_ac);
        safe_release(cap_client_ac);
        safe_release(render_dev);
        safe_release(cap_dev);
        safe_release(enumerator);
    };

    if (FAILED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                reinterpret_cast<void**>(&enumerator))) || !enumerator) {
        res.message = "Failed to initialize COM device enumerator";
        return res;
    }

    render_dev = open_device_by_id(enumerator, device_id, eRender, device_id.empty());
    cap_dev = open_device_by_id(enumerator, "", eCapture, true);
    if (!render_dev || !cap_dev) {
        cleanup();
        res.message = "Missing output endpoint or microphone for acoustic calibration";
        return res;
    }
    ensure_endpoint_unmuted(render_dev);

    if (FAILED(render_dev->Activate(kIidIAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&render_client_ac))) ||
        FAILED(cap_dev->Activate(kIidIAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&cap_client_ac))) ||
        FAILED(render_client_ac->GetMixFormat(&render_fmt)) ||
        FAILED(cap_client_ac->GetMixFormat(&cap_fmt))) {
        cleanup();
        res.message = "Failed to open WASAPI audio clients for calibration";
        return res;
    }

    UINT32 render_buf_frames = 0;
    if (FAILED(render_client_ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, render_fmt, nullptr)) ||
        FAILED(cap_client_ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, cap_fmt, nullptr)) ||
        FAILED(render_client_ac->GetBufferSize(&render_buf_frames)) ||
        FAILED(render_client_ac->GetService(kIidIAudioRenderClient, reinterpret_cast<void**>(&render_svc))) ||
        FAILED(cap_client_ac->GetService(kIidIAudioCaptureClient, reinterpret_cast<void**>(&cap_svc)))) {
        cleanup();
        res.message = "Failed to initialize calibration streams";
        return res;
    }

    auto chirp = AcousticCalibrator::generate_chirp(kDefaultSampleRate, 0.25f, 800.0f, 6000.0f, 0.70f);
    auto chirp_stereo = AcousticCalibrator::mono_to_interleaved(chirp, 2);

    std::vector<float> recorded_mono;
    recorded_mono.reserve(kDefaultSampleRate * 2);

    cap_client_ac->Start();

    // Capture 120ms pre-roll before starting chirp playback
    auto t0 = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(120)) {
        UINT32 pkt = 0;
        while (SUCCEEDED(cap_svc->GetNextPacketSize(&pkt)) && pkt > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(cap_svc->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
            if (frames > 0 && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                auto st = decode_to_stereo_48k(data, frames, cap_fmt);
                for (size_t i = 0; i + 1 < st.size(); i += 2) {
                    recorded_mono.push_back(0.5f * (st[i] + st[i + 1]));
                }
            } else if (frames > 0) {
                const size_t eq = static_cast<size_t>(std::llround(
                    static_cast<double>(frames) * kDefaultSampleRate / cap_fmt->nSamplesPerSec));
                recorded_mono.insert(recorded_mono.end(), eq, 0.0f);
            }
            cap_svc->ReleaseBuffer(frames);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }

    const size_t playback_start_sample = recorded_mono.size();

    // Write and play chirp
    render_client_ac->Start();
    size_t sent_48k = 0;
    const size_t total_48k = chirp.size();
    auto play_start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - play_start < std::chrono::milliseconds(900)) {
        if (sent_48k < total_48k) {
            UINT32 pad = 0;
            if (SUCCEEDED(render_client_ac->GetCurrentPadding(&pad))) {
                UINT32 free_dst = (render_buf_frames > pad) ? (render_buf_frames - pad) : 0;
                if (free_dst > 0) {
                    uint32_t max_48k = static_cast<uint32_t>(std::llround(
                        static_cast<double>(free_dst) * kDefaultSampleRate / render_fmt->nSamplesPerSec));
                    uint32_t chunk_48k = std::min<uint32_t>(max_48k, static_cast<uint32_t>(total_48k - sent_48k));
                    if (chunk_48k > 0) {
                        UINT32 write_dst = std::min<UINT32>(
                            free_dst,
                            std::max<UINT32>(1, static_cast<UINT32>(std::llround(
                                static_cast<double>(chunk_48k) * render_fmt->nSamplesPerSec / kDefaultSampleRate))));
                        BYTE* out_ptr = nullptr;
                        if (SUCCEEDED(render_svc->GetBuffer(write_dst, &out_ptr))) {
                            encode_from_stereo_48k(chirp_stereo.data() + sent_48k * 2, chunk_48k, out_ptr, write_dst, render_fmt);
                            render_svc->ReleaseBuffer(write_dst, 0);
                            sent_48k += chunk_48k;
                        }
                    }
                }
            }
        }

        UINT32 pkt = 0;
        while (SUCCEEDED(cap_svc->GetNextPacketSize(&pkt)) && pkt > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(cap_svc->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
            if (frames > 0 && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                auto st = decode_to_stereo_48k(data, frames, cap_fmt);
                for (size_t i = 0; i + 1 < st.size(); i += 2) {
                    recorded_mono.push_back(0.5f * (st[i] + st[i + 1]));
                }
            } else if (frames > 0) {
                const size_t eq = static_cast<size_t>(std::llround(
                    static_cast<double>(frames) * kDefaultSampleRate / cap_fmt->nSamplesPerSec));
                recorded_mono.insert(recorded_mono.end(), eq, 0.0f);
            }
            cap_svc->ReleaseBuffer(frames);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }

    cleanup();
    return AcousticCalibrator::detect_latency(chirp, recorded_mono, kDefaultSampleRate, playback_start_sample, 600.0f);
}

std::vector<std::pair<std::string, CalibrationResult>> WasapiEngine::auto_align_all_enabled() {
    std::vector<std::string> enabled_ids;
    {
        std::lock_guard<std::mutex> lk(workers_mtx_);
        for (const auto& [id, w] : workers_) {
            if (w->active.load()) enabled_ids.push_back(id);
        }
    }

    const bool was_running = running_.load();
    if (was_running) stop();

    std::vector<std::pair<std::string, CalibrationResult>> results;
    float max_latency_ms = 0.0f;
    for (const auto& id : enabled_ids) {
        auto r = calibrate_endpoint(id);
        if (r.success) {
            max_latency_ms = std::max(max_latency_ms, r.measured_latency_ms);
        }
        results.emplace_back(id, r);
    }

    for (const auto& [id, r] : results) {
        if (!r.success) continue;
        auto prof = get_listener_profile(id);
        prof.delay_ms = std::clamp(max_latency_ms - r.measured_latency_ms, 0.0f, 500.0f);
        update_listener_profile(id, prof);
    }

    if (was_running) start();
    return results;
}

std::vector<EndpointStats> WasapiEngine::get_output_stats() const {
    auto devices = list_devices(false);
    std::vector<EndpointStats> out;
    std::string cap_id;
    {
        std::lock_guard<std::mutex> slk(source_mtx_);
        cap_id = active_capture_id_;
    }
    const bool loopback_active = running_.load() && (source_mode_.load() == AudioSourceMode::SystemLoopback);
    const float cap_peak = capture_peak_.load();

    std::lock_guard<std::mutex> lk(workers_mtx_);

    for (const auto& d : devices) {
        EndpointStats s;
        s.id = d.id;
        s.name = d.name;
        s.is_bluetooth = d.is_bluetooth;
        s.is_default = d.is_default;
        s.is_source_passthrough = loopback_active && !cap_id.empty() && (d.id == cap_id);
        auto it = workers_.find(d.id);
        if (it != workers_.end()) {
            const auto& w = it->second;
            s.enabled = w->active.load();
            s.connected = w->connected.load();
            s.peak_level = s.is_source_passthrough ? cap_peak : w->peak_level.load();
            s.underruns = w->underruns.load();
            s.frames_written = w->frames_written.load();
            std::lock_guard<std::mutex> plk(w->profile_mtx);
            s.profile = w->profile;
        }
        out.push_back(std::move(s));
    }
    return out;
}

} // namespace syncsonic::win
