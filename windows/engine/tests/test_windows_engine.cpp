#include "network_host.hpp"
#include "syncsonic/codec.hpp"
#include "syncsonic/jitter_buffer.hpp"
#include "syncsonic/sync_protocol.hpp"
#include "syncsonic_c_api.h"
#include "wasapi_engine.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

using namespace syncsonic;
using namespace syncsonic::win;

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #cond << "\n";     \
            std::exit(1);                                                                    \
        }                                                                                    \
    } while (0)

static void test_wasapi_device_enumeration_and_testtone() {
    WasapiEngine engine;
    auto render_devs = engine.list_devices(false);
    auto cap_devs = engine.list_devices(true);
    std::cout << "Detected " << render_devs.size() << " render device(s), "
              << cap_devs.size() << " capture device(s)\n";

    // Test lifecycle even if machine has 0 or N audio devices
    engine.set_source(AudioSourceMode::TestTone);
    for (const auto& d : render_devs) {
        if (d.is_default) {
            ListenerProfile p;
            p.volume = 0.0f; // Silent during automated test
            p.muted = true;
            p.delay_ms = 25.0f;
            p.mono_downmix = true;
            engine.update_listener_profile(d.id, p);
            CHECK(engine.set_output_enabled(d.id, true));
        }
    }

    CHECK(engine.start());
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    CHECK(engine.is_running());
    CHECK(engine.capture_peak_level() > 0.05f); // TestTone generator is actively producing signal

    auto stats = engine.get_output_stats();
    CHECK(stats.size() == render_devs.size());
    engine.stop();
    CHECK(!engine.is_running());
    std::cout << "[PASS] test_wasapi_device_enumeration_and_testtone\n";
}

