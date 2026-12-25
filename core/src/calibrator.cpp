#include "syncsonic/calibrator.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <iomanip>

namespace syncsonic {

namespace {
constexpr float kPi = 3.14159265358979323846f;
}

std::vector<float> AcousticCalibrator::generate_chirp(
    uint32_t sample_rate,
    float duration_sec,
    float f_start_hz,
    float f_end_hz,
    float amplitude) {
    const size_t n = std::max<size_t>(64, static_cast<size_t>(std::llround(sample_rate * duration_sec)));
    std::vector<float> out(n, 0.0f);

    const double T = static_cast<double>(n) / static_cast<double>(sample_rate);
    const double k = std::log(f_end_hz / f_start_hz) / T;
    const size_t fade = std::min<size_t>(n / 10, static_cast<size_t>(sample_rate * 0.01f));

    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sample_rate);
        const double phase = 2.0 * kPi * f_start_hz * (std::exp(k * t) - 1.0) / k;
        double env = 1.0;
        if (fade > 0 && i < fade) {
            env = 0.5 * (1.0 - std::cos(kPi * static_cast<double>(i) / fade));
        } else if (fade > 0 && i >= n - fade) {
            env = 0.5 * (1.0 - std::cos(kPi * static_cast<double>(n - 1 - i) / fade));
        }
        out[i] = static_cast<float>(amplitude * env * std::sin(phase));
    }
    return out;
}

std::vector<float> AcousticCalibrator::mono_to_interleaved(const std::vector<float>& mono, uint16_t channels) {
    if (channels <= 1) return mono;
    std::vector<float> out(mono.size() * channels);
    for (size_t i = 0; i < mono.size(); ++i) {
        for (uint16_t ch = 0; ch < channels; ++ch) {
            out[i * channels + ch] = mono[i];
        }
    }
    return out;
}

CalibrationResult AcousticCalibrator::detect_latency(
    const std::vector<float>& chirp,
    const std::vector<float>& recorded_mono,
    uint32_t sample_rate,
    size_t playback_start_sample,
    float max_search_ms) {
    CalibrationResult res;
    if (chirp.empty() || recorded_mono.size() <= playback_start_sample + chirp.size()) {
        res.message = "Recording too short for latency detection";
        return res;
    }

    // Compute energy of the reference chirp
    double chirp_energy = 0.0;
    for (float s : chirp) {
        chirp_energy += static_cast<double>(s) * s;
    }
    if (chirp_energy < 1e-9) {
        res.message = "Reference chirp has zero energy";
        return res;
    }

    const size_t m = chirp.size();
    const size_t max_lag_limit = recorded_mono.size() - playback_start_sample - m;
    const size_t max_lag = std::min(
        max_lag_limit,
        static_cast<size_t>((max_search_ms / 1000.0f) * sample_rate));

    // Prefix sum of squared recording samples for O(1) window energy lookup
    std::vector<double> sq_prefix(recorded_mono.size() + 1, 0.0);
    for (size_t i = 0; i < recorded_mono.size(); ++i) {
        const double v = recorded_mono[i];
        sq_prefix[i + 1] = sq_prefix[i] + v * v;
    }

    double best_ncc = -1.0;
    size_t best_lag = 0;

    for (size_t lag = 0; lag <= max_lag; ++lag) {
        const size_t start = playback_start_sample + lag;
        const double win_energy = sq_prefix[start + m] - sq_prefix[start];
        if (win_energy < 1e-9) continue;

        double dot = 0.0;
        for (size_t j = 0; j < m; ++j) {
            dot += static_cast<double>(chirp[j]) * recorded_mono[start + j];
        }

        const double ncc = dot / std::sqrt(chirp_energy * win_energy);
        if (ncc > best_ncc) {
            best_ncc = ncc;
            best_lag = lag;
        }
    }

    res.confidence = static_cast<float>(std::clamp(best_ncc, 0.0, 1.0));
    res.measured_latency_ms = (static_cast<float>(best_lag) / static_cast<float>(sample_rate)) * 1000.0f;
    res.success = (best_ncc >= 0.28);

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    if (res.success) {
        oss << "Detected " << res.measured_latency_ms << " ms (confidence " << (res.confidence * 100.0f) << "%)";
    } else {
        oss << "Chirp not clearly detected (peak confidence " << (res.confidence * 100.0f)
            << "%). Move earphones closer to mic.";
    }
    res.message = oss.str();
    return res;
}

} // namespace syncsonic
