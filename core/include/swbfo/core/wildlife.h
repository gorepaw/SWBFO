#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/bot.h"
#include "swbfo/core/encounter.h"
#include "swbfo/core/hub_edit.h"
#include "swbfo/core/items.h"
#include "swbfo/core/npc_special.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/resources.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

class GameServer;
class NavGrid;
class World;

enum class CreatureBehavior : uint8_t { passive = 0, herd = 1, territorial = 2, aggressive = 3 };

// A lair's look when its creature type names none (Lair =): Galaxies'
// generic pile of bones.
inline constexpr const char* default_lair_template = "object/tangible/lair/base/shared_poi_all_lair_bones.iff";
// Galaxies' fliers (admin report 293: mynocks sat sunk in Tatooine's sand to
// their wings) hover in all their clips (swgtool's export_person gives them
// their hover and fly clips, as Galaxies' animation tables do), their body
// held up over their feet, which stay on the ground: where they walk, and
// where a blade reaches them. Their middle's height over their feet (m, at
// their look's size: idle, as exported), by their look (an object/mobile
// template); 0 for one that walks. Measured from game/imported_assets'
// exports (game/tests/flier_hover_test.gd checks them).
double creature_hover(std::string_view template_path);
// Where a flier's hit volume `height` high starts over its feet, its body's
// middle `hover` up (NpcCombatSpec::hit_lift): round its middle, never
// under its feet. 0 for one that walks.
inline double creature_hover_lift(double hover, double height) {
    return hover > 0 ? std::max(0.0, hover - 0.5 * height) : 0.0;
}

// A lair, as Galaxies': a den its creatures come from, to be destroyed
// (docs/LEGACY.md's destroy missions). ASSUMPTIONs: its health is its
// creatures' LairHealth (else six times one of them), it's worth three of
// them, and it stands again (its creatures with it) five minutes after.
inline constexpr double lair_health_factor = 6.0;
inline constexpr int64_t lair_xp_factor = 3;
inline constexpr double lair_respawn_seconds = 300.0;
// A lair's den as it's drawn: what a shot (or a blast) meets of it, an
// upright cylinder round its middle (bug reports 163 and 164: every den was
// 1.5 m round and 1.5 m high, so the ronto's, bantha's or dewback's pile of
// boulders, 22 m across and 8.7 m high, took only the shots that found a
// little spot among its rocks). The sizes are its look's, measured from the
// exported models (the radius taking in nine tenths of what stands above
// the ground); `below`, how far it reaches under the ground at its middle,
// where a slope falls away under its rocks (no more than its radius).
struct LairDenSize {
    double radius = 1.5;
    double height = 1.5;
    double below = 0;
};
// A den's size by its look (an object/tangible/lair template); one not
// measured, or smaller, is 1.5 m round and high, as every den was before.
LairDenSize lair_den_size(const std::string& lair_template);

struct CreatureArchetype {
    std::string id;
    std::string name;
    std::string template_path;
    std::string lair_template = default_lair_template;  // its lair's look (Lair: an object/tangible/lair template)
    double lair_health = 0;  // LairHealth; 0: lair_health_factor times its own
    int tier = 1;
    int level = 1;  // its combat level (Level; else tier_level(Tier))
    CreatureBehavior behavior = CreatureBehavior::passive;
    // Pack (bug report 244): when one is hit, or goes for someone, its pack
    // mates near it join in (WorldPopulation::alert_pack), as Galaxies' PACK
    // and HERD creatures did: most kinds, SWGEmu's mobiles say. Pack = no: it
    // fights alone (a durni, a nightspider). A passive kind flees alone either way.
    bool pack = true;
    double health = 120;
    double walk_speed = 2.6;
    double run_speed = 6.0;
    double radius = 0.6;
    double height = 1.2;
    // Nose to tail (m), hit along its facing (an eopie's 5.7 m: a row of
    // its radius's cylinders); 0, as wide as it's long (one).
    double length = 0;
    // A flier's (admin report 293): how high its body's middle hovers over
    // its feet (m), Hover; else creature_hover(its Template); 0: it walks.
    double hover = 0;
    double damage = 14;
    double attack_range = 2.4;
    double attack_cooldown = 1.4;
    double aggro_radius = 18;
    double leash_radius = 70;
    double respawn_time = 25;
    int64_t xp_reward = 50;
    std::string loot_table;
    // Boss = yes: a named elite or lair boss, who may carry rare jewelry
    // (roll_jewelry_drop, loot.h).
    bool boss = false;
    // A miniboss (make_minibosses, admin report 387): an open-world boss.
    bool miniboss = false;
    // Specials = its Galaxies special attacks, as SWGEmu's mobiles name them
    // (npc_special.h: knockdownattack, mildpoison, creatureareaattack...).
    std::vector<std::string> specials;
    // Resists = <damage type> <share>, ...: what it takes of each (docs/DUNGEONS.md, E3).
    std::array<double, damage_type_count> taken{1, 1, 1, 1, 1, 1};
    // Spit = what it spits, Galaxies' creature weapon (spit_small_yellow,
    // spit_spray_toxicgreen: npc_specials.ini's [spit]s), with its
    // creaturerangedattack special; empty: none.
    std::string spit;
    // Meat, Hide, Bone (and their Amounts): what its body gives when
    // harvested (docs/MATERIALS.md, tools/swg/creature_resources.py). Empty:
    // anything (a droid's: salvaged instead).
    std::vector<BodyResource> body;
};

