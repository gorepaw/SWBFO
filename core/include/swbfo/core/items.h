#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/loadout.h"
#include "swbfo/core/species.h"

namespace swbfo::core {

// A bodysuit is the one look-only item (docs/ARMOR.md): a whole-body model
// (a Battlefront II clone or droid), worn only in the cosmetic override.
enum class ItemKind : uint8_t {
    weapon, armor, deflector_shield, clothing, junk, supply, quest, enhancement, vehicle, ammo, bodysuit,
    sabacc_card,  // a side-deck card for the casinos' Sabacc tables (sabacc.h): its Card says which
    jewelry,      // a necklace, bracelet or ring (Slot = neck, wrist or ring): its Modifier lines, in the gear only
    instrument,   // a Musician's (the gear's Instrument slot): played when they perform (ItemDef's instrument keys)
    deed,         // a player structure's deed (docs/HOUSING.md): used, it's placed (its Deed: a StructureType id)
    decor,        // furniture placed in a house (docs/HOUSING.md, Part 2): its Template's look, or a
                  // storage container (Container) or private crafting station (Station)
    ship_chassis,  // a starship's frame (docs/SHIPS.md): its Vehicle class, Faction and Role
    ship_part,     // a Shipwright's ship part (docs/SHIPS.md): its Slot (ship_part_slots) and ShipMods
    sabacc_emblem  // fitted to a Sabacc card's emblem slot (docs/SABACC.md, Emblems): its Reputation
};

// Item grades (docs/DESIGN.md, Grades): an owned weapon's, armor piece's or
// Deflector Shield's (item_takes_grade), rolled when it's crafted or dropped.
// Its stats move by grade_stat_mult within its Mk. Each has a color (white,
// green, blue, purple, orange); every other item shows white, ungraded.
// Legendary isn't crafted: it's for endgame items (an ItemDef's Grade).
enum class ItemGrade : uint8_t { flawed, standard, fine, exceptional, legendary };
inline constexpr int item_grade_count = 5;
ItemGrade clamp_grade(int grade);
std::string_view item_grade_name(ItemGrade grade);  // "Flawed" ... "Legendary"
std::optional<ItemGrade> item_grade_from_name(std::string_view name);  // any case
// x0.92, x1, x1.08, x1.16 (Legendary's isn't decided: x1.16 for now).
double grade_stat_mult(ItemGrade grade);
// The grade nearest the stats of a 0..1 quality from before grades (0.5
// standard, ±8% at 0 and 1): old saves, and companions' quality.
ItemGrade grade_from_quality(double quality);
// A grade saved as text: its number (0..4), or a quality from before grades
// (a decimal, "0.65").
ItemGrade saved_grade(std::string_view text);

inline constexpr std::array<std::string_view, 4> playable_factions{"rebellion", "empire", "republic", "separatists"};

enum class RepTier : uint8_t { hated = 0, unfriendly, neutral, friendly, honored, revered, exalted };

std::string normalize_faction(std::string_view faction);
std::string opposing_faction(std::string_view faction);
RepTier reputation_tier(int64_t reputation);
std::string_view reputation_tier_name(RepTier tier);
std::optional<RepTier> reputation_tier_from_name(std::string_view name);
int64_t reputation_threshold(RepTier tier);
int64_t clamp_reputation(int64_t reputation);
// A guild faction's (Legacy: Jabba, the RSF, CorSec, the swoop racers): a
// [group] of the catalog's, its standing kept with the factions' as
// "group:<id>" (the same seven standings), and the rank its quests have
// given ("rank:<id>": 1 + the index of its Rank).
struct ReputationGroup {
    std::string id;           // "jabba"
    std::string name;         // "Jabba the Hutt"
    std::string description;
    std::vector<std::string> ranks;  // lowest first (the RSF's badges); may be empty

    friend bool operator==(const ReputationGroup&, const ReputationGroup&) = default;
};
std::string group_reputation_key(std::string_view group);
std::string group_rank_key(std::string_view group);

// An item set ([set]; docs/DUNGEONS.md, E5): pieces that, worn together, add
// bonuses. Each Bonus line ("Bonus = 3: max_energy * 1.03") comes with that
// many different pieces worn, and the bonuses add up (four pieces: the 2's,
// the 3's and the 4's).
struct ItemSetBonus {
    int pieces = 2;
    StatModifier modifier;

    friend bool operator==(const ItemSetBonus&, const ItemSetBonus&) = default;
};
struct ItemSet {
    std::string id;    // "heroism"
    std::string name;  // "Heroism"
    std::vector<ItemSetBonus> bonuses;

    friend bool operator==(const ItemSet&, const ItemSet&) = default;
};

// A city's reputation, kept with the factions' ("town:anchorhead"): its hub
// or town file's stem.
std::string town_reputation_key(std::string_view town);
// A token quartermaster's town key ("tokens:heroism", docs/DUNGEONS.md, E5):
// it sells for tokens, the heroics' No Trade currency (an item's CostTokens),
// and credits, at no standing.
inline constexpr std::string_view token_vendor_prefix = "tokens:";
std::string token_vendor_key(std::string_view vendor);
bool is_token_vendor(std::string_view town);
// City reputation a finished quest earns with its town (a mission's, less),
// and a profession terminal's job.
int64_t quest_town_reputation(int quest_level, bool mission);
inline constexpr int64_t job_town_reputation = 60;

inline constexpr double loadout_switch_time = 3.0;
// The open world: seconds for the tactical slot (grenades, mines, medpacks) to
// get a charge back, one at a time (game/scenes/battle_ui.gd draws it).
inline constexpr double tactical_recharge_seconds = 20.0;
inline constexpr int max_character_loadouts = 5;

struct BattleReward {
    int64_t xp = 0;  // experience as such (none since 2026-12-22: `units`)
    int64_t faction_points = 0;
    int64_t credits = 0;
    // Its experience in level-appropriate kills (u, level_unit_xp), for the
    // loadout's professions, each at its own level, half each to the weapon
    // and the armor (docs/XP_BALANCE.md, Part 8, Weapons).
    double units = 0;

