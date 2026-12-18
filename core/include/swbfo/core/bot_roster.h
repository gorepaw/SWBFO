#pragma once

#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/items.h"
#include "swbfo/core/species.h"

namespace swbfo::core {

// --- The roster's definition: game/items/bot_roster.ini ---
//
// Every playable side's stock bots, as data: the kits they carry, the looks
// they wear, how they're named, and the hand-made bots always in a side's
// pool. The file is built into the game (core/CMakeLists.txt embeds it:
// stock_roster_def()), and edited with the Roster Editor (tools/roster).

// What a kit is for: the armor and shield its side gives that role.
enum class BotRole : uint8_t { soldier, heavy, sniper, engineer, officer, special };
inline constexpr size_t bot_role_count = 6;
std::string_view bot_role_id(BotRole role);

// A kit: Battlefront II's weapons for one of its classes, as a bot can use
// them. A bot fires its primary at whatever range it sees someone and throws
// its secondary, so no weapon to charge (mortars, bowcasters, arc casters:
// held down, they never fire), no flamer or melee weapon as a secondary (in
// reach only), and no gadget in the secondary (only grenades and mines get
// used). A melee kit carries a two-handed blade and a pistol: the pistol at
// range, the blade once a foe is near (Bot's blade_main).
struct RosterKit {
    std::string name;
    std::array<std::string, 3> weapons;  // primary, sidearm, secondary
    BotRole role = BotRole::soldier;
    int weight = 1;                 // how often a bot carries it
    std::vector<std::string> only;  // the looks it's limited to (their own weapons); empty: any of its side's
    std::string shield;             // its own deflector shield; empty: its role's
};

// A look: one of its side's Battlefront II bodysuits (no heroes), how common
// among its generated bots, the kit it carries first (which a bot spawns with
// half the time and more) and its name style.
struct RosterLook {
    std::string suit;
    int weight = 1;
    std::string signature;  // a kit's name
    std::string names;      // a name style's id
    Species species = Species::human;
    // A special unit (a droideka, a Wookiee): it carries only the kits made
    // for it (a droideka never carries a B1's rifle), five or more, so its
    // five loadouts are all its own and all different, as everyone's are.
    bool special = false;
};

// One of a hand-made bot's loadouts: one of its side's kits, or its own.
struct RosterHandLoadout {
    std::string kit;  // a kit's name; empty: the fields below
    std::string name;
    std::array<std::string, 3> weapons;
    BotRole role = BotRole::soldier;
    std::string shield;  // empty: its role's
    std::string armor;   // an armor set's id; empty: its role's
};

// A hand-made bot: always in its side's pool, as it is written.
struct RosterHandBot {
    std::string name;
    std::string look;  // a bodysuit's item id
    Species species = Species::human;
    Gender gender = Gender::male;
    double height = 0.5, muscle = 0.5;  // the body sliders (0..1)
    double gear_tier = 0.6;             // its gear's grade (0..1)
    bool every_match = false;           // in every battle its side fights
    std::vector<RosterHandLoadout> loadouts;  // five, all different
};

struct RosterSide {
    std::string faction;       // normalized: rebellion | empire | republic | separatists
    int bots = 250;            // generated (its hand-made bots besides)
    std::string fallback;      // its look with no catalog (or the suit missing from it): a model path
    std::array<std::string, bot_role_count> armor;   // each role's armor set
    std::array<std::string, bot_role_count> shield;  // each role's deflector shield
    std::vector<RosterKit> kits;
    std::vector<RosterLook> looks;
    std::vector<RosterHandBot> hand;
};

// A name style: one of its patterns, drawn by share.
struct RosterNameStyle {
    std::string id;
    struct Pattern {
        double share = -1;  // 0..1; < 0: an even part of what the others leave
        std::string text;
    };
    std::vector<Pattern> patterns;
};

struct RosterRules {
    double gear_tier_min = 0.38, gear_tier_max = 0.86;  // a generated bot's grade, between
    double gear_spread = 0.14;                          // each piece this far either side of it, in all
    double height_min = 0.35, height_max = 0.75;
    double muscle_min = 0.35, muscle_max = 0.80;
    double own_kit_weight = 3;  // a look's own kits are this much likelier
};

struct RosterArmorSet {
    std::string id;
    std::vector<std::string> pieces;
};

struct RosterWordList {
    std::string id;
    std::vector<std::string> words;
};

struct RosterDef {
    RosterRules rules;
    std::vector<RosterArmorSet> armor;
    std::vector<RosterWordList> lists;
    std::vector<RosterNameStyle> names;
    std::vector<RosterSide> sides;

