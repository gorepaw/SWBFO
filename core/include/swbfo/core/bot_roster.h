#pragma once

#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swbfo/core/items.h"
#include "swbfo/core/species.h"

namespace swbfo::core {

// --- The roster: game/items/bot_roster.ini ---
//
// Every playable side's named loadouts and its bots. A named loadout ([kit])
// is a set of gear: weapons, shield and armor (every piece at its grade) and,
// optionally, a look: a bodysuit over everything, or items shown in place of
// what's worn. A bot is written out: its name, its body (species, gender,
// height, shape, colors, hair: a player's choices in the character creator),
// and its five loadouts. A bot's loadout named as one of its side's named
// loadouts takes that one's gear, but for what it writes itself, slot by
// slot: an item of its own (or none), or a grade alone (the named loadout's
// item at another grade). A loadout whose name is none of them has only
// what it writes. A side's pool is its bots: a battle drafts its bots from
// it at random. The file is built into the game (core/CMakeLists.txt embeds
// it: stock_roster_def()), and edited with the Roster Editor (tools/roster).

// An item and the grade it's at (Standard where none is written).
struct BotItem {
    std::string id;
    ItemGrade grade = ItemGrade::standard;

    friend bool operator==(const BotItem&, const BotItem&) = default;
};

// One of a bot's loadouts. A bot fires its primary at whatever range it sees
// someone and throws its secondary, so no primary to charge (mortars,
// bowcasters, arc casters: held down, they never fire) or that reaches only
// so far (a flamer), and only a grenade or mine as the secondary. A melee
// loadout carries a two-handed blade and a pistol: the pistol at range, the
// blade once a foe is near (Bot's blade_main).
inline constexpr int default_loadout_weight = 10;  // a [loadout] without a Weight
inline constexpr int max_loadout_weight = 1000;

// The slots a loadout fills, as the file names them (each a key: Primary,
// Sidearm, Secondary, Shield, Helmet ... Back).
inline constexpr std::array<std::string_view, 3> bot_weapon_slots{"primary", "sidearm", "secondary"};

// A loadout as it's built: a [kit] (a named loadout), or a bot's [loadout]
// with its named loadout's gear in it.
struct BotLoadoutPlan {
    std::string name;
    // How often it's the one a life takes, against its bot's other loadouts'
    // (0..1000; a share of their sum: Bot::choose_loadout,
    // spawn_loadout_weights). 0: never. (A bot's loadout's own: a named
    // loadout has none.)
    int weight = default_loadout_weight;
    std::array<BotItem, 3> weapons;  // primary, sidearm, secondary (an empty id: none)
    BotItem shield;                  // its deflector shield (an empty id: none)
    // What it wears, a piece on each worn slot (worn_slots' order; an empty
    // id: none): what it's worth.
    std::array<BotItem, worn_slots.size()> armor;
    // Its look. A bodysuit (an item id; empty: none) shows in place of
    // everything; without one, its body shows in what it wears, each of
    // `looks` (an item a worn slot, worn_slots' order; empty: as worn) in
    // place of what's worn there.
    std::string suit;
    std::array<std::string, worn_slots.size()> looks;

    friend bool operator==(const BotLoadoutPlan&, const BotLoadoutPlan&) = default;
};

// A bot's body: the character creator's choices, as percents (0..100) for
// the sliders and indices for colors and styles (core keeps them as written;
// the client draws them: game/rendering/player_appearance.gd).
struct BotBody {
    int height = 50;
    std::vector<std::pair<std::string, int>> shape;   // slider name, 0..100
    std::vector<std::pair<std::string, int>> colors;  // variable (index_color_skin ...), its index
    std::string hair;                                 // a hair style's id; empty: none

    friend bool operator==(const BotBody&, const BotBody&) = default;
};

struct RosterBot {
    std::string name;
    Species species = Species::human;
    Gender gender = Gender::male;
    BotBody body;
    // Its gear's Mk (items.h, Mk tiers: 0..max_mark): every item of its
    // loadouts that takes a Mk (item_takes_marks: weapons, armor, shields).
    int mark = 0;
    bool every_battle = false;  // drafted first, into every battle its side fights
    std::vector<BotLoadoutPlan> loadouts;  // max_character_loadouts (5)
};

struct RosterSide {
    std::string faction;   // normalized: rebellion | empire | republic | separatists
    std::string fallback;  // what a bot wears with no catalog: a model path (its side's soldier)
    // Its named loadouts ([kit]s): its bots' loadouts of their names take
    // their gear (each bot's `loadouts` already has it in).
    std::vector<BotLoadoutPlan> kits;
    std::vector<RosterBot> bots;

