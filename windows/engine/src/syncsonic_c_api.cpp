#include "syncsonic_c_api.h"
#include "media_player.hpp"
#include "network_host.hpp"
#include "wasapi_engine.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
struct SyncSonicInstance {
    syncsonic::win::WasapiEngine wasapi;
    syncsonic::win::NetworkHost net;
    syncsonic::win::MediaPlayer player;

    SyncSonicInstance() {
        wasapi.set_network_audio_callback([this](const float* pcm, uint32_t frames) {
            if (net.is_running()) {
                net.broadcast_audio(pcm, frames);
            }
        });
        player.set_pcm_callback([this](const float* pcm, uint32_t frames) {
            wasapi.push_in_app_audio(pcm, frames);
        });
    }
};

template <size_t N>
void copy_cstr(char (&dst)[N], const std::string& src) {
    if (N == 0) return;
    size_t len = std::min(src.size(), N - 1);
    // Avoid splitting a multi-byte UTF-8 sequence at the truncation boundary
    if (len < src.size()) {
        while (len > 0 && (static_cast<unsigned char>(src[len]) & 0xC0) == 0x80) {
            --len;
        }
    }
    if (len > 0) std::memcpy(dst, src.data(), len);
    dst[len] = '\0';
}
} // namespace

extern "C" {

SyncSonicHandle ss_create(void) {
    try {
        return new SyncSonicInstance();
    } catch (...) {
        return nullptr;
    }
}

void ss_destroy(SyncSonicHandle h) {
    if (!h) return;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        inst->player.stop();
        inst->wasapi.stop();
        inst->net.stop();
        delete inst;
    } catch (...) {
    }
}

int32_t ss_list_devices(SyncSonicHandle h, int32_t capture_devices, SSDeviceInfo* out_arr, int32_t max_count) {
    if (!h || !out_arr || max_count <= 0) return 0;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        auto list = inst->wasapi.list_devices(capture_devices != 0);
        int32_t n = std::min<int32_t>(static_cast<int32_t>(list.size()), max_count);
        for (int32_t i = 0; i < n; ++i) {
            std::memset(&out_arr[i], 0, sizeof(SSDeviceInfo));
            copy_cstr(out_arr[i].id, list[i].id);
            copy_cstr(out_arr[i].name, list[i].name);
            out_arr[i].is_capture = list[i].is_capture ? 1 : 0;
            out_arr[i].is_bluetooth = list[i].is_bluetooth ? 1 : 0;
            out_arr[i].is_default = list[i].is_default ? 1 : 0;
            out_arr[i].sample_rate = list[i].sample_rate;
            out_arr[i].channels = list[i].channels;
        }
        return n;
    } catch (...) {
        return 0;
    }
}

void ss_set_source(SyncSonicHandle h, int32_t source_mode, const char* loopback_device_id) {
    if (!h) return;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        auto mode = syncsonic::win::AudioSourceMode::SystemLoopback;
        if (source_mode == 1) mode = syncsonic::win::AudioSourceMode::TestTone;
        else if (source_mode == 2) mode = syncsonic::win::AudioSourceMode::InAppMedia;
        else if (source_mode != 0) return;
        inst->wasapi.set_source(mode, loopback_device_id ? std::string(loopback_device_id) : "");
    } catch (...) {
    }
}

