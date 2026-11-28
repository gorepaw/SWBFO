#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <vector>

#include "swbfo/core/net/link.h"

namespace swbfo::core::net {

// Non-blocking IPv4 UDP socket. Binds to `port` on all interfaces (0 picks a
// free port). Throws std::runtime_error if the socket can't be opened.
//
// Every datagram it sends is a frame of at most max_frame bytes (docs/BACKEND.md):
//
//   u16 link_magic, u8 link_version, u64 cookie, u16 message, u8 part, u8 parts, payload
//
// so a message (a Welcome, a big snapshot) larger than one frame goes out in
// numbered parts that receive() puts back together, instead of as one large
// datagram that IP would fragment (some routers, NATs and mobile networks drop
// fragments). A message is delivered only when all its parts arrive.
//
// A server's socket (verify_peers) also stops it being used to flood someone
// with spoofed requests: a frame from an address that doesn't carry that
// address's cookie (a keyed hash of it, secret to this socket) is dropped and
// answered only with a challenge frame no larger than it, carrying the cookie.
// Clients keep the cookie each server gave them and put it on everything they
// send there; the game resends its hellos and inputs, so a dropped first
// message costs one round trip.
class UdpLink : public Link {
public:
    static constexpr uint16_t link_magic = 0x4B4C;  // "LK"
    static constexpr uint8_t link_version = 1;
    static constexpr size_t header_size = 16;
    static constexpr size_t max_frame = 1200;  // fits any IPv4 or IPv6 path with room for IP and UDP headers
    static constexpr size_t max_payload = max_frame - header_size;
    static constexpr size_t max_parts = 64;    // about 75 KB, more than any message

    explicit UdpLink(uint16_t port = 0, bool verify_peers = false);
    ~UdpLink() override;
    UdpLink(const UdpLink&) = delete;
    UdpLink& operator=(const UdpLink&) = delete;

    void send(const Endpoint& to, std::span<const uint8_t> data) override;
    std::optional<Datagram> receive() override;
    uint16_t port() const { return port_; }

    struct Stats {
        uint64_t frames_sent = 0;
        uint64_t frames_received = 0;
        uint64_t challenges_sent = 0;     // frames from addresses without their cookie
        uint64_t messages_split = 0;      // messages sent in more than one part
        uint64_t parts_expired = 0;       // partial messages given up on
        uint64_t malformed = 0;           // frames that aren't ours (or another version's)
    };
    const Stats& stats() const { return stats_; }

private:
    struct Partial {
        uint8_t parts = 0;
        uint8_t have = 0;
        uint64_t started_ms = 0;
        std::vector<std::vector<uint8_t>> payloads;
    };
    struct Peer {
        std::map<uint16_t, Partial> partial;  // by message number
        uint64_t last_ms = 0;
    };

    uint64_t cookie_for(const Endpoint& peer) const;
    void send_frame(const Endpoint& to, uint64_t cookie, uint16_t message, uint8_t part, uint8_t parts,
                    std::span<const uint8_t> payload);
    std::optional<Datagram> take_frame(const Endpoint& from, std::span<const uint8_t> frame, uint64_t now_ms);
    void forget_stale(uint64_t now_ms);

    uintptr_t socket_;
    uint16_t port_ = 0;
    bool verify_peers_ = false;
    std::array<uint8_t, 16> secret_{};      // keys the cookies (verify_peers)
    std::map<Endpoint, uint64_t> cookies_;  // the cookie each server gave us
    std::map<Endpoint, Peer> peers_;        // partial messages being put back together
    uint16_t next_message_ = 0;
    uint64_t last_sweep_ms_ = 0;
    Stats stats_;
};

// SipHash-2-4 of `data` under a 128-bit key: the cookies' keyed hash.
uint64_t siphash24(const std::array<uint8_t, 16>& key, std::span<const uint8_t> data);

} // namespace swbfo::core::net