struct LairSpawn {
    std::string type_id;
    Vec3 position;  // game space
    double radius = 25;
    int count = 4;
    std::optional<double> height;  // Height (game y): on the floor at or below it (a cave's), not the terrain
    // Den = no: no den to destroy, its creatures always come back (a
    // dungeon's: the Bio-Lab's escaped creatures, docs/DUNGEONS.md, D2).
    bool den = true;
    // A quest-only foe's (QuestBook::gate_spawns): only players on its steps, and their group, see it.
    std::shared_ptr<const QuestGate> gate;
    // How many of its `count` are alphas (thin_big_packs, admin report 383):
    // the first so many, each counting as two for quests and paying as two.
    int veterans = 0;
};

// What a lair's creatures stand for (an alpha as two: LairSpawn::veterans).
inline int lair_worth(const LairSpawn& lair) {
    const int count = std::max(0, lair.count);
    return count + std::clamp(lair.veterans, 0, count);
}

struct BanditArchetype {
    std::string id;
    std::string name;
    std::string template_path;
    std::string gang = "Bandits";
    std::string faction;  // a faction trooper's ("imperial", "rebel", "republic", "separatist": faction_troops.ini); empty: a bandit
    int tier = 1;
    int level = 1;  // its combat level (Level; else tier_level(Tier))
    double health = 220;
    BotSkill skill;
    std::string weapon_id = "wp_rifle_e11";
    double aggro_radius = 35;
    double leash_radius = 85;
    double respawn_time = 30;
    int64_t xp_reward = 90;
    std::string loot_table;
    // Surrenders = yes: beaten, it gives up (GameServer::NpcCombatSpec::surrenders).
    bool surrenders = false;
    // Boss = yes: a named elite, who may carry rare jewelry (roll_jewelry_drop, loot.h).
    bool boss = false;
    // A miniboss (make_minibosses, admin report 387): an open-world boss.
    bool miniboss = false;
    // Specials = its Galaxies special attacks (SWGEmu's names, ranked:
    // headshot2, melee1hdizzyhit1, forcelightningcone1), those its weapon
    // can use (npc_special.h: a shot's ride on its next shot).
    std::vector<std::string> specials;
    // Resists = <damage type> <share>, ...: what it takes of each (docs/DUNGEONS.md, E3).
    std::array<double, damage_type_count> taken{1, 1, 1, 1, 1, 1};
};

struct CampSpawn {
    std::string name;
    Vec3 position;  // game space
    double radius = 22;
    std::vector<std::string> members;
    bool missions = true;  // mission terminals may send players here (Missions = no: a quest's, e.g. a boss)
    // Height (game y): its members stand on the floor at or below it, not on
    // the terrain (a bunker's rooms under the ground).
    std::optional<double> height;
    // Its quest-only foes' (QuestBook::gate_spawns), by member type id: only
    // players on their steps, and their group, see them.
    std::map<std::string, std::shared_ptr<const QuestGate>> gates;
    // What each member (by index, as `members`) stands for: 2 for a veteran
    // (thin_ranged_packs, admin report 380), who counts as two for quests
    // and pays as two. Empty, or past its end: 1 each.
    std::vector<int> worth;
};

// What a camp's member stands for (CampSpawn::worth): 1, or a veteran's 2.
inline int camp_member_worth(const CampSpawn& camp, size_t member) {
    return member < camp.worth.size() ? std::max(1, camp.worth[member]) : 1;
}

// Fewer but tougher (admin report 380: "humanoid ranged enemy packs
// especially indoors sometimes need to have fewer but tougher enemies, and
// more variety of equipment and/or behaviors within the pack"). A camp's
// outlaws of one kind with guns (not bosses, not blades) are put in fewer
// bodies: of n, ceil(n x keep) stand, the share pack_keep_indoors in a cave's
// or a building's rooms (a Height) and pack_keep_outdoors out of doors; as
// many of them as it takes are veterans (CampSpawn::worth 2) so the camp
// stands for as many as before. A veteran has twice its kind's health, its
// gun hits veteran_damage times as hard, it counts as two for a quest's kill
// step (KillTags::worth) and pays twice: experience, credits and loot. So a
// step's Count is still met by clearing the camp (QuestBook::fit_spawns, run
// before this). Docs: docs/NPC_ABILITIES.md, "Outlaw packs".
inline constexpr double pack_keep_indoors = 0.6;
inline constexpr double pack_keep_outdoors = 0.75;
inline constexpr double veteran_damage = 1.25;
// Whether a kind fights with a gun (its Weapon a pistol, carbine, rifle or
// heavy weapon), not a blade or a saber.
bool bandit_ranged(const BanditArchetype& type);
struct WorldSpawns;
// Thins a planet's camps (after QuestBook::fit_spawns, before the world is
// populated). What it thinned, as "camp <name> at x z: 8 -> 5 (3 veterans)".
std::vector<std::string> thin_ranged_packs(WorldSpawns& spawns);