    friend bool operator==(const BattleReward&, const BattleReward&) = default;
};

// A battle's reward in experience, in u (above): 10 for a win, 7 a draw, 4 a
// loss and 4 a capture. Its kills pay in the match (3 u each, to the weapon).
// Until 2026-12-22 these were flat: 1,250 / 750 / 500, 300 a capture and 125
// a kill.
inline constexpr double battle_win_units = 10;
inline constexpr double battle_draw_units = 7;
inline constexpr double battle_loss_units = 4;
inline constexpr double battle_capture_units = 4;
// Faction Points each capture a player made themselves earns (a command post
// taken or neutralized standing in it on foot, a flag brought home): a queued
// battle's, paid as it's made, before the Gear-Matters 15%; a city battle's,
// paid at its end with the place's points (admin requests 381 and 382, and
// the owner's revision: as many as a queued battle's). Bots earn none.
inline constexpr int64_t battle_capture_points = 25;
BattleReward compute_battle_reward(bool won, bool draw, uint16_t kills, uint16_t captures);
// Leaving a battle before its end: what the kills and captures earned, without
// the outcome's share.
BattleReward compute_left_battle_reward(uint16_t kills, uint16_t captures);

enum class WeaponArchetype : uint8_t {
    rifle_auto,
    carbine_burst,
    sniper,
    scatter,
    pistol,
    heavy_launcher,
    grenade,
    melee,
    beam,         // a rifle's continuous stream: near-instant, heat only (lightning, beam rifles)
    beam_cannon,  // a heavy weapon's (the particle and lightning beam cannons)
    flamer,       // a short cone of fire or acid: heat only, sets its effect (flamethrower, acid launcher)
    scatter_pistol,  // a spread of bolts at sidearm size, on heat (the scatter pistol)
    melee_2h,        // a two-handed sword, axe, hammer or polearm: a primary, heavier than `melee`
    placed,          // a mine or trap: tossed down, it goes off when an enemy comes near (tactical)
    utility,         // a tactical one-shot: a bolt that leaves its effect (the flare, tangle pistols)
    medpack,         // a tactical heal: used, it heals its user, at once or over time (a Doctor's)
    jump_pack,       // a tactical hop: used, it lifts its user up and forward, a few times a life
    gadget,          // a tactical Battlefront II gadget (ItemDef::gadget: a detpack, a recon droid, ...)
    lightsaber,      // a Jedi's blade (docs/JEDI.md, J3): a primary, on its combo, its blade's color ItemDef::blade_color
};

// A melee archetype: one-handed (`melee`, a sidearm), two-handed (`melee_2h`)
// or a lightsaber.
bool is_melee_archetype(WeaponArchetype a);

struct WeaponArchetypeInfo {
    WeaponArchetype archetype = WeaponArchetype::rifle_auto;
    std::string id;
    std::string bf2_weapon_base;
    std::string anim_set;
    std::string default_slot;
};

const WeaponArchetypeInfo& weapon_archetype_info(WeaponArchetype a);

// The Battlefront II combo a Galaxies melee weapon swings by (docs/JEDI.md,
// decision 8): a polearm Maul's double-saber one, another two-handed weapon
// Vader's heavier swings, a one-handed one Luke's; fists (the special
// folder's knucklers) none, as Battlefront has no unarmed fighting.
std::string default_melee_combo(WeaponArchetype archetype, std::string_view swg_template);
// What an archetype fires: the Battlefront II weapon it names (its numbers,
// exactly, so the game balances on Battlefront's with or without the import),
// or our own where Battlefront has none.
WeaponDef default_archetype_weapon(WeaponArchetype a);
// Bare fists: what an empty primary or sidearm slot holds (build_loadout).
// One-handed melee (it levels Melee, as Teras Kasi is part of it), lighter
// than a knuckler; nothing in the hands (model "none").
WeaponDef unarmed_weapon();

// An item weapon of these runs on heat, its clip turned into heat
// (resolve_weapon): every gun but the heavy weapons and tactical items
// (pistols and beams always did); melee has neither.
inline constexpr bool weapon_runs_on_heat(WeaponArchetype a) {
    return a == WeaponArchetype::rifle_auto || a == WeaponArchetype::carbine_burst || a == WeaponArchetype::sniper ||
           a == WeaponArchetype::scatter || a == WeaponArchetype::pistol || a == WeaponArchetype::scatter_pistol ||
           a == WeaponArchetype::beam;
}
// After overheating, a converted gun fires again at this heat (Battlefront
// II's pistol's 0.25).
inline constexpr double heat_converted_threshold = 0.25;
// However far an item's gun is cooled (its grade, HeatMult on it, its
// modules and ammo, ClipMult on a gun run on heat, a slice, a trainer
// perk's lasting heat cut), it fires at most this many times its stock shots
// from cold before it overheats (WeaponDef::heat_shots_cap; bug report 213:
// stacked cuts gave some guns endless fire), and keeps up at most this many
// times its stock shots a second on heat (WeaponDef::heat_rate_cap: a
// quicker reload cools it faster). A stance's or a moment's perk (Overwatch,
// Dead Man's Draw, Last Stand) works on top, while it lasts. ASSUMPTION: the
// owner may move it.
inline constexpr double max_heat_shots_gain = 1.5;
std::optional<WeaponArchetype> weapon_archetype_from_name(std::string_view name);
// What an item's weapon fires when the item names no AmmoClass
// (resolve_weapon): heavy rounds a heavy launcher; nothing a blade, a heal,
// a jump, a grenade, a placed one, a utility or a gadget; standard rounds
// any other gun.
AmmoClass default_ammo_class(WeaponArchetype archetype, Projectile projectile);
// Bug report 227: a loadout's weapons reach its client without what they
// fire (net::put_weapon_def doesn't carry it), so a gun on heat with no
// standard rounds left was predicted firing on, its bolts drawn and heard,
// while the server refused it. The client gives each item weapon (one with
// an archetype) it back by default_ammo_class (no weapon item names its
// own: items_test checks the catalog).
void restore_ammo_classes(Loadout& loadout);
// Battlefront II's gadgets, by their `Gadget` names: detpack, timebomb,
// turret (the auto-turret dispenser), drone (the recon droid), dispenser
// (the powerup dispenser), repair (the fusion cutter), cloak (the stealth
// field), and the jetpacks Battlefront gives its classes: jetpack (the jet
// trooper's), hero_jetpack (the Fetts'), dark_jumppack (the dark trooper's
// leap). gadget_weapon gives one's weapon, from Battlefront's numbers; none
// else has an empty name.
inline constexpr std::array<std::string_view, 10> gadget_kinds{
    "detpack", "timebomb", "turret", "drone", "dispenser", "repair", "cloak", "jetpack", "hero_jetpack", "dark_jumppack"};
WeaponDef gadget_weapon(std::string_view kind);
std::optional<ItemKind> item_kind_from_name(std::string_view name);
std::string_view item_kind_name(ItemKind k);

// Ships (docs/SHIPS.md). A ship loadout's part slots, in order: the pilot's
// guns, the second weapon (torpedoes, missiles or bombs: the chassis's
// kind), speed and turning, boost and energy, a shield over the hull, hull,
// and the gunner seats' guns (a transport's, the TIE Bomber's tail gun).
inline constexpr std::array<std::string_view, 7> ship_part_slots{"weapon", "ordnance", "engine", "booster",
                                                                 "shield", "armor",   "turret"};
inline constexpr int ship_loadout_count = 5;
// What a chassis is: its Battlefront class's role on its side.
inline constexpr std::array<std::string_view, 4> ship_roles{"fighter", "interceptor", "bomber", "transport"};

// What parts do to a chassis's class (derive_ship_class, ships.h): each a
// multiplier (1: as Battlefront has it) but `shield`, the shield's share of
// the hull (0: none), and `rounds`, ordnance rounds added a clip. `cannons`
// and `ordnance`: whether the pilot's guns and the second weapon are fitted
// (a part in those slots); without, the chassis has none. The gunner
// seats' guns are the chassis's own without a turret part (`turret_*`, 1).
// A part's own (ItemDef::ship) is its Standard grade's; combined, a loadout's.
struct ShipMods {
    double damage = 1, fire_rate = 1, heat = 1;      // the guns (fire_rate >1: faster)
    double turret_damage = 1, turret_fire_rate = 1, turret_heat = 1;  // the gunner seats' guns
    double ordnance_damage = 1, ordnance_reload = 1;  // the second weapon (reload >1: slower)
    int rounds = 0;
    double speed = 1, turn = 1, boost = 1, energy = 1, hull = 1;
    double shield = 0, shield_recharge = 1;
    bool cannons = false, ordnance = false;

