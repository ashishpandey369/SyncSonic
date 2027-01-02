#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace syncsonic::win {

struct MediaStatus {
    bool active = false;
    bool paused = false;
    bool loading = false;
    bool eof = false;
    int64_t position_ms = 0;
    int64_t duration_ms = 0;
    std::string url;
    std::string error;
};

using MediaPcmCallback = std::function<void(const float* interleaved_48k_stereo, uint32_t frame_count)>;

// Native Windows Media Foundation audio decoder/streamer.
// Decodes local files (MP3/M4A/FLAC/WAV) and HTTP/HTTPS streams (Audius/Radio)
// directly to 48 kHz stereo float PCM and feeds WasapiEngine + NetworkHost.
class MediaPlayer {
public:
    MediaPlayer();
    ~MediaPlayer();

    MediaPlayer(const MediaPlayer&) = delete;
    MediaPlayer& operator=(const MediaPlayer&) = delete;

    void set_pcm_callback(MediaPcmCallback cb);

    bool play(const std::string& url_or_path);
    void pause();
    void resume();
    void stop();
    void seek(int64_t position_ms);

    MediaStatus status() const;

private:
    void playback_loop(std::string target_url, uint64_t gen);

    MediaPcmCallback pcm_cb_;
    mutable std::mutex cb_mtx_;

    mutable std::mutex state_mtx_;
    MediaStatus status_;

    std::mutex lifecycle_mtx_;
    std::atomic<uint64_t> play_gen_{0};
    std::atomic<bool> stop_flag_{false};
    std::atomic<bool> paused_flag_{false};
    std::atomic<int64_t> seek_request_ms_{-1};
    std::thread worker_;
};

} // namespace syncsonic::win
