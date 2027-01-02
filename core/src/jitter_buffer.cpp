#include "syncsonic/jitter_buffer.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace syncsonic {

void ClockSyncEstimator::add_sample(int64_t client_t1_us, int64_t host_t2_us, int64_t host_t3_us, int64_t client_t4_us) {
    if (client_t4_us < client_t1_us || host_t3_us < host_t2_us) return;
    const uint64_t client_span = static_cast<uint64_t>(client_t4_us) - static_cast<uint64_t>(client_t1_us);
    const uint64_t host_span = static_cast<uint64_t>(host_t3_us) - static_cast<uint64_t>(host_t2_us);
    if (client_span < host_span) return;
    const uint64_t rtt_u = client_span - host_span;
    if (rtt_u > 2'000'000ULL) return;

    // Guard against signed int64 overflow in ((host_t2 - client_t1) + (host_t3 - client_t4)) / 2
    const long double d1 = static_cast<long double>(host_t2_us) - static_cast<long double>(client_t1_us);
    const long double d2 = static_cast<long double>(host_t3_us) - static_cast<long double>(client_t4_us);
    const long double off_ld = (d1 + d2) * 0.5L;
    constexpr long double kMinOff = static_cast<long double>(std::numeric_limits<int64_t>::min() / 4);
    constexpr long double kMaxOff = static_cast<long double>(std::numeric_limits<int64_t>::max() / 4);
    const int64_t rtt = static_cast<int64_t>(rtt_u);
    const int64_t offset = static_cast<int64_t>(std::clamp(off_ld, kMinOff, kMaxOff));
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
    target_buffer_ms_ = std::clamp(target_buffer_ms, 5.0f, 300.0f);
    reset();
}

void SyncJitterBuffer::reset() {
    queue_.clear();
    active_pcm_.clear();
    read_cursor_ = 0.0;
    active_pts_us_ = 0;
    active_seq_ = 0;
    has_active_seq_ = false;
    started_ = false;
    last_drift_ms_ = 0.0;
    rate_ratio_ = 1.0;
    underruns_ = 0;
    packets_received_ = 0;
}

void SyncJitterBuffer::push_frame(uint32_t seq, int64_t presentation_time_us, const float* interleaved_pcm, uint32_t frame_samples) {
    if (!interleaved_pcm || frame_samples == 0) return;

    // Reject duplicate sequence (active or queued) or stale frame behind active playback
    if (started_) {
        if (has_active_seq_ && seq == active_seq_) return;
        const bool is_stale = (presentation_time_us < active_pts_us_) &&
                              (static_cast<uint64_t>(active_pts_us_) - static_cast<uint64_t>(presentation_time_us) > 20'000ULL);
        if (is_stale) return;
    }
    for (const auto& q : queue_) {
        if (q.seq == seq) return;
    }

    ++packets_received_;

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

    if (!started_) {
        if (queue_.empty()) return;
        // Wait until the earliest queued frame reaches its presentation window
        const int64_t earliest_pts = queue_.front().pts_us;
        const int64_t wait_until_us = (earliest_pts > std::numeric_limits<int64_t>::min() + 5'000)
                                          ? (earliest_pts - 5'000)
                                          : std::numeric_limits<int64_t>::min();
        if (current_host_time_us < wait_until_us) {
            return;
        }

        // Discard frames that are already too old
        while (queue_.size() > 1 && queue_.front().pts_us < current_host_time_us - 40'000) {
            queue_.pop_front();
        }

        active_seq_ = queue_.front().seq;
        has_active_seq_ = true;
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

    // Hard resync if drift exceeds 25 ms (tight gaming sync)
    if (last_drift_ms_ < -25.0) {
        // Playing ahead of schedule: output silence and wait for host clock to catch up
        rate_ratio_ = 1.0;
        return;
    }
    if (last_drift_ms_ > 25.0 && !queue_.empty()) {
        while (queue_.size() > 1 && queue_.front().pts_us < current_host_time_us) {
            queue_.pop_front();
        }
        active_seq_ = queue_.front().seq;
        has_active_seq_ = true;
        active_pcm_ = std::move(queue_.front().pcm);
        active_pts_us_ = queue_.front().pts_us;
        queue_.pop_front();
        read_cursor_ = 0.0;
        if (current_host_time_us > active_pts_us_) {
            const double late_sec = static_cast<double>(current_host_time_us - active_pts_us_) / 1'000'000.0;
            read_cursor_ = std::min(late_sec * sample_rate_, static_cast<double>(active_pcm_.size() / channels_));
        }
        rate_ratio_ = 1.0;
        last_drift_ms_ = 0.0;
    } else {
        // Smooth proportional rate control (+/- 0.8%) to lock tightly to master clock without pitch artifacts
        rate_ratio_ = 1.0 + std::clamp(last_drift_ms_ * 0.00032, -0.008, 0.008);
    }

    for (uint32_t out_f = 0; out_f < requested_frames; ++out_f) {
        size_t active_frames = active_pcm_.size() / channels_;
        while (read_cursor_ >= static_cast<double>(active_frames)) {
            if (queue_.empty()) {
                ++underruns_;
                return;
            }
            // Carry positive fractional tail into next frame
            const double overflow = read_cursor_ - static_cast<double>(active_frames);
            active_seq_ = queue_.front().seq;
            has_active_seq_ = true;
            active_pcm_ = std::move(queue_.front().pcm);
            active_pts_us_ = queue_.front().pts_us;
            queue_.pop_front();
            active_frames = active_pcm_.size() / channels_;
            read_cursor_ = std::max(0.0, overflow);
        }

        const size_t idx0 = static_cast<size_t>(read_cursor_);
        const float frac = static_cast<float>(read_cursor_ - static_cast<double>(idx0));

        for (uint16_t ch = 0; ch < channels_; ++ch) {
            const float s0 = active_pcm_[idx0 * channels_ + ch];
            float s1 = s0;
            if (idx0 + 1 < active_frames) {
                s1 = active_pcm_[(idx0 + 1) * channels_ + ch];
            } else if (!queue_.empty() && queue_.front().pcm.size() >= channels_) {
                s1 = queue_.front().pcm[ch];
            }
            out_pcm[static_cast<size_t>(out_f) * channels_ + ch] = s0 + frac * (s1 - s0);
        }
        read_cursor_ += rate_ratio_;
    }
}

} // namespace syncsonic
