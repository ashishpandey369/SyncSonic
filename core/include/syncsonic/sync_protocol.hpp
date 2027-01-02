#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

namespace syncsonic {

inline constexpr uint32_t kProtocolMagic = 0x53594E43; // "SYNC"
inline constexpr uint16_t kProtocolVersion = 1;
inline constexpr uint16_t kDefaultControlPort = 47200; // Discovery / Join / Control UDP
inline constexpr uint16_t kDefaultAudioPort = 47201;   // Audio + ClockSync UDP

enum class PacketType : uint8_t {
    DiscoveryBeacon = 1, // Host -> Broadcast
    JoinRequest = 2,     // Client -> Host
    JoinAck = 3,         // Host -> Client
    Leave = 4,           // Client -> Host
    AudioFrame = 5,      // Host -> Client
    ClockPing = 6,       // Client -> Host
    ClockPong = 7,       // Host -> Client
    Heartbeat = 8        // Client -> Host
};

#pragma pack(push, 1)
struct PacketHeader {
    uint32_t magic = kProtocolMagic;
    uint16_t version = kProtocolVersion;
    uint8_t type = 0;
    uint8_t flags = 0;
    uint32_t payload_size = 0;
};

struct DiscoveryBeaconPayload {
    char room_name[48]{};
    uint16_t audio_port = kDefaultAudioPort;
    uint8_t requires_pin = 0;
    uint8_t codec = 1; // ImaAdpcm
    uint32_t sample_rate = 48000;
    uint16_t channels = 2;
    uint16_t client_count = 0;
};

struct JoinRequestPayload {
    char client_name[48]{};
    char pin[12]{};
    uint16_t preferred_codec = 1;
};

struct JoinAckPayload {
    uint8_t accepted = 0;
    uint8_t codec = 1;
    uint16_t channels = 2;
    uint32_t sample_rate = 48000;
    uint32_t session_id = 0;
    int64_t host_time_us = 0;
    char message[64]{};
};

struct AudioFrameHeader {
    uint32_t session_id = 0;
    uint32_t seq = 0;
    int64_t presentation_time_us = 0; // Master clock timestamp when this frame should play
    uint32_t sample_rate = 48000;
    uint16_t channels = 2;
    uint16_t frame_samples = 480;
    uint8_t codec = 1;
    uint8_t reserved = 0;
};

struct ClockSyncPayload {
    uint32_t seq = 0;
    int64_t client_t1_us = 0; // Client send time
    int64_t host_t2_us = 0;   // Host receive time
    int64_t host_t3_us = 0;   // Host send time
};
#pragma pack(pop)

inline std::vector<uint8_t> serialize_packet(PacketType type, const void* payload, uint32_t payload_size, uint8_t flags = 0) {
    if (payload_size > std::numeric_limits<size_t>::max() - sizeof(PacketHeader)) {
        return {};
    }
    std::vector<uint8_t> out(sizeof(PacketHeader) + static_cast<size_t>(payload_size));
    PacketHeader hdr;
    hdr.type = static_cast<uint8_t>(type);
    hdr.flags = flags;
    hdr.payload_size = payload_size;
    std::memcpy(out.data(), &hdr, sizeof(PacketHeader));
    if (payload && payload_size > 0) {
        std::memcpy(out.data() + sizeof(PacketHeader), payload, payload_size);
    }
    return out;
}

inline bool parse_packet_header(const uint8_t* data, size_t len, PacketHeader& out_hdr) {
    if (!data || len < sizeof(PacketHeader)) return false;
    std::memcpy(&out_hdr, data, sizeof(PacketHeader));
    if (out_hdr.magic != kProtocolMagic || out_hdr.version != kProtocolVersion) return false;
    if (out_hdr.payload_size > len - sizeof(PacketHeader)) return false;
    return true;
}

} // namespace syncsonic
