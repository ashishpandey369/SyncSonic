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
        initialized = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~WinsockInit() {
        if (initialized) WSACleanup();
    }
    bool initialized = false;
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

bool is_non_routable_or_link_local(uint32_t net_addr_host_order) {
    const uint8_t a = static_cast<uint8_t>((net_addr_host_order >> 24) & 0xFF);
    const uint8_t b = static_cast<uint8_t>((net_addr_host_order >> 16) & 0xFF);
    return (a == 127) || (a == 0) || (a == 169 && b == 254);
}

std::vector<std::pair<std::string, uint32_t>> enumerate_ipv4_interfaces() {
    std::vector<std::pair<std::string, uint32_t>> out;
    ULONG buf_len = 16384;
    std::vector<uint8_t> buf(buf_len);
    auto* addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
    ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr, addrs, &buf_len);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        buf.resize(buf_len);
        addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr, addrs, &buf_len);
    }
    if (rc != NO_ERROR) return out;

    for (auto* ad = addrs; ad != nullptr; ad = ad->Next) {
        if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* ua = ad->FirstUnicastAddress; ua != nullptr; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
            auto* sin = reinterpret_cast<sockaddr_in*>(ua->Address.lpSockaddr);
            const uint32_t ip_ho = ntohl(sin->sin_addr.s_addr);
            if (is_non_routable_or_link_local(ip_ho)) continue;
            const std::string ip = sockaddr_to_ip(*sin);
            if (ip.empty()) continue;

            uint32_t mask_ho = 0xFFFFFF00u;
            if (ua->OnLinkPrefixLength > 0 && ua->OnLinkPrefixLength <= 32) {
                mask_ho = (ua->OnLinkPrefixLength == 32)
                              ? 0xFFFFFFFFu
                              : (0xFFFFFFFFu << (32 - ua->OnLinkPrefixLength));
            }
            const uint32_t bcast_no = htonl(ip_ho | (~mask_ho));
            out.emplace_back(ip, bcast_no);
        }
    }
    return out;
}

