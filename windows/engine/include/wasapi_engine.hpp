#pragma once

#include "syncsonic/calibrator.hpp"
#include "syncsonic/dsp.hpp"
#include "syncsonic/ring_buffer.hpp"
#include "syncsonic/types.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace syncsonic::win {

enum class AudioSourceMode : uint8_t {
    SystemLoopback = 0, // Capture audio playing on selected/default Windows render device
    TestTone = 1,       // Built-in stereo 440Hz/554Hz test tone for verification without music
    InAppMedia = 2      // Decoded PCM pushed directly from SyncSonic's built-in Music/Radio player
};

struct AudioDeviceInfo {
    std::string id;
    std::string name;
    bool is_capture = false;
    bool is_bluetooth = false;
    bool is_default = false;
    uint32_t sample_rate = 48000;
    uint16_t channels = 2;
};

using AudioFrameCallback = std::function<void(const float* interleaved_48k_stereo, uint32_t frame_count)>;

class WasapiEngine {
public:
    WasapiEngine();
    ~WasapiEngine();

    WasapiEngine(const WasapiEngine&) = delete;
    WasapiEngine& operator=(const WasapiEngine&) = delete;

    // Enumerate active Windows render and capture devices
    std::vector<AudioDeviceInfo> list_devices(bool capture_devices = false) const;

    // Select source mode and optional loopback device ID (empty = default render endpoint)
    void set_source(AudioSourceMode mode, const std::string& loopback_device_id = "");
    AudioSourceMode source_mode() const { return source_mode_.load(); }
    std::string source_device_id() const;

    // Enable/disable output to a specific render endpoint (can be called live while running)
    bool set_output_enabled(const std::string& device_id, bool enabled);
    bool update_listener_profile(const std::string& device_id, const ListenerProfile& profile);
    ListenerProfile get_listener_profile(const std::string& device_id) const;

    // Whisper Mic: push-to-talk mic mixing with music ducking across all outputs + network
    void set_whisper_mic(bool active, const std::string& capture_device_id = "");
    bool is_whisper_mic_active() const { return whisper_active_.load(); }

    // Start/Stop multi-endpoint streaming
    bool start();
    void stop();
    bool is_running() const { return running_.load(); }

    // Optional hook called for every 10ms 48kHz stereo frame captured (used by NetworkHost)
    void set_network_audio_callback(AudioFrameCallback cb);

    // Used by built-in MediaPlayer when source mode is InAppMedia
    void push_in_app_audio(const float* pcm_48k_stereo, uint32_t frame_count);

    // Acoustic latency calibration for a single output endpoint using default Windows mic
    CalibrationResult calibrate_endpoint(const std::string& device_id);

    // Auto-aligns delays across all enabled endpoints by running calibrate_endpoint on each
    std::vector<std::pair<std::string, CalibrationResult>> auto_align_all_enabled();

    // Live stats snapshot for UI
    std::vector<EndpointStats> get_output_stats() const;
    float capture_peak_level() const { return capture_peak_.load(); }
    bool poll_devices_changed() { return devices_dirty_.exchange(false); }
    void mark_devices_dirty() { devices_dirty_.store(true); }

private:
    struct OutputWorker {
        std::string id;
        std::string name;
        bool is_bluetooth = false;
        bool is_default = false;
        std::atomic<bool> active{false};
        std::atomic<bool> connected{true};
        std::atomic<float> peak_level{0.0f};
        std::atomic<uint64_t> underruns{0};
        std::atomic<uint64_t> frames_written{0};

        mutable std::mutex profile_mtx;
        ListenerProfile profile;
        std::atomic<bool> profile_dirty{true};

        std::unique_ptr<SpscRingBuffer<float>> ring;
        std::mutex thread_mtx;
        std::thread thread;

        OutputWorker() : ring(std::make_unique<SpscRingBuffer<float>>(kDefaultSampleRate * 2)) {}
    };

    void capture_loop();
    void whisper_capture_loop();
    void output_loop(std::shared_ptr<OutputWorker> worker);
    void dispatch_audio_frame(const float* pcm_48k_stereo, uint32_t frame_count);

    std::mutex lifecycle_mtx_;
    std::mutex dispatch_mtx_;
    std::atomic<bool> running_{false};
    std::atomic<AudioSourceMode> source_mode_{AudioSourceMode::SystemLoopback};
    mutable std::mutex source_mtx_;
    std::string loopback_device_id_;
    std::string active_capture_id_;

    std::atomic<bool> whisper_active_{false};
    std::string whisper_device_id_;
    std::unique_ptr<SpscRingBuffer<float>> whisper_ring_;
    std::mutex whisper_thread_mtx_;
    std::thread whisper_thread_;

    std::thread capture_thread_;
    std::atomic<float> capture_peak_{0.0f};

    mutable std::mutex workers_mtx_;
    std::unordered_map<std::string, std::shared_ptr<OutputWorker>> workers_;

    mutable std::mutex net_cb_mtx_;
    AudioFrameCallback net_cb_;

    // Guarded real-time scratch buffers (protected by dispatch_mtx_)
    std::vector<float> dispatch_mix_buf_;
    std::vector<float> dispatch_mic_buf_;

    std::atomic<bool> devices_dirty_{false};
    std::atomic<bool> watcher_running_{false};
    std::thread watcher_thread_;
    void device_watcher_loop();

    // Preserved Windows endpoint volume/mute for Direct Source device when controlled by SyncSonic
    std::mutex passthrough_mtx_;
    bool passthrough_vol_saved_{false};
    std::string saved_passthrough_device_id_;
    float saved_passthrough_vol_{1.0f};
    bool saved_passthrough_muted_{false};
    bool passthrough_dirty_{false};
    std::string passthrough_target_id_;
    float passthrough_target_vol_{1.0f};
    bool passthrough_target_mute_{false};
    std::atomic<bool> passthrough_worker_running_{false};
    std::thread passthrough_worker_thread_;
    void passthrough_volume_loop();
    void apply_passthrough_volume(const std::string& device_id, const ListenerProfile& profile);
    void restore_passthrough_volume();
};

} // namespace syncsonic::win
