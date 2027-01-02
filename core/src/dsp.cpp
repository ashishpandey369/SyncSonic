#include "syncsonic/dsp.hpp"
#include <algorithm>
#include <cmath>

namespace syncsonic {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kMaxDelaySec = 0.6f; // 600 ms max per-earphone offset

inline float soft_limit(float x) {
    const float ax = std::fabs(x);
    if (ax <= 0.90f) return x;
    const float excess = ax - 0.90f;
    const float limited = 0.90f + 0.10f * std::tanh(excess * 10.0f);
    return (x >= 0.0f) ? limited : -limited;
}
} // namespace

void BiquadFilter::reset() {
    z1_[0] = z1_[1] = 0.0f;
    z2_[0] = z2_[1] = 0.0f;
}

void BiquadFilter::set_low_shelf(float sample_rate, float freq_hz, float gain_db, float slope) {
    if (!std::isfinite(sample_rate) || !std::isfinite(freq_hz) || !std::isfinite(gain_db) || !std::isfinite(slope) ||
        std::fabs(gain_db) < 0.01f) {
        b0_ = 1.0f; b1_ = 0.0f; b2_ = 0.0f; a1_ = 0.0f; a2_ = 0.0f;
        reset();
        return;
    }
    const float sr = std::max(100.0f, sample_rate);
    const float s = std::clamp(slope, 0.1f, 1.0f);
    const float A = std::pow(10.0f, std::clamp(gain_db, -24.0f, 24.0f) / 40.0f);
    const float w0 = 2.0f * kPi * std::clamp(freq_hz, 20.0f, sr * 0.45f) / sr;
    const float cos_w0 = std::cos(w0);
    const float sin_w0 = std::sin(w0);
    const float rad = std::max(0.0f, (A + 1.0f / A) * (1.0f / s - 1.0f) + 2.0f);
    const float alpha = sin_w0 / 2.0f * std::sqrt(rad);
    const float two_sqrt_a_alpha = 2.0f * std::sqrt(A) * alpha;

    const float a0 = (A + 1.0f) + (A - 1.0f) * cos_w0 + two_sqrt_a_alpha;
    b0_ = (A * ((A + 1.0f) - (A - 1.0f) * cos_w0 + two_sqrt_a_alpha)) / a0;
    b1_ = (2.0f * A * ((A - 1.0f) - (A + 1.0f) * cos_w0)) / a0;
    b2_ = (A * ((A + 1.0f) - (A - 1.0f) * cos_w0 - two_sqrt_a_alpha)) / a0;
    a1_ = (-2.0f * ((A - 1.0f) + (A + 1.0f) * cos_w0)) / a0;
    a2_ = ((A + 1.0f) + (A - 1.0f) * cos_w0 - two_sqrt_a_alpha) / a0;
}

void BiquadFilter::set_peaking(float sample_rate, float freq_hz, float gain_db, float q) {
    if (!std::isfinite(sample_rate) || !std::isfinite(freq_hz) || !std::isfinite(gain_db) || !std::isfinite(q) ||
        std::fabs(gain_db) < 0.01f) {
        b0_ = 1.0f; b1_ = 0.0f; b2_ = 0.0f; a1_ = 0.0f; a2_ = 0.0f;
        reset();
        return;
    }
    const float sr = std::max(100.0f, sample_rate);
    const float A = std::pow(10.0f, std::clamp(gain_db, -24.0f, 24.0f) / 40.0f);
    const float w0 = 2.0f * kPi * std::clamp(freq_hz, 20.0f, sr * 0.45f) / sr;
    const float cos_w0 = std::cos(w0);
    const float alpha = std::sin(w0) / (2.0f * std::max(0.1f, q));

    const float a0 = 1.0f + alpha / A;
    b0_ = (1.0f + alpha * A) / a0;
    b1_ = (-2.0f * cos_w0) / a0;
    b2_ = (1.0f - alpha * A) / a0;
    a1_ = (-2.0f * cos_w0) / a0;
    a2_ = (1.0f - alpha / A) / a0;
}