// Each gun in a camp of two or more of them (bosses and blades aside) has a
// part in the fight (admin report 380: "them not all moving as a single unit
// because they have the same gear and behaviors as eachother"), by its order
// among them: rifleman, skirmisher, grenadier, rifleman, medic, skirmisher,
// rifleman, grenadier, and round again (one medic a camp). ASSUMPTIONs, to tune:
//   rifleman    holds 12-28 m off (half its FireRange) while it sees them,
//               strafes little, rolls seldom, slower on the trigger (+0.5 s)
//   skirmisher  a pistol (an outlaw's DH-17; a trooper or a gang with its
//               own kind of gun keeps it), closes to 7 m, strafes and rolls
//               most, quick (+0.2 s)
//   grenadier   holds 16 m, slow (0.6 pace), no rolls, slowest on the
//               trigger (+0.9 s); throws a thermal detonator now and then
//               (npc_specials.ini's outlaw_thermal_detonator: a marked spot,
//               2 s to get off it)
//   medic       holds 18 m, mends the worst hurt of its side near it now and
//               then (outlaw_field_aid), +0.6 s
// A lone gun, a boss and a blade fight as before (closing to 10 m).
enum class PackRole : uint8_t { none = 0, rifleman, skirmisher, grenadier, medic };
PackRole pack_role(size_t order, size_t guns);
const char* pack_role_name(PackRole role);
// Its fighting skill in that part, from its kind's (`fire_range` and all).
BotSkill pack_role_skill(const BotSkill& base, PackRole role);
// The special a part has besides its kind's ("": none).
const char* pack_role_special(PackRole role);
// How long after a campmate is hit or killed one in a part turns on whoever
// did it (before: all at once): seconds, and `spread` more at random. Its own
// hurt, or someone it sees first, it turns on at once (its reaction aside).
double pack_role_alert_delay(PackRole role, double spread);

struct WorldSpawns {
    std::vector<CreatureArchetype> creatures;
    std::vector<LairSpawn> lairs;
    std::vector<BanditArchetype> bandits;
    std::vector<CampSpawn> camps;
    // Boss fights (docs/DUNGEONS.md, E2): the hub runs them (Encounter).
    std::vector<EncounterConfig> encounters;
    // Their wards' kinds ([ward_type]): an encounter's Ward lines name them.
    std::vector<WardType> wards;
    // What the types' Specials name (game/hubs/npc_specials.ini, the hub's).
    NpcSpecialBook specials;
    // Where each lair and camp is written (the placement editor's,
    // docs/HUB_EDITOR.md): HubPlaceKind::lair and camp, by index.
    std::vector<HubSource> sources;
};

WorldSpawns load_world_spawns(const std::filesystem::path& path);

// Faction troopers (faction_troops.ini, which every planet's hub loads) come up
// to the planet they're sent at (2026-12-07). A trooper of tier t fights at
// the planet's lowest outlaw level + t - 1 (planet_bandits: the planet's own,
// bosses aside), never below its own Level. Its health and XP grow with it as
// the planets' outlaws' do, in proportion to 15 + level, measured from level 4
// at least (Tatooine's, which the troopers were made for). A planet with no
// outlaws leaves them as they are.
void scale_troops_to_planet(std::vector<BanditArchetype>& troops,
                            const std::vector<BanditArchetype>& planet_bandits);

// The combat level a tier's creatures and bandits fight at when their type
// gives no Level: tier 1 level 1, tier 4 level 10, about what the towns'
// quests ask of their planets' tiers. A type a quest sends players after has
// the quest's Level written in (the Legacy's foes, the Galaxies levels of
// docs/LEGACY.md). A lair's or camp's mission suits its members' levels.
inline int tier_level(int tier) { return 1 + 3 * (tier - 1); }

// A pack's reach (bug report 244): one of a pack turning on someone calls
// its mates within this of it, and they theirs, so a group standing together
// comes as one (a shot from out past their AggroRadius too). Its mates are
// its lair's, and out of doors its kind's from a lair beside it (within twice
// this of the one that called).
inline constexpr double pack_assist_radius = 30.0;
// The most pack mates one pull wakes besides the one hit or that noticed
// someone (the nearest of those its call reaches), so a lair grown big for a
// quest (Mos Eisley's kreetles, eight for Bug Hunt) or two lairs side by side
// never come all at once: the balance simulator's level-2 pistol cleared 84%
// of pulls of five and 38% of eight (2026-12-23). Only a creature turning on
// someone calls: hitting one already fighting calls no more.
inline constexpr int pack_pull_most = 3;

// Attack slots (admin report 386: "we need to figure out how to slow the
// pace of npc encounters"; the owner, 2026-12-31: "do A and B"). At most
// attack_slots of the wild's outlaws and creatures attack one player at
// once; a player's companions share their owner's slots (a pet doesn't let
// three more at its owner). The rest stay in the fight but hold off, out of
// reach and in cover, without shooting, biting or using a special; one
// takes a slot as it frees: its holder dead, gone (asleep, retired), home
// (leashed), after someone else, or attack_slot_idle_seconds without a shot
// or a bite at them (then it waits attack_slot_rest_seconds before taking
// another). A boss (Boss = yes, or a Ranger's quarry) always attacks and
// takes none. Not in an instance: a dungeon's fights are tuned as they are.
inline constexpr int attack_slots = 3;
inline constexpr double attack_slot_idle_seconds = 6.0;
inline constexpr double attack_slot_rest_seconds = 2.0;
// While it waits for a slot, a gun holds at least this far off (to 0.9 of
// its reach) and a creature this far (or 3 m past its bite's reach, if more).
inline constexpr double attack_slot_hold_gun = 18.0;
inline constexpr double attack_slot_hold_creature = 6.0;

