#include "syncsonic/calibrator.hpp"
#include "syncsonic/codec.hpp"
#include "syncsonic/dsp.hpp"
#include "syncsonic/jitter_buffer.hpp"
#include "syncsonic/ring_buffer.hpp"
#include "syncsonic/sync_protocol.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace syncsonic;

static void test_ring_buffer() {
    SpscRingBuffer<float> rb(100);
    assert(rb.capacity() >= 100);
    std::vector<float> in(64), out(64);
    for (int i = 0; i < 64; ++i) in[i] = static_cast<float>(i);

    assert(rb.push(in.data(), 64) == 64);
    assert(rb.available_read() == 64);
    assert(rb.pop(out.data(), 32) == 32);
    for (int i = 0; i < 32; ++i) assert(out[i] == static_cast<float>(i));
    assert(rb.push(in.data(), 64) == 64);
    assert(rb.pop(out.data(), 64) == 64);
    assert(rb.available_read() == 32);
    rb.clear();
    assert(rb.available_read() == 0);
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
    assert(encoded.size() == frames * ch * 2);
    uint32_t out_frames = AudioCodec::decode(AudioCodecType::Pcm16, encoded.data(), encoded.size(), ch, decoded);
    assert(out_frames == frames);
    for (size_t i = 0; i < src.size(); ++i) {
        assert(std::fabs(src[i] - decoded[i]) < 0.001f);
    }

    // IMA-ADPCM roundtrip (~4x compression)
    AudioCodec::encode(AudioCodecType::ImaAdpcm, src.data(), frames, ch, encoded);
    assert(encoded.size() < frames * ch * 2 / 3);
    out_frames = AudioCodec::decode(AudioCodecType::ImaAdpcm, encoded.data(), encoded.size(), ch, decoded);
    assert(out_frames == frames);
    double mse = 0.0;
    for (size_t i = 0; i < src.size(); ++i) {
        double d = src[i] - decoded[i];
        mse += d * d;
    }
    mse /= src.size();
    assert(mse < 0.001);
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
    assert(peak > 0.1f);

    // First 479 frames must be silent due to 10ms delay
    for (int f = 0; f < 479; ++f) {
        assert(std::fabs(out[f * 2]) < 1e-6f);
        assert(std::fabs(out[f * 2 + 1]) < 1e-6f);
    }
    // Frame 480 should have equal L and R because of mono downmix
    assert(std::fabs(out[480 * 2]) > 0.1f);
    assert(std::fabs(out[480 * 2] - out[480 * 2 + 1]) < 1e-5f);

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
            assert(std::fabs(imp_out[f * 2]) < 1e-6f);
        }
        assert(std::fabs(imp_out[expected_frame * 2]) > 0.5f);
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
    assert(ramp_out[0] > 0.4f);
    assert(std::fabs(ramp_out[(480 - 1) * 2]) < 0.25f);
    std::cout << "[PASS] test_dsp_delay_mono_eq (0/10/200/500ms delay + smooth gain ramp verified)\n";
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
    assert(res.success);
    assert(std::fabs(res.measured_latency_ms - 145.0f) < 1.0f);
    assert(res.confidence > 0.9f);
    std::cout << "[PASS] test_acoustic_calibrator (" << res.message << ")\n";
}

static void test_clock_sync_and_jitter_buffer() {
    ClockSyncEstimator clk;
    // True host = local + 50,000 us; RTT = 4,000 us
    for (int i = 0; i < 6; ++i) {
        int64_t t1 = 1'000'000 + i * 100'000;
        int64_t t2 = t1 + 50'000 + 2'000;
        int64_t t3 = t2 + 100;
        int64_t t4 = t1 + 4'100;
        clk.add_sample(t1, t2, t3, t4);
    }
    assert(clk.is_synchronized());
    assert(std::llabs(clk.offset_us() - 50'000) < 200);

    SyncJitterBuffer jb(48000, 2, 40.0f);
    std::vector<float> frame_pcm(480 * 2, 0.25f);
    for (uint32_t seq = 0; seq < 10; ++seq) {
        jb.push_frame(seq, 1'000'000 + seq * 10'000, frame_pcm.data(), 480);
    }

    std::vector<float> out(480 * 2, 0.0f);
    jb.pull_audio(1'000'000, out.data(), 480);
    assert(std::fabs(out[0] - 0.25f) < 0.01f);
    std::cout << "[PASS] test_clock_sync_and_jitter_buffer\n";
}

static void test_protocol_serialization() {
    AudioFrameHeader hdr;
    hdr.session_id = 42;
    hdr.seq = 7;
    hdr.presentation_time_us = 123456789;
    auto pkt = serialize_packet(PacketType::AudioFrame, &hdr, sizeof(hdr));
    PacketHeader parsed;
    assert(parse_packet_header(pkt.data(), pkt.size(), parsed));
    assert(parsed.type == static_cast<uint8_t>(PacketType::AudioFrame));
    assert(parsed.payload_size == sizeof(AudioFrameHeader));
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
