#pragma once

#include <string>
#include <vector>

namespace swbfo::core {

class ProfessionBook;

// How experience works, in players' words, written from the rules' own
// numbers (docs/XP_BALANCE.md, Part 9 step 11): what /help xp says, and the
// rules on the wiki's "How experience works" page (swbfo_wiki_export), so
// neither goes stale when a number changes.
struct XpHelpLine {
    std::string topic;  // levels, unit, gap, armor, use, samples, dye, slice, trade, missions
    std::string text;
};
// Without a book, no line on the curve.
std::vector<XpHelpLine> experience_help(const ProfessionBook* book);

// The level-gap rule's shape, read from level_gap_share: content up to
// `full_until` levels below a profession pays in full, then `step` less a
// level, down to `floor` from `floor_from` levels below.
struct LevelGapShape {
    int full_until = 0;
    double step = 0;
    double floor = 0;
    int floor_from = 0;
};
LevelGapShape level_gap_shape();
// What a repeat pays of the full amount (xp_floor's share).
double repeat_share();

// How combat level works (docs/OPEN_WORLD_SCALING.md), the same way: what
// /help combat says and the wiki's page shows, from level_damage_factor's and
// combat_level_bonus's own numbers. Topics: level, gap, npc, guns, where.
std::vector<XpHelpLine> combat_level_help();
// The levels combat_level_help's npc line quotes (and the wiki tabulates).
inline constexpr int combat_level_help_levels[] = {10, 20, 30, 40, 50, 60, 70, 80, 90, 100};

}  // namespace swbfo::core