// How far a fight takes a creature or outlaw from its lair or camp out of
// doors (bug report 299: a dewback shot from a sniper's range turned for home
// 80 m out). Its type's LeashRadius, or this if more: 100 m past the
// DLT-20A's reach (300 m, the longest of the rifles and carbines the shops
// and crafters make; the E-11's 240), so whoever shoots it from as far as
// their gun carries is run down, and a pull still can't drag it across the
// map. Measured from its lair's or camp's middle. A cave's or building's
// rooms (a Height) and an instance keep their types' own, as do an
// encounter's spawns (WorldPopulation::set_chase_leash).
inline constexpr double open_world_chase_leash = 400.0;
// A creature or outlaw after someone gives up and goes home (healing as it
// goes, whole once there) when for this long it hasn't been hurt, hasn't hit
// or shot at them (in its reach, a spitter in its spit's, an outlaw seeing
// them in its range) and hasn't got any closer to them (bug report 299): a
// target it can't reach (up on a rock, behind a wall) or that outruns it.
inline constexpr double chase_give_up_seconds = 30.0;

// Open-world creature tuning (2026-12-07 playtest: early creatures' bites too
// soft). A creature's bite is its type's Damage times creature_bite_factor(level):
// twice it to level 10, easing to 1.25x by level 40 and on.
// Boss creatures are bigger (bug report 172): a Ranger's quarry, and a type
// with Boss = yes at an outdoor lair (one with no Height: a cave's rooms keep
// theirs) or in a quest's ambush out of doors. A dungeon encounter's (placed
// in its rooms, hand-tuned) keep their size. The smaller the kind, the more
// it grows: by the square root of boss_target_size over its size (its
// height, or half its length if that's more), between boss_least_growth and
// boss_most_growth, and never past boss_largest_size. A worrt (0.4 m) 2.5x,
// a womp rat (2 m long) 2.45x, a bantha 1.32x, a rancor 1.1x, a krayt (29 m
// long) 1.1x. Its body grows to match: where it's hit, what it bumps into,
// its bite's reach and where it bites and spits from, and how it's drawn
// (EntityState::scale).
inline constexpr double boss_target_size = 6.0;    // m
inline constexpr double boss_least_growth = 1.1;
inline constexpr double boss_most_growth = 2.5;    // (EntityState::scale's percent byte holds up to 2.55)
inline constexpr double boss_largest_size = 16.0;  // m
inline double creature_size(const CreatureArchetype& c) { return std::max({c.height, 0.5 * c.length, 0.2}); }
inline double boss_growth(const CreatureArchetype& c) {
    const double size = creature_size(c);
    const double grow = std::clamp(std::sqrt(boss_target_size / size), boss_least_growth, boss_most_growth);
    return std::min(grow, std::max(1.0, boss_largest_size / size));
}

// Big creatures in fewer, tougher packs (admin report 383: "these kinds of
// big creatures should also come in smaller packs of more powerful
// individuals"), as thin_ranged_packs does outlaws. A big creature is a kind
// at least big_creature_size (creature_size: its height, or half its length
// if more), not a boss and not a droid or other machine (the owner,
// 2026-12-30: mechanical_look of its Template, as what salvages rather than
// harvests is told; a binary load lifter, an AT-ST): a gronda (3 m), a bantha (3.45 m), a dewback, an
// eopie, a ronto, a rancor, a kimogila, a krayt and a dragonet; not a kaadu
// (2.4 m), an arachne, a squill, a womp rat or a kreetle. Of a lair's
// n, ceil(n x big_pack_keep) stand (never fewer than half), and as many of
// them as it takes are alphas (LairSpawn::veterans) so the lair stands for
// as many as before: 16 dragonet runts are 10 (6 alphas), 8 are 5 (3), 4 are
// 3 (1), 2 stay 2. An alpha is named "Alpha <its kind>", is alpha_growth
// bigger (drawn, hit and reaching), has twice its kind's health, bites
// veteran_damage times as hard, counts as two for a quest's kill step and
// pays twice (experience, loot, its companion's share). Its den and a
// lair's mission are as before. Run after QuestBook::fit_spawns. Docs:
// docs/NPC_ABILITIES.md, "Big creatures".
inline constexpr double big_creature_size = 3.0;  // m
inline constexpr double big_pack_keep = 0.6;
inline constexpr double alpha_growth = 1.15;
bool big_creature(const CreatureArchetype& c);
// What it thinned, as "lair of <type> at x z: 16 -> 10 (6 alphas)".
std::vector<std::string> thin_big_packs(WorldSpawns& spawns);

