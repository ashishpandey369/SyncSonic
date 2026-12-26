#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace syncsonic {

inline constexpr uint32_t kDefaultSampleRate = 48000;
inline constexpr uint16_t kDefaultChannels = 2;
inline constexpr uint32_t kFrameDurationMs = 10; // 10ms frames = 480 samples/ch @ 48kHz
inline constexpr uint32_t kDefaultFrameSamples = (kDefaultSampleRate * kFrameDurationMs) / 1000;

enum class EqPreset : uint8_t {
    Flat = 0,
    BassBoost = 1,
    VocalClarity = 2,
    TrebleBoost = 3,
    Cinema = 4,
    Custom = 5
};

struct ListenerProfile {
    float volume = 1.0f;            // 0.0 to 2.0 (200% boost with soft limiter)
    float delay_ms = 0.0f;          // 0.0 to 500.0 ms compensation delay
    bool muted = false;
    bool mono_downmix = false;      // 1-earbud mode: mixes L+R equally into both channels
    EqPreset eq_preset = EqPreset::Flat;
    float bass_db = 0.0f;           // -12 to +12 dB (low shelf ~120 Hz)
    float mid_db = 0.0f;            // -12 to +12 dB (peaking ~1 kHz)
    float treble_db = 0.0f;         // -12 to +12 dB (high shelf ~6 kHz)
};

inline void apply_eq_preset_gains(ListenerProfile& profile) {
    switch (profile.eq_preset) {
        case EqPreset::Flat:
            profile.bass_db = 0.0f;
            profile.mid_db = 0.0f;
            profile.treble_db = 0.0f;
            break;
        case EqPreset::BassBoost:
            profile.bass_db = 9.5f;
            profile.mid_db = -2.0f;
            profile.treble_db = 1.5f;
            break;
        case EqPreset::VocalClarity:
            profile.bass_db = -5.0f;
            profile.mid_db = 7.0f;
            profile.treble_db = 3.5f;
            break;
        case EqPreset::TrebleBoost:
            profile.bass_db = -1.0f;
            profile.mid_db = 1.0f;
            profile.treble_db = 8.5f;
            break;
        case EqPreset::Cinema:
            profile.bass_db = 7.5f;
            profile.mid_db = 2.5f;
            profile.treble_db = 5.0f;
            break;
        case EqPreset::Custom:
            break;
    }
}

struct EndpointStats {
    std::string id;
    std::string name;
    bool is_bluetooth = false;
    bool is_default = false;
    bool enabled = false;
    bool connected = true;
    bool is_source_passthrough = false;
    float peak_level = 0.0f;        // 0.0 to 1.0
    uint64_t underruns = 0;
    uint64_t frames_written = 0;
    ListenerProfile profile;
};

struct CalibrationResult {
    bool success = false;
    float measured_latency_ms = 0.0f;
    float confidence = 0.0f;        // 0.0 to 1.0 normalized correlation peak
    std::string message;
};

} // namespace syncsonic