void BiquadFilter::set_high_shelf(float sample_rate, float freq_hz, float gain_db, float slope) {
    if (!std::isfinite(sample_rate) || !std::isfinite(freq_hz) || !std::isfinite(gain_db) || !std::isfinite(slope) ||
        std::fabs(gain_db) < 0.01f) {
        b0_ = 1.0f; b1_ = 0.0f; b2_ = 0.0f; a1_ = 0.0f; a2_ = 0.0f;
        reset();
        return;
    }
    const float sr = std::max(100.0f, sample_rate);
    const float s = std::clamp(slope, 0.1f, 1.0f);
    const float A = std::pow(10.0f, std::clamp(gain_db, -24.0f, 24.0f) / 40.0f);
    const float w0 = 2.0f * kPi * std::clamp(freq_hz, 20.0f, sr * 0.45f) / sr;
    const float cos_w0 = std::cos(w0);
    const float sin_w0 = std::sin(w0);
    const float rad = std::max(0.0f, (A + 1.0f / A) * (1.0f / s - 1.0f) + 2.0f);
    const float alpha = sin_w0 / 2.0f * std::sqrt(rad);
    const float two_sqrt_a_alpha = 2.0f * std::sqrt(A) * alpha;

    const float a0 = (A + 1.0f) - (A - 1.0f) * cos_w0 + two_sqrt_a_alpha;
    b0_ = (A * ((A + 1.0f) + (A - 1.0f) * cos_w0 + two_sqrt_a_alpha)) / a0;
    b1_ = (-2.0f * A * ((A - 1.0f) + (A + 1.0f) * cos_w0)) / a0;
    b2_ = (A * ((A + 1.0f) + (A - 1.0f) * cos_w0 - two_sqrt_a_alpha)) / a0;
    a1_ = (2.0f * ((A - 1.0f) - (A + 1.0f) * cos_w0)) / a0;
    a2_ = ((A + 1.0f) - (A - 1.0f) * cos_w0 - two_sqrt_a_alpha) / a0;
}

float BiquadFilter::process(float x, uint16_t channel) {
    const uint16_t ch = (channel < 2) ? channel : 0;
    if (!std::isfinite(x)) {
        z1_[ch] = 0.0f;
        z2_[ch] = 0.0f;
        return 0.0f;
    }
    const float y = b0_ * x + z1_[ch];
    z1_[ch] = b1_ * x - a1_ * y + z2_[ch];
    z2_[ch] = b2_ * x - a2_ * y;
    if (!std::isfinite(y) || !std::isfinite(z1_[ch]) || !std::isfinite(z2_[ch])) {
        z1_[ch] = 0.0f;
        z2_[ch] = 0.0f;
        return 0.0f;
    }
    return y;
}

ListenerDsp::ListenerDsp(uint32_t sample_rate, uint16_t channels) {
    configure(sample_rate, channels);
}

void ListenerDsp::configure(uint32_t sample_rate, uint16_t channels) {
    sample_rate_ = std::clamp<uint32_t>(sample_rate, 8000, 384000);
    channels_ = std::clamp<uint16_t>(channels, 1, 2);
    const size_t max_frames = static_cast<size_t>(sample_rate_ * kMaxDelaySec) + 1;
    delay_buf_.assign(max_frames * channels_, 0.0f);
    delay_write_pos_ = 0;
    low_shelf_.reset();
    mid_peak_.reset();
    high_shelf_.reset();
    // ~12 ms exponential smoothing time constant for click-free, lag-free volume changes
    gain_smooth_coeff_ = 1.0f - std::exp(-1.0f / (0.012f * static_cast<float>(sample_rate_)));
    const float safe_vol = std::isfinite(profile_.volume) ? std::clamp(profile_.volume, 0.0f, 2.0f) : 1.0f;
    smoothed_gain_ = profile_.muted ? 0.0f : safe_vol;
    update_profile(profile_);
}

