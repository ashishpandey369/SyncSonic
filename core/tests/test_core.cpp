#include "syncsonic/calibrator.hpp"
#include "syncsonic/codec.hpp"
#include "syncsonic/dsp.hpp"
#include "syncsonic/jitter_buffer.hpp"
#include "syncsonic/ring_buffer.hpp"
#include "syncsonic/sync_protocol.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace syncsonic;

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #cond << "\n";     \
            std::exit(1);                                                                    \
        }                                                                                    \
    } while (0)

static void test_ring_buffer() {
    SpscRingBuffer<float> rb(100);
    CHECK(rb.capacity() >= 100);
    std::vector<float> in(64), out(64);
    for (int i = 0; i < 64; ++i) in[i] = static_cast<float>(i);

    CHECK(rb.push(in.data(), 64) == 64);
    CHECK(rb.available_read() == 64);
    CHECK(rb.pop(out.data(), 32) == 32);
    for (int i = 0; i < 32; ++i) CHECK(out[i] == static_cast<float>(i));
    CHECK(rb.push(in.data(), 64) == 64);
    CHECK(rb.pop(out.data(), 64) == 64);
    CHECK(rb.available_read() == 32);
    CHECK(rb.push(nullptr, 10) == 0);
    CHECK(rb.pop(nullptr, 10) == 0);
    rb.clear();
    CHECK(rb.available_read() == 0);
    std::cout << "[PASS] test_ring_buffer\n";
}

static void test_codec_roundtrip() {
    constexpr uint32_t frames = 480;
    constexpr uint16_t ch = 2;
    std::vector<float> src(frames * ch);
    for (uint32_t f = 0; f < frames; ++f) {
        src[f * 2] = 0.5f * std::sin(2.0f * 3.1415926f * 440.0f * f / 48000.0f);
        src[f * 2 + 1] = 0.4f * std::cos(2.0f * 3.1415926f * 880.0f * f / 48000.0f);
    }

    std::vector<uint8_t> encoded;
    std::vector<float> decoded;

    // PCM16 roundtrip
    AudioCodec::encode(AudioCodecType::Pcm16, src.data(), frames, ch, encoded);
    CHECK(encoded.size() == frames * ch * 2);
    uint32_t out_frames = AudioCodec::decode(AudioCodecType::Pcm16, encoded.data(), encoded.size(), ch, decoded);
    CHECK(out_frames == frames);
    for (size_t i = 0; i < src.size(); ++i) {
        CHECK(std::fabs(src[i] - decoded[i]) < 0.001f);
    }

    // IMA-ADPCM roundtrip (~4x compression, 5-byte packed state per channel)
    AudioCodec::encode(AudioCodecType::ImaAdpcm, src.data(), frames, ch, encoded);
    CHECK(encoded.size() == 4 + ch * kAdpcmStateWireBytes + ((static_cast<size_t>(frames - 1) * ch + 1) / 2));
    out_frames = AudioCodec::decode(AudioCodecType::ImaAdpcm, encoded.data(), encoded.size(), ch, decoded);
    CHECK(out_frames == frames);
    double mse = 0.0;
    for (size_t i = 0; i < src.size(); ++i) {
        double d = src[i] - decoded[i];
        mse += d * d;
    }
    mse /= src.size();
    CHECK(mse < 0.001);

    // Invalid codec type & overflowed frame_count rejected cleanly
    CHECK(AudioCodec::decode(static_cast<AudioCodecType>(99), encoded.data(), encoded.size(), ch, decoded) == 0);
    std::vector<uint8_t> bad(4 + ch * kAdpcmStateWireBytes, 0);
    uint32_t huge = 0x80000001u;
    std::memcpy(bad.data(), &huge, sizeof(huge));
    CHECK(AudioCodec::decode(AudioCodecType::ImaAdpcm, bad.data(), bad.size(), ch, decoded) == 0);

    // NaN and Inf samples encode safely as 0
    float nan_pcm[2] = {std::numeric_limits<float>::quiet_NaN(), -std::numeric_limits<float>::infinity()};
    CHECK(AudioCodec::encode(AudioCodecType::Pcm16, nan_pcm, 1, 2, encoded) == 4);
    CHECK(AudioCodec::decode(AudioCodecType::Pcm16, encoded.data(), encoded.size(), 2, decoded) == 1);
    CHECK(decoded[0] == 0.0f && decoded[1] == 0.0f);
    std::cout << "[PASS] test_codec_roundtrip (ADPCM MSE=" << mse << ", bytes=" << encoded.size() << ")\n";
}

