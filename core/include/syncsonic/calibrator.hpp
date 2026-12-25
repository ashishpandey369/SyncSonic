#pragma once

#include "syncsonic/types.hpp"
#include <cstdint>
#include <vector>

namespace syncsonic {

// Auto-acoustic latency calibrator:
// Generates a short logarithmic sine sweep (chirp) to play through a Bluetooth headset,
// and detects the exact arrival offset in a microphone recording using normalized cross-correlation.
class AcousticCalibrator {
public:
    // Generates a normalized mono chirp signal (e.g. 250ms, 800Hz -> 6000Hz)
    static std::vector<float> generate_chirp(
        uint32_t sample_rate = kDefaultSampleRate,
        float duration_sec = 0.25f,
        float f_start_hz = 800.0f,
        float f_end_hz = 6000.0f,
        float amplitude = 0.65f);

    // Converts mono chirp to interleaved stereo (or N channels)
    static std::vector<float> mono_to_interleaved(const std::vector<float>& mono, uint16_t channels);

    // Finds the time offset (in milliseconds) where `chirp` appears inside `recorded_mono`.
    // `playback_start_sample` is the sample index in `recorded_mono` corresponding to t=0 of emission.
    static CalibrationResult detect_latency(
        const std::vector<float>& chirp,
        const std::vector<float>& recorded_mono,
        uint32_t sample_rate = kDefaultSampleRate,
        size_t playback_start_sample = 0,
        float max_search_ms = 600.0f);
};

} // namespace syncsonic
