#include "swbfo/core/pvp.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>

#include "swbfo/core/items.h"

namespace swbfo::core {

namespace {

bool valid_side(int side) { return side >= 0 && side < pvp_side_count; }

}  // namespace

std::string_view pvp_side_key(int side) {
    return valid_side(side) ? playable_factions[size_t(side)] : std::string_view();
}

std::string_view pvp_side_name(int side) {
    static constexpr std::array<std::string_view, pvp_side_count> names{"the Rebellion", "the Empire", "the Republic",
                                                                        "the Separatists"};
    return valid_side(side) ? names[size_t(side)] : std::string_view("no side");
}

int pvp_side_of(std::string_view faction) {
    const std::string key = normalize_faction(faction);
    for (int i = 0; i < pvp_side_count; ++i) {
        if (playable_factions[size_t(i)] == key) return i;
    }
    return -1;
}

std::string encode_pvp_flag(const PvpFlag& flag) {
    if (!flag.flagged() || flag.kind == PvpFlagKind::none) return {};
    return std::format("{} {} {} {} {} {}", flag.side, int(flag.kind), flag.unflag_at, flag.next_side,
                       flag.battle_ends_at, flag.prior_side);
}

PvpFlag decode_pvp_flag(std::string_view text) {
    std::array<int64_t, 6> v{};
    size_t at = 0;
    for (int64_t& value : v) {
        while (at < text.size() && text[at] == ' ') ++at;
        const auto [end, ec] = std::from_chars(text.data() + at, text.data() + text.size(), value);
        if (ec != std::errc()) return {};
        at = size_t(end - text.data());
    }
    PvpFlag flag;
    flag.side = int(v[0]);
    flag.kind = v[1] == 1 ? PvpFlagKind::quartermaster : v[1] == 2 ? PvpFlagKind::battle : PvpFlagKind::none;
    flag.unflag_at = std::max<int64_t>(0, v[2]);
    flag.next_side = valid_side(int(v[3])) ? int(v[3]) : -1;
    flag.battle_ends_at = std::max<int64_t>(0, v[4]);
    flag.prior_side = valid_side(int(v[5])) ? int(v[5]) : -1;
    if (!flag.flagged() || flag.kind == PvpFlagKind::none) return {};
    if (flag.kind != PvpFlagKind::quartermaster) flag.unflag_at = 0, flag.next_side = -1;
    if (flag.kind != PvpFlagKind::battle) flag.battle_ends_at = 0, flag.prior_side = -1;
    return flag;
}

PvpChange pvp_request_flag(PvpFlag& flag, int side, int64_t now) {
    if (!valid_side(side)) return PvpChange::nothing;
    switch (flag.kind) {
    case PvpFlagKind::battle:
        if (flag.prior_side == side) return PvpChange::nothing;
        flag.prior_side = side;
        return PvpChange::later;
    case PvpFlagKind::quartermaster:
        if (flag.side == side) {
            if (flag.unflag_at == 0) return PvpChange::nothing;
            flag.unflag_at = 0;
            flag.next_side = -1;
            return PvpChange::unflag_stopped;
        }
        if (flag.unflag_at != 0 && flag.next_side == side) return PvpChange::nothing;
        if (flag.unflag_at == 0) flag.unflag_at = now + pvp_unflag_seconds;
        flag.next_side = side;
        return PvpChange::unflag_started;
    case PvpFlagKind::none:
        break;
    }
    flag = PvpFlag{};
    flag.side = side;
    flag.kind = PvpFlagKind::quartermaster;
    return PvpChange::flagged;
}

PvpChange pvp_request_unflag(PvpFlag& flag, int64_t now) {
    switch (flag.kind) {
    case PvpFlagKind::battle:
        if (flag.prior_side < 0) return PvpChange::nothing;
        flag.prior_side = -1;
        return PvpChange::later;
    case PvpFlagKind::quartermaster:
        if (flag.unflag_at != 0 && flag.next_side < 0) return PvpChange::nothing;
        if (flag.unflag_at == 0) flag.unflag_at = now + pvp_unflag_seconds;
        flag.next_side = -1;
        return PvpChange::unflag_started;
    case PvpFlagKind::none:
        break;
    }
    return PvpChange::nothing;
}

PvpChange pvp_battle_flag(PvpFlag& flag, int side) {
    if (!valid_side(side)) return PvpChange::nothing;
    if (flag.kind == PvpFlagKind::battle) {
        flag.battle_ends_at = 0;
        if (flag.side == side) return PvpChange::nothing;
        flag.side = side;
        return PvpChange::flagged;
    }
    // What to go back to: a quartermaster's flag (the side it's changing to,
    // if an unflag was under way; none if it was an unflag).
    int prior = -1;
    if (flag.kind == PvpFlagKind::quartermaster) prior = flag.unflag_at != 0 ? flag.next_side : flag.side;
    const bool same = flag.flagged() && flag.side == side;
    flag = PvpFlag{};
    flag.side = side;
    flag.kind = PvpFlagKind::battle;
    flag.prior_side = prior;
    return same ? PvpChange::nothing : PvpChange::flagged;
}

void pvp_battle_over(PvpFlag& flag, int64_t now) {
    if (flag.kind == PvpFlagKind::battle && flag.battle_ends_at == 0) {
        flag.battle_ends_at = now + pvp_battle_flag_seconds;
    }
}

PvpChange pvp_update(PvpFlag& flag, int64_t now) {
    if (flag.kind == PvpFlagKind::quartermaster && flag.unflag_at != 0 && now >= flag.unflag_at) {
        const int next = flag.next_side;
        flag = PvpFlag{};
        if (next < 0) return PvpChange::unflagged;
        flag.side = next;
        flag.kind = PvpFlagKind::quartermaster;
        return PvpChange::flagged;
    }
    if (flag.kind == PvpFlagKind::battle && flag.battle_ends_at != 0 && now >= flag.battle_ends_at) {
        const int prior = flag.prior_side;
        flag = PvpFlag{};
        if (prior < 0) return PvpChange::unflagged;
        flag.side = prior;
        flag.kind = PvpFlagKind::quartermaster;
        return PvpChange::returned;
    }
    return PvpChange::nothing;
}

}  // namespace swbfo::core
