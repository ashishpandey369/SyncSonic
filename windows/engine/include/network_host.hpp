#pragma once

#include "syncsonic/codec.hpp"
#include "syncsonic/sync_protocol.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace syncsonic::win {

struct ConnectedClientInfo {
    uint32_t session_id = 0;
    std::string name;
    std::string ip_address;
    uint16_t port = 0;
    int64_t last_seen_us = 0;
    uint64_t packets_sent = 0;
};

class NetworkHost {
public:
    NetworkHost();
    ~NetworkHost();

    NetworkHost(const NetworkHost&) = delete;
    NetworkHost& operator=(const NetworkHost&) = delete;

    bool start(
        const std::string& room_name,
        const std::string& pin = "",
        AudioCodecType codec = AudioCodecType::ImaAdpcm,
        uint16_t control_port = kDefaultControlPort,
        uint16_t audio_port = kDefaultAudioPort);
    void stop();
    bool is_running() const { return running_.load(); }

    void set_room_config(const std::string& room_name, const std::string& pin);
    void set_codec(AudioCodecType codec) { codec_.store(codec); }

    // Called from audio capture thread for each 48kHz stereo frame
    void broadcast_audio(const float* interleaved_48k_stereo, uint32_t frame_count);

    std::vector<ConnectedClientInfo> get_clients() const;
    std::vector<std::string> get_local_ipv4_addresses() const;
    uint16_t control_port() const { return control_port_; }
    uint16_t audio_port() const { return audio_port_; }

    static int64_t monotonic_us();

private:
    void control_loop();
    void audio_sync_loop();
    void beacon_loop();

    struct ClientEntry {
        ConnectedClientInfo info;
        uint64_t control_addr_len = 0;
        uint8_t control_addr_bytes[128]{};
        uint64_t audio_addr_len = 0;
        uint8_t audio_addr_bytes[128]{};
        uint16_t audio_port = 0;
        bool has_audio_addr = false;
    };

    std::atomic<bool> running_{false};
    std::atomic<AudioCodecType> codec_{AudioCodecType::ImaAdpcm};
    uint16_t control_port_ = kDefaultControlPort;
    uint16_t audio_port_ = kDefaultAudioPort;

    mutable std::mutex config_mtx_;
    std::string room_name_ = "SyncSonic PC";
    std::string pin_;

    std::mutex lifecycle_mtx_;
    std::mutex sock_mtx_;
    uintptr_t control_sock_ = ~uintptr_t(0);
    uintptr_t audio_sock_ = ~uintptr_t(0);

    std::thread control_thread_;
    std::thread audio_sync_thread_;
    std::thread beacon_thread_;

    mutable std::mutex clients_mtx_;
    std::unordered_map<uint32_t, ClientEntry> clients_;
    std::atomic<uint32_t> next_session_id_{100};
    std::atomic<uint32_t> audio_seq_{0};

    // Guarded reusable broadcast buffers (avoid per-10ms heap allocs)
    std::mutex tx_mtx_;
    std::vector<ClientEntry> tx_clients_scratch_;
    std::vector<uint32_t> tx_sent_sids_;
    std::vector<uint8_t> tx_encoded_buf_;
    std::vector<uint8_t> tx_packet_buf_;
};

} // namespace syncsonic::win