// Named enemies are minibosses (admin report 387: "any named enemies could
// be like minibosses"; the owner, 2026-12-31: "make named enemies minibosses
// too"). A miniboss is an open-world boss: a type with Boss = yes placed in
// a camp or lair that isn't a dungeon's (`dungeon_camps`, `dungeon_lairs`:
// by index, those read from a dungeons folder), or the one member of a
// quest's own camp (Missions = no) that a quest step sends players to kill
// (`quest_targets`, its type id), which is made a boss. Instances' hubs
// don't call it: a dungeon's bosses are tuned as they are. A miniboss
// (BanditArchetype / CreatureArchetype::miniboss):
// - has at least miniboss_kind_health times its campmates' kind's health
//   (their median), and miniboss_band_health times its planet's median for
//   its level band (non-boss outlaws or creatures within
//   miniboss_band_levels of its level; twice that if fewer than three are);
// - hits miniboss_damage times as hard (its gun and so its shots'
//   specials; a creature's bite and specials);
// - is miniboss_growth bigger out of doors (a creature boss's boss_growth
//   too, within boss_most_growth and boss_largest_size);
// - has its name in gold (EntityState::elite);
// - has a signature attack, telegraphed (a marked spot to get off): an
//   outlaw's miniboss_signature_gun on a clock of its own, a creature's
//   miniboss_signature_bite among its specials;
// - pays miniboss_xp times its written experience, rolls its loot table's
//   gear for sure, and counts as one, as before.
// Its escort, the other members of camps within miniboss_escort_reach of its
// own (bosses aside), lose one body for each miniboss there, never under
// half of what they were. Run before the quests are fitted, so a step that
// needs them grows them back. What it did, for the log and the audit.
inline constexpr double miniboss_kind_health = 4.0;
inline constexpr double miniboss_band_health = 3.0;
inline constexpr int miniboss_band_levels = 5;
inline constexpr double miniboss_damage = 1.25;
inline constexpr double miniboss_growth = 1.15;
inline constexpr double miniboss_xp = 3.0;
inline constexpr double miniboss_escort_reach = 30.0;
inline constexpr std::string_view miniboss_signature_gun = "miniboss_barrage";
inline constexpr std::string_view miniboss_signature_bite = "miniboss_slam";
std::vector<std::string> make_minibosses(WorldSpawns& spawns, const std::set<std::string>& quest_targets,
                                         const std::vector<bool>& dungeon_camps = {},
                                         const std::vector<bool>& dungeon_lairs = {});
// How much bigger a miniboss creature is out of doors: its boss_growth,
// times miniboss_growth, within boss_most_growth and boss_largest_size.
inline double miniboss_creature_growth(const CreatureArchetype& c) {
    const double size = creature_size(c);
    return std::max(boss_growth(c),
                    std::min({boss_growth(c) * miniboss_growth, boss_most_growth, boss_largest_size / size}));
}

// A Ranger's quarry (bug report 170) is an elite of its hunt's level, the
// hunter's Ranger level: its kind (the planet's toughest wild creature up to
// that level) grown to it as the planets' creatures grow, its health, bite
// and experience in proportion to 15 + level (as scale_troops_to_planet's
// troopers), then times these. A named elite, it rolls a boss's jewelry
// (boss_level), and its loot's Mk follows its level.
inline constexpr double quarry_elite_health = 3.0;
inline constexpr double quarry_elite_damage = 1.5;
inline constexpr double quarry_elite_xp = 3.0;
// What a kind of `kind_level` grows by to fight at `level` (15 + level in proportion).
inline double level_growth(int kind_level, int level) {
    return (15.0 + std::max(level, 1)) / (15.0 + std::max(kind_level, 1));
}

inline double creature_bite_factor(int level) {
    constexpr double low = 2.0, high = 1.25;
    constexpr int from = 10, to = 40;
    if (level <= from) return low;
    if (level >= to) return high;
    return low + (high - low) * double(level - from) / double(to - from);
}

// When a lair or camp is simulated (Stage 13). A whole planet's wildlife
// can't think all the time for a few players: a group is asleep (its living
// members out of the world, at home and healed; its dead waiting to come
// back) until a player comes within wake_radius of its edge, and goes back to
// sleep once none has been within wake_radius + sleep_margin for `linger`
// seconds and none of its members is fighting or going home.
struct PopulationActivity {
    double wake_radius = 300;   // 0: every group always awake
    double sleep_margin = 100;
    double linger = 15;
    double check_interval = 0.5;  // seconds between looks at who's near
    // A group's RespawnTime suits a busy server. With fewer players near
    // (within wake_radius of its edge) it waits longer: times
    // clamp(respawn_players / players near, 1, respawn_max_scale).
    double respawn_players = 4;
    double respawn_max_scale = 3;
};

class WorldPopulation {
public:
    WorldPopulation(GameServer& server, const World& world, const NavGrid* nav, const WorldSpawns& spawns,
                    const ItemCatalog* catalog, const std::map<std::string, uint16_t>& look_indices);

    // A catalog item's weapon (an encounter's ward's), if it is one.
    std::optional<WeaponDef> catalog_weapon(const std::string& item_id) const;

    // Before spawn_all().
    void set_activity(const PopulationActivity& activity) { activity_ = activity; }
    // Before spawn_all(): the least leash its outdoor lairs and camps (and a
    // mark's, a quarry's, an ambush's out of doors) give their own (bug
    // report 299: open_world_chase_leash). 0: their types' LeashRadius alone
    // (an instance's hub).
    void set_chase_leash(double meters) { chase_leash_ = std::max(0.0, meters); }
    void spawn_all();
    void update(double now);