bool is_fatal_recv_error(int err) {
    return err == WSAENOTSOCK || err == WSAENETDOWN || err == WSAEINVAL || err == WSAEBADF || err == WSAEACCES;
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
    std::lock_guard<std::mutex> life_lk(lifecycle_mtx_);
    if (running_.load()) return true;
    if (!ensure_winsock().initialized) return false;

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

    BOOL exclusive = TRUE;
    BOOL bcast = TRUE;
    setsockopt(cs, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
    setsockopt(cs, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
    setsockopt(as, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));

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

    {
        std::lock_guard<std::mutex> sk_lk(sock_mtx_);
        control_sock_ = static_cast<uintptr_t>(cs);
        audio_sock_ = static_cast<uintptr_t>(as);
    }
    running_.store(true);

    control_thread_ = std::thread(&NetworkHost::control_loop, this);
    audio_sync_thread_ = std::thread(&NetworkHost::audio_sync_loop, this);
    beacon_thread_ = std::thread(&NetworkHost::beacon_loop, this);
    return true;
}

void NetworkHost::stop() {
    std::lock_guard<std::mutex> life_lk(lifecycle_mtx_);
    running_.store(false);

    {
        std::lock_guard<std::mutex> sk_lk(sock_mtx_);
        if (control_sock_ != ~uintptr_t(0)) {
            closesocket(static_cast<SOCKET>(control_sock_));
            control_sock_ = ~uintptr_t(0);
        }
        if (audio_sock_ != ~uintptr_t(0)) {
            closesocket(static_cast<SOCKET>(audio_sock_));
            audio_sock_ = ~uintptr_t(0);
        }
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

    std::lock_guard<std::mutex> tx_lk(tx_mtx_);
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
    // Split PCM16 into <= 240-frame chunks (<= 998 B UDP payload) to avoid IPv4 fragmentation on 1500 B MTU links.
    const uint32_t max_chunk_frames = (codec == AudioCodecType::Pcm16) ? 240u : frame_count;
    // Low-latency gaming presentation target (20 ms ahead to absorb LAN jitter without noticeable lag).
    const int64_t base_pts_us = monotonic_us() + 20'000;

    tx_sent_sids_.clear();
    for (uint32_t offset = 0; offset < frame_count; offset += max_chunk_frames) {
        const uint32_t chunk_frames = std::min(max_chunk_frames, frame_count - offset);
        const float* chunk_ptr = interleaved_48k_stereo + static_cast<size_t>(offset) * kDefaultChannels;
        AudioCodec::encode(codec, chunk_ptr, chunk_frames, kDefaultChannels, tx_encoded_buf_);

        AudioFrameHeader fhdr{};
        fhdr.session_id = 0;
        fhdr.seq = audio_seq_.fetch_add(1);
        fhdr.presentation_time_us = base_pts_us + (static_cast<int64_t>(offset) * 1'000'000LL) / kDefaultSampleRate;
        fhdr.sample_rate = kDefaultSampleRate;
        fhdr.channels = kDefaultChannels;
        fhdr.frame_samples = static_cast<uint16_t>(chunk_frames);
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

        std::lock_guard<std::mutex> sk_lk(sock_mtx_);
        if (audio_sock_ == ~uintptr_t(0)) return;
        SOCKET as = static_cast<SOCKET>(audio_sock_);
        for (const auto& c : tx_clients_scratch_) {
            const uint8_t* addr_bytes = c.has_audio_addr ? c.audio_addr_bytes : c.control_addr_bytes;
            const int addr_len = static_cast<int>(c.has_audio_addr ? c.audio_addr_len : c.control_addr_len);
            const int sent = sendto(as, reinterpret_cast<const char*>(tx_packet_buf_.data()),
                                    static_cast<int>(tx_packet_buf_.size()), 0,
                                    reinterpret_cast<const sockaddr*>(addr_bytes), addr_len);
            if (sent != SOCKET_ERROR) {
                tx_sent_sids_.push_back(c.info.session_id);
            }
        }
    }

    if (!tx_sent_sids_.empty()) {
        std::lock_guard<std::mutex> lk(clients_mtx_);
        for (uint32_t sid : tx_sent_sids_) {
            auto it = clients_.find(sid);
            if (it != clients_.end()) {
                it->second.info.packets_sent += 1;
            }
        }
    }
}

void NetworkHost::control_loop() {
    uint8_t buf[2048]{};

    while (running_.load()) {
        SOCKET cs = INVALID_SOCKET;
        {
            std::lock_guard<std::mutex> sk_lk(sock_mtx_);
            if (control_sock_ == ~uintptr_t(0)) break;
            cs = static_cast<SOCKET>(control_sock_);
        }

        sockaddr_in from{};
        int from_len = sizeof(from);
        int n = recvfrom(cs, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                         reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n <= 0) {
            const int err = WSAGetLastError();
            if (is_fatal_recv_error(err)) break;
            continue;
        }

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
                const std::string ip = sockaddr_to_ip(from);
                const uint16_t port = ntohs(from.sin_port);
                const std::string cname = req.client_name[0] ? std::string(req.client_name) : "Listener";
                uint32_t sid = 0;
                {
                    std::lock_guard<std::mutex> lk(clients_mtx_);
                    // Deduplicate UDP JoinRequest retries from the same control endpoint/name
                    for (auto& [existing_sid, existing] : clients_) {
                        if (existing.info.ip_address == ip && existing.info.port == port && existing.info.name == cname) {
                            sid = existing_sid;
                            existing.info.last_seen_us = monotonic_us();
                            break;
                        }
                    }
                    if (sid == 0) {
                        sid = next_session_id_.fetch_add(1);
                        ClientEntry entry;
                        entry.info.session_id = sid;
                        entry.info.name = cname;
                        entry.info.ip_address = ip;
                        entry.info.port = port;
                        entry.info.last_seen_us = monotonic_us();
                        entry.control_addr_len = static_cast<uint64_t>(from_len);
                        std::memcpy(entry.control_addr_bytes, &from, static_cast<size_t>(from_len));
                        entry.audio_addr_len = static_cast<uint64_t>(from_len);
                        std::memcpy(entry.audio_addr_bytes, &from, static_cast<size_t>(from_len));
                        entry.audio_port = port;
                        clients_[sid] = entry;
                    }
                }
                ack.accepted = 1;
                ack.session_id = sid;
                std::snprintf(ack.message, sizeof(ack.message), "Connected to SyncSonic");
            }

            auto resp = serialize_packet(PacketType::JoinAck, &ack, sizeof(ack));
            std::lock_guard<std::mutex> sk_lk(sock_mtx_);
            if (control_sock_ != ~uintptr_t(0)) {
                sendto(static_cast<SOCKET>(control_sock_), reinterpret_cast<const char*>(resp.data()),
                       static_cast<int>(resp.size()), 0, reinterpret_cast<const sockaddr*>(&from), from_len);
            }
        } else if (ptype == PacketType::Heartbeat || ptype == PacketType::Leave) {
            const std::string ip = sockaddr_to_ip(from);
            const uint16_t port = ntohs(from.sin_port);
            std::lock_guard<std::mutex> lk(clients_mtx_);
            for (auto it = clients_.begin(); it != clients_.end();) {
                if (it->second.info.ip_address == ip && it->second.info.port == port) {
                    if (ptype == PacketType::Leave) {
                        it = clients_.erase(it);
                        continue;
                    }
                    it->second.info.last_seen_us = monotonic_us();
                }
                ++it;
            }
        }
    }
}