    friend bool operator==(const ShipMods&, const ShipMods&) = default;
};

// A dyeable piece's customization variable (ItemDef::dye_variables).
struct DyeVariable {
    std::string variable;  // "index_color_1"
    std::string palette;   // "palette/wr_cloth_general.pal"
    int default_index = 0;
};

// Static item definition loaded from game/items/swg_catalog.ini. Weapon
// keys (multipliers over the archetype's Battlefront weapon): DamageMult,
// RateMult, HeatMult, SpreadMult, RangeMult, ClipMult, ReloadMult,
// VelocityMult, HeadshotMult, VehicleMult, ShieldMult, SwapMult,
// AimSpeedMult; and CritChance, CritMult, Recoil (degrees), OnHit (a
// [hit_effect]'s Id). Ammo takes the same (its OnHit goes to every gun
// firing it).
// A player city's mission terminal's kind from its decor Terminal
// (docs/HOUSING.md, Civic structures): "mission" general, "mission_artisan"
// artisan, and bounty, entertainer and scout; "" for any other Terminal.
std::string city_mission_terminal_kind(std::string_view terminal);

struct ItemDef {
    std::string id;
    std::string display_name;
    std::string description;
    ItemKind kind = ItemKind::weapon;
    std::string slot = "primary";
    WeaponArchetype archetype = WeaponArchetype::rifle_auto;
    std::string anim_set = "rifle";
    // A melee weapon's combo (the catalog's Combo; "none" for none), else
    // its kind's (default_melee_combo).
    std::string combo;
    // A lightsaber's blade color (BladeColor: green, blue, red, darkred,
    // violet; saber_blade_look): its hilt's blades drawn so. Empty: no blade.
    std::string blade_color;
    std::string faction = "neutral";  // neutral | empire | rebellion | republic | separatists
    RepTier required_rank = RepTier::neutral;
    // Optional quest Id that must be completed before buying this blueprint
    // (or the finished gear sold alongside it) at a quartermaster.
    std::string required_quest;
    int64_t cost_faction_points = 0;
    int64_t cost_credits = 0;
    // Quartermaster = yes: its Faction's quartermaster sells it, for its
    // CostCredits at its RequiredRank, and no vendor does (what you own and
    // use costs credits, what you learn or wear as a look Faction Points: the
    // owner, 2026-12-28). A war faction's Sabacc emblems, the Alliance Flight
    // Jacket.
    bool quartermaster_ware = false;
    int64_t sell_value = 0;
    double heal_amount = 0.0;
    // A medpack (weapon, Archetype = medpack): HealAmount is what it heals,
    // over HealTime seconds (0: at once), and Carried how many a life (0:
    // the archetype's 2).
    double heal_time = 0.0;
    int carried = 0;
    // A jump pack (Archetype = jump_pack): how fast it lifts, m/s (`Jump`; 0:
    // the archetype's 11), Carried hops a life (0: the archetype's 3).
    double jump = 0.0;
    // A blueprint (a supply: `Teaches = <schematic id>, ...`): used, its
    // owner learns those `Blueprint = yes` schematics (docs/CRAFTING.md). A
    // [blueprint] section makes one (a city or faction quartermaster's).
    std::string teaches;
    // The inventory button's verb for using it (`UseLabel = Drink`): empty,
    // the client picks one from what using it does (use_label in
    // game/ui/item_tooltip.gd). Only for a supply whose default verb is wrong.
    std::string use_label;
    // A dyeable piece's own colors (game/items/dye_palettes.ini's [dye_item]):
    // each customization variable the Dye tab offers, its palette and its
    // default entry. Empty: no dye data (its model wasn't exported), any dye goes.
    std::vector<DyeVariable> dye_variables;
    // A city quartermaster's blueprint: the town that sells it (its hub or
    // town file's stem, "anchorhead"), for CostCredits at RequiredRank with
    // that town (town_reputation_key); a guild faction's: "group:<id>". A
    // faction quartermaster's has no town: its Faction, for CostFactionPoints.
    std::string town;
    // What a token quartermaster asks for it besides its CostCredits
    // (`CostTokens = axkva_min_token 2, ...`: each a token item and how many;
    // `TokenVendor = heroism` puts it in that one's stock, its town
    // "tokens:heroism"). A token is a quest item: No Trade, never sold.
    std::vector<std::pair<std::string, int>> cost_tokens;
    // A piece of an item set (`Set = heroism`, a [set]'s Id): worn with
    // others of it, their set's bonuses (ItemSet). Jewelry only, for now.
    std::string item_set;
    // `NoTrade = yes`: it stays with whoever has it, as quest items do (no
    // vendor stall, house container or sale; their own bank is fine). A
    // token quartermaster's jewelry (item_no_trade).
    bool no_trade = false;
    // `NoDestroy = yes`: the destroy-item request is refused and the screen
    // hides its button (the rescue beacon, which everyone must keep).
    bool no_destroy = false;
    // A Sabacc side-deck card (Kind = sabacc_card): its Card spec, "plus 3",
    // "flip_2_4" ... (sabacc_card_from_spec).
    std::string sabacc_card;
    // A Sabacc emblem (Kind = sabacc_emblem; docs/SABACC.md, Emblems): fitted
    // to a card's emblem slot, it pays Faction Points and standing with its
    // Reputation ("town:<id>", "group:<id>" or a war faction) each time that
    // card is played; ReputationName names that standing. That reputation's
    // quartermaster sells it: a town's or guild's for CostCredits (an offer
    // at RequiredRank, default Friendly), a war faction's for its
    // CostFactionPoints. Color: its pip on the card. Flourish: a show as its
    // card is played (action_looks.ini, by its id); Voice: a voice line too,
    // one to a card.
    std::string emblem_reputation;
    std::string emblem_reputation_name;
    std::array<double, 3> emblem_color{0.9, 0.85, 0.6};
    bool emblem_flourish = false;
    bool emblem_voice = false;
    // A deed (Kind = deed): the structure it puts up (Deed = <StructureType id>, game/structures/).
    std::string deed;
    // Decor (Kind = decor; its look: Template). A storage container holds
    // Container items (whatever its grade); a private
    // crafting station (Station = weapon, clothing, food or structure) is a
    // workbench of that kind for whoever may come in.
    int decor_container = 0;
    std::string decor_station;
    // A terminal (Terminal = network: a Harvester Network terminal, where
    // installations' hoppers are collected from, docs/HOUSING.md, Part 4;
    // vendor: a Merchant's vendor, Part 7).
    std::string decor_terminal;
    // Where else it's sold ([sabacc_offer]): quartermasters of these towns
    // (or guild factions, "group:<id>") sell it for Cost credits at Rank
    // standing with them. Each card is sold by a few, scattered.
    struct Offer {
        std::string town;
        RepTier rank = RepTier::neutral;
        int64_t cost = 0;
    };
    std::vector<Offer> offers;
    // A basic item ([basic] Items): the one weapon of each crafting group,
    // armor set of each class and Deflector Shield anyone can make from level
    // 1 (never a blueprint). Gear vendors and the bazaar's general store sell it.
    bool basic = false;
    // Whether a city blueprint teaches its schematic (set by the catalog): a
    // crafter's, so no gear vendor sells it.
    bool blueprint_taught = false;
    // A weapon, armor piece or Deflector Shield a [blueprint] teaches: that
    // blueprint's id. Its quartermaster sells this finished too, Standard, at
    // the buyer's Mk, at the blueprint's standing (quartermaster_gear_cost).
    std::string sold_with_blueprint;
    // A blueprint that only drops ([blueprint] Drop = yes: docs/BLUEPRINT_SOURCES.md):
    // no quartermaster sells it, nor the gear it teaches finished.
    bool drop_only = false;
    // A blueprint whose schematics every crafter knew until 2026-12-21
    // ([blueprint] Grandfather = yes): a crafter who could make them then
    // keeps them (grandfathered_schematics, crafting.h).
    bool grandfather = false;
    AmmoClass ammo_class = AmmoClass::none;
    int ammo_batch = 100;
    std::string armor_class;  // armor: light, medium or heavy (its armor profession's)
    // A Tailor's clothing (docs/TAILORING.md): trade garb's one non-combat
    // effect (`Garb = field_workshop`, a garb_effects() id), or the
    // profession line it's garb for (`GarbLine = doctor` or `force`): its
    // Modifier lines are that profession's, scaled by its grade and Mk, which
    // the wearer's level in it caps (mark_profession). Empty: neither.
    std::string garb;
    std::string garb_line;
    std::string vehicle;      // a vehicle: its class (a world vehicle class file's Name), called by using it;
                              // a ship chassis: its Battlefront flyer class
    // A ship chassis's role (ship_roles), and a ship part's modifiers (its
    // Slot is a ship_part_slots name): Damage, FireRate, Heat,
    // OrdnanceDamage, OrdnanceReload, Rounds, Speed, Turn, Boost, Energy,
    // Hull, Shield, ShieldRecharge, TurretDamage, TurretFireRate,
    // TurretHeat. A weapon part fits the guns, an ordnance part the second
    // weapon, a turret part the gunner seats' guns.
    std::string ship_role;
    ShipMods ship;
    std::string model_path;  // relative to game/imported_assets/, may contain {g} for m/f; worn pieces may list several, comma-separated
    std::string ordnance_model;  // a weapon's thrown or placed model (OrdnanceModel), if not its own
    // One of Battlefront II's own weapons (its Bf2Base not its archetype's,
    // or a Bf2Weapon whose models it takes): as Battlefront balanced it,
    // not held to the sidegrade budget.
    bool battlefront = false;
    // A weapon's Galaxies object (Template = object/weapon/.../shared_*.iff):
    // `swgtool export-items` exports its model, as Galaxies shows it, to
    // weapons/<id>/<id>.gltf, which is its Model unless it names another.
    std::string swg_template;
    // How the exporter turns the model to lie along +Z with the guns
    // (ModelForward = +y or -y: a melee weapon modeled standing along Y; 0
    // as modeled), and whether it makes a muzzle at the model's front
    // (ModelMuzzle = front: for a model with no muzzle hardpoint).
    int model_forward = 0;
    bool model_add_muzzle = false;
    std::string bf2_base;    // overrides archetype's default BF2 weapon .ini if non-empty