static void test_dsp_delay_mono_eq() {
    ListenerDsp dsp(48000, 2);
    ListenerProfile prof;
    prof.delay_ms = 10.0f; // 480 frames
    prof.mono_downmix = true;
    prof.eq_preset = EqPreset::BassBoost;
    dsp.update_profile(prof);

    std::vector<float> in(960 * 2, 0.0f);
    // Impulse on Left channel only at frame 0
    in[0] = 0.8f;
    in[1] = 0.0f;

    std::vector<float> out(960 * 2, 0.0f);
    float peak = dsp.process(in.data(), out.data(), 960);
    CHECK(peak > 0.1f);

    // First 479 frames must be silent due to 10ms delay
    for (int f = 0; f < 479; ++f) {
        CHECK(std::fabs(out[f * 2]) < 1e-6f);
        CHECK(std::fabs(out[f * 2 + 1]) < 1e-6f);
    }
    // Frame 480 should have equal L and R because of mono downmix
    CHECK(std::fabs(out[480 * 2]) > 0.1f);
    CHECK(std::fabs(out[480 * 2] - out[480 * 2 + 1]) < 1e-5f);

    // Verify 200ms and 500ms exact delay accuracy + smooth volume ramping
    for (float test_ms : {200.0f, 500.0f}) {
        ListenerDsp dsp2(48000, 2);
        ListenerProfile p2;
        p2.delay_ms = test_ms;
        p2.volume = 1.0f;
        dsp2.update_profile(p2);

        const uint32_t expected_frame = static_cast<uint32_t>(std::llround((test_ms / 1000.0f) * 48000.0f));
        const uint32_t total_frames = expected_frame + 100;
        std::vector<float> imp_in(total_frames * 2, 0.0f);
        std::vector<float> imp_out(total_frames * 2, 0.0f);
        imp_in[0] = 0.75f;
        imp_in[1] = 0.75f;
        dsp2.process(imp_in.data(), imp_out.data(), total_frames);

        for (uint32_t f = 0; f < expected_frame; ++f) {
            CHECK(std::fabs(imp_out[f * 2]) < 1e-6f);
        }
        CHECK(std::fabs(imp_out[expected_frame * 2]) > 0.5f);
    }

    // Verify smooth gain ramping (no instantaneous step jump when volume changes 1.0 -> 0.0)
    ListenerDsp dsp_ramp(48000, 2);
    ListenerProfile p_ramp;
    p_ramp.volume = 0.0f;
    dsp_ramp.update_profile(p_ramp);
    std::vector<float> ones(480 * 2, 0.5f);
    std::vector<float> ramp_out(480 * 2, 0.0f);
    dsp_ramp.process(ones.data(), ramp_out.data(), 480);
    // Early samples glide down rather than dropping to 0 instantly, tail is near 0
    CHECK(ramp_out[0] > 0.4f);
    CHECK(std::fabs(ramp_out[(480 - 1) * 2]) < 0.25f);

    // NaN inputs & profile fields do not poison DSP state
    ListenerProfile bad_prof;
    bad_prof.volume = std::numeric_limits<float>::quiet_NaN();
    bad_prof.delay_ms = std::numeric_limits<float>::quiet_NaN();
    bad_prof.bass_db = std::numeric_limits<float>::quiet_NaN();
    dsp_ramp.update_profile(bad_prof);
    float nan_in[4] = {std::numeric_limits<float>::quiet_NaN(), 0.2f, 0.3f, 0.4f};
    float nan_out[4] = {};
    float nan_peak = dsp_ramp.process(nan_in, nan_out, 2);
    CHECK(std::isfinite(nan_peak));
    for (float s : nan_out) CHECK(std::isfinite(s));
    std::cout << "[PASS] test_dsp_delay_mono_eq (0/10/200/500ms delay + smooth gain ramp + NaN guard verified)\n";
}

