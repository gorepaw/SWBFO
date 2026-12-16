#pragma once

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "bf2/hud.h"
#include "bf2/ucfb.h"

namespace swbfo::bf2 {

// Battlefront II's melee combos ("comb" chunks in the side files, munged from
// its .combo files): the state machine its saber heroes fight by. A combo is
// a config tree in the same encoding as HUD layouts and world effects
// (read_config_tree): State("IDLE") { Transition("ATTACK1") { If() {
// Button("Fire", "Press"); } } }, State("ATTACK1") { Animation("stand_attack1a")
// { BlendInTime(0.1); } Attack() { DamageTime(2, 7, "Frames"); Damage(400);
// ... } }. Clip names in it are the bank's without its prefix and suffix
// (stand_attack1a is human_sabre_stand_attack1a_full).
//
// Keyword names were recovered by hashing candidates (combo_keyword); a few
// remain unknown and are kept as their hash: 27d0b9e7 (a top-level clip and
// weapon-state pair, "stand_useforce", "FIRE"), 66a4c1b6, f081f01b, 8f04cb51.
// AnimatedMove's own values are hashes, not numbers (its children carry the
// velocities).

// A side file's combo, named by the saber whose ComboAnimationBank (bank,
// weapon set, combo: "human_sabre melee imp_hero_darthvader") names it.
struct SideCombo {
    std::string name;    // "imp_hero_darthvader"
    std::string bank;    // "human_sabre"
    std::string weapon;  // the first saber class naming it, "imp_weap_lightsaber"
    std::vector<HudNode> tree;
};

// A combo keyword's name, or empty if it isn't known.
std::string_view combo_keyword(uint32_t hash);

// Reads a comb chunk's records, with combo keywords named.
std::vector<HudNode> read_combo(const UcfbNode& comb);

// The tree written back in .combo syntax, one record a line, children in
// braces; numbers as %g, AnimatedMove's hashes and unknown keywords as hex.
std::string combo_text(const std::vector<HudNode>& tree);

// Every combo in a side file, each once. A comb chunk sits in the same
// sub-level (lvl_) as the saber that names it; a sub-level whose combos and
// named combos don't pair one to one is skipped (its combos are elsewhere
// too: every hero's saber shares a sub-level with its combo).
std::vector<SideCombo> read_side_combos(const UcfbNode& root);

// The clip names a combo plays (Animation, DeflectAnimation, ThrowAnimation,
// BlendTimeTo, SyncType, 27d0b9e7): "stand_attack1a", ...
std::set<std::string> combo_clips(const std::vector<HudNode>& tree);

// Full names a saber bank's clips may have, for matching its name hashes:
// <bank prefix>_<clip><suffix>, the clip from `clips` (a combo's) or the
// soldier postures and moves, the suffix _full, _upper, _lower or none. The
// prefix is the bank's for human_sabre and human_doublesabre, and a hero
// bank's own name with _sabre (vader_sabre_stand_attack1a_full).
std::vector<std::string> saber_clip_candidates(std::string_view bank, const std::set<std::string>& clips);

} // namespace swbfo::bf2