    // Weapon sidegrade multipliers over the BF2 archetype base.
    double damage_mult = 1.0;
    double rate_mult = 1.0;    // >1 fires faster (divides shot_delay)
    double heat_mult = 1.0;    // >1 builds more heat per shot
    double spread_mult = 1.0;  // >1 wider spread
    // Spread set outright, before spread_mult (degrees; negative: the base's).
    // For a base with none to multiply, as the droideka's repeater has none.
    double spread = -1;           // Spread: yaw and pitch spread
    double spread_per_shot = -1;  // SpreadPerShot: what each shot adds
    double range_mult = 1.0;   // >1 longer bolt_life / transition delay
    double clip_mult = 1.0;    // >1 more rounds_per_clip
    double reload_mult = 1.0;  // >1 longer reload_time
    double melee_range = 0.0;
    double melee_arc = 0.0;
    double melee_lunge = 0.0;
    double melee_stagger = 0.0;
    double shield_disrupt = 0.0;
    // A placed trap (the auto laser trap): bolts it fires at an enemy who
    // comes near, instead of exploding. 0: a mine.
    int trap_shots = 0;
    // A gadget (Archetype = gadget): which of Battlefront II's it is
    // (`Gadget`, gadget_kinds: gadget_weapon), Carried a life (0: its own).
    std::string gadget;
    // A jetpack's model on the back while it's the tactical (`Back`: a held
    // prop's Id, game/items/held_props.ini, on its Bone): resolve_worn_models
    // shows it in place of the back slot's. "": none (Battlefront's packs are
    // their class bodies').
    std::string back_prop;
    double velocity_mult = 1.0;  // >1 faster bolts (over the same reach)
    double headshot_mult = 1.0;  // times the base headshot multiplier
    double crit_chance = 0.0;    // added to the weapon's (0: none)
    double crit_mult = 0.0;      // the crit multiplier, if > 0
    double vehicle_mult = 1.0;   // damage to vehicles
    double shield_mult = 1.0;    // damage to Deflector Shields
    double armor_mult = 1.0;     // its armor_factor (damage to the armored)
    double swap_mult = 1.0;      // >1 slower to bring up
    double recoil = -1;          // degrees of kick a shot (-1: the archetype's)
    double aim_speed_mult = 1.0; // >1 faster to aim down
    std::string hit_effect;      // a [hit_effect]'s Id ("" none): ammo's, mostly
    std::string signature;       // a [signature]'s Id ("" none): what this weapon alone does
    double pierces = 0;          // bodies its bolts go through
    double pierced_damage = 1;   // ...and what they do past the first, times their damage
    double guided = 0;           // a rocket steered by its firer's aim, at this many m/s (0: it isn't)
    // The species that may use it ("Species = wookiee", comma-separated; empty:
    // anyone). A species weapon has a bigger sidegrade budget in return.
    std::vector<Species> species;
    std::optional<DamageType> damage_type;
    std::string bolt_color_name;  // optional red/blue/green/yellow
    // `Grade = legendary`: every copy's grade (a graded item's), or the color
    // it shows (any other's; white if unset).
    std::optional<ItemGrade> grade;
    // A dungeon boss's familiar (docs/COMPANIONS.md, 7; Kind = supply): the
    // companion template it unpacks into ("Companion = bantha"), Mk 0 at its
    // Grade, and a droid's primary function ("CompanionModule = dmod_repeater").
    std::string companion;
    std::string companion_module;

    // Armor: how its class's typed resistance is spread ("Resist = laser:0.6,
    // ballistic:0.4", shares summing to 1), and its own small perk (its
    // Modifier lines), beyond the class budget. The loader adds its slot's
    // share of the class budget (armor_budget) to `modifiers`.
    std::vector<std::pair<DamageType, double>> resist;
    std::vector<StatModifier> perks;
    // Paint schemes ("Paint = empire: index_color_1=1, index_texture_1=0"):
    // the customization values its model is drawn with, by scheme, a
    // faction's or "neutral" (the default). An owned piece's scheme is its
    // color_json's "paint" (painted_color_json). Kept as a query string,
    // "index_color_1=1&index_texture_1=0".
    std::map<std::string, std::string> paints;
    // A robe or a dress, drawn over the legs too ("Covers = leggings"): the
    // worn slots its model hides, so what's worn there isn't drawn.
    std::vector<std::string> covers;
    // An enhancement module (docs/CRAFTING.md, Modules): what it fits
    // ("ModuleFor = ranged", melee, armor or shield; droid, a droid module
    // that a droid's schematic takes in its bays, specialists.ini's of its
    // id; "" for one that only adds quality, a medicine's), and how it tunes
    // what it's crafted into: a
    // weapon's multipliers (its DamageMult ...), armor's typed resistance
    // (module_resist_share of the piece's spread moves to its Resist), a
    // shield's Modifier lines.
    std::string module_for;
    // Set only on a copy ItemCatalog::tuned makes: augment_socket_bonus for
    // each filled socket, on everything its grade scales (resolve_weapon,
    // resolve_gear).
    double socket_bonus = 0.0;

    // Stat modifiers for armor, deflector shields, or weapon carry penalties.
    std::vector<StatModifier> modifiers;

    // A meal's (a Chef's; Kind = supply): its Buff lines, a timed "Well Fed"
    // effect for BuffMinutes when eaten (longer or shorter by its grade,
    // food_grade_duration). One meal's at a time (meal_effect_id).
    std::vector<StatModifier> buff;
    double buff_minutes = 0;
    // BuffId: a stim's (a quest reward's Multi-Scope, binoculars): its buff
    // has a slot of its own ("buff:<id>", named for the item), so it neither
    // replaces a meal's Well Fed nor is replaced by one. Empty: a meal.
    std::string buff_id;

    // A structure kit's (an Architect's; Kind = supply): used, it places a
    // structure where you stand (`Structure`: rest, barricade or camp, a
    // DeployKind's name) reaching StructureRadius m for StructureMinutes,
    // healing StructureHeal health a second and taking StructureCover of the
    // damage your side there takes. Its grade scales the heal and the time
    // (food_grade_duration's).
    std::string structure;
    double structure_radius = 0;
    double structure_minutes = 0;
    double structure_heal = 0;
    double structure_cover = 0;