static void test_acoustic_calibrator() {
    constexpr uint32_t sr = 48000;
    auto chirp = AcousticCalibrator::generate_chirp(sr, 0.25f);
    // Simulate a Bluetooth headset with 145 ms latency + slight room noise
    const size_t true_delay_samples = static_cast<size_t>(0.145f * sr);
    std::vector<float> recording(sr, 0.0f);
    for (size_t i = 0; i < chirp.size(); ++i) {
        recording[true_delay_samples + i] += chirp[i] * 0.4f;
    }
    auto res = AcousticCalibrator::detect_latency(chirp, recording, sr, 0, 500.0f);
    CHECK(res.success);
    CHECK(std::fabs(res.measured_latency_ms - 145.0f) < 1.0f);
    CHECK(res.confidence > 0.9f);

    // Edge cases: constant freq, 0 sample rate, 0 channels, negative max_search_ms
    auto sine = AcousticCalibrator::generate_chirp(sr, 0.05f, 1000.0f, 1000.0f);
    CHECK(!sine.empty() && std::isfinite(sine[sine.size() / 2]));
    CHECK(AcousticCalibrator::generate_chirp(0, 0.1f).empty());
    CHECK(AcousticCalibrator::mono_to_interleaved(sine, 0).empty());
    auto exact = AcousticCalibrator::detect_latency(chirp, chirp, sr, 0, -5.0f);
    CHECK(exact.success && exact.measured_latency_ms == 0.0f);
    std::cout << "[PASS] test_acoustic_calibrator (" << res.message << ")\n";
}

static void test_clock_sync_and_jitter_buffer() {
    ClockSyncEstimator clk;
    // Reject inverted timestamps
    clk.add_sample(2'000'000, 1'000'000, 900'000, 1'500'000);
    CHECK(!clk.is_synchronized());
    // True host = local + 50,000 us; RTT = 4,000 us
    for (int i = 0; i < 6; ++i) {
        int64_t t1 = 1'000'000 + i * 100'000;
        int64_t t2 = t1 + 50'000 + 2'000;
        int64_t t3 = t2 + 100;
        int64_t t4 = t1 + 4'100;
        clk.add_sample(t1, t2, t3, t4);
    }
    CHECK(clk.is_synchronized());
    CHECK(std::llabs(clk.offset_us() - 50'000) < 200);

    // Wait for earliest_pts instead of starting prematurely when target_buf_us is queued
    SyncJitterBuffer jb(48000, 2, 40.0f);
    std::vector<float> ramp_frame(480 * 2, 0.0f);
    for (uint32_t seq = 0; seq < 10; ++seq) {
        for (uint32_t f = 0; f < 480; ++f) {
            const float v = static_cast<float>(seq * 480 + f) * 0.0001f;
            ramp_frame[f * 2] = v;
            ramp_frame[f * 2 + 1] = v;
        }
        jb.push_frame(seq, 1'080'000 + seq * 10'000, ramp_frame.data(), 480);
    }
    std::vector<float> out(480 * 2, 0.0f);
    jb.pull_audio(1'000'000, out.data(), 480); // 80ms early -> silence
    CHECK(out[0] == 0.0f);
    // Duplicate of queued frame does not bump packets_received
    const uint64_t rx_before = jb.packets_received();
    jb.push_frame(0, 1'080'000, ramp_frame.data(), 480);
    CHECK(jb.packets_received() == rx_before);

    // At presentation time, pull across 3 frames and verify no sample dropped at boundary
    jb.pull_audio(1'080'000, out.data(), 480);
    CHECK(std::fabs(out[0] - 0.0f) < 1e-6f);
    CHECK(std::fabs(out[479 * 2] - 479 * 0.0001f) < 1e-5f);
    jb.pull_audio(1'090'000, out.data(), 480);
    CHECK(std::fabs(out[0] - 480 * 0.0001f) < 1e-5f);
    std::cout << "[PASS] test_clock_sync_and_jitter_buffer\n";
}

static void test_protocol_serialization() {
    AudioFrameHeader hdr;
    hdr.session_id = 42;
    hdr.seq = 7;
    hdr.presentation_time_us = 123456789;
    auto pkt = serialize_packet(PacketType::AudioFrame, &hdr, sizeof(hdr));
    PacketHeader parsed;
    CHECK(parse_packet_header(pkt.data(), pkt.size(), parsed));
    CHECK(parsed.type == static_cast<uint8_t>(PacketType::AudioFrame));
    CHECK(parsed.payload_size == sizeof(AudioFrameHeader));
    CHECK(!parse_packet_header(nullptr, 100, parsed));
    // Overflow payload_size rejected
    uint32_t bad_sz = 0xFFFFFFFFu;
    std::memcpy(pkt.data() + 8, &bad_sz, sizeof(bad_sz));
    CHECK(!parse_packet_header(pkt.data(), pkt.size(), parsed));
    std::cout << "[PASS] test_protocol_serialization\n";
}

int main() {
    test_ring_buffer();
    test_codec_roundtrip();
    test_dsp_delay_mono_eq();
    test_acoustic_calibrator();
    test_clock_sync_and_jitter_buffer();
    test_protocol_serialization();
    std::cout << "ALL SYNCSONIC CORE TESTS PASSED!\n";
    return 0;
}