static void test_network_host_end_to_end_udp_sync() {
    NetworkHost host;
    const uint16_t ctrl_port = 47250;
    const uint16_t aud_port = 47251;
    CHECK(host.start("TestRoom", "1234", AudioCodecType::ImaAdpcm, ctrl_port, aud_port));

    // Separate control & audio client sockets simulating Android receiver on localhost
    SOCKET cs = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKET as = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    CHECK(cs != INVALID_SOCKET && as != INVALID_SOCKET);
    DWORD timeout = 500;
    setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    setsockopt(as, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    sockaddr_in host_ctrl{};
    host_ctrl.sin_family = AF_INET;
    host_ctrl.sin_port = htons(ctrl_port);
    inet_pton(AF_INET, "127.0.0.1", &host_ctrl.sin_addr);

    // 1. Wrong PIN must be rejected
    JoinRequestPayload bad_req{};
    std::snprintf(bad_req.client_name, sizeof(bad_req.client_name), "Pixel9");
    std::snprintf(bad_req.pin, sizeof(bad_req.pin), "9999");
    auto bad_pkt = serialize_packet(PacketType::JoinRequest, &bad_req, sizeof(bad_req));
    sendto(cs, reinterpret_cast<const char*>(bad_pkt.data()), static_cast<int>(bad_pkt.size()), 0,
           reinterpret_cast<sockaddr*>(&host_ctrl), sizeof(host_ctrl));

    uint8_t rbuf[2048]{};
    int rn = recvfrom(cs, reinterpret_cast<char*>(rbuf), sizeof(rbuf), 0, nullptr, nullptr);
    CHECK(rn > 0);
    PacketHeader rhdr{};
    CHECK(parse_packet_header(rbuf, static_cast<size_t>(rn), rhdr));
    CHECK(static_cast<PacketType>(rhdr.type) == PacketType::JoinAck);
    JoinAckPayload ack{};
    std::memcpy(&ack, rbuf + sizeof(PacketHeader), sizeof(ack));
    CHECK(ack.accepted == 0);

    // 2. Correct PIN must be accepted
    std::snprintf(bad_req.pin, sizeof(bad_req.pin), "1234");
    auto ok_pkt = serialize_packet(PacketType::JoinRequest, &bad_req, sizeof(bad_req));
    sendto(cs, reinterpret_cast<const char*>(ok_pkt.data()), static_cast<int>(ok_pkt.size()), 0,
           reinterpret_cast<sockaddr*>(&host_ctrl), sizeof(host_ctrl));

    rn = recvfrom(cs, reinterpret_cast<char*>(rbuf), sizeof(rbuf), 0, nullptr, nullptr);
    CHECK(rn > 0);
    CHECK(parse_packet_header(rbuf, static_cast<size_t>(rn), rhdr));
    std::memcpy(&ack, rbuf + sizeof(PacketHeader), sizeof(ack));
    CHECK(ack.accepted == 1);
    CHECK(ack.session_id >= 100);

    // 3. Send ClockPing on separate audio socket & receive ClockPong
    sockaddr_in host_aud{};
    host_aud.sin_family = AF_INET;
    host_aud.sin_port = htons(aud_port);
    inet_pton(AF_INET, "127.0.0.1", &host_aud.sin_addr);

    ClockSyncPayload ping{};
    ping.seq = 1;
    ping.client_t1_us = NetworkHost::monotonic_us();
    auto ping_pkt = serialize_packet(PacketType::ClockPing, &ping, sizeof(ping));
    sendto(as, reinterpret_cast<const char*>(ping_pkt.data()), static_cast<int>(ping_pkt.size()), 0,
           reinterpret_cast<sockaddr*>(&host_aud), sizeof(host_aud));

    rn = recvfrom(as, reinterpret_cast<char*>(rbuf), sizeof(rbuf), 0, nullptr, nullptr);
    CHECK(rn > 0);
    CHECK(parse_packet_header(rbuf, static_cast<size_t>(rn), rhdr));
    CHECK(static_cast<PacketType>(rhdr.type) == PacketType::ClockPong);

    // 4. Broadcast audio frame from host and verify client receives + decodes it
    std::vector<float> tone(480 * 2, 0.35f);
    host.broadcast_audio(tone.data(), 480);

    rn = recvfrom(as, reinterpret_cast<char*>(rbuf), sizeof(rbuf), 0, nullptr, nullptr);
    CHECK(rn > static_cast<int>(sizeof(PacketHeader) + sizeof(AudioFrameHeader)));
    CHECK(parse_packet_header(rbuf, static_cast<size_t>(rn), rhdr));
    CHECK(static_cast<PacketType>(rhdr.type) == PacketType::AudioFrame);
    CHECK(rhdr.payload_size >= sizeof(AudioFrameHeader));

    AudioFrameHeader fhdr{};
    std::memcpy(&fhdr, rbuf + sizeof(PacketHeader), sizeof(fhdr));
    CHECK(fhdr.frame_samples == 480);

    std::vector<float> decoded;
    const uint8_t* enc_ptr = rbuf + sizeof(PacketHeader) + sizeof(AudioFrameHeader);
    const size_t enc_len = rhdr.payload_size - sizeof(AudioFrameHeader);
    uint32_t dec_frames = AudioCodec::decode(AudioCodecType::ImaAdpcm, enc_ptr, enc_len, fhdr.channels, decoded);
    CHECK(dec_frames == 480);
    CHECK(std::fabs(decoded[0] - 0.35f) < 0.02f);

    closesocket(as);
    closesocket(cs);
    host.stop();
    std::cout << "[PASS] test_network_host_end_to_end_udp_sync\n";
}

static void test_c_api_smoke() {
    SyncSonicHandle h = ss_create();
    CHECK(h != nullptr);
    char ips[256]{};
    int cnt = ss_get_local_ips(h, ips, sizeof(ips));
    CHECK(cnt >= 1);
    ss_destroy(h);
    std::cout << "[PASS] test_c_api_smoke (IPs: " << ips << ")\n";
}

static void test_in_app_media_player_wav() {
    // Write a short 0.4s 440Hz stereo WAV file in temp dir and play it via MediaFoundation -> WasapiEngine
    const std::string wav_path = "test_syncsonic_tone.wav";
    constexpr uint32_t sr = 48000;
    constexpr uint16_t ch = 2;
    constexpr uint32_t frames = sr * 4 / 10;
    constexpr uint32_t data_bytes = frames * ch * sizeof(int16_t);
    {
        std::ofstream f(wav_path, std::ios::binary);
        const uint32_t chunk_size = 36 + data_bytes;
        const uint32_t fmt_size = 16;
        const uint16_t audio_fmt = 1;
        const uint32_t byte_rate = sr * ch * 2;
        const uint16_t block_align = ch * 2;
        const uint16_t bps = 16;
        f.write("RIFF", 4);
        f.write(reinterpret_cast<const char*>(&chunk_size), 4);
        f.write("WAVEfmt ", 8);
        f.write(reinterpret_cast<const char*>(&fmt_size), 4);
        f.write(reinterpret_cast<const char*>(&audio_fmt), 2);
        f.write(reinterpret_cast<const char*>(&ch), 2);
        f.write(reinterpret_cast<const char*>(&sr), 4);
        f.write(reinterpret_cast<const char*>(&byte_rate), 4);
        f.write(reinterpret_cast<const char*>(&block_align), 2);
        f.write(reinterpret_cast<const char*>(&bps), 2);
        f.write("data", 4);
        f.write(reinterpret_cast<const char*>(&data_bytes), 4);
        for (uint32_t i = 0; i < frames; ++i) {
            int16_t s = static_cast<int16_t>(std::lrintf(12000.0 * std::sin(2.0 * 3.14159265 * 440.0 * i / sr)));
            f.write(reinterpret_cast<const char*>(&s), 2);
            f.write(reinterpret_cast<const char*>(&s), 2);
        }
    }

    SyncSonicHandle h = ss_create();
    CHECK(h != nullptr);
    CHECK(ss_media_play(h, wav_path.c_str()) == 1);
    float max_peak = 0.0f;
    for (int i = 0; i < 100; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        max_peak = std::max(max_peak, ss_get_capture_peak(h));
        if (max_peak > 0.05f) break;
    }
    SSMediaStatus st{};
    ss_media_get_status(h, &st);
    if (st.error[0] != '\0' || max_peak <= 0.05f) {
        std::cerr << "MediaPlayer status: active=" << st.active << " loading=" << st.loading
                  << " pos=" << st.position_ms << " dur=" << st.duration_ms
                  << " peak=" << max_peak << " err=" << st.error << "\n";
    }
    ss_media_stop(h);
    ss_destroy(h);
    std::remove(wav_path.c_str());
    CHECK(st.error[0] == '\0');
    CHECK(max_peak > 0.05f);
    std::cout << "[PASS] test_in_app_media_player_wav (MediaFoundation -> WasapiEngine verified)\n";
}

int main() {
    test_wasapi_device_enumeration_and_testtone();
    test_network_host_end_to_end_udp_sync();
    test_c_api_smoke();
    test_in_app_media_player_wav();
    std::cout << "ALL WINDOWS ENGINE TESTS PASSED!\n";
    return 0;
}
