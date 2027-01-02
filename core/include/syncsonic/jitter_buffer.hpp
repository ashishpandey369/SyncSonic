#pragma once

#include "syncsonic/codec.hpp"
#include "syncsonic/types.hpp"
#include <cstdint>
#include <deque>
#include <vector>

namespace syncsonic {

// Estimates clock offset between Client local monotonic clock (us) and Host clock (us):
// host_time_us ~= local_time_us + offset_us
class ClockSyncEstimator {
public:
    void add_sample(int64_t client_t1_us, int64_t host_t2_us, int64_t host_t3_us, int64_t client_t4_us);
    void reset();

    bool is_synchronized() const { return sample_count_ > 0; }
    int64_t offset_us() const { return offset_us_; }
    double rtt_ms() const { return last_rtt_us_ / 1000.0; }
    int64_t local_to_host_us(int64_t local_us) const { return local_us + offset_us_; }

private:
    struct Sample {
        int64_t offset_us;
        int64_t rtt_us;
    };
    std::deque<Sample> window_;
    int64_t offset_us_ = 0;
    int64_t last_rtt_us_ = 0;
    size_t sample_count_ = 0;
};

// Adaptive Jitter Buffer with drift-compensating fractional resampler.
// Aligns incoming AudioFrames to the synchronized master clock so multiple Android/Windows
// receivers play the exact same sample at the exact same physical time.
class SyncJitterBuffer {
public:
    explicit SyncJitterBuffer(
        uint32_t sample_rate = kDefaultSampleRate,
        uint16_t channels = kDefaultChannels,
        float target_buffer_ms = 20.0f);

    void configure(uint32_t sample_rate, uint16_t channels, float target_buffer_ms);
    void reset();

    // Push a decoded (or raw) frame stamped with its host presentation timestamp.
    void push_frame(uint32_t seq, int64_t presentation_time_us, const float* interleaved_pcm, uint32_t frame_samples);

    // Pull `requested_frames` for local audio output at `current_host_time_us` (plus user delay offset).
    // Performs time-alignment and micro-resampling (+/- 0.5%) to eliminate clock drift without clicks.
    void pull_audio(int64_t current_host_time_us, float* out_pcm, uint32_t requested_frames);

    double current_drift_ms() const { return last_drift_ms_; }
    size_t queued_frames() const { return queue_.size(); }
    uint64_t underruns() const { return underruns_; }
    uint64_t packets_received() const { return packets_received_; }

private:
    struct QueuedFrame {
        uint32_t seq = 0;
        int64_t pts_us = 0;
        std::vector<float> pcm;
    };

    uint32_t sample_rate_ = kDefaultSampleRate;
    uint16_t channels_ = kDefaultChannels;
    float target_buffer_ms_ = 60.0f;

    std::deque<QueuedFrame> queue_;
    std::vector<float> active_pcm_;
    double read_cursor_ = 0.0;
    int64_t active_pts_us_ = 0;
    uint32_t active_seq_ = 0;
    bool has_active_seq_ = false;
    bool started_ = false;

    double last_drift_ms_ = 0.0;
    double rate_ratio_ = 1.0;
    uint64_t underruns_ = 0;
    uint64_t packets_received_ = 0;
};

} // namespace syncsonic