    // An instrument (Kind = instrument; docs/PROFESSIONS.md, Instruments): a
    // Musician plays the one in their gear's Instrument slot (else the first
    // they carry), Galaxies' model in the hands, or on the floor before them
    // (Placed = yes: the Ommni Box, the organs). Perform: the Galaxies clip
    // its player plays it with (guitar, sax, bandfill, organ,
    // ommni_box: all_b_dnc_musician_<Perform>_loop). What it adds to a
    // performance: AudienceRadius (m, over a Musician's reach), InspireMult
    // (the Inspiration an audience builds a pulse) and TipsMult. DropLevel:
    // the least level of an outlaw or trooper that may drop it (0: none
    // does; roll_instrument_drop, loot.h); jewelry's, of a boss
    // (roll_jewelry_drop).
    std::string perform_clip;
    bool placed = false;
    double audience_radius = 0;
    double inspire_mult = 1.0;
    double tips_mult = 1.0;
    int drop_level = 0;
};

// A number an item tunes a weapon by: the weapon's own catalog key, an
// enhancement module's, or its ammo's. Every layer works from the one list,
// weapon_knobs(): the catalog reads the keys, modules and ammo fold theirs in
// (combine_knobs), resolve_weapon applies them in the list's order, perks
// reuse those that mean the same (apply_weapon_knob), and the sidegrade
// budget, tooltips and the wiki weigh and name them from it. A new knob is
// its ItemDef field and an entry in the list (items.cpp).
struct WeaponKnob {
    enum class Combine : uint8_t {
        multiply,  // layers multiply (1 changes nothing)
        add,       // layers add (0 changes nothing)
        set,       // the last layer to set it wins (its `neutral`: unset)
    };
    std::string_view key;    // its catalog key, "DamageMult"
    std::string_view label;  // for people, "Damage"
    double ItemDef::*field;
    Combine combine;
    double neutral;  // the value that changes nothing
    // Its weight in sidegrade_score, which is times value^weight (0: weighed
    // by a rule of its own there, or not at all).
    double score_weight;
    bool higher_better;  // for tooltips: whether more is better
    // What it does to a weapon (never called with `neutral`).
    void (*apply)(WeaponDef& weapon, double value);
};
std::span<const WeaponKnob> weapon_knobs();
const WeaponKnob& weapon_knob(std::string_view key);  // throws on an unknown key
// Whether `def` holds something other than the knob's neutral value.
bool knob_set(const ItemDef& def, const WeaponKnob& knob);
// `layer`'s knobs (a module's, ammo's) folded into `into`'s, by each's Combine.
void combine_knobs(ItemDef& into, const ItemDef& layer);
// Every knob `def` sets, applied to `weapon` in the list's order.
void apply_knobs(WeaponDef& weapon, const ItemDef& def);
// One knob by its key, as an item's would be (perks that mean the same).
void apply_weapon_knob(WeaponDef& weapon, std::string_view key, double value);

// The gear slot an instrument goes in.
inline constexpr std::string_view instrument_slot = "instrument";

// The worn slots (docs/ARMOR.md): armor and clothing each go in one, in a
// loadout's gear or its cosmetic override (appearance). The override also
// has "full_body", for a bodysuit, which shows in place of all of them.
// The back is a backpack's (clothing, Slot = back): it carries modifiers
// as jewelry does, and isn't a piece of a kit (no armor share, and it
// doesn't count toward being unarmored).
inline constexpr std::array<std::string_view, 9> worn_slots{"helmet", "chest",    "biceps", "bracers", "gloves",
                                                            "belt",   "leggings", "boots",  "back"};
inline constexpr std::string_view back_slot = "back";
inline constexpr std::string_view full_body_slot = "full_body";
bool is_worn_slot(std::string_view slot);  // one of worn_slots
// Jewelry's gear slots: a necklace (Slot = neck), a bracelet (wrist) and two
// rings (Slot = ring goes in either). Jewelry isn't drawn on the body, so
// it has no place in the cosmetic override.
inline constexpr std::array<std::string_view, 4> jewelry_slots{"neck", "wrist", "ring1", "ring2"};

// A full kit's statistics for an armor class (docs/ARMOR.md, Balance): every
// set of the class has the same, and each piece its slot's share. Clothing
// ("none") has nothing.
struct ArmorBudget {
    double mitigation = 0;      // general
    double typed = 0;           // by type, spread as the set's Resist says
    double health = 0;
    double run_speed = 1;       // multipliers: a piece gets them to the power of its share
    double sprint_factor = 1;
    double energy_restore = 1;
};
const ArmorBudget& armor_budget(std::string_view armor_class);
// A worn slot's share of a full kit: its defense_mark_weight over the worn
// slots' (the chest's 2/7 ...); 0 for anything else.
double armor_slot_share(std::string_view slot);

// Whether an item goes in a loadout slot: in its gear (`appearance` false),
// or in its cosmetic override, which only shows (`appearance` true). Any
// armor or clothing goes in either; weapons, shields, ammo and mounts only
// in the gear; a bodysuit only in the override's full_body.
bool item_fits_slot(const ItemDef& def, std::string_view slot, bool appearance);

// An owned item's color_json fields: "paint" (its scheme), "dye" (a Tailor's
// colors, a query string as a paint's: docs/CRAFTING.md, Dyes), "mods" (the
// modules crafted into it, comma-separated ids). "" if it has none.
std::string item_json_field(std::string_view json, std::string_view key);
// The color_json with a field set ("" removes it). Values hold no quotes.
std::string with_item_json_field(std::string_view json, std::string_view key, std::string_view value);
// An owned item's paint scheme: its color_json's "paint" ("" if none).
struct ItemInstance;
std::string item_paint(const ItemInstance& inst);
// The modules crafted into an owned item (their ids).
std::vector<std::string> item_modules(const ItemInstance& inst);
// Whether an enhancement module tunes an item: its ModuleFor is the item's
// kind (a ranged or melee weapon, armor, a Deflector Shield). A droid
// module tunes no item: it goes in a droid schematic's bays.
bool module_fits(const ItemDef& module, const ItemDef& item);
// The share of a piece's typed resistance each armor module moves to its own
// spread.
inline constexpr double module_resist_share = 0.25;

// Augment sockets (docs/AUGMENTS.md): a crafted weapon, armor piece or
// Deflector Shield rolls 0 to max_sockets of them (its color_json's
// "sockets"), and the modules fitted in them afterwards are its augments
// ("mods", in socket order). Not grenades, mines, tacticals or gadgets.
inline constexpr int max_sockets = 3;
bool item_takes_sockets(const ItemDef& def);
// A Sabacc card's emblem slots (docs/SABACC.md, Emblems) are kept as gear's
// sockets are ("sockets", and its emblems in "mods": item_sockets,
// item_modules), but aren't gear's: no socket bonus, crafting or salvage.
// A card rolls them when it drops or is bought, at socket_odds(0)
// (10 / 5 / 1%).
bool item_takes_emblems(const ItemDef& def);
class ItemCatalog;
// Why `emblem` can't go in slot `slot` of the card `card` holding
// `emblems` (its slots' emblems, in order), else "": only an emblem, in a
// slot the card has, and one voice emblem to a card (it may replace itself).
std::string emblem_fit_problem(const ItemCatalog& catalog, const ItemDef& emblem, const ItemDef& card, int slots,
                               const std::vector<std::string>& emblems, int slot);
// An owned item's sockets: its "sockets", and never fewer than the modules in
// it (gear crafted before sockets keeps its crafted-in modules as filled
// ones), 0..max_sockets.
int item_sockets(const ItemInstance& inst);
// A new item's color_json with its sockets ("{}" with none: dropped gear's).
std::string sockets_json(int sockets);
// Each filled socket (an augment that fits the item) adds this to the stats
// its grade scales (ItemDef::socket_bonus): damage; health, resistances,
// shield capacity and recharge. Three are 7.5%, about a grade (8%).
inline constexpr double augment_socket_bonus = 0.025;
// The odds of 0, 1, 2 and 3 sockets (summing to 1) for a craft's
// Experimentation Focus (0..100): with m = 1 + 9 x focus, at least one is
// 16% x m^0.5, at least two 6% x m^0.85, at least three 1% x m^1.3, so at no
// focus 84 / 10 / 5 / 1 and at full 49.4 / 8.1 / 22.5 / 20. Focus is the
// cheapest way to three per material, plain crafts to one or two. `extra`:
// a Socket Craft perk's chance that a craft with any gets one more.
// `share`: the odds of any times this, the rest none (dropped gear's
// loot_socket_share).
inline constexpr std::array<double, 3> socket_base_odds{0.16, 0.06, 0.01};
inline constexpr std::array<double, 3> socket_focus_power{0.5, 0.85, 1.3};
inline constexpr double loot_socket_share = 0.5;
std::array<double, 4> socket_odds(int focus_pct, double extra = 0.0, double share = 1.0);
// Sockets for a 0..1 roll (the most on the lowest rolls).
int roll_sockets(const std::array<double, 4>& odds, double unit_roll);
// A new item's color_json, painted in a faction's scheme if it has one
// (a Katarn from the Imperial quartermaster), else "{}".
std::string painted_color_json(const ItemDef& def, std::string_view faction);

// An item owned by a character (persisted in SQLite).
struct ItemInstance {
    uint64_t id = 0;
    uint64_t owner_id = 0;
    std::string def_id;
    ItemGrade grade = ItemGrade::standard;  // a graded item's (item_takes_grade); others ignore it
    std::string custom_name;
    std::string color_json = "{}";
    int quantity = 1;
    int mark = 0;  // its Mk, 0..max_mark (0: unmarked, level 1); see mark_scale