void NetworkHost::audio_sync_loop() {
    uint8_t buf[1024]{};

    while (running_.load()) {
        SOCKET as = INVALID_SOCKET;
        {
            std::lock_guard<std::mutex> sk_lk(sock_mtx_);
            if (audio_sock_ == ~uintptr_t(0)) break;
            as = static_cast<SOCKET>(audio_sock_);
        }

        sockaddr_in from{};
        int from_len = sizeof(from);
        int n = recvfrom(as, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                         reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n <= 0) {
            const int err = WSAGetLastError();
            if (is_fatal_recv_error(err)) break;
            continue;
        }

        const int64_t t2 = monotonic_us();
        PacketHeader hdr{};
        if (!parse_packet_header(buf, static_cast<size_t>(n), hdr)) continue;
        const uint8_t* payload = buf + sizeof(PacketHeader);

        if (static_cast<PacketType>(hdr.type) == PacketType::ClockPing && hdr.payload_size >= sizeof(ClockSyncPayload)) {
            ClockSyncPayload ping{};
            std::memcpy(&ping, payload, sizeof(ping));
            ping.host_t2_us = t2;
            ping.host_t3_us = monotonic_us();

            // Record client's audio socket address separately without overwriting its control port.
            const std::string ip = sockaddr_to_ip(from);
            const uint16_t from_port = ntohs(from.sin_port);
            {
                std::lock_guard<std::mutex> lk(clients_mtx_);
                size_t ip_count = 0;
                ClientEntry* single_match = nullptr;
                ClientEntry* port_match = nullptr;
                ClientEntry* unassigned_match = nullptr;
                for (auto& [sid, entry] : clients_) {
                    if (entry.info.ip_address != ip) continue;
                    ++ip_count;
                    single_match = &entry;
                    if (entry.has_audio_addr && entry.audio_port == from_port) {
                        port_match = &entry;
                    } else if (!entry.has_audio_addr && !unassigned_match) {
                        unassigned_match = &entry;
                    }
                }
                ClientEntry* target = port_match ? port_match : (ip_count == 1 ? single_match : unassigned_match);
                if (target) {
                    target->audio_port = from_port;
                    target->has_audio_addr = true;
                    target->info.last_seen_us = t2;
                    target->audio_addr_len = static_cast<uint64_t>(from_len);
                    std::memcpy(target->audio_addr_bytes, &from, static_cast<size_t>(from_len));
                }
            }

            auto pong = serialize_packet(PacketType::ClockPong, &ping, sizeof(ping));
            std::lock_guard<std::mutex> sk_lk(sock_mtx_);
            if (audio_sock_ != ~uintptr_t(0)) {
                sendto(static_cast<SOCKET>(audio_sock_), reinterpret_cast<const char*>(pong.data()),
                       static_cast<int>(pong.size()), 0, reinterpret_cast<const sockaddr*>(&from), from_len);
            }
        }
    }
}

void NetworkHost::beacon_loop() {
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
        auto ifaces = enumerate_ipv4_interfaces();
        {
            std::lock_guard<std::mutex> sk_lk(sock_mtx_);
            if (control_sock_ == ~uintptr_t(0)) break;
            SOCKET cs = static_cast<SOCKET>(control_sock_);
            sockaddr_in bcast_addr{};
            bcast_addr.sin_family = AF_INET;
            bcast_addr.sin_port = htons(control_port_);
            bcast_addr.sin_addr.s_addr = INADDR_BROADCAST;
            sendto(cs, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), 0,
                   reinterpret_cast<sockaddr*>(&bcast_addr), sizeof(bcast_addr));

            for (const auto& [ip, bcast_no] : ifaces) {
                if (bcast_no == INADDR_BROADCAST) continue;
                bcast_addr.sin_addr.s_addr = bcast_no;
                sendto(cs, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), 0,
                       reinterpret_cast<sockaddr*>(&bcast_addr), sizeof(bcast_addr));
            }
        }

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
    for (const auto& [ip, bcast_no] : enumerate_ipv4_interfaces()) {
        (void)bcast_no;
        if (std::find(ips.begin(), ips.end(), ip) == ips.end()) {
            ips.push_back(ip);
        }
    }
    if (ips.empty()) {
        char host[256]{};
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        if (gethostname(host, sizeof(host)) == 0 && getaddrinfo(host, nullptr, &hints, &res) == 0 && res) {
            for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
                auto* sin = reinterpret_cast<sockaddr_in*>(p->ai_addr);
                if (is_non_routable_or_link_local(ntohl(sin->sin_addr.s_addr))) continue;
                std::string ip = sockaddr_to_ip(*sin);
                if (!ip.empty() && std::find(ips.begin(), ips.end(), ip) == ips.end()) {
                    ips.push_back(ip);
                }
            }
            freeaddrinfo(res);
        }
    }
    if (ips.empty()) ips.push_back("127.0.0.1");
    return ips;
}

} // namespace syncsonic::win
