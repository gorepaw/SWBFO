#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/loadout.h"

namespace swbfo::core {

class Ini;

// NPC special attacks (docs/NPC_ABILITIES.md): what Galaxies' creatures and
// humanoids used besides their plain attack (a kimogila's dizzying blow, a
// womp rat's intimidating snarl, a Nightsister's force lightning), as
// game/hubs/npc_specials.ini adapts them to Battlefront's combat: each a
// readable wind-up (its clip, its client effect), then a hit that can be
// stepped out of or dodged, leaving Galaxies' states as our effects.
//
// Ids are Galaxies' command names as SWGEmu's mobiles list them, without
// their rank ("headshot" for headshot1..3): a type's Specials name them with
// it (Specials = intimidationattack, headshot2), and each rank above the
// first hits harder (RankDamage).

// How a special reaches its victims.
enum class SpecialDelivery : uint8_t {
    melee,   // the attacker's own blow, at its reach, on whom it's after
    area,    // everyone within Radius of the attacker (a creature's area attacks)
    ranged,  // a spit: a slow bolt at whom it's after, hitting what it meets
    shot,    // a humanoid's: its weapon's next shot carries it (its bolt, its blow)
    // docs/DUNGEONS.md, E3 (a boss's):
    marker,  // a circle on the ground under whom it's after (Each: under everyone in Reach),
             // bursting after its Windup on all in its Radius (orbital strikes, red circles)
    field,   // a circle under whom it's after, burning for Duration: a pulse a second on all
             // in its Radius (fire rings, Force Storms, gas)
    heal,    // mends the most hurt of its side within its Radius (itself too), Heal of their health
    trap,    // a crystal (Look) at whom it's after, who's held there TrapTime s, then takes its
             // Damage unless they or theirs break the crystal first (TrapHealth): Banishment Crystals
    buff,    // on itself, for Duration: Reflect of the harm it takes back on who dealt it (Shared
             // Pain); Cloak = yes, out of sight and reach (Lelli Hi)
};
std::optional<SpecialDelivery> special_delivery_from_name(std::string_view name);
std::string_view special_delivery_name(SpecialDelivery delivery);

// A creature's poses (net::EntityState::pose) while it attacks: the clip
// each plays (swgtool export-people: Galaxies' cbt_..._attack_special_1 and
// _2, cbt_attack_ranged). 2 is its plain attack; 3 a humanoid's surrender.
inline constexpr uint8_t pose_attack = 2;
inline constexpr uint8_t pose_special_1 = 4;
inline constexpr uint8_t pose_special_2 = 5;
inline constexpr uint8_t pose_ranged = 6;
std::optional<uint8_t> special_clip_from_name(std::string_view name);

struct NpcSpecial {
    std::string id;    // Galaxies' command name, rank left off
    std::string name;  // as players read it ("Knockdown")
    // Also = other command names it stands for (the same blow with another
    // weapon: unarmedstun, polearmstun as melee1hstun).
    std::vector<std::string> also;
    SpecialDelivery delivery = SpecialDelivery::melee;
    uint8_t clip = pose_special_1;  // a creature's pose while it winds up and strikes
    double windup = 0.6;     // s from its tell to its hit (a shot's: how long its next shot stays armed)
    double cooldown = 12;    // s before the same attacker uses it again
    double damage = 1;       // times its plain hit (0: only its effects)
    double rank_damage = 0.15;  // more per rank above 1
    std::optional<DamageType> damage_type;  // its own (force lightning: electro); else its plain hit's
    double reach = 0;        // m: a melee's beyond the attacker's reach; a ranged's range (0: 30)
    double radius = 0;       // m: an area's around the attacker (and its body); a shot's splash around its victim
    double speed = 22;       // m/s: a spit's
    double chance = 1;       // of its states landing on each victim it hits
    // What it leaves, Galaxies' states as Battlefront has them:
    double knockback = 0;    // m/s thrown off its feet (knockdown)
    double stagger = 0;      // s staggered: can't fire, sprint, roll or jump (stun, knockdown, posture down)
    double dizzy = 0;        // s: sprinting or rolling may stumble (a short stagger)
    double blind = 0;        // s: the screen white, no HUD (a flashbang's)
    double intimidate = 0;   // s: dealing intimidate_damage_dealt of its damage
    double snare = 1;        // run_speed times this...
    double snare_time = 0;   // ...for this long
    double energy = 0;       // energy taken (Galaxies' action pool)
    // Damage over time: a share of its plain hit a second, for dot_time s
    // (poison, disease, bleeding, fire), and a disease's hold on max health.
    std::string dot;         // "poison", "disease", "bleed", "fire", "acid" (empty: none)
    double dot_damage = 0;
    double dot_time = 0;
    DamageType dot_type = DamageType::bio;
    double max_health = 1;   // while the dot lasts (a disease's)
    // E3: a field's lifetime (s); a heal's share of its patient's health; a
    // marker under everyone in Reach (Each), not only its target; and how
    // clients draw its circle (FieldHazard::kind: "strike" a flashing disc,
    // "zone_fire", "zone_storm", "zone_gas"...).
    double duration = 0;
    double heal = 0;
    bool each = false;
    std::string look;
    double spread = 0;       // m: its dot spreads to players this near (Green Fire)
    double trap_health = 0;  // a trap's crystal
    double trap_time = 0;    // s held before its damage
    double reflect = 0;      // a buff's share of harm sent back
    bool cloak = false;      // a buff's: hidden
};

// What intimidated characters deal (Galaxies: intimidated, its target's
// blows land softer).
inline constexpr double intimidate_damage_dealt = 0.75;
// Once knocked down, a character can't be again for this long (Galaxies'
// knockdownRecovery); stunned or put down, for stagger_immunity.
inline constexpr double knockdown_immunity = 8.0;
inline constexpr double stagger_immunity = 4.0;
// Dizzy: a stumble this long, then at most once in dizzy_stumble_rest.
inline constexpr double dizzy_stumble = 0.7;
inline constexpr double dizzy_stumble_rest = 2.5;
// How often an NPC with specials uses one: one at most every this many
// seconds (plus up to half again at random), each then waiting its own
// cooldown.
inline constexpr double special_interval = 7.0;

// What a creature spits (Galaxies' creature weapons: creature_spit_small_
// yellow...), as its client's combat_effects_ranged table draws it: its bolt
// and where it hits (particles), and the client effects whose sounds it
// fires and lands with. A spit's bolt is told to clients as weapon
// spit_weapon_base + its index (net::BoltState::weapon).
struct CreatureSpit {
    std::string id;          // "spit_small_yellow"
    std::string bolt;        // appearance/pt_spit_yellow_sm.prt
    std::string hit;         // appearance/pt_slg_1_hit_creature.prt
    std::string fire_effect; // clienteffect: combat_cr_spit_tooth
    std::string hit_effect;  // clienteffect: combat_cr_spit_tooth_impact
};
inline constexpr uint8_t spit_weapon_base = 0xE0;  // (below the explosion sentinels 0xFD..0xFF)
inline constexpr size_t max_spits = 0xFD - spit_weapon_base;

// A special with the rank a type names it at.
struct SpecialUse {
    size_t special = 0;  // into the catalog
    int rank = 1;
};

class NpcSpecialBook {
public:
    // game/hubs/npc_specials.ini. Throws std::runtime_error on a bad entry.
    static NpcSpecialBook load(const std::filesystem::path& path);
    static NpcSpecialBook parse(std::string_view text, const std::string& where = "npc_specials");

