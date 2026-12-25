#include "syncsonic/jitter_buffer.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace syncsonic {

void ClockSyncEstimator::add_sample(int64_t client_t1_us, int64_t host_t2_us, int64_t host_t3_us, int64_t client_t4_us) {
    const int64_t rtt = (client_t4_us - client_t1_us) - (host_t3_us - host_t2_us);
    if (rtt < 0 || rtt > 2'000'000) return;

    const int64_t offset = ((host_t2_us - client_t1_us) + (host_t3_us - client_t4_us)) / 2;
    last_rtt_us_ = rtt;
    window_.push_back({offset, rtt});
    if (window_.size() > 16) {
        window_.pop_front();
    }

    // Use the average of the lowest-RTT 25% samples to reject network queueing jitter
    std::vector<Sample> sorted(window_.begin(), window_.end());
    std::sort(sorted.begin(), sorted.end(), [](const Sample& a, const Sample& b) {
        return a.rtt_us < b.rtt_us;
    });

    const size_t keep = std::max<size_t>(1, sorted.size() / 4);
    int64_t sum = 0;
    for (size_t i = 0; i < keep; ++i) {
        sum += sorted[i].offset_us;
    }
    offset_us_ = sum / static_cast<int64_t>(keep);
    ++sample_count_;
}

void ClockSyncEstimator::reset() {
    window_.clear();
    offset_us_ = 0;
    last_rtt_us_ = 0;
    sample_count_ = 0;
}

SyncJitterBuffer::SyncJitterBuffer(uint32_t sample_rate, uint16_t channels, float target_buffer_ms) {
    configure(sample_rate, channels, target_buffer_ms);
}

void SyncJitterBuffer::configure(uint32_t sample_rate, uint16_t channels, float target_buffer_ms) {
    sample_rate_ = std::max<uint32_t>(8000, sample_rate);
    channels_ = std::clamp<uint16_t>(channels, 1, 2);
    target_buffer_ms_ = std::clamp(target_buffer_ms, 20.0f, 300.0f);
    reset();
}

void SyncJitterBuffer::reset() {
    queue_.clear();
    active_pcm_.clear();
    read_cursor_ = 0.0;
    active_pts_us_ = 0;
    started_ = false;
    last_drift_ms_ = 0.0;
    rate_ratio_ = 1.0;
    underruns_ = 0;
    packets_received_ = 0;
}

void SyncJitterBuffer::push_frame(uint32_t seq, int64_t presentation_time_us, const float* interleaved_pcm, uint32_t frame_samples) {
    if (!interleaved_pcm || frame_samples == 0) return;

    ++packets_received_;

    // Reject duplicate sequence or stale frame already behind active playback
    if (started_ && presentation_time_us + 20'000 < active_pts_us_) {
        return;
    }
    for (const auto& q : queue_) {
        if (q.seq == seq) return;
    }

    QueuedFrame frame;
    frame.seq = seq;
    frame.pts_us = presentation_time_us;
    frame.pcm.assign(interleaved_pcm, interleaved_pcm + static_cast<size_t>(frame_samples) * channels_);

    auto it = std::lower_bound(queue_.begin(), queue_.end(), frame.pts_us,
        [](const QueuedFrame& q, int64_t pts) { return q.pts_us < pts; });
    queue_.insert(it, std::move(frame));

    // Bound queue memory (~500ms)
    while (queue_.size() > 60) {
        queue_.pop_front();
    }
}

void SyncJitterBuffer::pull_audio(int64_t current_host_time_us, float* out_pcm, uint32_t requested_frames) {
    if (!out_pcm || requested_frames == 0) return;
    std::fill(out_pcm, out_pcm + static_cast<size_t>(requested_frames) * channels_, 0.0f);

    const int64_t target_buf_us = static_cast<int64_t>(target_buffer_ms_ * 1000.0f);

    if (!started_) {
        if (queue_.empty()) return;
        // Wait until the earliest queued frame reaches its presentation window (with target buffer slack)
        const int64_t earliest_pts = queue_.front().pts_us;
        const int64_t total_queued_us = static_cast<int64_t>(
            (static_cast<double>(queue_.size()) * (queue_.front().pcm.size() / channels_) / sample_rate_) * 1'000'000.0);

        if (current_host_time_us + 5'000 < earliest_pts && total_queued_us < target_buf_us) {
            return;
        }

        // Discard frames that are already too old
        while (queue_.size() > 1 && queue_.front().pts_us < current_host_time_us - 40'000) {
            queue_.pop_front();
        }

        active_pcm_ = std::move(queue_.front().pcm);
        active_pts_us_ = queue_.front().pts_us;
        queue_.pop_front();
        read_cursor_ = 0.0;
        if (current_host_time_us > active_pts_us_) {
            const double late_sec = static_cast<double>(current_host_time_us - active_pts_us_) / 1'000'000.0;
            read_cursor_ = std::min(late_sec * sample_rate_, static_cast<double>(active_pcm_.size() / channels_));
        }
        started_ = true;
    }

    // Measure current playback timestamp vs master clock
    const double played_us = (read_cursor_ / static_cast<double>(sample_rate_)) * 1'000'000.0;
    const double effective_pts_us = static_cast<double>(active_pts_us_) + played_us;
    const double drift_us = static_cast<double>(current_host_time_us) - effective_pts_us;
    last_drift_ms_ = drift_us / 1000.0;

    // Hard resync if drift exceeds 45 ms (e.g. after Wi-Fi hiccup)
    if (std::fabs(last_drift_ms_) > 45.0 && !queue_.empty()) {
        while (queue_.size() > 1 && queue_.front().pts_us < current_host_time_us) {
            queue_.pop_front();
        }
        active_pcm_ = std::move(queue_.front().pcm);
        active_pts_us_ = queue_.front().pts_us;
        queue_.pop_front();
        read_cursor_ = 0.0;
        rate_ratio_ = 1.0;
        last_drift_ms_ = 0.0;
    } else {
        // Smooth proportional rate control (+/- 0.4%) to track master clock without pitch artifacts
        rate_ratio_ = 1.0 + std::clamp(last_drift_ms_ * 0.00018, -0.004, 0.004);
    }

    for (uint32_t out_f = 0; out_f < requested_frames; ++out_f) {
        size_t active_frames = active_pcm_.size() / channels_;
        while (static_cast<size_t>(read_cursor_) + 1 >= active_frames) {
            if (queue_.empty()) {
                ++underruns_;
                return;
            }
            // Carry fractional tail into next frame
            const double overflow = read_cursor_ - static_cast<double>(active_frames);
            active_pcm_ = std::move(queue_.front().pcm);
            active_pts_us_ = queue_.front().pts_us;
            queue_.pop_front();
            active_frames = active_pcm_.size() / channels_;
            read_cursor_ = std::max(0.0, overflow);
        }

        const size_t idx0 = static_cast<size_t>(read_cursor_);
        const size_t idx1 = std::min(idx0 + 1, active_frames - 1);
        const float frac = static_cast<float>(read_cursor_ - static_cast<double>(idx0));

        for (uint16_t ch = 0; ch < channels_; ++ch) {
            const float s0 = active_pcm_[idx0 * channels_ + ch];
            const float s1 = active_pcm_[idx1 * channels_ + ch];
            out_pcm[static_cast<size_t>(out_f) * channels_ + ch] = s0 + frac * (s1 - s0);
        }
        read_cursor_ += rate_ratio_;
    }
}

} // namespace syncsonic