    size_t creature_count() const { return creatures_.size(); }
    size_t bandit_count() const { return bandits_.size(); }
    std::vector<uint32_t> mob_entities() const;
    // The grid its creatures find their way over (none: straight lines).
    const NavGrid* nav() const { return nav_; }
    // A LairSpawn's den (spawn_all's: in the order of the spawns' lairs); 0 if none.
    uint32_t lair_den(size_t lair) const { return lair < lair_states_.size() ? lair_states_[lair].structure : 0; }
    int64_t xp_for(uint32_t entity) const;
    // What a creature's body gives (its type's Meat, Hide, Bone); empty for
    // anyone else.
    std::vector<BodyResource> body_of(uint32_t entity) const;
    std::string loot_table_for(uint32_t entity) const;
    // A humanoid foe's (an outlaw's or trooper's) combat level; 0 for a
    // creature, a lair or anything else (roll_sabacc_drop's).
    int bandit_level(uint32_t entity) const;
    // Any creature's or bandit's combat level (its type's); 0 for a lair or
    // anything else. Its loot's Mk follows it (LootTableSet::roll).
    int mob_level(uint32_t entity) const;
    // A boss's (Boss = yes on its type, creature or humanoid) combat level;
    // 0 for anyone else (roll_jewelry_drop's).
    int boss_level(uint32_t entity) const;
    // A Force-using humanoid's (a Force power among its type's Specials:
    // force*, mindblast*) combat level; 0 for anyone else
    // (roll_force_garb_drop's, docs/TAILORING.md).
    int force_user_level(uint32_t entity) const;
    // What a creature or bandit counts as for quests (empty type id: neither).
    KillTags kill_tags(uint32_t entity) const;
    // What a kill stands for (a veteran's 2, CampSpawn::worth, or an alpha's,
    // LairSpawn::veterans: its experience, credits and loot twice); 1 for
    // anyone else.
    int worth_of(uint32_t entity) const;
    // An outlaw's part in its camp's fight (PackRole::none: not one), and
    // the name of the gun it carries ("": not an outlaw).
    PackRole bandit_role(uint32_t entity) const;
    std::string bandit_weapon(uint32_t entity) const;
    // Whom an outlaw is after (0: no one, or not an outlaw).
    uint32_t bandit_target(uint32_t entity) const;
    // Attack slots (attack_slots): whether a creature or outlaw holds one
    // now, and how many of a player's (and their companions') are held.
    bool has_attack_slot(uint32_t entity) const;
    int attack_slots_held(uint32_t player) const;
    // How many may attack one player at once (attack_slots); 0: as many as
    // like (the balance simulator's and pace measurements' before).
    void set_attack_slots(int slots) { attack_slots_ = std::max(0, slots); }
    // Whether a creature or outlaw is a miniboss (make_minibosses).
    bool miniboss(uint32_t entity) const;
    // Its plain hit as written times its own factors (a veteran's, an
    // alpha's, a miniboss's), levels aside: an outlaw's gun's damage, a
    // creature's bite. 0: none of ours.
    double hit_damage(uint32_t entity) const;

    // Lairs and camps, and how many are awake; mobs asleep (out of the world).
    size_t group_count() const { return lair_states_.size() + camp_states_.size(); }
    size_t awake_groups() const;
    size_t dormant_mobs() const;
    bool lair_awake(size_t lair) const { return lair < lair_states_.size() && lair_states_[lair].awake; }
    bool camp_awake(size_t camp) const { return camp < camp_states_.size() && camp_states_[camp].awake; }
    // Whether a creature or bandit is asleep (out of the world until a player comes near).
    bool dormant(uint32_t entity) const;

