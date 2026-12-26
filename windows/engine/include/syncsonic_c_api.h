#pragma once

#include <stdint.h>

#ifdef _WIN32
  #ifdef SYNCSONIC_ENGINE_EXPORTS
    #define SYNCSONIC_API __declspec(dllexport)
  #else
    #define SYNCSONIC_API __declspec(dllimport)
  #endif
#else
  #define SYNCSONIC_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef void* SyncSonicHandle;

typedef struct {
    char id[256];
    char name[256];
    int32_t is_capture;
    int32_t is_bluetooth;
    int32_t is_default;
    uint32_t sample_rate;
    uint16_t channels;
} SSDeviceInfo;

typedef struct {
    float volume;
    float delay_ms;
    int32_t muted;
    int32_t mono_downmix;
    uint8_t eq_preset;
    float bass_db;
    float mid_db;
    float treble_db;
} SSListenerProfile;

typedef struct {
    char id[256];
    char name[256];
    int32_t is_bluetooth;
    int32_t is_default;
    int32_t enabled;
    int32_t connected;
    int32_t is_source_passthrough;
    float peak_level;
    uint64_t underruns;
    uint64_t frames_written;
    SSListenerProfile profile;
} SSEndpointStats;

typedef struct {
    uint32_t session_id;
    char name[64];
    char ip_address[64];
    uint16_t port;
    uint64_t packets_sent;
} SSNetworkClient;

typedef struct {
    int32_t success;
    float measured_latency_ms;
    float confidence;
    char message[256];
} SSCalibrationResult;

typedef struct {
    int32_t active;
    int32_t paused;
    int32_t loading;
    int32_t eof;
    int64_t position_ms;
    int64_t duration_ms;
    char error[256];
} SSMediaStatus;

SYNCSONIC_API SyncSonicHandle ss_create(void);
SYNCSONIC_API void ss_destroy(SyncSonicHandle h);

SYNCSONIC_API int32_t ss_list_devices(SyncSonicHandle h, int32_t capture_devices, SSDeviceInfo* out_arr, int32_t max_count);
SYNCSONIC_API void ss_set_source(SyncSonicHandle h, int32_t source_mode, const char* loopback_device_id);

SYNCSONIC_API int32_t ss_set_output_enabled(SyncSonicHandle h, const char* device_id, int32_t enabled);
SYNCSONIC_API int32_t ss_update_listener_profile(SyncSonicHandle h, const char* device_id, const SSListenerProfile* profile);

SYNCSONIC_API void ss_set_whisper_mic(SyncSonicHandle h, int32_t active, const char* capture_device_id);

SYNCSONIC_API int32_t ss_start_engine(SyncSonicHandle h);
SYNCSONIC_API void ss_stop_engine(SyncSonicHandle h);
SYNCSONIC_API int32_t ss_is_engine_running(SyncSonicHandle h);
SYNCSONIC_API float ss_get_capture_peak(SyncSonicHandle h);
SYNCSONIC_API int32_t ss_poll_devices_changed(SyncSonicHandle h);
SYNCSONIC_API int32_t ss_get_output_stats(SyncSonicHandle h, SSEndpointStats* out_arr, int32_t max_count);

SYNCSONIC_API int32_t ss_calibrate_endpoint(SyncSonicHandle h, const char* device_id, SSCalibrationResult* out_result);
SYNCSONIC_API int32_t ss_auto_align_all(SyncSonicHandle h);

SYNCSONIC_API int32_t ss_start_network_host(SyncSonicHandle h, const char* room_name, const char* pin, int32_t codec_type);
SYNCSONIC_API void ss_stop_network_host(SyncSonicHandle h);
SYNCSONIC_API int32_t ss_is_network_host_running(SyncSonicHandle h);
SYNCSONIC_API int32_t ss_get_network_clients(SyncSonicHandle h, SSNetworkClient* out_arr, int32_t max_count);
SYNCSONIC_API int32_t ss_get_local_ips(SyncSonicHandle h, char* out_csv, int32_t buf_len);

SYNCSONIC_API int32_t ss_media_play(SyncSonicHandle h, const char* url_or_path);
SYNCSONIC_API void ss_media_pause(SyncSonicHandle h);
SYNCSONIC_API void ss_media_resume(SyncSonicHandle h);
SYNCSONIC_API void ss_media_stop(SyncSonicHandle h);
SYNCSONIC_API void ss_media_seek(SyncSonicHandle h, int64_t position_ms);
SYNCSONIC_API void ss_media_get_status(SyncSonicHandle h, SSMediaStatus* out_status);

#ifdef __cplusplus
}
#endif