    // Its named loadout called `name` (the first, if two are), or nullptr.
    const BotLoadoutPlan* kit(std::string_view name) const;
};

struct RosterDef {
    std::vector<RosterSide> sides;

    const RosterSide* side(std::string_view faction) const;
};

// Reads a roster file's text, each bot's loadouts with their named
// loadouts' gear in. Throws std::runtime_error (naming `where` and the
// section) on what it can't read: a bot or named loadout outside a [side], a
// loadout outside a [bot], a grade or number that isn't one, a key it hasn't
// got.
RosterDef parse_bot_roster(std::string_view text, std::string_view where = "bot_roster.ini");

// What's wrong with a roster, in words, for the editor and the tests: a side
// missing, two bots with one name, two named loadouts with one, a bot
// without five loadouts, a slider out of 0..100, a Mk out of 0..10, a grade
// with no item to be at; with a catalog, items it hasn't got, or of the wrong
// kind, slot or side, and what a bot can't use (see BotLoadoutPlan). A named
// loadout's problem is said once, as its own ("the Rifleman loadout
// (rebellion): ..."), not again for each bot's loadout that has it.
std::vector<std::string> check_bot_roster(const RosterDef& def, const ItemCatalog* catalog);

// Whether a bot uses `def` in its secondary (Tactical) slot: a grenade, a
// mine or trap, a tactical shot, a fusion cutter (Bot::choose_mend), a
// jetpack. Other gadgets it would carry and never use.
bool bot_uses_secondary(const ItemDef& def);

// The roster built into the game: game/items/bot_roster.ini as it was built.
const RosterDef& stock_roster_def();
std::string_view stock_roster_text();

// --- Built bots ---

struct BotProfileEntry {
    std::string name;
    std::string faction;  // normalized: rebellion | empire | republic | separatists
    Species species = Species::human;
    Gender gender = Gender::male;
    std::string appearance;  // its body as the client reads it (a player's appearance JSON)
    // Its loadouts as item ids (built when a battle takes it: a built
    // Loadout is some 10 KB, and a roster is a thousand bots).
    std::vector<BotLoadoutPlan> plans;
    std::string fallback;      // "override:<its side's soldier's gltf>"
    int mark = 0;              // its gear's Mk (RosterBot::mark)
    bool every_match = false;  // drafted into every battle its side fights
};

// A bot's loadouts, built: what a battle server gives it.
struct BotLoadouts {
    std::vector<Loadout> loadouts;
    std::vector<std::string> worn;  // per loadout: its worn models (resolve_worn_models)
};

// A body as the client reads it: {"height":0.52,"sliders":{...},"colors":{...},"hair":"..."}.
std::string bot_appearance_json(const BotBody& body);

// The bots a roster makes, side by side, each as it's written.
std::vector<BotProfileEntry> build_bot_roster(const RosterDef& def);

// build_bot_roster of the roster built into the game.
std::vector<BotProfileEntry> build_stock_bot_roster();

// Its loadouts from its plans (the same every time); with no catalog, named
// and empty, in its side's soldier's look.
BotLoadouts build_bot_loadouts(const BotProfileEntry& bot, const ItemCatalog* catalog);
// Its loadouts' weights, in order (ClientConfig::loadout_weights).
std::vector<double> bot_loadout_weights(const BotProfileEntry& bot);

// Filters `roster` down to characters matching normalized `faction`.
std::vector<const BotProfileEntry*> roster_for_faction(const std::vector<BotProfileEntry>& roster,
                                                       std::string_view faction);

// The order a battle drafts a side's pool in: its every-battle bots first,
// then everyone else, each part shuffled, so each member is drawn at random.
// (Its own Fisher-Yates over `random`: the same on every platform.)
std::vector<const BotProfileEntry*> draft_order(const std::vector<const BotProfileEntry*>& pool,
                                                std::mt19937_64& random);

} // namespace swbfo::core