    // A bounty mark (docs/PROFESSIONS.md, Bounty Hunter): a named outlaw and
    // `guards` gang members at `center`, of bandits up to `tier`, who fight
    // like any camp's but never come back once dead. Their entities, the
    // leader first; empty if there are no bandits to make them of. With a
    // `faction`, of its troopers instead (a faction terminal's destroy
    // mission), the leader named for his type when `name` is empty.
    std::vector<uint32_t> spawn_mark(const std::string& name, Vec3 center, int tier, int guards,
                                     std::string_view faction = {});
    // A Ranger's quarry (docs/PROFESSIONS.md): one named creature, an elite
    // of `level` (quarry_elite_health and the rest: bug report 170), of the
    // toughest wild kind up to that level (the weakest there is, if none
    // is; of several that are, the one its name picks, the same each time:
    // bug report 325), that never comes back once dead. Its entity, or 0 if there are no
    // creatures to make it of.
    uint32_t spawn_quarry(const std::string& name, Vec3 center, int level);
    // A quest's ambush (Legacy phase 1e): `count` of a creature or bandit
    // type (its id), 15 to 22 m from `center`, already after `target` (a
    // player). Like a mark's, their dead stay dead (retire_mark takes the
    // rest). Their entities; empty if the type is neither.
    std::vector<uint32_t> spawn_ambush(const std::string& type_id, int count, Vec3 center, uint32_t target,
                                       bool on_spot = false);
    // Whether it gives up when beaten (BanditArchetype::surrenders).
    bool surrenders(uint32_t entity) const;
    // Takes a mark's outlaws or a quarry (spawn_mark's, spawn_quarry's
    // entities) out of the world for good.
    void retire_mark(const std::vector<uint32_t>& entities);

private:
    struct CreatureMob {
        uint32_t entity = 0;
        size_t archetype = 0;
        size_t lair = 0;
        Vec3 home;
        Vec3 goal;
        double wait_until = 0;
        uint8_t pose = 0;
        double attack_pose_until = 0;
        double next_attack = 0;
        uint32_t target = 0;
        double flee_until = 0;
        double flee_turn = 0;    // radians its flight turns off straight away (a wall met)
        bool returning = false;
        double dead_since = -1;
        bool corpse_hidden = false;
        uint32_t last_seen_damage_tick = 0;
        // Where it last got somewhere, and when (moving, and not on from
        // there for a while: stuck on a wall).
        Vec3 progress_at;
        double progress_since = 0;
        bool dormant = false;  // alive, out of the world while its lair sleeps
        bool gone = false;     // a retired quarry's: out of the world for good
        // A quarry's (spawn_quarry, bug report 170): the level it fights at,
        // and its kind's bite and experience times these. 0: its kind's level.
        int level = 0;
        double damage_scale = 1.0;
        double xp_scale = 1.0;
        // How much bigger than its kind it is (a boss's: boss_growth, bug report 172).
        double size = 1.0;
        // What it stands for: an alpha's 2 (thin_big_packs, admin report 383).
        int worth = 1;
        // Its special attacks (npc_special.h): when it may use one next (0:
        // not yet fighting), each one's own cooldown, and the one it's
        // winding up (an index into its type's; -1: none), struck then.
        double next_special = 0;
        std::vector<double> special_ready;
        int pending = -1;
        double pending_at = 0;
        // Its chase (chase_give_up_seconds): whom it's after, the closest
        // it's been to them, and when it was last hurt, hit at them or got
        // closer.
        uint32_t chase_target = 0;
        double chase_closest = 0;
        double engaged_at = 0;
        std::shared_ptr<const QuestGate> gate;  // a quest-only foe's (LairSpawn::gate)
        // Attack slots: when it last bit, spat or used a special on its
        // target (or took its slot), and till when it may take none.
        double attacked_at = 0;
        double slot_rest_until = 0;
    };

    struct LairState {
        Vec3 center;
        double radius = 25;
        bool temporary = false;  // a quarry's: its dead stay dead
        Vec3 herd_anchor;
        double next_herd_move = 0;
        bool awake = true;
        double quiet_since = -1;    // when no player was last near (or -1)
        std::vector<size_t> mobs;   // indices into creatures_
        std::optional<double> floor;  // LairSpawn::height
        // Its den (a LairSpawn's: a quarry's has none): an entity to destroy,
        // standing still. While it's down, its creatures don't come back.
        uint32_t structure = 0;
        double destroyed_at = -1;
        uint32_t structure_damage_tick = 0;
        // Its creatures' leash at least (set_chase_leash; 0: their type's alone).
        double leash_floor = 0;
    };

    struct BanditMob {
        uint32_t entity = 0;
        size_t archetype = 0;
        size_t camp = 0;
        Vec3 home;
        Vec3 patrol_goal;
        double wait_until = 0;
        uint32_t target = 0;
        double lost_target_at = 0;
        // Until then it's hitting back at whoever hit it or its camp: it
        // shoots at them from further than its FireRange and holds at the
        // leash's edge instead of going home (a sniper out of reach).
        double retaliating_until = 0;
        bool returning = false;
        double dead_since = -1;
        bool corpse_hidden = false;
        uint32_t last_seen_damage_tick = 0;
        Loadout loadout;
        CombatBrain brain;
        bool dormant = false;
        bool gone = false;  // a retired mark's: out of the world for good
        double next_special = 0;  // (as a creature's)
        std::vector<double> special_ready;
        uint32_t chase_target = 0;  // (as a creature's: chase_give_up_seconds)
        double chase_closest = 0;
        double engaged_at = 0;
        std::shared_ptr<const QuestGate> gate;  // a quest-only foe's (CampSpawn::gates)
        // Admin report 380: what it stands for (a veteran's 2), its health
        // (its kind's, a veteran's twice), its part in the camp's fight and
        // the skill it fights with in it (its kind's, for PackRole::none).
        int worth = 1;
        double max_health = 0;
        PackRole role = PackRole::none;
        BotSkill skill;
        // A campmate's call it hasn't answered yet (pack_role_alert_delay):
        // whom, and when it turns on them.
        uint32_t pending_target = 0;
        double pending_at = 0;
        // Its part's special (pack_role_special, if the book has it), and
        // when it may use it next (0: not yet fighting).
        std::optional<SpecialUse> role_special;
        double role_ready = 0;
        // Attack slots (as a creature's): when it last had its target in
        // sight and reach (or took its slot), and till when it may take none.
        double attacked_at = 0;
        double slot_rest_until = 0;
    };

    struct CampState {
        Vec3 center;
        double radius = 22;
        bool temporary = false;  // a bounty mark's: its dead stay dead
        bool awake = true;
        double quiet_since = -1;
        std::vector<size_t> mobs;  // indices into bandits_
        std::optional<double> floor;  // CampSpawn::height: its members stand on the floor below it
        double leash_floor = 0;  // (as a lair's)
        // A staggered start (admin report 386): by player, the member that
        // saw them first. While it's still after them, a campmate that sees
        // them too answers its call (pack_role_alert_delay), not at once.
        std::map<uint32_t, uint32_t> spotter;
    };

