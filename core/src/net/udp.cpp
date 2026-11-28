#include "swbfo/core/net/udp.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <random>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
using socklen_t = int;
using native_socket = SOCKET;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using native_socket = int;
#endif

namespace swbfo::core::net {

namespace {

#ifdef _WIN32
constexpr uintptr_t invalid_socket = INVALID_SOCKET;

// Winsock needs starting once per process.
void start_sockets() {
    static const bool started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    if (!started) {
        throw std::runtime_error("WSAStartup failed");
    }
}

void close_socket(uintptr_t s) {
    closesocket(SOCKET(s));
}

bool set_non_blocking(uintptr_t s) {
    u_long on = 1;
    return ioctlsocket(SOCKET(s), FIONBIO, &on) == 0;
}
#else
constexpr uintptr_t invalid_socket = uintptr_t(-1);

void start_sockets() {}

void close_socket(uintptr_t s) {
    close(int(s));
}

bool set_non_blocking(uintptr_t s) {
    return fcntl(int(s), F_SETFL, fcntl(int(s), F_GETFL, 0) | O_NONBLOCK) == 0;
}
#endif

// Frame kinds.
constexpr uint8_t kind_data = 0;
constexpr uint8_t kind_challenge = 1;

// A partial message is given up on after this long, and a peer with nothing
// pending is forgotten after peer_idle_ms.
constexpr uint64_t partial_timeout_ms = 2000;
constexpr uint64_t peer_idle_ms = 10000;
constexpr size_t max_partial_per_peer = 8;
constexpr size_t max_peers_reassembling = 4096;

uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

void put16(uint8_t* p, uint16_t v) {
    p[0] = uint8_t(v);
    p[1] = uint8_t(v >> 8);
}
void put64(uint8_t* p, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        p[i] = uint8_t(v >> (8 * i));
    }
}
uint16_t get16(const uint8_t* p) {
    return uint16_t(p[0] | (p[1] << 8));
}
uint64_t get64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) {
        v = (v << 8) | p[i];
    }
    return v;
}

uint64_t rotl(uint64_t x, int b) {
    return (x << b) | (x >> (64 - b));
}

} // namespace

uint64_t siphash24(const std::array<uint8_t, 16>& key, std::span<const uint8_t> data) {
    const uint64_t k0 = get64(key.data());
    const uint64_t k1 = get64(key.data() + 8);
    uint64_t v0 = 0x736f6d6570736575ULL ^ k0;
    uint64_t v1 = 0x646f72616e646f6dULL ^ k1;
    uint64_t v2 = 0x6c7967656e657261ULL ^ k0;
    uint64_t v3 = 0x7465646279746573ULL ^ k1;
    auto round = [&] {
        v0 += v1; v1 = rotl(v1, 13); v1 ^= v0; v0 = rotl(v0, 32);
        v2 += v3; v3 = rotl(v3, 16); v3 ^= v2;
        v0 += v3; v3 = rotl(v3, 21); v3 ^= v0;
        v2 += v1; v1 = rotl(v1, 17); v1 ^= v2; v2 = rotl(v2, 32);
    };
    const size_t n = data.size();
    const size_t whole = n - n % 8;
    for (size_t i = 0; i < whole; i += 8) {
        const uint64_t m = get64(data.data() + i);
        v3 ^= m;
        round();
        round();
        v0 ^= m;
    }
    uint64_t last = uint64_t(n & 0xFF) << 56;
    for (size_t i = 0; i < n % 8; ++i) {
        last |= uint64_t(data[whole + i]) << (8 * i);
    }
    v3 ^= last;
    round();
    round();
    v0 ^= last;
    v2 ^= 0xFF;
    round();
    round();
    round();
    round();
    return v0 ^ v1 ^ v2 ^ v3;
}