    const RosterArmorSet* armor_set(std::string_view id) const;
    const RosterWordList* list(std::string_view id) const;
    const RosterNameStyle* name_style(std::string_view id) const;
    const RosterSide* side(std::string_view faction) const;
};

// Reads a roster file's text. Throws std::runtime_error (naming `where` and
// the line's section) on what it can't read: an unknown role, a kit or look
// outside a [side], a number that isn't one.
RosterDef parse_bot_roster(std::string_view text, std::string_view where = "bot_roster.ini");

// What's wrong with a roster, in words, for the editor and the tests: names
// that point at nothing (a look's signature kit, name style, armor set), a
// side with no looks, a weight under 1, a look fewer than five kits fit (a
// bot's five loadouts are all different), a hand-made bot without five
// different loadouts; with a catalog,
// item ids it hasn't got or that are the wrong kind or side.
std::vector<std::string> check_bot_roster(const RosterDef& def, const ItemCatalog* catalog);

// The roster built into the game: game/items/bot_roster.ini as it was built.
const RosterDef& stock_roster_def();
std::string_view stock_roster_text();

// --- Built bots ---

// One of a stock bot's loadouts, as item ids (built when a battle takes it:
// a built Loadout is some 10 KB, and a roster is a thousand bots).
struct BotLoadoutPlan {
    std::string name;                    // its kit's
    std::array<std::string, 3> weapons;  // primary, sidearm, secondary
    std::string shield;
    std::vector<std::string> armor;      // worn under its look: what it's worth, not how it looks
};

struct BotProfileEntry {
    std::string name;
    std::string faction;  // normalized: rebellion | empire | republic | separatists
    Species species = Species::human;
    Gender gender = Gender::male;
    std::string appearance;
    // Its look: one Battlefront II bodysuit (an item id), the cosmetic
    // override of every one of its loadouts, so it looks the same whichever
    // it spawns with.
    std::string look;
    std::vector<BotLoadoutPlan> plans;  // max_character_loadouts (5)
    // Its gear's quality: the grade its items center on (0..1), and the seed
    // that puts each a little either side.
    double gear_tier = 0.5;
    uint64_t gear_seed = 0;
    double gear_spread = 0.14;
    std::string fallback;      // "override:<its side's soldier's gltf>"
    bool hand_made = false;    // written in the roster file as it is
    bool every_match = false;  // drafted into every battle its side fights
};

// A stock bot's loadouts, built: what a battle server gives it.
struct BotLoadouts {
    std::vector<Loadout> loadouts;
    std::vector<std::string> worn;  // per loadout: "override:<its bodysuit's gltf>"
};

// The bots a roster makes, side by side: each side's generated bots (in its
// looks by their weights, each with five kits drawn for it, named in its
// look's style), then its hand-made ones. The same seed, the same bots.
std::vector<BotProfileEntry> build_bot_roster(const RosterDef& def, uint32_t seed = 1);

// build_bot_roster of the roster built into the game.
std::vector<BotProfileEntry> build_stock_bot_roster(uint32_t seed = 1);

// Its loadouts from its plans (the same every time); with no catalog,
// named and empty, in its side's soldier's look.
BotLoadouts build_bot_loadouts(const BotProfileEntry& bot, const ItemCatalog* catalog);

// Filters `roster` down to characters matching normalized `faction`.
std::vector<const BotProfileEntry*> roster_for_faction(const std::vector<BotProfileEntry>& roster,
                                                       std::string_view faction);

// The order a battle drafts a side's pool in: its every-match bots first,
// then everyone else, each part shuffled, so each member is drawn at random.
// (Its own Fisher-Yates over `random`: the same on every platform.)
std::vector<const BotProfileEntry*> draft_order(const std::vector<const BotProfileEntry*>& pool,
                                                std::mt19937_64& random);

} // namespace swbfo::core
