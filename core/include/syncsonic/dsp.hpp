#pragma once

#include "syncsonic/types.hpp"
#include <cstdint>
#include <vector>

namespace syncsonic {

class BiquadFilter {
public:
    void set_low_shelf(float sample_rate, float freq_hz, float gain_db, float slope = 0.707f);
    void set_peaking(float sample_rate, float freq_hz, float gain_db, float q = 1.0f);
    void set_high_shelf(float sample_rate, float freq_hz, float gain_db, float slope = 0.707f);
    void reset();

    float process(float x, uint16_t channel);

private:
    float b0_ = 1.0f, b1_ = 0.0f, b2_ = 0.0f;
    float a1_ = 0.0f, a2_ = 0.0f;
    float z1_[2] = {0.0f, 0.0f};
    float z2_[2] = {0.0f, 0.0f};
};

// Stateful per-listener DSP processor:
// Delay line -> Mono downmix -> 3-band EQ -> Gain -> Soft Clipper -> Peak meter
class ListenerDsp {
public:
    explicit ListenerDsp(uint32_t sample_rate = kDefaultSampleRate, uint16_t channels = kDefaultChannels);

    void configure(uint32_t sample_rate, uint16_t channels);
    void update_profile(const ListenerProfile& profile);

    // Processes interleaved audio in-place (or from in to out). Returns peak amplitude [0..1].
    float process(const float* in, float* out, uint32_t frame_count);

    // Mixes an additional mono mic/whisper signal into interleaved output with music ducking.
    static void mix_whisper_mic(
        float* interleaved_audio,
        const float* mono_mic,
        uint32_t frame_count,
        uint16_t channels,
        float duck_gain = 0.25f,
        float mic_gain = 1.15f);

private:
    uint32_t sample_rate_ = kDefaultSampleRate;
    uint16_t channels_ = kDefaultChannels;
    ListenerProfile profile_;

    BiquadFilter low_shelf_;
    BiquadFilter mid_peak_;
    BiquadFilter high_shelf_;

    // Delay line up to 600 ms
    std::vector<float> delay_buf_;
    size_t delay_write_pos_ = 0;
    size_t delay_samples_ = 0;
    float smoothed_gain_ = 1.0f;
    float gain_smooth_coeff_ = 0.002f;
};

} // namespace syncsonic