    friend bool operator==(const ItemInstance&, const ItemInstance&) = default;
};

// Whether grades move an item's stats: a weapon, armor or a Deflector Shield
// (and clothing, meals, structure kits, what you ride, deeds, decor and
// remedies, their own way).
bool item_takes_grade(const ItemDef& def);
// Whether it stays with its owner: a quest item (a heroic's token too) or
// one marked NoTrade.
bool item_no_trade(const ItemDef& def);
// A speeder's or mount's grade (a Shipwright's craft; bought ones are
// Standard) is its hull: the damage it takes is times this (1 / its
// grade_stat_mult: Flawed x1.09 ... Exceptional x0.86).
double vehicle_hull_factor(ItemGrade grade);
// A Shipwright's Reinforced Hulls: what they build takes this much of it
// (its "hull" json field), sold or not.
inline constexpr double reinforced_hull_factor = 0.9;
// Clothing's grade (a Tailor's craft; dropped and sold clothing is
// Standard): worn, stamina comes back this much faster a grade above
// Standard, slower for Flawed; an Exceptional piece by a Couturier (its
// "couture" json field) twice that.
inline constexpr double clothing_grade_stamina = 0.02;
double clothing_stamina_mult(ItemGrade grade, bool couture);

// Trade garb (docs/TAILORING.md): clothing with one non-combat effect, worn
// in the gear panel (Loadout::garb). Each is an id the server looks for by
// name, its name and its tooltip line.
struct GarbEffect {
    std::string_view id;
    std::string_view name;
    std::string_view text;
};
std::span<const GarbEffect> garb_effects();
const GarbEffect* garb_effect(std::string_view id);
// Field Workshop: what's crafted away from a station comes out no better than this.
inline constexpr ItemGrade field_workshop_best = ItemGrade::standard;
// Apprentice's Share: group members this near, trained in the profession,
// get this share of a craft's experience.
inline constexpr double apprentice_share = 0.25;
inline constexpr double apprentice_reach = 10.0;
// Heads Down: while channelling, foes notice its wearer from no farther (m).
inline constexpr double heads_down_notice = 5.0;
// Beast Friend: creatures up to the wearer's highest profession level, at
// most this, don't attack first (the user's cap, 2026-12-17).
inline constexpr int beast_friend_level_cap = 90;
// Courier: this many more terminal missions at once.
inline constexpr int courier_missions = 1;
// Banquet: a platter eaten feeds its Well Fed to the eater's group this near (m).
inline constexpr double banquet_reach = 15.0;
// Doctor's and Force garb: clothing with a GarbLine.
bool is_line_garb(const ItemDef& def);
// The gear entry a Force garb piece's stats are under (build_loadout): its
// name starts with this, so a wearer the Force isn't open to loses them.
inline constexpr std::string_view force_garb_gear = "force_garb:";
// A meal (supply with a Buff): graded by the Chef who cooks it.
bool is_meal(const ItemDef& def);
// A meal's buff lasts this many times its BuffMinutes for its grade
// (Flawed 0.75 ... Exceptional 1.5).
double food_grade_duration(ItemGrade grade);
// A structure kit (supply with a Structure): graded by the Architect who builds it.
bool is_structure_kit(const ItemDef& def);
// Decor with a job (a storage container or a private crafting station):
// graded by the Architect who makes it, as deeds are (docs/HOUSING.md, Part 5).
bool is_graded_decor(const ItemDef& def);
// Furniture with no job (not a container, station or terminal): it has a
// quality, which its house's Quality Score counts (docs/HOUSING.md, Quality).
bool item_takes_quality(const ItemDef& def);
// A piece of decor's quality, 1 to 100: its grade's band (Flawed 1-25,
// Standard 26-50, Fine 51-75, Exceptional 76-100, Legendary 100), and where
// in it, 60% its materials' score and 40% luck (both 0..1).
inline constexpr int max_quality = 100;
int decor_quality(ItemGrade grade, double material_score, double unit_roll);
// An owned piece's: its "quality" json field, kept within its grade's band;
// one without (found, bought, or made before quality): the middle of the
// band. 0 for what has none.
int item_quality(const ItemDef& def, ItemGrade grade, std::string_view color_json);
// Medicine and repair kits a craft grades: a Doctor's Bio Antidote and
// Performance Stim, a Droid Engineer's repair kits.
bool is_graded_remedy(const ItemDef& def);
// What a remedy's grade makes of its time or healing: a meal's (0.75 to 1.5).
inline double remedy_grade_mult(ItemGrade grade) { return food_grade_duration(grade); }
// A Bio Antidote's resistance afterwards: this much, 5 s a grade above Flawed.
inline constexpr double antidote_resistance = 0.25;
double antidote_resistance_seconds(ItemGrade grade);
// Whether only a craft gives it a grade (clothing, meals, structure kits,
// speeders and mounts, deeds, decor, remedies): dropped or sold, it's Standard.
bool crafted_grade_only(const ItemDef& def);
// The grade an owned item shows: its def's Grade, else a graded item's own;
// none (white) for anything else.
std::optional<ItemGrade> shown_grade(const ItemDef& def, ItemGrade instance_grade);

// Mk tiers (docs/DESIGN.md, Power curve): any item at levels 1 (Mk 0, the
// plain item), 10 (Mk I), 20 (Mk II) ... 100 (Mk X). An item's mark is its
// owned copy's, so every item has every tier without a catalog entry each;
// which tiers drop or sell is up to loot tables and vendors.
inline constexpr int max_mark = 10;
int clamp_mark(int mark);
// The level a mark asks for: 1 for Mk 0, else 10 a mark.
int mark_level(int mark);
// What a mark multiplies an item's power by: 1 at Mk 0, 2 at Mk X (a
// weapon's damage; worn gear's Mk health, see mark_health; a Deflector
// Shield's capacity and recharge).
double mark_scale(int mark);
// "Mk IV" ("" for Mk 0).
std::string mark_name(int mark);
// "E-11 Blaster Rifle Mk IV".
std::string item_display_name(const ItemDef& def, int mark);
// A worn slot's weight in a full kit: the Deflector Shield's 0.3, the
// chest's 0.2 and so on, summing to 1 over every slot; 0 for any other slot.
// It sets armor_slot_share (an armor piece's share of its class's budget);
// the Mk's health has its own weights (mark_health_weight).
double defense_mark_weight(std::string_view slot);
// A slot's weight in Mk health (docs/GEAR_SCALING.md, Option B): the
// Deflector Shield's 0.30, chest 0.15, leggings 0.11, helmet 0.08, boots
// 0.06, gloves, biceps, bracers and belt 0.075 each (the small slots'
// floor), summing to 1 over every slot; 0 for any other slot.
double mark_health_weight(std::string_view slot);
// The health a Mk's health is a share of: the base character's 400 plus
// what the armor worn adds. An armor piece's is its class's full kit
// (light 460, medium 500, heavy 540); a Deflector Shield's the armor worn
// with it (build_loadout), or a medium kit's where nothing's worn with it
// (a tooltip's).
inline constexpr double mark_reference_base_health = 400.0;
double armor_mark_reference(std::string_view armor_class);
inline constexpr double shield_default_mark_reference = 500.0;
// An armor piece's or Deflector Shield's Mk health, before its grade: its
// slot's weight x 0.1 x Mk x the reference health. Worn, it's flat health on
// the piece (resolve_gear, times its grade), so a whole Standard kit of one
// class at Mk N has its class's health x mark_scale(N), and every piece's
// health line rises at every Mk.
double mark_health(std::string_view slot, int mark, double reference);

// What a vendor pays for an owned item: its def's SellValue x its Mk's
// mark_scale x its grade's grade_stat_mult (a graded item's only); at least
// 1 where the def sells at all, 0 where it doesn't.
int64_t item_sell_value(const ItemDef& def, ItemGrade grade, int mark);

// What's never sold to a vendor, salvaged or traded (the owner, 2026-12-28):
// Sabacc emblems, ship chassis and bodysuits. Their SellValue is 0 whatever
// the data says, they have nothing in them (salvage_parts) and they're No
// Trade (item_no_trade), so no screen offers any of it and the server refuses.
bool item_unsellable(const ItemDef& def);

// Whether a species may use an item: a species weapon only its own.
bool species_can_use(const ItemDef& def, Species species);

// Whether an ammo is the plain kind (Standard Tibanna Cells, Standard Heavy
// Warheads): no effect on its hits and none of a sidegrade's multipliers.
bool is_generic_ammo(const ItemDef& def);

// Whether an ammo in its slot is spent from its stack (bug report 189):
// every standard ammo, plain or not, and an effect or sidegrade heavy one.
// Plain heavy warheads aren't counted: a launcher with them (or none)
// carries Battlefront's own load, unlimited out in the world
// (unlimited_world_ammo) and its normal clips in a match.
bool is_counted_ammo(const ItemDef& def);

// The plain standard ammo (bug report 189): what characters start with
// (2,000, ensure_starter_kit), are given once (ensure_standard_ammo_grant),
// buy at gear vendors and the bazaar's general store, and craft.
inline constexpr std::string_view standard_ammo_item = "ammo_tibanna_standard";
inline constexpr int starting_standard_ammo = 2000;

// The sidegrade budget (docs/WEAPONS.md, Balance): what a weapon's or ammo's
// multipliers over its archetype add up to, as one number. Damage and rate
// of fire count in full; accuracy, range, heat, clip, reload and the rest by
// weights; crits by their expected damage; an on-hit effect by its chance; a
// carry penalty (slower running) gives budget back. The archetype itself
// scores 1. Every weapon in the catalog scores within sidegrade_tolerance of
// its budget: 1, or 1 + species_weapon_bonus for a species weapon.
double sidegrade_score(const ItemDef& def);
double sidegrade_budget(const ItemDef& def);
inline constexpr double sidegrade_tolerance = 0.06;
inline constexpr double species_weapon_bonus = 0.10;

// How a species whose body doesn't show the standard armor (a Wookiee, an
// Ithorian) looks armored (docs/ARMOR.md, Species sets): its own set's piece
// for a worn slot and an armor class, shown in place of a piece of that class
// worn there. Not an item: a catalog [species_armor] section.
struct SpeciesArmorLook {
    Species species = Species::human;
    std::string armor_class;   // light, medium or heavy
    std::string slot;          // a worn slot
    std::string set_name;      // "Kashyyykian Hunting"
    std::string model_path;    // like an item's: {g}, comma-separated (a pair of bracers)
    std::string swg_template;  // its Galaxies objects, one a model, for the exporter
};

// One of a character's up to 5 saved loadouts.
struct CharacterLoadout {
    int slot_index = 0;
    std::string name = "Loadout 1";
    uint64_t primary_id = 0;
    uint64_t sidearm_id = 0;
    uint64_t secondary_id = 0;
    std::map<std::string, uint64_t> gear_ids;        // worn slots, deflector_shield, ammo, mount
    std::map<std::string, uint64_t> appearance_ids;  // the cosmetic override: worn slots, shown over the gear
    // The cosmetic override's hidden slots (bug report 318): worn slots, or
    // full_body, where nothing is drawn, neither the gear's piece nor the
    // override's (hiding wins over an override item, which stays). What's
    // under shows, as with nothing worn there; the gear still counts.
    std::set<std::string> appearance_hidden;
    // Its Companion Slot: a companion from the datapad (its id), or none.
    std::string companion;

