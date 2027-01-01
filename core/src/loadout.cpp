#include "swbfo/core/loadout.h"

#include <algorithm>
#include <format>
#include <cmath>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/aim_assist.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"

namespace swbfo::core {

namespace {

constexpr std::array<std::pair<std::string_view, Stat>, 47> stat_names{{
    {"max_health", Stat::max_health},
    {"run_speed", Stat::run_speed},
    {"strafe_speed", Stat::strafe_speed},
    {"sprint_factor", Stat::sprint_factor},
    {"sprint_strafe", Stat::sprint_strafe},
    {"jump_height", Stat::jump_height},
    {"acceleration", Stat::acceleration},
    {"max_energy", Stat::max_energy},
    {"energy_restore", Stat::energy_restore},
    {"energy_restore_idle", Stat::energy_restore_idle},
    {"energy_drain_sprint", Stat::energy_drain_sprint},
    {"mitigation", Stat::mitigation},
    {"mitigation_ballistic", Stat::mitigation_ballistic},
    {"mitigation_laser", Stat::mitigation_laser},
    {"mitigation_electro", Stat::mitigation_electro},
    {"mitigation_bio", Stat::mitigation_bio},
    {"mitigation_explosive", Stat::mitigation_explosive},
    {"mitigation_melee", Stat::mitigation_melee},
    {"shield_capacity", Stat::shield_capacity},
    {"shield_recharge", Stat::shield_recharge},
    {"shield_delay", Stat::shield_delay},
    {"explosion_push_resist", Stat::explosion_push_resist},
    {"healing_received", Stat::healing_received},
    {"ability_cooldown", Stat::ability_cooldown},
    {"effect_resistance", Stat::effect_resistance},
    {"roll_cost", Stat::roll_cost},
    {"ammo_saving", Stat::ammo_saving},
    {"self_blast", Stat::self_blast},
    {"stagger_resist", Stat::stagger_resist},
    {"slow_resist", Stat::slow_resist},
    {"blast_shield", Stat::blast_shield},
    {"shield_overcharge", Stat::shield_overcharge},
    {"notice", Stat::notice},
    {"slide_time", Stat::slide_time},
    {"roll_chain", Stat::roll_chain},
    {"charge", Stat::charge},
    {"radar_quiet", Stat::radar_quiet},
    {"xp_gain", Stat::xp_gain},
    {"faction_gain", Stat::faction_gain},
    {"vehicle_speed", Stat::vehicle_speed},
    {"vehicle_boost_drain", Stat::vehicle_boost_drain},
    {"damage_taken", Stat::damage_taken},
    {"max_force", Stat::max_force},
    {"force_regen", Stat::force_regen},
    {"heal_given", Stat::heal_given},
    {"doctor_cooldown", Stat::doctor_cooldown},
    {"force_power", Stat::force_power},
}};

constexpr std::array<std::string_view, damage_type_count> damage_type_names{"ballistic", "laser",     "electro",
                                                                            "bio",       "explosive", "melee"};

double& stat_value(CharacterStats& stats, Stat stat, double& jump_height) {
    MoveParams& m = stats.move;
    switch (stat) {
    case Stat::max_health: return stats.max_health;
    case Stat::run_speed: return m.run_speed;
    case Stat::strafe_speed: return m.strafe_speed;
    case Stat::sprint_factor: return m.sprint_factor;
    case Stat::sprint_strafe: return m.sprint_strafe;
    case Stat::jump_height: return jump_height;
    case Stat::acceleration: return m.ground_accel;
    case Stat::max_energy: return m.max_energy;
    case Stat::energy_restore: return m.energy_restore;
    case Stat::energy_restore_idle: return m.energy_restore_idle;
    case Stat::energy_drain_sprint: return m.energy_drain_sprint;
    case Stat::mitigation: return stats.mitigation;
    case Stat::shield_capacity: return stats.shield_capacity;
    case Stat::shield_recharge: return stats.shield_recharge;
    case Stat::shield_delay: return stats.shield_delay;
    case Stat::explosion_push_resist: return stats.explosion_push_resist;
    case Stat::healing_received: return stats.healing_received;
    case Stat::ability_cooldown: return stats.ability_cooldown;
    case Stat::effect_resistance: return stats.effect_resistance;
    case Stat::roll_cost: return m.energy_cost_roll;
    case Stat::ammo_saving: return stats.ammo_saving;
    case Stat::self_blast: return stats.self_blast;
    case Stat::stagger_resist: return stats.stagger_resist;
    case Stat::slow_resist: return stats.slow_resist;
    case Stat::blast_shield: return stats.blast_shield;
    case Stat::shield_overcharge: return stats.shield_overcharge;
    case Stat::notice: return stats.notice;
    case Stat::slide_time: return m.slide_time;
    case Stat::roll_chain: return m.roll_chain;
    case Stat::charge: return stats.charge;
    case Stat::radar_quiet: return stats.radar_quiet;
    case Stat::xp_gain: return stats.xp_gain;
    case Stat::faction_gain: return stats.faction_gain;
    case Stat::vehicle_speed: return stats.vehicle_speed;
    case Stat::vehicle_boost_drain: return stats.vehicle_boost_drain;
    case Stat::damage_taken: return stats.damage_taken;
    case Stat::max_force: return m.max_force;
    case Stat::force_regen: return m.force_regen;
    case Stat::heal_given: return stats.heal_given;
    case Stat::doctor_cooldown: return stats.doctor_cooldown;
    case Stat::force_power: return stats.force_power;
    default: return stats.mitigation_by_type[size_t(stat) - size_t(Stat::mitigation_ballistic)];
    }
}

// "run_speed * 0.9", "mitigation_laser + 0.15", "max_health - 50"
StatModifier parse_modifier(const std::string& text, const std::string& where) {
    std::istringstream fields(text);
    std::string name, op;
    double value = 0;
    if (!(fields >> name >> op >> value)) {
        throw std::runtime_error(where + ": Modifier is \"<stat> + <n>\" or \"<stat> * <n>\", not \"" + text + "\"");
    }
    const auto stat = stat_from_name(name);
    if (!stat) {
        throw std::runtime_error(where + ": unknown statistic " + name);
    }
    StatModifier modifier{*stat};
    if (op == "+") {
        modifier.add = value;
    } else if (op == "-") {
        modifier.add = -value;
    } else if (op == "*") {
        modifier.multiply = value;
    } else {
        throw std::runtime_error(where + ": Modifier operator is +, - or *, not " + op);
    }
    return modifier;
}

std::vector<StatModifier> read_modifiers(const Ini::Section& section, const std::string& where) {
    std::vector<StatModifier> modifiers;
    for (const auto& [key, value] : section.values) {
        if (key == "Modifier") {
            modifiers.push_back(parse_modifier(value, where));
        }
    }
    return modifiers;
}

} // namespace

void shield_trade(WeaponDef& w, double shield_scale) {
    const double shortfall = std::clamp(1.0 - shield_scale, 0.0, 1.0);
    w.shield_factor = shield_scale < 1.0 ? 1.0 - shortfall * shield_shortfall_kept : shield_scale;
    w.armor_factor = 1.0 + shortfall * armor_per_shortfall;
}

void apply_weapon_modifier(WeaponDef& w, const WeaponModifier& m) {
    // Those that mean what an item's knob does go through it (items.h,
    // weapon_knobs): one definition of what "spread * 0.9" does to a weapon.
    switch (m.field) {
    case WeaponModifier::spread: apply_weapon_knob(w, "SpreadMult", m.multiply); break;
    case WeaponModifier::heat: apply_weapon_knob(w, "HeatMult", m.multiply); break;
    case WeaponModifier::reload: apply_weapon_knob(w, "ReloadMult", m.multiply); break;
    case WeaponModifier::speed:  // (times the time between shots: a fire rate of its inverse)
        apply_weapon_knob(w, "RateMult", 1.0 / std::max(0.1, m.multiply));
        break;
    case WeaponModifier::velocity: apply_weapon_knob(w, "VelocityMult", m.multiply); break;
    case WeaponModifier::headshot: apply_weapon_knob(w, "HeadshotMult", m.multiply); break;
    case WeaponModifier::vehicle: apply_weapon_knob(w, "VehicleMult", m.multiply); break;
    case WeaponModifier::shield: apply_weapon_knob(w, "ShieldMult", m.multiply); break;
    case WeaponModifier::swap: apply_weapon_knob(w, "SwapMult", m.multiply); break;
    case WeaponModifier::aim: apply_weapon_knob(w, "AimSpeedMult", m.multiply); break;
    case WeaponModifier::recovery:
        w.spread_recover_rate *= m.multiply;
        break;
    case WeaponModifier::range:
        w.damage_transition_delay *= m.multiply;
        break;
    case WeaponModifier::lunge:
        w.melee_lunge *= m.multiply;
        break;
    case WeaponModifier::disrupt:
        w.shield_disrupt *= m.multiply;
        break;
    case WeaponModifier::crit:  // the chance
        w.crit_chance = std::clamp(w.crit_chance * m.multiply, 0.0, 1.0);
        break;
    case WeaponModifier::recoil:
        w.recoil *= m.multiply;
        break;
    case WeaponModifier::reach:
        w.melee_range *= m.multiply;
        break;
    case WeaponModifier::bloom:
        w.spread_per_shot *= m.multiply;
        break;
    case WeaponModifier::body:
        w.body_multiplier *= m.multiply;
        break;
    case WeaponModifier::blast:  // its radii, damage and push alike
        w.explosion_inner *= m.multiply;
        w.explosion_outer *= m.multiply;
        w.push_inner *= m.multiply;
        w.push_outer *= m.multiply;
        break;
    case WeaponModifier::blast_damage:
        w.explosion_damage *= m.multiply;
        break;
    case WeaponModifier::effect:
        if (w.hit_effect) w.hit_effect->duration *= m.multiply;
        break;
    case WeaponModifier::carry:  // its movement penalties (only those) times this
        for (StatModifier& s : w.modifiers) {
            const bool movement = s.stat == Stat::run_speed || s.stat == Stat::strafe_speed ||
                                  s.stat == Stat::sprint_factor || s.stat == Stat::sprint_strafe ||
                                  s.stat == Stat::jump_height || s.stat == Stat::acceleration;
            if (!movement) continue;
            if (s.multiply < 1) s.multiply = 1 - (1 - s.multiply) * m.multiply;
            if (s.add < 0) s.add *= m.multiply;
        }
        break;
    case WeaponModifier::holster_cool:
        w.holster_cooling *= m.multiply;
        break;
    case WeaponModifier::flank:
        w.flank_multiplier *= m.multiply;
        break;
    case WeaponModifier::guard:
        w.block_leak = std::clamp(w.block_leak * m.multiply, 0.0, 1.0);
        break;
    case WeaponModifier::block:
        w.block_cost *= m.multiply;
        break;
    case WeaponModifier::parry:
        w.parry_window *= m.multiply;
        break;
    case WeaponModifier::combo:
        w.combo_stagger *= m.multiply;
        break;
    case WeaponModifier::ricochet:
        w.ricochets = std::clamp(w.ricochets + int(std::lround(m.multiply)), 0, 8);
        break;
    case WeaponModifier::pierce:
        w.pierces = std::clamp(w.pierces + int(std::lround(m.multiply)), 0, 8);
        break;
    case WeaponModifier::proximity:
        w.proximity_fuse = std::max(0.0, w.proximity_fuse + m.multiply);
        break;
    case WeaponModifier::deflect:
        w.deflect = std::max(0.0, w.deflect + m.multiply);
        break;
    case WeaponModifier::knockback:
        w.knockback = std::max(0.0, w.knockback + m.multiply);
        break;
    case WeaponModifier::sprint_reload:
        w.reload_sprinting = w.reload_sprinting || m.multiply > 0;
        break;
    case WeaponModifier::roll_fire:
        w.fire_rolling = w.fire_rolling || m.multiply > 0;
        break;
    case WeaponModifier::holster_reload:
        w.holster_reload = w.holster_reload || m.multiply > 0;
        break;
    case WeaponModifier::riposte:
        w.riposte = w.riposte || m.multiply > 0;
        break;
    case WeaponModifier::unblockable:
        w.unblockable = w.unblockable || m.multiply > 0;
        break;
    }
}

namespace {

// A trigger held from a ready gun on simulate_weapons' refire timer
// (count_down_refire, refire_ready; a salvo's shots SalvoDelay apart, then
// ShotDelay to the next): step() runs a tick, true when it fired.
struct RefireClock {
    const WeaponDef& w;
    double left = 0;
    int burst = 0;
    bool step() {
        left = count_down_refire(left, weapon_tick);
        if (!refire_ready(left)) return false;
        if (burst > 0) {
            --burst;
        } else if (w.salvo_count > 1) {
            burst = std::min(63, w.salvo_count - 1);
        }
        left = add_refire(left, burst > 0 ? w.salvo_delay : w.shot_delay, weapon_tick);
        return true;
    }
};

// Shots counted one by one; past these, at their average.
constexpr int counted_shots = 4096;
constexpr long counted_ticks = 10'000'000;

} // namespace

double full_rate_shot_time(const WeaponDef& w) {
    // Exactly its delays, but never two shots a tick (refire). (A salvo's
    // delays under a tick each, though their sum isn't, come out a little
    // slower than this.)
    const int shots = std::max(1, w.salvo_count);
    const double cycle = (shots - 1) * w.salvo_delay + w.shot_delay;
    return std::max(weapon_tick, cycle / shots);
}

double heat_carry(const WeaponDef& w) { return std::max(0.0, w.heat_recover_rate) * full_rate_shot_time(w); }

double net_heat_per_shot(const WeaponDef& w) { return w.heat_per_shot - heat_carry(w); }

double full_rate_elapsed(const WeaponDef& w, double shot) {
    shot = std::max(1.0, shot);
    const int whole = int(std::min<double>(std::floor(shot), counted_shots));
    RefireClock clock{w};
    double at_whole = 0, at_next = 0;
    int fired = 0;
    for (long tick = 0; fired <= whole && tick < counted_ticks; ++tick) {
        if (!clock.step()) continue;
        ++fired;
        if (fired == whole) at_whole = double(tick) * weapon_tick;
        if (fired == whole + 1) at_next = double(tick) * weapon_tick;
    }
    if (shot > counted_shots) return at_whole + (shot - counted_shots) * full_rate_shot_time(w);
    return at_whole + (shot - whole) * (at_next - at_whole);
}

double heat_shots_exact(const WeaponDef& w) {
    // simulate_weapons' own sums, heat a float as there: it cools at the top
    // of each tick, then a shot adds its heat, and it's overheated at 1.
    const double net = net_heat_per_shot(w);
    if (w.heat_per_shot <= 0 || net <= 0) return 0;
    const double cooling = std::max(0.0, w.heat_recover_rate) * weapon_tick;
    RefireClock clock{w};
    float heat = 0;
    int shots = 0;
    for (long tick = 0; shots < counted_shots && tick < counted_ticks; ++tick) {
        heat = float(std::max(0.0, double(heat) - cooling));
        if (!clock.step()) continue;
        heat = float(std::min(1.0, double(heat) + w.heat_per_shot));
        ++shots;
        if (heat >= 1) return shots;
    }
    return shots + std::ceil((1.0 - double(heat)) / net);
}

double heat_shots_from_cold(const WeaponDef& w) { return heat_shots_exact(w); }

double heat_for_shots(const WeaponDef& w, double shots) {
    // n shots' heat less what it cools by the nth reaches 1 there (and a
    // hair over, for the float heat's rounding, so it's the nth and not the
    // next).
    shots = std::max(1.0, shots);
    return (1.0 + std::max(0.0, w.heat_recover_rate) * full_rate_elapsed(w, shots)) / shots + 1e-5;
}

double heat_shots_floor(const WeaponDef& w) {
    // (Cooling a whole overheat away between shots, it never overheats.)
    const double rate = std::max(0.0, w.heat_recover_rate);
    const double gap = std::max(weapon_tick, w.shot_delay);
    if (w.heat_per_shot <= 0 || rate * gap >= 1) return 0;
    const double cold = w.heat_shots_cap > 0 ? heat_for_shots(w, w.heat_shots_cap) : 0;
    // (Kept up, a gun on heat fires its cooling over its heat a shot a second.)
    const double kept_up = w.heat_rate_cap > 0 ? rate / w.heat_rate_cap : 0;
    return std::max(cold, kept_up);
}

double scaled_heat_per_shot(const WeaponDef& w, double mult, bool capped) {
    mult = std::max(0.0, mult);
    const double carry = heat_carry(w);
    const double net = w.heat_per_shot - carry;
    // (Never overheating firing non-stop, it's cut whole: it cools as fast.)
    double out = net > 0 ? carry + net * mult : w.heat_per_shot * mult;
    if (capped) out = std::max(out, std::min(w.heat_per_shot, heat_shots_floor(w)));
    return out;
}

void enforce_heat_cap(WeaponDef& w) {
    if (w.heat_per_shot > 0) w.heat_per_shot = std::max(w.heat_per_shot, heat_shots_floor(w));
}

void apply_heat_recovery(WeaponDef& w, double mult) {
    if (w.rounds_per_clip > 0 || w.heat_per_shot <= 0 || w.heat_recover_rate <= 0 || mult == 1) return;
    mult = std::clamp(mult, 0.25, 4.0);
    const double shots = heat_shots_exact(w);  // (0: it never overheats firing non-stop)
    const double was = w.heat_recover_rate;
    w.heat_recover_rate /= mult;
    if (shots > 0 && mult < 1 && w.heat_rate_cap > 0) {
        // Kept up, n shots from cold whose last is T after the first fire
        // R n / (1 + R T) a second: R at most cap / (n - cap T), and no
        // limit once n <= cap T.
        const double room = shots - w.heat_rate_cap * full_rate_elapsed(w, shots);
        if (room > 0) w.heat_recover_rate = std::max(was, std::min(w.heat_recover_rate, w.heat_rate_cap / room));
    }
    if (shots > 0) w.heat_per_shot = heat_for_shots(w, shots);
    enforce_heat_cap(w);
}

void scale_clip(WeaponDef& w, double mult) {
    if (w.rounds_per_clip <= 0 || mult == 1) return;
    const int shot = std::max(1, std::min(w.shots_per_salvo, w.rounds_per_clip));
    const auto whole = [&](double rounds) { return std::max(1, int(std::lround(rounds / shot))) * shot; };
    // (Set some other way since: from what it holds now.)
    if (w.clip_exact <= 0 || whole(w.clip_exact) != w.rounds_per_clip) w.clip_exact = w.rounds_per_clip;
    w.clip_exact *= std::max(0.0, mult);
    if (w.clip_cap > 0) {  // (whole shots under it: a shotgun's 60 is 7 of 8 pellets)
        w.clip_exact = std::min(w.clip_exact, std::max(1.0, std::floor(w.clip_cap / shot)) * shot);
    }
    w.rounds_per_clip = whole(w.clip_exact);
}

double heat_recovery_time(const WeaponDef& w) {
    if (w.heat_per_shot <= 0 || w.heat_recover_rate <= 0) return 0;
    return std::max(0.0, 1.0 - w.heat_threshold) / w.heat_recover_rate;
}

namespace {

constexpr std::array<std::string_view, size_t(last_perk_trigger) + 1> perk_trigger_names{
    "crouched", "crouched_still", "paused", "rolling", "roll", "overheat", "kill", "headshot_kill",
    "hit", "target_low_health", "shield_broken", "unhit", "low_health", "lethal", "hit_by",
    "planted", "draw", "opening", "vehicle_hit"};

} // namespace

std::optional<PerkTrigger> perk_trigger_from_name(std::string_view name) {
    for (size_t i = 0; i < perk_trigger_names.size(); ++i) {
        if (perk_trigger_names[i] == name) return PerkTrigger(i);
    }
    return std::nullopt;
}

std::string_view perk_trigger_name(PerkTrigger trigger) {
    return perk_trigger_names[size_t(trigger)];
}

bool is_stance(PerkTrigger trigger) {
    return trigger <= PerkTrigger::rolling || trigger == PerkTrigger::planted;
}

StatModifier parse_stat_modifier(const std::string& text, const std::string& where) {
    return parse_modifier(text, where);
}

std::optional<Stat> stat_from_name(std::string_view name) {
    for (const auto& [text, stat] : stat_names) {
        if (text == name) {
            return stat;
        }
    }
    return std::nullopt;
}

std::string_view stat_name(Stat stat) {
    for (const auto& [text, s] : stat_names) {
        if (s == stat) {
            return text;
        }
    }
    return "max_health";
}

std::optional<DamageType> damage_type_from_name(std::string_view name) {
    for (size_t i = 0; i < damage_type_names.size(); ++i) {
        if (damage_type_names[i] == name) {
            return DamageType(i);
        }
    }
    return std::nullopt;
}

std::string_view damage_type_name(DamageType type) {
    const size_t i = size_t(type);
    return i < damage_type_names.size() ? damage_type_names[i] : "laser";
}

double mitigated_damage(const CharacterStats& stats, double amount, DamageType type) {
    const double general = std::clamp(stats.mitigation, 0.0, max_mitigation);
    const double specific = std::clamp(stats.mitigation_by_type[size_t(type)], 0.0, max_mitigation);
    return amount * (1 - general) * (1 - specific) * std::max(0.0, stats.damage_taken);
}

const WeaponDef* weapon_in_slot(const Loadout& loadout, int slot) {
    if (slot < 0 || slot >= weapon_slots || !loadout.weapons[size_t(slot)]) {
        return nullptr;
    }
    return &*loadout.weapons[size_t(slot)];
}

int preferred_hand_slot(const Loadout& loadout) {
    const WeaponDef* primary = weapon_in_slot(loadout, primary_slot);
    const WeaponDef* sidearm = weapon_in_slot(loadout, sidearm_slot);
    const bool sidearm_first =
        sidearm != nullptr && (primary == nullptr || (is_unarmed(*primary) && !is_unarmed(*sidearm)));
    return sidearm_first ? sidearm_slot : primary_slot;
}

namespace {

// Each statistic plus all additions, times all multipliers; then clamped.
CharacterStats apply_all(const CharacterStats& base, std::span<const StatModifier* const> modifiers) {
    CharacterStats stats = base;
    MoveParams& move = stats.move;
    double jump_height = move.jump_speed * move.jump_speed / (2 * move.gravity);
    for (const auto& [name, stat] : stat_names) {
        double add = 0, multiply = 1;
        for (const StatModifier* m : modifiers) {
            if (m->stat == stat) {
                add += m->add;
                multiply *= m->multiply;
            }
        }
        if (add == 0 && multiply == 1) continue;
        double& value = stat_value(stats, stat, jump_height);
        value = std::max(0.0, (value + add) * multiply);
    }
    move.jump_speed = std::sqrt(2 * move.gravity * jump_height);
    stats.max_health = std::max(1.0, stats.max_health);
    stats.shield_delay = std::max(0.5, stats.shield_delay);
    stats.explosion_push_resist = std::clamp(stats.explosion_push_resist, 0.0, max_mitigation);
    stats.effect_resistance = std::clamp(stats.effect_resistance, 0.0, max_mitigation);
    stats.stagger_resist = std::clamp(stats.stagger_resist, 0.0, 1.0);
    stats.slow_resist = std::clamp(stats.slow_resist, 0.0, 1.0);
    stats.blast_shield = std::clamp(stats.blast_shield, 0.0, 0.5);
    stats.shield_overcharge = std::clamp(stats.shield_overcharge, 0.0, 0.4);
    stats.self_blast = std::clamp(stats.self_blast, 0.1, 2.0);
    stats.notice = std::clamp(stats.notice, 0.25, 2.0);
    stats.move.slide_time = std::clamp(stats.move.slide_time, 0.0, 1.4);
    stats.move.roll_chain = std::clamp(stats.move.roll_chain, 0.0, 2.0);
    stats.charge = std::clamp(stats.charge, 0.0, 1.2);
    stats.ammo_saving = std::clamp(stats.ammo_saving, 0.0, max_ammo_saving);
    stats.ability_cooldown = std::max(0.1, stats.ability_cooldown);  // (never instant)
    stats.doctor_cooldown = std::max(0.1, stats.doctor_cooldown);
    return stats;
}

} // namespace

CharacterStats with_modifiers(const CharacterStats& stats, std::span<const StatModifier> modifiers) {
    std::vector<const StatModifier*> all;
    all.reserve(modifiers.size());
    for (const StatModifier& m : modifiers) all.push_back(&m);
    return apply_all(stats, all);
}

CharacterStats stats_for(const Loadout& loadout, const CharacterStats& base) {
    std::vector<const StatModifier*> modifiers;
    for (const auto& weapon : loadout.weapons) {
        if (weapon) {
            for (const StatModifier& m : weapon->modifiers) {
                modifiers.push_back(&m);
            }
        }
    }
    for (const Gear& gear : loadout.gear) {
        for (const StatModifier& m : gear.modifiers) {
            modifiers.push_back(&m);
        }
    }
    return apply_all(base, modifiers);
}

int ammo_saving_permille(const Loadout& loadout) {
    double add = 0, multiply = 1;
    const auto count = [&](const std::vector<StatModifier>& mods) {
        for (const StatModifier& m : mods) {
            if (m.stat == Stat::ammo_saving) {
                add += m.add;
                multiply *= m.multiply;
            }
        }
    };
    for (const auto& weapon : loadout.weapons) {
        if (weapon) count(weapon->modifiers);
    }
    for (const Gear& gear : loadout.gear) count(gear.modifiers);
    const double saving = std::clamp(add * multiply, 0.0, max_ammo_saving);
    return int(std::lround(saving * 1000));
}

std::string default_weapon_model(std::string_view name) {
    const auto has = [&](std::string_view part) { return name.find(part) != std::string_view::npos; };
    const auto model = [](std::string_view id) { return std::format("weapons/{}/{}.gltf", id, id); };
    const bool imp = name.starts_with("imp_"), all = name.starts_with("all_"), rep = name.starts_with("rep_");
    if (has("bowcaster")) {
        return model("wp_rifle_bowcaster");
    }
    if (has("pistol")) {
        return model(imp ? "wp_pistol_d18" : "wp_pistol_dl44");
    }
    if (has("sniper")) {
        return model("wp_rifle_dlt20a");
    }
    if (has("shotgun") || has("blunderbuss")) {
        return model("wp_rifle_sg82");
    }
    if (has("launcher") || has("rocket") || has("mortar")) {
        return model("wp_rifle_t21");
    }
    if (has("rifle") || has("carbine") || has("blaster") || has("chaingun") || has("bulldog")) {
        return model(imp ? "wp_rifle_e11" : all ? "wp_carbine_dh17" : rep ? "wp_carbine_ee3" : "wp_carbine_laser");
    }
    return "";
}

namespace {
constexpr std::array<const char*, 12> projectile_names{"bolt", "missile", "grenade", "melee", "heal",  "jump",
                                                       "cone", "dispense", "repair",  "cloak", "saber", "jet"};
} // namespace

const char* projectile_name(Projectile p) {
    return size_t(p) < projectile_names.size() ? projectile_names[size_t(p)] : "bolt";
}

std::optional<Projectile> projectile_from_name(std::string_view name) {
    for (size_t i = 0; i < projectile_names.size(); ++i) {
        if (name == projectile_names[i]) return Projectile(i);
    }
    return std::nullopt;
}

std::string default_anim_set(std::string_view name, bool missile) {
    if (name.find("pistol") != std::string_view::npos) {
        return "pistol";
    }
    if (missile || name.find("launcher") != std::string_view::npos) {
        return "bazooka";
    }
    return "rifle";
}

WeaponDef load_weapon(const std::filesystem::path& path) {
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    for (size_t i = 0; i < ini.sections().size(); ++i) {
        if (ini.sections()[i].name == "weapon") {
            return weapon_from_section(ini, i, where, path.stem().string());
        }
    }
    throw std::runtime_error(where + ": no [weapon] section");
}

WeaponDef weapon_from_section(const Ini& ini, size_t section, const std::string& where,
                              const std::string& fallback_name) {
    const Ini::Section& s = ini.sections().at(section);
    WeaponDef w;
    w.name = s.get("Name").value_or(fallback_name);
    // ("none": a gadget bf2tool writes only the looks of; its item says what it does.)
    const std::string projectile = s.get("Projectile").value_or("bolt");
    w.projectile = projectile_from_name(projectile).value_or(Projectile::bolt);
    w.model = s.get("Model").value_or(default_weapon_model(w.name));
    w.anim_set = s.get("AnimSet").value_or(default_anim_set(w.name, w.projectile == Projectile::missile));
    // Explosives hit explosive; blasters are lasers, unless the file says.
    const auto damage_type = s.get("DamageType");
    if (damage_type) {
        const auto type = damage_type_from_name(*damage_type);
        if (!type) {
            throw std::runtime_error(where + ": unknown DamageType " + *damage_type);
        }
        w.damage_type = *type;
    } else {
        w.damage_type = w.projectile == Projectile::bolt ? DamageType::laser : DamageType::explosive;
    }
    w.ammo = std::max(0, int(s.number("WeaponAmmo", 0)));
    w.shot_delay = s.number("ShotDelay", w.shot_delay);
    w.rounds_per_clip = int(s.number("RoundsPerClip", w.rounds_per_clip));
    w.reload_time = s.number("ReloadTime", w.reload_time);
    w.heat_per_shot = s.number("HeatPerShot", w.heat_per_shot);
    w.heat_recover_rate = s.number("HeatRecoverRate", w.heat_recover_rate);
    w.heat_threshold = s.number("HeatThreshold", w.heat_threshold);
    // A weapon without spread values (grenades) has none.
    w.yaw_spread = s.number("YawSpread", 0);
    w.pitch_spread = s.number("PitchSpread", 0);
    w.spread_per_shot = s.number("SpreadPerShot", 0);
    w.spread_recover_rate = s.number("SpreadRecoverRate", w.spread_recover_rate);
    w.spread_limit = s.number("SpreadLimit", 0);
    w.shots_per_salvo = std::max(1, int(s.number("ShotsPerSalvo", w.shots_per_salvo)));
    w.ai_people = s.number("AITargetPerson", w.ai_people ? 1 : 0) != 0;
    w.salvo_count = std::max(1, int(s.number("SalvoCount", w.salvo_count)));
    w.salvo_delay = std::max(0.0, s.number("SalvoDelay", w.salvo_delay));
    w.max_pressed_time = std::max(0.0, s.number("MaxPressedTime", w.max_pressed_time));
    // A press each, held or not (a wrist rocket's: bug report 334).
    w.trigger_single = s.number("TriggerSingle", w.trigger_single ? 1 : 0) != 0;
    w.cone_length = std::max(0.0, s.number("ConeLength", w.cone_length));
    w.cone_angle = std::clamp(s.number("ConeAngle", w.cone_angle), 0.0, 180.0);
    w.max_targets = std::max(0, int(s.number("MaxTargets", w.max_targets)));
    // Only missiles home: other weapons' LockOnRange is their aim assist's.
    if (w.projectile == Projectile::missile) {
        w.lock_on_range = std::max(0.0, s.number("LockOnRange", 0));
        w.turn_rate = std::max(0.0, s.number("TurnRate", 0));
        w.guided = s.number("Guided", 0) != 0;
        w.lock_time = std::max(0.0, s.number("LockTime", 0));
        w.lock_on_angle = std::clamp(s.number("LockOnAngle", 0), 0.0, 90.0);
        w.lock_off_angle = std::clamp(s.number("LockOffAngle", w.lock_on_angle), w.lock_on_angle, 90.0);
    }
    w.target_lock_distance = std::max(0.0, s.number("TargetLockMaxDistance", 0));
    w.target_lock_lose = std::max(w.target_lock_distance, s.number("TargetLockMaxDistanceLose", 0));
    w.auto_aim_size = std::max(0.0, s.number("AutoAimSize", default_auto_aim_size));
    w.zoom_min = std::max(1.0, s.number("ZoomMin", w.zoom_min));
    w.zoom_max = std::max(w.zoom_min, s.number("ZoomMax", w.zoom_min));
    w.zoom_first_person = s.number("ZoomFirstPerson", 0) != 0;
    w.damage = s.number("MaxDamage", w.damage) * s.number("PersonScale", 1.0);
    if (w.projectile == Projectile::cone) {
        // An emitter's Damage, MaxDamage fully charged (the arc caster's 300 to 325).
        w.damage = s.number("Damage", w.damage) * s.number("PersonScale", 1.0);
        w.cone_max_damage = s.number("MaxDamage", w.damage) * s.number("PersonScale", 1.0);
    }
    const double person_scale = s.number("PersonScale", 1.0);
    w.vehicle_factor = person_scale > 0 ? s.number("VehicleScale", 1.0) / person_scale : 0;
    const double explosion_person = s.number("ExplosionPersonScale", 1.0);
    w.explosion_vehicle_factor = explosion_person > 0 ? s.number("ExplosionVehicleScale", 1.0) / explosion_person : 0;
    w.building_factor = person_scale > 0 ? s.number("BuildingScale", person_scale) / person_scale : 0;
    w.explosion_building_factor =
        explosion_person > 0 ? s.number("ExplosionBuildingScale", explosion_person) / explosion_person : 0;
    w.bolt_speed = s.number("Velocity", w.bolt_speed);
    w.bolt_gravity = s.number("Gravity", w.bolt_gravity);
    w.bolt_life = s.number("LifeSpan", w.bolt_life);
    w.beam_time = w.projectile == Projectile::bolt ? std::max(0.0, s.number("BeamTime", 0)) : 0.0;
    w.ai_range = w.beam_time > 0 ? std::max(0.0, s.number("MaxRange", 0)) : 0.0;
    w.damage_transition_delay = s.number("DamageTransitionDelay", 0);
    w.damage_transition_period = s.number("DamageTransitionPeriod", 0);
    if (const double final_damage = s.number("DamageFinalDamage", -1); final_damage >= 0) {
        w.damage_final = final_damage * s.number("PersonScale", 1.0);
    }
    w.bolt_acceleration = s.number("Acceleration", 0);
    w.rebound = s.number("Rebound", 0);
    w.explode_on_impact = s.number("ExplosionImpact", w.projectile == Projectile::grenade ? 0 : 1) != 0;
    w.friction = s.number("Friction", 0);
    w.fuse = s.number("Fuse", w.bolt_life);
    w.timer_on_contact = s.number("StartTimerOnContact", 0) != 0;
    w.shot_elevate = s.number("ShotElevate", 0);
    w.explosion_damage = s.number("ExplosionDamage", 0) * s.number("ExplosionPersonScale", 1.0);
    w.explosion_inner = s.number("ExplosionRadiusInner", 0);
    w.explosion_outer = std::max(w.explosion_inner, s.number("ExplosionRadiusOuter", 0));
    w.explosion_push = s.number("ExplosionPush", 0);
    w.push_inner = s.number("ExplosionPushRadiusInner", 0);
    w.push_outer = std::max(w.push_inner, s.number("ExplosionPushRadiusOuter", 0));
    w.melee_range = s.number("MeleeRange", w.melee_range);
    w.melee_arc = s.number("MeleeArc", w.melee_arc);
    w.melee_lunge = s.number("MeleeLunge", w.melee_lunge);
    w.melee_stagger = s.number("MeleeStagger", w.melee_stagger);
    w.shield_disrupt = s.number("ShieldDisrupt", w.shield_disrupt);
    // Not Battlefront's: ours, for weapons written by hand.
    w.headshot_multiplier = std::max(1.0, s.number("HeadshotMultiplier", w.headshot_multiplier));
    w.crit_chance = std::clamp(s.number("CritChance", w.crit_chance), 0.0, 1.0);
    w.crit_multiplier = std::max(1.0, s.number("CritMultiplier", w.crit_multiplier));
    shield_trade(w, std::max(0.0, s.number("ShieldScale", w.shield_factor)));
    w.swap_time = std::max(0.0, s.number("SwapTime", w.swap_time));
    w.recoil = std::max(0.0, s.number("Recoil", w.recoil));
    w.aim_speed = std::max(0.1, s.number("AimSpeed", w.aim_speed));
    const auto read_color = [&](const char* key, std::array<double, 4>& out) {
        if (const auto color = s.get(key)) {
            std::istringstream fields(*color);
            for (double& channel : out) {
                double value = channel * 255;
                if (fields >> value) {
                    channel = value / 255;
                }
            }
        }
    };
    read_color("LaserGlowColor", w.bolt_color);
    w.bolt_length = s.number("LaserLength", w.bolt_length);
    w.bolt_width = s.number("LaserWidth", w.bolt_width);
    if (const auto tex = s.get("LaserTexture")) {
        w.bolt_texture = *tex;
    } else if (w.projectile != Projectile::bolt) {
        w.bolt_texture.clear();
    }
    w.glow_length = s.number("GlowLength", w.bolt_length * 3.0);
    w.blur_length = s.number("BlurLength", w.glow_length);
    read_color("LightColor", w.light_color);
    w.light_radius = s.number("LightRadius", w.light_radius);
    w.ordnance_model = s.get("OrdnanceModel").value_or(s.get("GeometryName").value_or(""));
    w.trail_effect = s.get("TrailEffect").value_or("");
    w.impact_effect = s.get("ImpactEffect").value_or(w.impact_effect);
    w.impact_effect_rigid = s.get("ImpactEffectRigid").value_or(w.impact_effect_rigid);
    w.impact_effect_shield = s.get("ImpactEffectShield").value_or(w.impact_effect_shield);
    w.impact_sound = s.get("ImpactSound").value_or(w.impact_sound);
    if (const auto shake = s.get("ExplosionShake")) {
        std::istringstream fields(*shake);
        double amount = 0, length = 0, radius = 0;
        if (fields >> amount >> length >> radius && amount > 0 && length > 0 && radius > 0) {
            w.explosion_shake = amount, w.explosion_shake_length = length, w.explosion_shake_radius = radius;
        }
    }
    w.explosion_effect = s.get("ExplosionEffect").value_or("");
    w.muzzle_flash = s.get("MuzzleFlash").value_or(w.projectile == Projectile::grenade ? "" : w.muzzle_flash);
    read_color("FlashColor", w.flash_color);
    w.flash_length = s.number("FlashLength", w.flash_length);
    read_color("FlashLightColor", w.flash_light_color);
    w.flash_light_radius = s.number("FlashLightRadius", w.flash_light_radius);
    w.flash_light_duration = s.number("FlashLightDuration", w.flash_light_duration);
    if (w.projectile == Projectile::grenade) {
        w.fire_sound = "com_weap_throw";
        w.reload_sound.clear();
        w.weapon_change_sound.clear();
    }
    w.fire_sound = s.get("FireSound").value_or(w.fire_sound);
    w.fire_empty_sound = s.get("FireEmptySound").value_or(w.fire_empty_sound);
    w.reload_sound = s.get("ReloadSound").value_or(w.reload_sound);
    w.overheat_sound = s.get("OverheatSound").value_or("");
    w.overheat_stop_sound = s.get("OverheatStopSound").value_or("");
    w.weapon_change_sound = s.get("WeaponChangeSound").value_or(w.weapon_change_sound);
    w.ordnance_sound = s.get("OrdnanceSound").value_or("");
    w.bounce_sound = s.get("CollisionOtherSound").value_or("");
    w.explosion_sound = s.get("ExplosionSound").value_or("");
    w.modifiers = read_modifiers(s, where);
    return w;
}

Gear load_gear(const std::filesystem::path& path) {
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    const Ini::Section* s = ini.section("gear");
    if (s == nullptr) {
        throw std::runtime_error(where + ": no [gear] section");
    }
    Gear gear;
    gear.name = s->get("Name").value_or(path.stem().string());
    gear.slot = s->get("Slot").value_or("");
    gear.modifiers = read_modifiers(*s, where);
    return gear;
}

Loadout load_loadout(const std::filesystem::path& path) {
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    const Ini::Section* s = ini.section("loadout");
    if (s == nullptr) {
        throw std::runtime_error(where + ": no [loadout] section");
    }
    std::vector<std::filesystem::path> folders;
    std::istringstream items(s->get("Items").value_or("../items ../imported_assets/items"));
    for (std::string folder; items >> folder;) {
        folders.push_back(path.parent_path() / folder);
    }
    const auto find = [&](const std::string& name) {
        if (name.find_first_of("/\\") != std::string::npos) {
            throw std::runtime_error(where + ": item names are file names without .ini, not paths: " + name);
        }
        for (const auto& folder : folders) {
            if (const auto file = folder / (name + ".ini"); std::filesystem::exists(file)) {
                return file;
            }
        }
        throw std::runtime_error(where + ": no item file " + name +
                                 ".ini in its Items folders (Battlefront weapons come from bf2tool export-loadout)");
    };

    Loadout loadout;
    loadout.name = s->get("Name").value_or(path.stem().string());
    loadout.weapons = {};
    const std::array<const char*, weapon_slots> keys{"Primary", "Sidearm", "Secondary"};
    for (int slot = 0; slot < weapon_slots; ++slot) {
        if (const auto name = s->get(keys[size_t(slot)]); name && !name->empty()) {
            loadout.weapons[size_t(slot)] = load_weapon(find(*name));
        }
    }
    for (const auto& [key, value] : s->values) {
        if (key == "Gear") {
            Gear gear = load_gear(find(value));
            const bool taken = !gear.slot.empty() && std::any_of(loadout.gear.begin(), loadout.gear.end(),
                                                                 [&](const Gear& g) { return g.slot == gear.slot; });
            if (taken) {
                throw std::runtime_error(where + ": two pieces of gear for the " + gear.slot + " slot");
            }
            loadout.gear.push_back(std::move(gear));
        }
    }
    if (!loadout.weapons[primary_slot] && !loadout.weapons[sidearm_slot]) {
        throw std::runtime_error(where + ": needs a Primary or a Sidearm");
    }
    return loadout;
}

} // namespace swbfo::core