    struct PlayerPos {
        uint32_t entity;
        Vec3 pos;
        Vec3 vel;
        double notice = 1;  // times how far it's noticed from (a perk's: Quiet Step)
        // Trade garb's (docs/TAILORING.md): noticed from no farther (m;
        // Heads Down), and creatures up to this level don't go for it first
        // (Beast Friend; 0: none).
        double notice_reach = 1e9;
        int beast_friend = 0;
    };

    double random_unit();
    // A point within `radius` of `center` on the ground (on the floor at or
    // below `floor` if given, else on the terrain or what stands on it).
    Vec3 random_point_around(Vec3 center, double radius, std::optional<double> floor = std::nullopt);
    const CreatureArchetype* find_creature_type(const std::string& id, size_t& out_index) const;
    const BanditArchetype* find_bandit_type(const std::string& id, size_t& out_index) const;
    // Its kind's gun; a skirmisher's a pistol (pack_role: an outlaw's whose
    // kind carries a common blaster, not a trooper's), a veteran's hitting
    // veteran_damage times as hard (`worth` 2).
    Loadout build_bandit_loadout(const BanditArchetype& arch, PackRole role = PackRole::none, int worth = 1) const;
    void update_creatures(double now);
    // creatures_[first], of a pack, has turned on `target`: its pack mates
    // near it (pack_assist_radius), and theirs near them, go for `target` too,
    // the nearest pack_pull_most of them.
    void alert_pack(size_t first, uint32_t target);
    // The level a creature fights at: its kind's, or a quarry's own (CreatureMob::level).
    int creature_level(const CreatureMob& mob) const;
    // How far its bite reaches: its kind's AttackRange, more by what its body
    // grew (CreatureMob::size: its radius, or half its length, grown).
    double creature_reach(const CreatureMob& mob, const CreatureArchetype& arch) const;
    // A creature in a fight, in reach of its target `dist` away: whether it
    // starts (or strikes with) a special attack this update.
    bool creature_special(CreatureMob& mob, const CreatureArchetype& arch, Vec3 pos, const MoveState& target,
                          double dist, double now);
    void bandit_special(BanditMob& mob, double dist, double now);
    // A humanoid's special `s` at `rank`, as it begins (bandit_special's).
    void use_bandit_special(BanditMob& mob, const NpcSpecial& s, int rank);
    // A marker's or field's circles (docs/DUNGEONS.md, E3): under its target,
    // or (Each) under every player within its Reach of `from`.
    void place_circles(uint32_t entity, const NpcSpecial& s, int rank, double raw, uint32_t target, Vec3 from);
    void update_lairs(double now);
    void update_bandits(double now);
    void update_activity(double now);
    void sleep_creature(CreatureMob& mob);
    void sleep_bandit(BanditMob& mob);
    // How many times its RespawnTime a group's dead wait (PopulationActivity).
    double respawn_scale(Vec3 center, double radius) const;
    // Attack slots (attack_slots): whose slots a target's are (a companion's:
    // its owner's); whether `entity` (after `target`) may attack this
    // update, taking a free slot if it has none (a boss always, taking
    // none); whether a holder still holds its slot in `pool` (gone idle it
    // doesn't if `idle_frees`, and rests attack_slot_rest_seconds if
    // `rest_if_idle`).
    uint32_t slot_pool(uint32_t target) const;
    bool attack_slot(uint32_t entity, uint32_t target, bool boss, double now);
    bool slot_held(uint32_t entity, uint32_t pool, double now, bool idle_frees, bool rest_if_idle);

    GameServer& server_;
    const World& world_;
    const NavGrid* nav_;
    WorldSpawns spawns_;
    const ItemCatalog* catalog_;
    std::map<std::string, uint16_t> look_indices_;
    std::vector<LairState> lair_states_;
    std::vector<CreatureMob> creatures_;
    std::vector<CampState> camp_states_;
    std::vector<BanditMob> bandits_;
    // Each type's specials (its Specials the book has), and a creature
    // type's spit (an index into the book's spits).
    std::vector<std::vector<SpecialUse>> creature_specials_;
    std::vector<std::optional<size_t>> creature_spit_;
    std::vector<std::vector<SpecialUse>> bandit_specials_;
    NpcSpecial plain_spit_;  // a spitter's plain attack at range (the book's creaturerangedattack)
    uint64_t rng_ = 0x5441544F4F494E45ull;
    double last_update_ = 0;
    PopulationActivity activity_;
    double chase_leash_ = open_world_chase_leash;
    double next_activity_check_ = 0;
    std::vector<PlayerPos> players_;  // this update's, alive
    // entity -> (bandit?, index into creatures_ or bandits_)
    std::map<uint32_t, std::pair<bool, size_t>> by_entity_;
    std::map<uint32_t, size_t> lair_by_entity_;  // a lair's den: its lair's index
    // Attack slots: by pool (a player, or a companion's owner), who holds one.
    std::map<uint32_t, std::vector<uint32_t>> slot_holders_;
    int attack_slots_ = attack_slots;
};

} // namespace swbfo::core