    friend bool operator==(const CharacterLoadout&, const CharacterLoadout&) = default;
};

// One of a character's up to 5 ship loadouts (docs/SHIPS.md): a chassis and
// a part in each ship_part_slots slot (by slot name; missing: none).
struct ShipLoadout {
    int slot_index = 0;
    std::string name;  // blank: unnamed, its chassis names it (ship_loadout_names)
    uint64_t chassis_id = 0;
    std::map<std::string, uint64_t> part_ids;

    friend bool operator==(const ShipLoadout&, const ShipLoadout&) = default;
};

// A glob with '*' for any run of characters ("armor_bone_*").
bool id_glob_match(std::string_view pattern, std::string_view text);
// Weapons (not medpacks or jump packs), armor and Deflector Shields: what
// weaponsmiths and armorsmiths make.
bool is_smith_gear(const ItemDef& def);
// Whether a gear vendor sells it, for its CostCredits: anything priced but a
// city's blueprint and what one teaches (of the smiths' gear, the basics and
// what no crafter makes, like the Katarn), a Sabacc card or decor (an
// Architect's, or a drop: docs/BLUEPRINT_SOURCES.md), or a quartermaster's
// ware (Quartermaster = yes).
bool gear_vendor_sells(const ItemDef& def);
// Whether a flight instructor's ship dealer sells it (docs/SHIPS.md Part 7): a
// chassis with a Credits price alone. A faction chassis also costs Faction
// Points, and only its quartermaster sells it.
bool ship_dealer_sells(const ItemDef& def);
// A Sabacc card's finer copies (docs/SABACC.md). Each card in the catalog
// is Flawed (white): those are sold and given. The catalog makes three
// copies of each, "<id>_silvered" (Standard, green), "<id>_gilded" (Fine,
// blue) and "<id>_prismatic" (Exceptional, purple), that play the same but
// shine silver, gold or rainbow at the table. No one sells them: the open
// world's outlaws and troopers drop them (roll_sabacc_drop, loot.h).
struct SabaccFinish {
    ItemGrade grade;
    std::string_view suffix;  // its id's: "silvered"
    std::string_view name;    // before the card's name: "Silvered"
    std::string_view look;    // its description's: "shines silver"
};
inline constexpr std::array<SabaccFinish, 3> sabacc_finishes{{
    {ItemGrade::standard, "silvered", "Silvered", "shines silver"},
    {ItemGrade::fine, "gilded", "Gilded", "shines gold"},
    {ItemGrade::exceptional, "prismatic", "Prismatic", "shimmers in every colour"},
}};
// The offer a quartermaster of `town` makes for a Sabacc card (its town
// key, as net::Quartermaster::town has it); null if it doesn't sell it.
const ItemDef::Offer* find_offer(const ItemDef& def, std::string_view town);
// The schematics a blueprint teaches (its Teaches, comma-separated).
std::vector<std::string> blueprint_teaches(const ItemDef& def);
// Credits for each Faction Point a war faction's quartermaster ware was
// priced at before it moved to credits (the owner, 2026-12-28): its finished
// gear's, its Sabacc emblems', the flight jacket's.
inline constexpr int64_t credits_per_faction_point = 50;
// What a city blueprint costs at a standing, in credits (a whole armor set's
// twice as much).
int64_t city_blueprint_cost(RepTier rank, bool armor_set);
// What a city's [offer] costs at a standing when it names no Cost and its
// item no CostCredits: a look (a Dye Formula, a native's bodysuit), at what a
// blueprint cost until 2026-12-28 (city_blueprint_cost went x5 then; looks
// didn't).
int64_t city_offer_cost(RepTier rank);
// Finished gear from a quartermaster (docs/CRAFTING.md, Finished gear): one
// weapon, armor piece or Deflector Shield its blueprint `bp` teaches, Standard,
// at `mark`, in credits. A quarter of the blueprint's price (a set's: of half
// of it, as a set's blueprint costs twice), times mark_scale, to the nearest
// 10; a war faction's blueprint's price is in Faction Points, so its gear's is
// that figure x credits_per_faction_point.
int64_t quartermaster_gear_cost(const ItemDef& bp, int mark);

// Dyes (docs/CRAFTING.md, Dyes; game/items/dyes.ini): a color a dyer learns
// from its Dye Formula (an item the catalog makes, dye_item_id), which
// unlocks every palette entry that counts as it (dye_palettes.ini). Known:
// every dyer knows it. A Faction's formula is its faction quartermaster's,
// for CostFactionPoints at Rank.
struct DyeColor {
    std::string id;
    std::string name;
    std::array<uint8_t, 3> rgb{};
    bool neutral = false;
    bool known = false;
};
// A learned color's entry in the crafter's learned list (beside the
// blueprints' schematics, CraftingSync's): "dye:crimson". A formula's
// Teaches is it.
inline constexpr std::string_view dye_learned_prefix = "dye:";
std::string dye_learned_id(std::string_view dye_id);
// A color's formula: "dye_crimson".
std::string dye_item_id(std::string_view dye_id);

// An item id that was shipped and is no longer in the catalog
// (game/items/retired_items.ini, [retired]; the owner, 2026-12-29, report
// 349). A saved item of it, wherever it's kept, becomes ReplacedBy (the same
// row, its grade, Mk and name kept), or is taken away and its RefundCredits
// or RefundFactionPoints (each, times its quantity) given its owner, told
// once in chat. An id that's neither in the catalog nor retired is kept as
// it is (a "Retired item" the player can destroy) and the server warns of
// it. items_test checks every id in game/items/shipped_item_ids.txt is one
// or the other.
struct RetiredItem {
    std::string id;
    std::string name;         // what it was called ("Blueprint: Chitin Armor")
    std::string reason;       // why it went, for the notice
    std::string replaced_by;  // a catalog id; empty: refunded
    int64_t refund_credits = 0;
    int64_t refund_faction_points = 0;
};

// What a weapon alone does ([signature], docs/WEAPONS.md, Signatures): an award,
// hero or special unit's weapon hits about as hard as standard issue, and has
// this instead. Its `perk` runs as a trainer's triggered perk does, for that
// weapon only; none where the item's own numbers do it (a piercing beam).
struct WeaponSignature {
    std::string id;
    std::string name;
    std::string description;  // for the tooltip and the wiki
    std::optional<TriggeredPerk> perk;
};

class ItemCatalog {
public:
    // A catalog file; its [include] Path = <file> sections (relative to it)
    // are read with it. Besides [item]s: [basic] Items = <id globs> marks the
    // basics, and each [blueprint] (Town, Group or Faction; Rank, Items =
    // <id globs>, Name, Cost) makes a quartermaster's blueprint item, named
    // "Blueprint: <Name>", that teaches the matching items' schematics
    // (sch_<id>), its id bp_<item id> (a set's glob armor_bone_*:
    // bp_armor_bone). A Faction's costs Faction Points (Cost, required).
    void load(const std::filesystem::path& catalog_ini, const std::filesystem::path& bf2_items_dir = {});

