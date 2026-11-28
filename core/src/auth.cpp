#include "swbfo/core/auth.h"

#include <monocypher-ed25519.h>

#include <vector>

namespace swbfo::core {

namespace {

constexpr size_t signature_size = 64;

std::optional<std::vector<uint8_t>> from_base64url(std::string_view text) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-') return 62;
        if (c == '_') return 63;
        return -1;
    };
    std::vector<uint8_t> out;
    uint32_t bits = 0;
    int count = 0;
    for (const char c : text) {
        const int v = value(c);
        if (v < 0) {
            return std::nullopt;
        }
        bits = (bits << 6) | uint32_t(v);
        count += 6;
        if (count >= 8) {
            count -= 8;
            out.push_back(uint8_t(bits >> count));
        }
    }
    return out;
}

uint64_t le64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) {
        v = (v << 8) | p[i];
    }
    return v;
}

} // namespace

std::optional<JoinToken> read_join_token(std::string_view text, const PublicKey& key) {
    if (text.size() > 1024) {
        return std::nullopt;
    }
    const auto bytes = from_base64url(text);
    // version + account + expires + nonce + role + two length bytes + signature
    if (!bytes || bytes->size() < 1 + 8 + 8 + 16 + 1 + 1 + 1 + signature_size) {
        return std::nullopt;
    }
    const size_t body = bytes->size() - signature_size;
    const uint8_t* b = bytes->data();
    if (crypto_ed25519_check(b + body, key.data(), b, body) != 0 || b[0] != 1) {
        return std::nullopt;
    }
    JoinToken token;
    token.account = le64(b + 1);
    token.expires = le64(b + 9);
    std::copy(b + 17, b + 33, token.nonce.begin());
    token.admin = b[33] == 1;
    size_t at = 34;
    auto field = [&](std::string& out) {
        if (at >= body || at + 1 + b[at] > body) {
            return false;
        }
        out.assign(reinterpret_cast<const char*>(b + at + 1), b[at]);
        at += 1 + b[at];
        return true;
    };
    if (!field(token.name) || !field(token.server) || at != body) {
        return std::nullopt;
    }
    return token;
}

std::optional<PublicKey> parse_public_key(std::string_view hex) {
    if (hex.size() != 64) {
        return std::nullopt;
    }
    PublicKey key{};
    for (size_t i = 0; i < 32; ++i) {
        unsigned v = 0;
        for (size_t j = 0; j < 2; ++j) {
            const char c = hex[2 * i + j];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else return std::nullopt;
        }
        key[i] = uint8_t(v);
    }
    return key;
}

JoinTokenCheck::Result JoinTokenCheck::check(std::string_view text, uint64_t now, bool allow_expired) {
    // Forget nonces whose tokens have expired: they can't be replayed anyway.
    std::erase_if(used_, [&](const auto& entry) { return entry.second < now; });
    auto token = read_join_token(text, key_);
    if (!token) {
        return {std::nullopt, text.empty() ? "sign in with the launcher to play here" : "that sign-in isn't valid"};
    }
    if (token->server != server_id_) {
        return {std::nullopt, "that sign-in is for another server"};
    }
    if (!allow_expired) {
        if (token->expires < now) {
            return {std::nullopt, "that sign-in has expired: join again from the launcher"};
        }
        if (!used_.emplace(token->nonce, token->expires).second) {
            return {std::nullopt, "that sign-in was already used"};
        }
    }
    return {std::move(token), ""};
}

} // namespace swbfo::core
