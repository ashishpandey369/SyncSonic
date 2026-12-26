#include "network_host.hpp"
#include "syncsonic/types.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include <algorithm>
#include <chrono>
#include <cstring>

namespace syncsonic::win {

namespace {

struct WinsockInit {
    WinsockInit() {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    ~WinsockInit() { WSACleanup(); }
};

WinsockInit& ensure_winsock() {
    static WinsockInit inst;
    return inst;
}

std::string sockaddr_to_ip(const sockaddr_in& addr) {
    char buf[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf));
    return std::string(buf);
}

} // namespace

NetworkHost::NetworkHost() {
    ensure_winsock();
}

NetworkHost::~NetworkHost() {
    stop();
}

int64_t NetworkHost::monotonic_us() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

bool NetworkHost::start(
    const std::string& room_name,
    const std::string& pin,
    AudioCodecType codec,
    uint16_t control_port,
    uint16_t audio_port) {
    if (running_.load()) return true;

    set_room_config(room_name, pin);
    codec_.store(codec);
    control_port_ = control_port;
    audio_port_ = audio_port;

    SOCKET cs = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKET as = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (cs == INVALID_SOCKET || as == INVALID_SOCKET) {
        if (cs != INVALID_SOCKET) closesocket(cs);
        if (as != INVALID_SOCKET) closesocket(as);
        return false;
    }

    BOOL reuse = TRUE;
    BOOL bcast = TRUE;
    setsockopt(cs, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    setsockopt(cs, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
    setsockopt(as, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    DWORD rcv_timeout = 100;
    setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcv_timeout), sizeof(rcv_timeout));
    setsockopt(as, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcv_timeout), sizeof(rcv_timeout));

    sockaddr_in caddr{};
    caddr.sin_family = AF_INET;
    caddr.sin_addr.s_addr = INADDR_ANY;
    caddr.sin_port = htons(control_port_);

    sockaddr_in aaddr{};
    aaddr.sin_family = AF_INET;
    aaddr.sin_addr.s_addr = INADDR_ANY;
    aaddr.sin_port = htons(audio_port_);

    if (bind(cs, reinterpret_cast<sockaddr*>(&caddr), sizeof(caddr)) == SOCKET_ERROR ||
        bind(as, reinterpret_cast<sockaddr*>(&aaddr), sizeof(aaddr)) == SOCKET_ERROR) {
        closesocket(cs);
        closesocket(as);
        return false;
    }

    control_sock_ = static_cast<uintptr_t>(cs);
    audio_sock_ = static_cast<uintptr_t>(as);
    running_.store(true);

    control_thread_ = std::thread(&NetworkHost::control_loop, this);
    audio_sync_thread_ = std::thread(&NetworkHost::audio_sync_loop, this);
    beacon_thread_ = std::thread(&NetworkHost::beacon_loop, this);
    return true;
}

void NetworkHost::stop() {
    if (!running_.exchange(false)) return;

    if (control_sock_ != ~uintptr_t(0)) {
        closesocket(static_cast<SOCKET>(control_sock_));
        control_sock_ = ~uintptr_t(0);
    }
    if (audio_sock_ != ~uintptr_t(0)) {
        closesocket(static_cast<SOCKET>(audio_sock_));
        audio_sock_ = ~uintptr_t(0);
    }

    if (control_thread_.joinable()) control_thread_.join();
    if (audio_sync_thread_.joinable()) audio_sync_thread_.join();
    if (beacon_thread_.joinable()) beacon_thread_.join();

    std::lock_guard<std::mutex> lk(clients_mtx_);
    clients_.clear();
}

void NetworkHost::set_room_config(const std::string& room_name, const std::string& pin) {
    std::lock_guard<std::mutex> lk(config_mtx_);
    room_name_ = room_name.empty() ? "SyncSonic PC" : room_name;
    pin_ = pin;
}

void NetworkHost::broadcast_audio(const float* interleaved_48k_stereo, uint32_t frame_count) {
    if (!running_.load() || !interleaved_48k_stereo || frame_count == 0) return;

    tx_clients_scratch_.clear();
    {
        std::lock_guard<std::mutex> lk(clients_mtx_);
        if (clients_.empty()) return;
        const int64_t now = monotonic_us();
        for (auto it = clients_.begin(); it != clients_.end();) {
            if (now - it->second.info.last_seen_us > 15'000'000) {
                it = clients_.erase(it);
            } else {
                tx_clients_scratch_.push_back(it->second);
                ++it;
            }
        }
    }
    if (tx_clients_scratch_.empty()) return;

    const AudioCodecType codec = codec_.load();
    AudioCodec::encode(codec, interleaved_48k_stereo, frame_count, kDefaultChannels, tx_encoded_buf_);

    AudioFrameHeader fhdr{};
    fhdr.session_id = 0;
    fhdr.seq = audio_seq_.fetch_add(1);
    fhdr.presentation_time_us = monotonic_us() + 80'000; // 80ms future presentation target
    fhdr.sample_rate = kDefaultSampleRate;
    fhdr.channels = kDefaultChannels;
    fhdr.frame_samples = static_cast<uint16_t>(frame_count);
    fhdr.codec = static_cast<uint8_t>(codec);

    const uint32_t payload_size = static_cast<uint32_t>(sizeof(AudioFrameHeader) + tx_encoded_buf_.size());
    tx_packet_buf_.resize(sizeof(PacketHeader) + payload_size);
    PacketHeader phdr{};
    phdr.type = static_cast<uint8_t>(PacketType::AudioFrame);
    phdr.payload_size = payload_size;
    std::memcpy(tx_packet_buf_.data(), &phdr, sizeof(PacketHeader));
    std::memcpy(tx_packet_buf_.data() + sizeof(PacketHeader), &fhdr, sizeof(AudioFrameHeader));
    if (!tx_encoded_buf_.empty()) {
        std::memcpy(tx_packet_buf_.data() + sizeof(PacketHeader) + sizeof(AudioFrameHeader),
                    tx_encoded_buf_.data(), tx_encoded_buf_.size());
    }

    SOCKET as = static_cast<SOCKET>(audio_sock_);
    for (const auto& c : tx_clients_scratch_) {
        sendto(as, reinterpret_cast<const char*>(tx_packet_buf_.data()), static_cast<int>(tx_packet_buf_.size()), 0,
               reinterpret_cast<const sockaddr*>(c.sockaddr_bytes), static_cast<int>(c.sockaddr_storage_len));
    }

    std::lock_guard<std::mutex> lk(clients_mtx_);
    for (auto& [sid, entry] : clients_) {
        entry.info.packets_sent += 1;
    }
}

void NetworkHost::control_loop() {
    SOCKET cs = static_cast<SOCKET>(control_sock_);
    uint8_t buf[2048]{};

    while (running_.load()) {
        sockaddr_in from{};
        int from_len = sizeof(from);
        int n = recvfrom(cs, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                         reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n <= 0) continue;

        PacketHeader hdr{};
        if (!parse_packet_header(buf, static_cast<size_t>(n), hdr)) continue;
        const uint8_t* payload = buf + sizeof(PacketHeader);

        const auto ptype = static_cast<PacketType>(hdr.type);
        if (ptype == PacketType::JoinRequest && hdr.payload_size >= sizeof(JoinRequestPayload)) {
            JoinRequestPayload req{};
            std::memcpy(&req, payload, sizeof(req));
            req.client_name[sizeof(req.client_name) - 1] = '\0';
            req.pin[sizeof(req.pin) - 1] = '\0';

            std::string required_pin;
            {
                std::lock_guard<std::mutex> lk(config_mtx_);
                required_pin = pin_;
            }

            JoinAckPayload ack{};
            ack.codec = static_cast<uint8_t>(codec_.load());
            ack.channels = kDefaultChannels;
            ack.sample_rate = kDefaultSampleRate;
            ack.host_time_us = monotonic_us();

            if (!required_pin.empty() && required_pin != std::string(req.pin)) {
                ack.accepted = 0;
                std::snprintf(ack.message, sizeof(ack.message), "Invalid Room PIN");
            } else {
                const uint32_t sid = next_session_id_.fetch_add(1);
                ack.accepted = 1;
                ack.session_id = sid;
                std::snprintf(ack.message, sizeof(ack.message), "Connected to SyncSonic");

                ClientEntry entry;
                entry.info.session_id = sid;
                entry.info.name = req.client_name[0] ? std::string(req.client_name) : "Listener";
                entry.info.ip_address = sockaddr_to_ip(from);
                entry.info.port = ntohs(from.sin_port);
                entry.info.last_seen_us = monotonic_us();
                // Default audio port on client matches sender's source port unless client pings audio port
                entry.sockaddr_storage_len = static_cast<uint64_t>(from_len);
                std::memcpy(entry.sockaddr_bytes, &from, static_cast<size_t>(from_len));

                std::lock_guard<std::mutex> lk(clients_mtx_);
                clients_[sid] = entry;
            }

            auto resp = serialize_packet(PacketType::JoinAck, &ack, sizeof(ack));
            sendto(cs, reinterpret_cast<const char*>(resp.data()), static_cast<int>(resp.size()), 0,
                   reinterpret_cast<const sockaddr*>(&from), from_len);
        } else if (ptype == PacketType::Heartbeat || ptype == PacketType::Leave) {
            const std::string ip = sockaddr_to_ip(from);
            const uint16_t port = ntohs(from.sin_port);
            std::lock_guard<std::mutex> lk(clients_mtx_);
            for (auto it = clients_.begin(); it != clients_.end();) {
                if (it->second.info.ip_address == ip && (it->second.info.port == port || ptype == PacketType::Leave)) {
                    if (ptype == PacketType::Leave) {
                        it = clients_.erase(it);
                        continue;
                    } else {
                        it->second.info.last_seen_us = monotonic_us();
                    }
                }
                ++it;
            }
        }
    }
}

void NetworkHost::audio_sync_loop() {
    SOCKET as = static_cast<SOCKET>(audio_sock_);
    uint8_t buf[1024]{};

    while (running_.load()) {
        sockaddr_in from{};
        int from_len = sizeof(from);
        int n = recvfrom(as, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                         reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n <= 0) continue;

        const int64_t t2 = monotonic_us();
        PacketHeader hdr{};
        if (!parse_packet_header(buf, static_cast<size_t>(n), hdr)) continue;
        const uint8_t* payload = buf + sizeof(PacketHeader);

        if (static_cast<PacketType>(hdr.type) == PacketType::ClockPing && hdr.payload_size >= sizeof(ClockSyncPayload)) {
            ClockSyncPayload ping{};
            std::memcpy(&ping, payload, sizeof(ping));
            ping.host_t2_us = t2;
            ping.host_t3_us = monotonic_us();

            // Update client's audio socket address so AudioFrame reaches its exact NAT/ephemeral audio port
            const std::string ip = sockaddr_to_ip(from);
            {
                std::lock_guard<std::mutex> lk(clients_mtx_);
                for (auto& [sid, entry] : clients_) {
                    if (entry.info.ip_address == ip) {
                        entry.info.port = ntohs(from.sin_port);
                        entry.info.last_seen_us = t2;
                        entry.sockaddr_storage_len = static_cast<uint64_t>(from_len);
                        std::memcpy(entry.sockaddr_bytes, &from, static_cast<size_t>(from_len));
                    }
                }
            }

            auto pong = serialize_packet(PacketType::ClockPong, &ping, sizeof(ping));
            sendto(as, reinterpret_cast<const char*>(pong.data()), static_cast<int>(pong.size()), 0,
                   reinterpret_cast<const sockaddr*>(&from), from_len);
        }
    }
}

void NetworkHost::beacon_loop() {
    SOCKET cs = static_cast<SOCKET>(control_sock_);
    sockaddr_in bcast_addr{};
    bcast_addr.sin_family = AF_INET;
    bcast_addr.sin_port = htons(control_port_);
    bcast_addr.sin_addr.s_addr = INADDR_BROADCAST;

    while (running_.load()) {
        DiscoveryBeaconPayload beacon{};
        {
            std::lock_guard<std::mutex> lk(config_mtx_);
            std::snprintf(beacon.room_name, sizeof(beacon.room_name), "%s", room_name_.c_str());
            beacon.requires_pin = pin_.empty() ? 0 : 1;
        }
        beacon.audio_port = audio_port_;
        beacon.codec = static_cast<uint8_t>(codec_.load());
        beacon.sample_rate = kDefaultSampleRate;
        beacon.channels = kDefaultChannels;
        {
            std::lock_guard<std::mutex> lk(clients_mtx_);
            beacon.client_count = static_cast<uint16_t>(clients_.size());
        }

        auto pkt = serialize_packet(PacketType::DiscoveryBeacon, &beacon, sizeof(beacon));
        sendto(cs, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), 0,
               reinterpret_cast<sockaddr*>(&bcast_addr), sizeof(bcast_addr));

        for (int i = 0; i < 10 && running_.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

std::vector<ConnectedClientInfo> NetworkHost::get_clients() const {
    std::lock_guard<std::mutex> lk(clients_mtx_);
    std::vector<ConnectedClientInfo> out;
    out.reserve(clients_.size());
    for (const auto& [sid, entry] : clients_) {
        out.push_back(entry.info);
    }
    return out;
}

std::vector<std::string> NetworkHost::get_local_ipv4_addresses() const {
    std::vector<std::string> ips;
    char host[256]{};
    if (gethostname(host, sizeof(host)) != 0) return ips;

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return ips;

    for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
        auto* sin = reinterpret_cast<sockaddr_in*>(p->ai_addr);
        std::string ip = sockaddr_to_ip(*sin);
        if (!ip.empty() && ip != "127.0.0.1") {
            if (std::find(ips.begin(), ips.end(), ip) == ips.end()) {
                ips.push_back(ip);
            }
        }
    }
    freeaddrinfo(res);
    if (ips.empty()) ips.push_back("127.0.0.1");
    return ips;
}

} // namespace syncsonic::win
