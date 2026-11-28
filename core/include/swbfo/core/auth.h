#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace swbfo::core {

// Join tokens (docs/BACKEND.md): the accounts API signs one for a signed-in
// player and a server; the launcher hands it to the game, the game sends it
// in its Hello, and the server checks it against the API's public key, with
// no call to the API. Base64url of, little-endian:
//
//   u8 version (1), u64 account, u64 expires (unix s), 16 B nonce, u8 role
//   (0 player, 1 admin), u8 + name, u8 + server id, 64 B Ed25519 signature
//
// (web/api/src/crypto.js makes them.)
struct JoinToken {
    uint64_t account = 0;
    uint64_t expires = 0;  // unix seconds
    std::array<uint8_t, 16> nonce{};
    bool admin = false;
    std::string name;      // the account's display name
    std::string server;    // the server it was made for
};

using PublicKey = std::array<uint8_t, 32>;

// The token's contents if it's well formed and signed by `key`; nullopt
// otherwise. Doesn't judge expiry or server: see JoinTokenCheck.
std::optional<JoinToken> read_join_token(std::string_view token, const PublicKey& key);

// "a1b2..." (64 hex digits) as a key; nullopt if it isn't one.
std::optional<PublicKey> parse_public_key(std::string_view hex);

// What a server asks of a token beyond its signature: made for this server,
// not expired, and not used before (each nonce once, until it would have
// expired anyway).
class JoinTokenCheck {
public:
    JoinTokenCheck(PublicKey key, std::string server_id) : key_(key), server_id_(std::move(server_id)) {}

    // The token, or why it's refused. `now` is unix seconds. With
    // `allow_expired` (a player the server is expecting from another planet,
    // whose token was checked fully when they first joined) its expiry and
    // its nonce aren't judged.
    struct Result {
        std::optional<JoinToken> token;
        std::string refusal;
    };
    Result check(std::string_view token, uint64_t now, bool allow_expired = false);

private:
    PublicKey key_;
    std::string server_id_;
    std::map<std::array<uint8_t, 16>, uint64_t> used_;  // nonce -> expiry
};

} // namespace swbfo::core
