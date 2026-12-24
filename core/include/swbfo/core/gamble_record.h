#pragma once
// A character's lifetime record at one of the gambling games (bug reports
// 196 and 236): the Lugjacks (slots.h) and the Jubilee Wheels (roulette.h).
// The server keeps it as an extra, "slots_lifetime" or "roulette_lifetime",
// written after every play, and the website's leaderboards read it from
// there (server/public_export.cpp).
//
// The extra's text is "plays staked paid high low": the number of plays,
// the credits bet and paid back over them, and the highest and lowest the
// running net (paid - staked, after each play) has ever been. The net
// starts at 0, so high is never below 0 and low never above it. Records
// written before bug report 236 have only the first three: their high and
// low start from the net then (and 0), since the history behind it was
// never kept.

#include <algorithm>
#include <cstdint>
#include <format>
#include <sstream>
#include <string>
#include <string_view>

namespace swbfo::core {

struct GambleRecord {
    int64_t plays = 0;
    int64_t staked = 0;
    int64_t paid = 0;
    int64_t net_high = 0;  // the running net's peak (>= 0)
    int64_t net_low = 0;   // and its trough (<= 0)

    int64_t net() const { return paid - staked; }

    // One play: `stake` bet, `payout` paid back (0: lost).
    void add(int64_t stake, int64_t payout) {
        ++plays;
        staked += stake;
        paid += payout;
        net_high = std::max(net_high, net());
        net_low = std::min(net_low, net());
    }

    friend bool operator==(const GambleRecord&, const GambleRecord&) = default;
};

// The extra's text read back. Empty or unreadable: none yet.
inline GambleRecord parse_gamble_record(std::string_view text) {
    std::istringstream fields{std::string(text)};
    GambleRecord r;
    if (!(fields >> r.plays >> r.staked >> r.paid) || r.plays < 0 || r.staked < 0 || r.paid < 0) return {};
    int64_t high = 0, low = 0;
    if (!(fields >> high >> low)) high = low = 0;  // (an older record: from its net, below)
    r.net_high = std::max({high, r.net(), int64_t(0)});
    r.net_low = std::min({low, r.net(), int64_t(0)});
    return r;
}

inline std::string gamble_record_text(const GambleRecord& r) {
    return std::format("{} {} {} {} {}", r.plays, r.staked, r.paid, r.net_high, r.net_low);
}

} // namespace swbfo::core