int32_t ss_set_output_enabled(SyncSonicHandle h, const char* device_id, int32_t enabled) {
    if (!h || !device_id) return 0;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        return inst->wasapi.set_output_enabled(device_id, enabled != 0) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

int32_t ss_update_listener_profile(SyncSonicHandle h, const char* device_id, const SSListenerProfile* profile) {
    if (!h || !device_id || !profile) return 0;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        syncsonic::ListenerProfile p;
        p.volume = profile->volume;
        p.delay_ms = profile->delay_ms;
        p.muted = profile->muted != 0;
        p.mono_downmix = profile->mono_downmix != 0;
        p.eq_preset = (profile->eq_preset <= static_cast<uint8_t>(syncsonic::EqPreset::Custom))
                          ? static_cast<syncsonic::EqPreset>(profile->eq_preset)
                          : syncsonic::EqPreset::Flat;
        p.bass_db = profile->bass_db;
        p.mid_db = profile->mid_db;
        p.treble_db = profile->treble_db;
        return inst->wasapi.update_listener_profile(device_id, p) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

void ss_set_whisper_mic(SyncSonicHandle h, int32_t active, const char* capture_device_id) {
    if (!h) return;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        inst->wasapi.set_whisper_mic(active != 0, capture_device_id ? std::string(capture_device_id) : "");
    } catch (...) {
    }
}

int32_t ss_start_engine(SyncSonicHandle h) {
    if (!h) return 0;
    try {
        return static_cast<SyncSonicInstance*>(h)->wasapi.start() ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

void ss_stop_engine(SyncSonicHandle h) {
    if (!h) return;
    try {
        static_cast<SyncSonicInstance*>(h)->wasapi.stop();
    } catch (...) {
    }
}

int32_t ss_is_engine_running(SyncSonicHandle h) {
    if (!h) return 0;
    try {
        return static_cast<SyncSonicInstance*>(h)->wasapi.is_running() ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

float ss_get_capture_peak(SyncSonicHandle h) {
    if (!h) return 0.0f;
    try {
        return static_cast<SyncSonicInstance*>(h)->wasapi.capture_peak_level();
    } catch (...) {
        return 0.0f;
    }
}

int32_t ss_poll_devices_changed(SyncSonicHandle h) {
    if (!h) return 0;
    try {
        return static_cast<SyncSonicInstance*>(h)->wasapi.poll_devices_changed() ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

int32_t ss_get_output_stats(SyncSonicHandle h, SSEndpointStats* out_arr, int32_t max_count) {
    if (!h || !out_arr || max_count <= 0) return 0;
    try {
        auto list = static_cast<SyncSonicInstance*>(h)->wasapi.get_output_stats();
        int32_t n = std::min<int32_t>(static_cast<int32_t>(list.size()), max_count);
        for (int32_t i = 0; i < n; ++i) {
            std::memset(&out_arr[i], 0, sizeof(SSEndpointStats));
            copy_cstr(out_arr[i].id, list[i].id);
            copy_cstr(out_arr[i].name, list[i].name);
            out_arr[i].is_bluetooth = list[i].is_bluetooth ? 1 : 0;
            out_arr[i].is_default = list[i].is_default ? 1 : 0;
            out_arr[i].enabled = list[i].enabled ? 1 : 0;
            out_arr[i].connected = list[i].connected ? 1 : 0;
            out_arr[i].is_source_passthrough = list[i].is_source_passthrough ? 1 : 0;
            out_arr[i].peak_level = list[i].peak_level;
            out_arr[i].underruns = list[i].underruns;
            out_arr[i].frames_written = list[i].frames_written;
            out_arr[i].profile.volume = list[i].profile.volume;
            out_arr[i].profile.delay_ms = list[i].profile.delay_ms;
            out_arr[i].profile.muted = list[i].profile.muted ? 1 : 0;
            out_arr[i].profile.mono_downmix = list[i].profile.mono_downmix ? 1 : 0;
            out_arr[i].profile.eq_preset = static_cast<uint8_t>(list[i].profile.eq_preset);
            out_arr[i].profile.bass_db = list[i].profile.bass_db;
            out_arr[i].profile.mid_db = list[i].profile.mid_db;
            out_arr[i].profile.treble_db = list[i].profile.treble_db;
        }
        return n;
    } catch (...) {
        return 0;
    }
}

int32_t ss_calibrate_endpoint(SyncSonicHandle h, const char* device_id, SSCalibrationResult* out_result) {
    if (!h || !device_id || !out_result) return 0;
    try {
        auto res = static_cast<SyncSonicInstance*>(h)->wasapi.calibrate_endpoint(device_id);
        std::memset(out_result, 0, sizeof(SSCalibrationResult));
        out_result->success = res.success ? 1 : 0;
        out_result->measured_latency_ms = res.measured_latency_ms;
        out_result->confidence = res.confidence;
        copy_cstr(out_result->message, res.message);
        return res.success ? 1 : 0;
    } catch (...) {
        std::memset(out_result, 0, sizeof(SSCalibrationResult));
        copy_cstr(out_result->message, "Calibration error");
        return 0;
    }
}

int32_t ss_auto_align_all(SyncSonicHandle h) {
    if (!h) return 0;
    try {
        auto results = static_cast<SyncSonicInstance*>(h)->wasapi.auto_align_all_enabled();
        int32_t ok_count = 0;
        for (const auto& [id, r] : results) {
            if (r.success) ++ok_count;
        }
        return ok_count;
    } catch (...) {
        return 0;
    }
}

int32_t ss_start_network_host(SyncSonicHandle h, const char* room_name, const char* pin, int32_t codec_type) {
    if (!h) return 0;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        if (codec_type != 0 && codec_type != 1) codec_type = 1;
        auto codec = (codec_type == 0) ? syncsonic::AudioCodecType::Pcm16 : syncsonic::AudioCodecType::ImaAdpcm;
        return inst->net.start(room_name ? room_name : "SyncSonic PC", pin ? pin : "", codec) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

void ss_stop_network_host(SyncSonicHandle h) {
    if (!h) return;
    try {
        static_cast<SyncSonicInstance*>(h)->net.stop();
    } catch (...) {
    }
}

int32_t ss_is_network_host_running(SyncSonicHandle h) {
    if (!h) return 0;
    try {
        return static_cast<SyncSonicInstance*>(h)->net.is_running() ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

int32_t ss_get_network_clients(SyncSonicHandle h, SSNetworkClient* out_arr, int32_t max_count) {
    if (!h || !out_arr || max_count <= 0) return 0;
    try {
        auto clients = static_cast<SyncSonicInstance*>(h)->net.get_clients();
        int32_t n = std::min<int32_t>(static_cast<int32_t>(clients.size()), max_count);
        for (int32_t i = 0; i < n; ++i) {
            std::memset(&out_arr[i], 0, sizeof(SSNetworkClient));
            out_arr[i].session_id = clients[i].session_id;
            copy_cstr(out_arr[i].name, clients[i].name);
            copy_cstr(out_arr[i].ip_address, clients[i].ip_address);
            out_arr[i].port = clients[i].port;
            out_arr[i].packets_sent = clients[i].packets_sent;
        }
        return n;
    } catch (...) {
        return 0;
    }
}

int32_t ss_get_local_ips(SyncSonicHandle h, char* out_csv, int32_t buf_len) {
    if (!h || !out_csv || buf_len <= 0) return 0;
    try {
        auto ips = static_cast<SyncSonicInstance*>(h)->net.get_local_ipv4_addresses();
        std::string joined;
        for (size_t i = 0; i < ips.size(); ++i) {
            if (i > 0) joined += ", ";
            joined += ips[i];
        }
        std::snprintf(out_csv, static_cast<size_t>(buf_len), "%s", joined.c_str());
        return static_cast<int32_t>(ips.size());
    } catch (...) {
        out_csv[0] = '\0';
        return 0;
    }
}

int32_t ss_media_play(SyncSonicHandle h, const char* url_or_path) {
    if (!h || !url_or_path) return 0;
    try {
        auto* inst = static_cast<SyncSonicInstance*>(h);
        inst->wasapi.set_source(syncsonic::win::AudioSourceMode::InAppMedia, "");
        if (!inst->wasapi.is_running()) {
            inst->wasapi.start();
        }
        return inst->player.play(url_or_path) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

void ss_media_pause(SyncSonicHandle h) {
    if (!h) return;
    try {
        static_cast<SyncSonicInstance*>(h)->player.pause();
    } catch (...) {
    }
}

void ss_media_resume(SyncSonicHandle h) {
    if (!h) return;
    try {
        static_cast<SyncSonicInstance*>(h)->player.resume();
    } catch (...) {
    }
}

void ss_media_stop(SyncSonicHandle h) {
    if (!h) return;
    try {
        static_cast<SyncSonicInstance*>(h)->player.stop();
    } catch (...) {
    }
}

void ss_media_seek(SyncSonicHandle h, int64_t position_ms) {
    if (!h) return;
    try {
        static_cast<SyncSonicInstance*>(h)->player.seek(position_ms);
    } catch (...) {
    }
}

void ss_media_get_status(SyncSonicHandle h, SSMediaStatus* out_status) {
    if (!h || !out_status) return;
    try {
        auto st = static_cast<SyncSonicInstance*>(h)->player.status();
        std::memset(out_status, 0, sizeof(SSMediaStatus));
        out_status->active = st.active ? 1 : 0;
        out_status->paused = st.paused ? 1 : 0;
        out_status->loading = st.loading ? 1 : 0;
        out_status->eof = st.eof ? 1 : 0;
        out_status->position_ms = st.position_ms;
        out_status->duration_ms = st.duration_ms;
        copy_cstr(out_status->error, st.error);
    } catch (...) {
        std::memset(out_status, 0, sizeof(SSMediaStatus));
    }
}

} // extern "C"