UdpLink::UdpLink(uint16_t port, bool verify_peers) : verify_peers_(verify_peers) {
    start_sockets();
    const auto s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    socket_ = uintptr_t(s);
    if (socket_ == invalid_socket) {
        throw std::runtime_error("cannot open a UDP socket");
    }
#ifdef _WIN32
    // Don't let an ICMP "port unreachable" from a vanished peer fail later reads.
    BOOL report = FALSE;
    DWORD returned = 0;
    WSAIoctl(SOCKET(socket_), _WSAIOW(IOC_VENDOR, 12), &report, sizeof(report), nullptr, 0, &returned, nullptr,
             nullptr);
#endif
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    socklen_t length = sizeof(address);
    if (bind(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || !set_non_blocking(socket_) ||
        getsockname(s, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        close_socket(socket_);
        throw std::runtime_error("cannot bind UDP port " + std::to_string(port));
    }
    port_ = ntohs(address.sin_port);
    if (verify_peers_) {
        std::random_device random;
        for (size_t i = 0; i < secret_.size(); i += 4) {
            const uint32_t r = random();
            std::memcpy(secret_.data() + i, &r, 4);
        }
    }
}

UdpLink::~UdpLink() {
    close_socket(socket_);
}

uint64_t UdpLink::cookie_for(const Endpoint& peer) const {
    std::array<uint8_t, 6> bytes{};
    std::memcpy(bytes.data(), &peer.address, 4);
    std::memcpy(bytes.data() + 4, &peer.port, 2);
    const uint64_t cookie = siphash24(secret_, bytes);
    return cookie == 0 ? 1 : cookie;  // 0 means "no cookie"
}

void UdpLink::send_frame(const Endpoint& to, uint64_t cookie, uint16_t message, uint8_t part, uint8_t parts,
                         std::span<const uint8_t> payload) {
    std::array<uint8_t, max_frame> frame;
    put16(frame.data(), link_magic);
    frame[2] = link_version;
    frame[3] = payload.empty() && parts == 0 ? kind_challenge : kind_data;
    put64(frame.data() + 4, cookie);
    put16(frame.data() + 12, message);
    frame[14] = part;
    frame[15] = parts;
    std::copy(payload.begin(), payload.end(), frame.begin() + header_size);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(to.address);
    address.sin_port = htons(to.port);
    // Unreliable by contract: a failed send is a lost datagram.
    sendto(native_socket(socket_), reinterpret_cast<const char*>(frame.data()), int(header_size + payload.size()), 0,
           reinterpret_cast<sockaddr*>(&address), sizeof(address));
    ++stats_.frames_sent;
}

void UdpLink::send(const Endpoint& to, std::span<const uint8_t> data) {
    const size_t parts = std::max<size_t>(1, (data.size() + max_payload - 1) / max_payload);
    if (parts > max_parts) {
        return;  // larger than any message the game makes: lost, like a datagram too large for UDP
    }
    const auto known = cookies_.find(to);
    const uint64_t cookie = known == cookies_.end() ? 0 : known->second;
    const uint16_t message = next_message_++;
    if (parts > 1) {
        ++stats_.messages_split;
    }
    for (size_t i = 0; i < parts; ++i) {
        const size_t begin = i * max_payload;
        const size_t end = std::min(data.size(), begin + max_payload);
        send_frame(to, cookie, message, uint8_t(i), uint8_t(parts), data.subspan(begin, end - begin));
    }
}

std::optional<Datagram> UdpLink::take_frame(const Endpoint& from, std::span<const uint8_t> frame, uint64_t now) {
    if (frame.size() < header_size || get16(frame.data()) != link_magic || frame[2] != link_version) {
        ++stats_.malformed;
        return std::nullopt;
    }
    ++stats_.frames_received;
    const uint8_t kind = frame[3];
    const uint64_t cookie = get64(frame.data() + 4);
    if (kind == kind_challenge) {
        // A server's cookie for us: carried on everything we send it from now on.
        if (cookie != 0) {
            cookies_[from] = cookie;
        }
        return std::nullopt;
    }
    if (kind != kind_data) {
        ++stats_.malformed;
        return std::nullopt;
    }
    if (verify_peers_) {
        const uint64_t expected = cookie_for(from);
        if (cookie != expected) {
            // Answer with the cookie, in a frame no larger than the one received.
            send_frame(from, expected, 0, 0, 0, {});
            ++stats_.challenges_sent;
            return std::nullopt;
        }
    }
    const uint16_t message = get16(frame.data() + 12);
    const uint8_t part = frame[14];
    const uint8_t parts = frame[15];
    const auto payload = frame.subspan(header_size);
    if (parts == 0 || part >= parts || parts > max_parts) {
        ++stats_.malformed;
        return std::nullopt;
    }
    if (parts == 1) {
        return Datagram{from, {payload.begin(), payload.end()}};
    }
    if (peers_.size() >= max_peers_reassembling && !peers_.contains(from)) {
        return std::nullopt;  // too many half-sent messages about: drop rather than grow
    }
    Peer& peer = peers_[from];
    peer.last_ms = now;
    auto it = peer.partial.find(message);
    if (it == peer.partial.end()) {
        if (peer.partial.size() >= max_partial_per_peer) {
            // The oldest half-received message is stale by now.
            auto oldest = std::min_element(peer.partial.begin(), peer.partial.end(), [](const auto& a, const auto& b) {
                return a.second.started_ms < b.second.started_ms;
            });
            peer.partial.erase(oldest);
            ++stats_.parts_expired;
        }
        Partial fresh;
        fresh.parts = parts;
        fresh.started_ms = now;
        fresh.payloads.resize(parts);
        it = peer.partial.emplace(message, std::move(fresh)).first;
    }
    Partial& partial = it->second;
    if (partial.parts != parts || !partial.payloads[part].empty()) {
        return std::nullopt;  // a duplicate, or a reused number from long ago
    }
    partial.payloads[part].assign(payload.begin(), payload.end());
    if (partial.payloads[part].empty()) {
        partial.payloads[part].push_back(0);  // can't happen for a sent part (only the last can be short, never empty)
    }
    if (++partial.have < partial.parts) {
        return std::nullopt;
    }
    Datagram whole{from, {}};
    for (const auto& piece : partial.payloads) {
        whole.data.insert(whole.data.end(), piece.begin(), piece.end());
    }
    peer.partial.erase(it);
    if (peer.partial.empty()) {
        peers_.erase(from);
    }
    return whole;
}

void UdpLink::forget_stale(uint64_t now) {
    for (auto peer = peers_.begin(); peer != peers_.end();) {
        auto& partial = peer->second.partial;
        for (auto it = partial.begin(); it != partial.end();) {
            if (now - it->second.started_ms > partial_timeout_ms) {
                it = partial.erase(it);
                ++stats_.parts_expired;
            } else {
                ++it;
            }
        }
        if (partial.empty() || now - peer->second.last_ms > peer_idle_ms) {
            peer = peers_.erase(peer);
        } else {
            ++peer;
        }
    }
}

std::optional<Datagram> UdpLink::receive() {
    std::array<uint8_t, 65536> buffer;  // the largest UDP payload
    const uint64_t now = now_ms();
    if (now - last_sweep_ms_ > 500) {
        forget_stale(now);
        last_sweep_ms_ = now;
    }
    for (;;) {
        sockaddr_in address{};
        socklen_t length = sizeof(address);
        const auto received = recvfrom(native_socket(socket_), reinterpret_cast<char*>(buffer.data()),
                                       int(buffer.size()), 0, reinterpret_cast<sockaddr*>(&address), &length);
        if (received >= 0) {
            const Endpoint from{ntohl(address.sin_addr.s_addr), ntohs(address.sin_port)};
            if (auto message = take_frame(from, {buffer.data(), size_t(received)}, now)) {
                return message;
            }
            continue;  // a part, a challenge or junk: read on
        }
#ifdef _WIN32
        // An oversized datagram is dropped; keep reading.
        if (WSAGetLastError() == WSAEMSGSIZE) {
            continue;
        }
#endif
        return std::nullopt;  // nothing waiting (or an error: treated as no data)
    }
}

} // namespace swbfo::core::net