void ListenerDsp::update_profile(const ListenerProfile& profile) {
    profile_ = profile;
    profile_.volume = std::isfinite(profile_.volume) ? std::clamp(profile_.volume, 0.0f, 2.0f) : 1.0f;
    profile_.delay_ms = std::isfinite(profile_.delay_ms) ? std::clamp(profile_.delay_ms, 0.0f, kMaxDelaySec * 1000.0f) : 0.0f;
    profile_.bass_db = std::isfinite(profile_.bass_db) ? std::clamp(profile_.bass_db, -12.0f, 12.0f) : 0.0f;
    profile_.mid_db = std::isfinite(profile_.mid_db) ? std::clamp(profile_.mid_db, -12.0f, 12.0f) : 0.0f;
    profile_.treble_db = std::isfinite(profile_.treble_db) ? std::clamp(profile_.treble_db, -12.0f, 12.0f) : 0.0f;
    if (profile_.eq_preset != EqPreset::Custom) {
        apply_eq_preset_gains(profile_);
    }

    const float sr = static_cast<float>(sample_rate_);
    low_shelf_.set_low_shelf(sr, 140.0f, profile_.bass_db);
    mid_peak_.set_peaking(sr, 1000.0f, profile_.mid_db, 1.0f);
    high_shelf_.set_high_shelf(sr, 4500.0f, profile_.treble_db);

    const size_t max_frames = delay_buf_.size() / channels_;
    delay_samples_ = std::min(max_frames > 0 ? max_frames - 1 : 0,
                              static_cast<size_t>(std::llround((profile_.delay_ms / 1000.0f) * sr)));
}

float ListenerDsp::process(const float* in, float* out, uint32_t frame_count) {
    if (!in || !out || frame_count == 0) return 0.0f;

    const size_t total_delay_frames = delay_buf_.size() / channels_;
    const float safe_vol = std::isfinite(profile_.volume) ? std::clamp(profile_.volume, 0.0f, 2.0f) : 1.0f;
    const float target_gain = profile_.muted ? 0.0f : safe_vol;
    if (!std::isfinite(smoothed_gain_)) smoothed_gain_ = target_gain;
    float peak = 0.0f;

    for (uint32_t f = 0; f < frame_count; ++f) {
        smoothed_gain_ += (target_gain - smoothed_gain_) * gain_smooth_coeff_;

        // Write current frame into circular delay buffer (sanitize non-finite samples)
        for (uint16_t ch = 0; ch < channels_; ++ch) {
            const float sample = in[static_cast<size_t>(f) * channels_ + ch];
            delay_buf_[delay_write_pos_ * channels_ + ch] = std::isfinite(sample) ? sample : 0.0f;
        }

        // Read delayed frame
        const size_t read_pos = (delay_write_pos_ + total_delay_frames - delay_samples_) % total_delay_frames;
        float s0 = delay_buf_[read_pos * channels_];
        float s1 = (channels_ == 2) ? delay_buf_[read_pos * channels_ + 1] : s0;

        if (profile_.mono_downmix && channels_ == 2) {
            const float m = 0.5f * (s0 + s1);
            s0 = m;
            s1 = m;
        }

        // 3-band EQ + smooth gain + soft limiter
        float samples[2] = {s0, s1};
        for (uint16_t ch = 0; ch < channels_; ++ch) {
            float x = samples[ch];
            x = low_shelf_.process(x, ch);
            x = mid_peak_.process(x, ch);
            x = high_shelf_.process(x, ch);
            x = std::isfinite(x) ? soft_limit(x * smoothed_gain_) : 0.0f;
            out[static_cast<size_t>(f) * channels_ + ch] = x;
            peak = std::max(peak, std::fabs(x));
        }

        delay_write_pos_ = (delay_write_pos_ + 1) % total_delay_frames;
    }

    return std::min(1.0f, peak);
}

void ListenerDsp::mix_whisper_mic(
    float* interleaved_audio,
    const float* mono_mic,
    uint32_t frame_count,
    uint16_t channels,
    float duck_gain,
    float mic_gain) {
    if (!interleaved_audio || !mono_mic || frame_count == 0 || channels == 0) return;

    for (uint32_t f = 0; f < frame_count; ++f) {
        const float m = mono_mic[f] * mic_gain;
        for (uint16_t ch = 0; ch < channels; ++ch) {
            const size_t idx = static_cast<size_t>(f) * channels + ch;
            interleaved_audio[idx] = soft_limit(interleaved_audio[idx] * duck_gain + m);
        }
    }
}

} // namespace syncsonic