    const std::vector<NpcSpecial>& specials() const { return specials_; }
    const std::vector<CreatureSpit>& spits() const { return spits_; }
    // Its index in spits(), if the book has it.
    std::optional<size_t> spit_index(std::string_view id) const;
    // By its id or one it stands for (Also).
    const NpcSpecial* find(std::string_view id) const;
    // A type's Specials entry ("headshot2": headshot at rank 2), if the book
    // has it (exactly, else without its rank digits).
    std::optional<SpecialUse> resolve(std::string_view entry) const;
    // Those of a type's entries the book has (the rest, unknown, left out:
    // a Galaxies attack with nothing here, like a stance).
    std::vector<SpecialUse> resolve_all(std::span<const std::string> entries) const;

private:
    static NpcSpecialBook parse_sections_(const Ini& ini, const std::string& where);
    std::vector<NpcSpecial> specials_;
    std::vector<CreatureSpit> spits_;
};

// Its damage factor at a rank (1 + RankDamage per rank above the first).
inline double special_damage(const NpcSpecial& s, int rank) {
    return s.damage * (1.0 + s.rank_damage * double(rank > 1 ? rank - 1 : 0));
}

// The TimedEffect ids a special leaves on a character (and NpcEffect ids on
// an NPC): "npc:<state>".
inline constexpr std::string_view special_effect_prefix = "npc:";

// What clients draw on someone in a state (net::FieldState::flair's bits
// past holo flair 1 and inspired 2): Galaxies' state effects, looping on
// them while it lasts. From effect ids: a special's (npc:...) and an ammo's
// hit effects (hit:poisoned, hit:bleeding, hit:burning).
namespace state_look {
inline constexpr uint16_t stunned = 1 << 2;
inline constexpr uint16_t dizzy = 1 << 3;
inline constexpr uint16_t intimidated = 1 << 4;
inline constexpr uint16_t knocked_down = 1 << 5;
inline constexpr uint16_t poisoned = 1 << 6;
inline constexpr uint16_t diseased = 1 << 7;
inline constexpr uint16_t bleeding = 1 << 8;
inline constexpr uint16_t burning = 1 << 9;
inline constexpr uint16_t blinded = 1 << 10;
}  // namespace state_look
uint16_t state_look_bits(std::string_view effect_id);

}  // namespace swbfo::core