    const ItemDef* find(std::string_view id) const;
    // A retired id's entry ([retired], RetiredItem); nullptr for one that
    // isn't retired, or is in the catalog (the catalog's item wins).
    const RetiredItem* retired(std::string_view id) const;
    const std::vector<RetiredItem>& retired_items() const { return retired_; }
    // The guild factions ([group]s), and one by id; nullptr if none.
    const std::vector<ReputationGroup>& groups() const { return groups_; }
    const ReputationGroup* group(std::string_view id) const;
    const std::vector<ItemSet>& item_sets() const { return item_sets_; }
    const ItemSet* item_set(std::string_view id) const;
    const std::vector<ItemDef>& all() const { return items_; }
    // A [hit_effect] section's effect by its Id; nullptr if there's none.
    const HitEffect* hit_effect(std::string_view id) const;
    // A [signature] section's by its Id; nullptr if there's none.
    const WeaponSignature* signature(std::string_view id) const;
    const std::vector<HitEffect>& hit_effects() const { return hit_effects_; }
    const std::vector<SpeciesArmorLook>& species_looks() const { return species_looks_; }
    // A species' own piece for a slot and an armor class; nullptr if it has none.
    const SpeciesArmorLook* species_look(Species species, std::string_view armor_class, std::string_view slot) const;
    // Dye colors ([dye]s, in file order), one by id, and the color a palette's
    // entry counts as (nullptr: none, or past the entries [dye_palette] lists).
    const std::vector<DyeColor>& dyes() const { return dyes_; }
    const DyeColor* dye(std::string_view id) const;
    const DyeColor* dye_at(std::string_view palette, int index) const;
    // A palette's entries' color ids ([dye_palette] Colors); nullptr if it has none.
    const std::vector<std::string>* dye_palette(std::string_view palette) const;

    WeaponDef resolve_weapon(const ItemDef& def, ItemGrade grade = ItemGrade::standard, int mark = 0) const;
    // (`couture`: a Couturier's Exceptional piece of Doctor's or Force garb,
    // its grade's step twice over: docs/TAILORING.md.) An armor piece's or
    // Deflector Shield's Mk health goes on its Max Health line, times its
    // grade (mark_health); a shield's is a share of `shield_reference`, the
    // health before marks of what's worn with it (0: a medium kit's).
    Gear resolve_gear(const ItemDef& def, ItemGrade grade = ItemGrade::standard, int mark = 0,
                      bool couture = false, double shield_reference = 0) const;
    // A character loadout as fought with. An ammo slot holding a counted
    // ammo (is_counted_ammo: any standard one, an effect heavy one) gives
    // its guns that ammo's pool (its stack's quantity); empty or plain
    // heavy, the pool is -1: each gun's own load, as Battlefront's. (A
    // player's empty Std Ammo slot is a pool of 0 instead: the server's
    // require_standard_ammo.)
    Loadout build_loadout(const CharacterLoadout& cl, std::span<const ItemInstance> inventory, Species species) const;
    // An owned item's def, tuned by the modules crafted into it (item_modules;
    // those that don't fit it, or the catalog lacks, do nothing).
    ItemDef tuned(const ItemDef& def, const ItemInstance& inst) const;

private:
    std::vector<ItemDef> items_;
    std::map<std::string, size_t, std::less<>> index_;
    std::vector<HitEffect> hit_effects_;
    std::vector<WeaponSignature> signatures_;
    std::vector<ReputationGroup> groups_;
    std::vector<ItemSet> item_sets_;
    std::vector<SpeciesArmorLook> species_looks_;
    std::map<std::string, WeaponDef, std::less<>> bf2_bases_;
    std::vector<DyeColor> dyes_;
    std::map<std::string, std::vector<std::string>, std::less<>> dye_palettes_;
    std::vector<RetiredItem> retired_;
};

// Whether a dyer may put `dye` (a query string, dye_values_ok's) on `piece`:
// each value its piece's own default, or an entry of a color they know (a
// Known one, or one `learned` lists, dye_learned_id). A variable or piece the
// catalog has no dye data for takes anything. `refused`: the first color
// they don't know.
bool dye_allowed(const ItemCatalog& catalog, const ItemDef& piece, std::string_view dye,
                 std::span<const std::string> learned, const DyeColor** refused = nullptr);

// A jetpack (Archetype = gadget, Gadget = jetpack, hero_jetpack or
// dark_jumppack): in the tactical slot, it's what shows on the back.
bool is_jetpack(const ItemDef& def);

// The models a loadout shows (comma-separated, game/imported_assets/-relative;
// "override:<path>" for a bodysuit): its gear's worn slots, each shown as
// what its cosmetic override has there instead, if anything; or the
// override's bodysuit, in place of all of them. A slot in the override's
// appearance_hidden shows nothing (a hidden full_body: no bodysuit, the
// pieces show). In a slot this species
// doesn't show, its own piece of the worn piece's armor class
// (species_look), if it has one; else nothing; but a piece cut for this
// species (its own clothing) shows wherever it's worn. A painted piece's models carry
// its paint as a query ("armor/katarn/chest_m.gltf?index_color_1=1&..."): its
// own scheme, else its "neutral" one; then its dye, if it's dyed; a bodysuit's
// too ("override:characters/swg_battle_droid/swg_battle_droid.gltf?index_texture_1=3&...").
// What a shown robe covers (its legs) isn't drawn. A jetpack in its tactical
// slot (is_jetpack) takes the back: the back slot's piece, gear's or the
// override's, isn't shown, and the jetpack's Back prop is, as "prop:<id>"
// (last). A bodysuit shows alone still.
std::string resolve_worn_models(const ItemCatalog& catalog, const CharacterLoadout& cl,
                                std::span<const ItemInstance> inventory, Species species, Gender gender);

// What a new character of a species starts in (ensure_starter_kit): item ids
// of a chest, leggings and boots piece. A tunic, pants and boots; a Wookiee's
// or an Ithorian's own shirt and trousers instead (no boots: their feet show).
std::vector<std::string_view> starter_clothes(Species species);

// The starting gear a player picks in the character creator (2026-12-24):
// a primary weapon type, an armor weight and a sidearm. It only decides
// what a new character starts with (ensure_starter_kit); nothing is locked
// in, and any character can use any weapon or armor later. Each option's
// items are the basics (city_quartermasters.ini [basic]) where there is
// one: what any crafter makes and gear vendors sell.
struct StarterPiece {
    std::string_view slot;  // the loadout slot it's worn or held in
    std::string_view item;  // catalog id
};
struct StarterOption {
    std::string_view id;     // what the creator sends ("carbine", "heavy", "pistol")
    std::string_view label;  // what it shows
    std::vector<StarterPiece> pieces;
};
// carbine (the default), rifle, scattergun, sniper, launcher, melee (two-handed).
const std::vector<StarterOption>& starter_primaries();
// unarmored (the default: clothes, and starter_unarmored_credits), light,
// medium, heavy (each a whole basic set).
const std::vector<StarterOption>& starter_armors();
// pistol (the default), vibroblade.
const std::vector<StarterOption>& starter_sidearms();
// Starting unarmored, chosen: credits on top of the usual 500, a part of
// what the armor would have cost (a light set is about 900, a heavy 2,000).
inline constexpr int64_t starter_unarmored_credits = 750;
// What every new character has besides (ensure_starter_kit): its credits and
// Faction Points.
inline constexpr int64_t starter_credits = 500;
inline constexpr int64_t starter_faction_points = 100;

struct StarterChoice {
    std::string primary = "carbine";
    std::string armor = "unarmored";
    std::string sidearm = "pistol";
    bool chosen = false;  // the player picked (else the old kit, with no unarmored credits)
    friend bool operator==(const StarterChoice&, const StarterChoice&) = default;
};
// "launcher,heavy,vibroblade" (primary, armor, sidearm): a part that isn't
// one of the options keeps its default; empty text is no choice.
StarterChoice parse_starter_choice(std::string_view text);
std::string format_starter_choice(const StarterChoice& choice);
// The creator puts the choice in the appearance JSON it sends, as
// "starter":"<parse_starter_choice's text>" (no protocol change). Takes it
// out of `appearance` (what's left is the look alone) and returns its text,
// or "" if there was none.
std::string take_starter_choice(std::string& appearance);

// Plain clothes (starter_clothes): what a soldier with no wardrobe of its own,
// a guest, wears; only what this species' body shows. Empty if the catalog has
// none of them.
std::string plain_clothes(const ItemCatalog& catalog, Species species, Gender gender);

} // namespace swbfo::core
