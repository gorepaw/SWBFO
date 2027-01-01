#include "swbfo/core/combat.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <string_view>

#include "swbfo/core/melee_combo.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

constexpr double degrees = std::numbers::pi / 180;

// Two numbers in -1..1 from a 64-bit seed (splitmix64).
std::pair<double, double> random_pair(uint64_t seed) {
    const auto next = [&seed] {
        uint64_t z = (seed += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return double(z >> 11) / double(1ull << 53) * 2 - 1;
    };
    const double a = next();
    return {a, next()};
}

} // namespace

Vec3 aim_direction(double yaw, double pitch) {
    const double cp = std::cos(pitch);
    return {-std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp};
}

std::optional<double> ballistic_pitch(double speed, double gravity, double dx, double dy) {
    if (gravity <= 0 || dx <= 0) {
        return std::atan2(dy, std::max(dx, 1e-9));
    }
    const double v2 = speed * speed;
    const double root = v2 * v2 - gravity * (gravity * dx * dx + 2 * dy * v2);
    if (root < 0) {
        return std::nullopt;
    }
    return std::atan((v2 - std::sqrt(root)) / (gravity * dx));
}

bool perk_active(const Loadout& loadout, const MoveState& state, size_t index) {
    if (index >= loadout.triggered.size() || index >= state.perk_time.size()) return false;
    const TriggeredPerk& p = loadout.triggered[index];
    switch (p.trigger) {
    case PerkTrigger::crouched: return state.crouched && !state.rolling();
    case PerkTrigger::crouched_still: return state.crouched && state.still >= p.after;
    case PerkTrigger::paused: return state.combat.idle >= p.after;
    case PerkTrigger::rolling: return state.rolling();
    case PerkTrigger::planted: return state.planted >= p.after;
    default: return !p.timer_is_cooldown() && state.perk_time[index] > 0;
    }
}

bool start_perk(const Loadout& loadout, MoveState& state, size_t index) {
    if (index >= loadout.triggered.size() || index >= state.perk_time.size()) return false;
    const TriggeredPerk& p = loadout.triggered[index];
    float& timer = state.perk_time[index];
    if (p.timer_is_cooldown()) {
        if (timer > 0) return false;
        timer = float(p.cooldown);
    } else if (p.duration > 0) {
        timer = float(p.duration);
    }
    return true;
}

CharacterStats perk_stats(const CharacterStats& stats, const Loadout& loadout, const MoveState& state) {
    std::vector<StatModifier> mods;
    for (size_t i = 0; i < loadout.triggered.size(); ++i) {
        if (!loadout.triggered[i].stats.empty() && perk_active(loadout, state, i)) {
            mods.insert(mods.end(), loadout.triggered[i].stats.begin(), loadout.triggered[i].stats.end());
        }
    }
    return mods.empty() ? stats : with_modifiers(stats, mods);
}

PerkHandling perk_handling(const Loadout& loadout, const MoveState& state, int slot) {
    PerkHandling h;
    for (size_t i = 0; i < loadout.triggered.size(); ++i) {
        const TriggeredPerk& p = loadout.triggered[i];
        // (An armor perk, without slots, is for every weapon.)
        if (p.weapons.empty() || slot < 0 || (p.slots != 0 && (p.slots & (1u << slot)) == 0) ||
            !perk_active(loadout, state, i)) {
            continue;
        }
        for (const WeaponModifier& m : p.weapons) {
            switch (m.field) {
            case WeaponModifier::spread: h.spread *= m.multiply; break;
            case WeaponModifier::bloom: h.bloom *= m.multiply; break;
            case WeaponModifier::heat: h.heat *= m.multiply; break;
            case WeaponModifier::reload: h.reload *= m.multiply; break;
            case WeaponModifier::recovery: h.recovery *= m.multiply; break;
            case WeaponModifier::speed: h.speed *= m.multiply; break;
            case WeaponModifier::swap: h.swap *= m.multiply; break;
            default: break;  // (what a bolt carries isn't triggered)
            }
        }
    }
    return h;
}

void reset_loadout(MoveState& state, const Loadout& loadout, const CharacterStats& stats) {
    const uint16_t ammo_credit = state.combat.ammo_credit;  // (kept: a pouch's free one comes in time)
    state.combat = {};
    state.combat.ammo_credit = ammo_credit;
    state.jetting = false;
    state.perk_time = {};
    state.still = 0;
    state.planted = 0;
    state.slide = 0;
    state.rolls = 0;
    state.combat.weapon = uint8_t(preferred_hand_slot(loadout));
    // (A stack from before 2026-12-27 may be bigger than the standard; it's
    // never cut back here, which would lose rounds: max_old_ammo_stack.)
    int pools[3] = {-1, loadout.unified_standard_ammo, loadout.unified_heavy_ammo};
    for (int i = 1; i <= 2; ++i) {
        if (pools[i] >= 0) {
            pools[i] = std::min(pools[i], int(max_ammo_for(AmmoClass(i)) * max_old_ammo_stack));
        }
    }
    for (int slot = 0; slot < weapon_slots; ++slot) {
        if (const WeaponDef* def = weapon_in_slot(loadout, slot)) {
            WeaponState& w = state.combat.weapons[size_t(slot)];
            const AmmoClass ac = def->ammo_class;
            if (ac != AmmoClass::none && loadout.unified_ammo(ac) >= 0) {
                int& pool = pools[size_t(ac)];
                if (def->rounds_per_clip > 0) {
                    w.rounds = int16_t(std::min(def->rounds_per_clip, std::max(0, pool)));
                    pool -= w.rounds;
                    // (None left: a standard gun comes with a clip of backup power.)
                    if (w.rounds == 0 && ac == AmmoClass::standard && def->projectile != Projectile::melee) {
                        w.rounds = int16_t(-def->rounds_per_clip);
                    }
                } else {
                    w.rounds = 0;
                }
            } else {
                w.rounds = int16_t(def->rounds_per_clip);
                // Its clips, as many as its file says (an ammo saving makes
                // them last longer instead: spend_ammo).
                const int carried = def->ammo * def->rounds_per_clip;
                w.reserve = def->ammo > 0 ? int16_t(std::clamp(carried - def->rounds_per_clip, 0, 32000))
                                          : int16_t(-1);
            }
        }
    }
    for (int slot = 0; slot < weapon_slots; ++slot) {
        if (const WeaponDef* def = weapon_in_slot(loadout, slot)) {
            if (def->ammo_class != AmmoClass::none && loadout.unified_ammo(def->ammo_class) >= 0) {
                state.combat.weapons[size_t(slot)].reserve = int16_t(std::max(0, pools[size_t(def->ammo_class)]));
            }
        }
    }
    state.energy = stats.move.max_energy;
    state.force = stats.move.max_force;
    state.sprinting = false;
}

bool fall_back_to_plain_ammo(Loadout& loadout, AmmoClass ac) {
    if (ac == AmmoClass::none || loadout.unified_ammo(ac) < 0) {
        return false;  // (plain already, or fallen back)
    }
    loadout.set_unified_ammo(ac, -1);
    loadout.ammo_spent[size_t(ac)] = true;
    for (int s = 0; s < weapon_slots; ++s) {
        std::optional<WeaponDef>& w = loadout.weapons[size_t(s)];
        if (w && w->ammo_class == ac && loadout.plain_weapons[size_t(s)]) {
            w = loadout.plain_weapons[size_t(s)];
        }
    }
    return true;
}

bool carry_ammo_left(Loadout& loadout, int rem_std, int rem_hvy) {
    if (rem_std >= 0 && loadout.unified_standard_ammo >= 0) {
        loadout.unified_standard_ammo = rem_std;
        if (rem_std == 0 && !loadout.standard_ammo_plain) {
            // A specialist standard ammo stack ran dry: switch to plain weapon
            // profiles so backup power (80%) or droid-issued standard cells
            // never keep firing the spent special ammo's effects.
            loadout.standard_ammo_plain = true;
            loadout.free_standard_ammo = true;
            for (int s = 0; s < weapon_slots; ++s) {
                std::optional<WeaponDef>& w = loadout.weapons[size_t(s)];
                if (w && w->ammo_class == AmmoClass::standard && loadout.plain_weapons[size_t(s)]) {
                    w = loadout.plain_weapons[size_t(s)];
                }
            }
        }
    }
    if (rem_hvy >= 0 && loadout.unified_heavy_ammo >= 0) loadout.unified_heavy_ammo = rem_hvy;
    return rem_hvy == 0 && fall_back_to_plain_ammo(loadout, AmmoClass::heavy);
}

bool shares_ammo_pool(const Loadout& from, const Loadout& other, AmmoClass ac) {
    if (ac == AmmoClass::standard && (from.free_standard_ammo || other.free_standard_ammo)) {
        return from.free_standard_ammo && other.free_standard_ammo;
    }
    return from.ammo_stack[size_t(ac)] == other.ammo_stack[size_t(ac)];
}

std::vector<StackAmmoLeft> stack_ammo_left(const std::vector<Loadout>& loadouts, size_t current,
                                           const CombatState& combat) {
    std::vector<StackAmmoLeft> out;
    const auto add = [&](size_t i) {
        const Loadout& lo = loadouts[i];
        for (const AmmoClass ac : {AmmoClass::standard, AmmoClass::heavy}) {
            const uint64_t id = lo.ammo_stack[size_t(ac)];
            if (id == 0 || std::any_of(out.begin(), out.end(), [&](const StackAmmoLeft& s) { return s.stack == id; })) {
                continue;
            }
            int left = i == current ? remaining_unified_ammo(combat, lo, ac)
                                    : (lo.ammo_spent[size_t(ac)] ? 0 : lo.unified_ammo(ac));
            if (ac == AmmoClass::standard && lo.free_standard_ammo) left = 0;  // (the battle's, not theirs)
            if (left >= 0) out.push_back({id, ac, left});
        }
    };
    if (current < loadouts.size()) add(current);  // (in hand: its live count first)
    for (size_t i = 0; i < loadouts.size(); ++i) {
        if (i != current) add(i);
    }
    return out;
}

bool carry_stack_ammo_left(Loadout& loadout, const std::vector<StackAmmoLeft>& stacks) {
    bool fell_back = false;
    for (const StackAmmoLeft& s : stacks) {
        if (s.stack == 0 || s.ammo_class == AmmoClass::none || loadout.ammo_stack[size_t(s.ammo_class)] != s.stack) {
            continue;
        }
        fell_back |= carry_ammo_left(loadout, s.ammo_class == AmmoClass::standard ? s.left : -1,
                                     s.ammo_class == AmmoClass::heavy ? s.left : -1);
    }
    return fell_back;
}

std::string battle_ammo_left_text(int remaining_std_ammo) {
    if (remaining_std_ammo < 0) return "";
    if (remaining_std_ammo == 0) {
        return "; no standard ammo left (backup power 80%): buy or craft Standard Tibanna Cells";
    }
    return std::format("; {} standard round{} left", remaining_std_ammo, remaining_std_ammo == 1 ? "" : "s");
}

void require_standard_ammo(Loadout& loadout) {
    if (loadout.unified_standard_ammo < 0) {
        loadout.unified_standard_ammo = 0;
    }
}

bool issue_free_standard_ammo(Loadout& loadout, int rounds) {
    if (loadout.unified_standard_ammo < 0 || rounds <= 0) {
        return false;
    }
    loadout.unified_standard_ammo = rounds;
    loadout.free_standard_ammo = true;  // (none of them its stack's)
    loadout.standard_ammo_plain = true;
    for (int s = 0; s < weapon_slots; ++s) {
        std::optional<WeaponDef>& w = loadout.weapons[size_t(s)];
        if (w && w->ammo_class == AmmoClass::standard && loadout.plain_weapons[size_t(s)]) {
            w = loadout.plain_weapons[size_t(s)];
        }
    }
    return true;
}

void unlimited_world_ammo(Loadout& loadout) {
    for (std::optional<WeaponDef>& w : loadout.weapons) {
        if (w && w->ammo_class != AmmoClass::none && loadout.unified_ammo(w->ammo_class) < 0) {
            w->ammo = 0;
        }
    }
}

namespace {

// The archetypes' swing times (items.cpp default_archetype_weapon): a
// combo weapon's clock runs at these over its own.
constexpr double melee_shot_delay = 0.55;
constexpr double melee_2h_shot_delay = 0.65;

// A melee weapon swinging by its combo (docs/JEDI.md, J2): the combo steps
// on the buttons and the stick, and an attack whose window opens is a hit
// (those opening the same tick, a double blade's edges, one hit). Its
// guard is the block button's own system (movement.cpp: blocking, parry),
// shown by the combo: the combos' FireSecondary press goes in as the guard
// goes up, and again each step it's down until the combo leaves its
// deflect stance.
std::optional<Shot> step_melee_combo(MoveState& state, const MoveInput& input, const WeaponDef& def,
                                     const ComboDef& combo, double dt, const BodySize& body) {
    CombatState& c = state.combat;
    ComboRun run = start_combo(combo);
    if (c.combo >= 0 && c.combo < int(combo.states.size())) {
        run.state = c.combo;
        run.time = c.combo_time;
        run.buffered = c.combo_buffered;
        for (size_t i = 0; i < c.combo_pressed.size(); ++i) run.pressed_at[i] = c.combo_pressed[i];
    }
    uint8_t down = 0;
    if (input.held(MoveInput::fire) && refire_ready(c.cooldown)) down |= combo_bit(ComboButton::fire);
    if (input.held(MoveInput::jump)) down |= combo_bit(ComboButton::jump);
    if (input.held(MoveInput::crouch)) down |= combo_bit(ComboButton::crouch);
    if (input.held(MoveInput::sprint)) down |= combo_bit(ComboButton::sprint);
    if (input.held(MoveInput::reload)) down |= combo_bit(ComboButton::reload);
    ComboInput in;
    in.down = down;
    in.pressed = uint8_t(down & ~c.combo_held);
    in.released = uint8_t(c.combo_held & ~down);
    c.combo_held = down;
    if (run.state >= 0 && size_t(run.state) < combo.states.size() &&
        state.blocking != combo.states[size_t(run.state)].deflect) {
        in.pressed |= combo_bit(ComboButton::fire_secondary);
    }
    in.posture = !state.grounded ? combo_jump
                 : state.rolling() ? combo_roll
                 : state.sprinting ? combo_sprint
                 : state.crouched  ? combo_crouch
                                   : combo_stand;
    const double fwd = input.forward / 127.0, right = input.right / 127.0;
    in.thrust = std::min(1.0, std::hypot(fwd, right));
    in.thrust_angle = in.thrust > 0.01 ? std::atan2(right, fwd) * 180.0 / std::numbers::pi : 0.0;
    in.energy = state.energy;

    const int from = run.state;
    const ComboStep step = step_combo(combo, run, in, dt);
    state.energy = std::max(0.0, state.energy - step.energy_cost);
    c.combo = int8_t(run.state);
    c.combo_time = float(run.time);
    c.combo_buffered = run.buffered;
    // (Only presses held over count; the rest are zero, as the wire leaves them.)
    for (size_t i = 0; i < c.combo_pressed.size(); ++i) {
        c.combo_pressed[i] = (run.buffered & (1u << i)) ? float(run.pressed_at[i]) : 0.0f;
    }

    const ComboState& now = combo.states[size_t(run.state)];
    if (step.changed && !now.attacks.empty()) {
        c.idle = 0;
        // Into a swing: it lunges, as a plain swing does.
        if (def.melee_lunge > 0) {
            const Vec3 ahead{-std::sin(double(input.yaw)), 0, -std::cos(double(input.yaw))};
            state.velocity.x += ahead.x * def.melee_lunge;
            state.velocity.z += ahead.z * def.melee_lunge;
            const double horiz = std::hypot(state.velocity.x, state.velocity.z);
            const double cap = std::max(12.0, def.melee_lunge * 1.4);
            if (horiz > cap) {
                state.velocity.x *= cap / horiz;
                state.velocity.z *= cap / horiz;
            }
        }
    }
    if (step.attacks.empty()) {
        return std::nullopt;
    }
    c.idle = 0;
    Shot shot{state.position + Vec3{0, eye_height_of(state, body), 0}, {aim_direction(input.yaw, input.pitch)}, c.weapon,
              input.aiming};
    // Every attack starting this tick: a double blade's two edges swing
    // together (Edge 0 and 1 at the same frames), and each one cuts, so
    // one hit carries both their damage, at the longer reach.
    shot.melee_scale = 0;
    shot.melee_reach = 0;
    for (const int i : step.attacks) {
        const ComboAttack& attack = combo.states[size_t(from)].attacks[size_t(i)];
        shot.melee_scale += attack.damage * combo.damage_scale / combo_reference_damage;
        shot.melee_reach = std::max(shot.melee_reach, attack.length);
    }
    return shot;
}

void sync_unified_pool(CombatState& combat, const Loadout& loadout, AmmoClass ac, int new_reserve) {
    if (ac == AmmoClass::none || loadout.unified_ammo(ac) < 0) return;
    for (int slot = 0; slot < weapon_slots; ++slot) {
        if (const WeaponDef* def = weapon_in_slot(loadout, slot)) {
            if (def->ammo_class == ac) {
                combat.weapons[size_t(slot)].reserve = int16_t(std::max(0, new_reserve));
            }
        }
    }
}

// Of `charges` ammo charges a shot or throw uses from a counted pool, how
// many it spends: each adds the loadout's saving to the character's credit,
// and each whole charge of credit pays for one (loadout.h,
// ammo_saving_permille: 10% skips exactly every tenth).
int spend_ammo(CombatState& c, const Loadout& loadout, int charges) {
    const int saving = ammo_saving_permille(loadout);
    if (saving <= 0 || charges <= 0) return charges;
    const int credit = int(c.ammo_credit) + saving * charges;
    const int saved = std::min(charges, credit / 1000);
    c.ammo_credit = uint16_t(std::clamp(credit - saved * 1000, 0, 999));
    return charges - saved;
}

// Whether a gun out of rounds fires on: a standard gun on a counted stack
// has endless backup power (80% damage).
bool has_backup_power(const WeaponDef& def, const Loadout& loadout) {
    return def.ammo_class == AmmoClass::standard && loadout.unified_ammo(def.ammo_class) >= 0 &&
           def.projectile != Projectile::melee;
}

// Refills a clip from what's carried; with nothing carried and nothing in
// it, a gun with backup power gets a clip of that (WeaponState::rounds).
void refill(WeaponState& w, const WeaponDef& def, bool backup = false) {
    if (w.rounds < 0 && w.reserve != 0) w.rounds = 0;
    if (w.rounds <= 0 && w.reserve == 0) {
        w.rounds = int16_t(backup ? -def.rounds_per_clip : 0);
        return;
    }
    const int wanted = std::max(0, def.rounds_per_clip - w.rounds);
    const int taken = w.reserve < 0 ? wanted : std::min(wanted, int(w.reserve));
    w.rounds = int16_t(w.rounds + taken);
    if (w.reserve >= 0) {
        w.reserve = int16_t(w.reserve - taken);
    }
}

// A reload starting: what's left in the clip goes back to what's carried, as
// in Battlefront II (its clip reads empty till the reload's done).
void unload(WeaponState& w) {
    if (w.reserve >= 0) {
        w.reserve = int16_t(std::min(32000, int(w.reserve) + std::max<int>(0, w.rounds)));
    }
    w.rounds = 0;
}

// A perk's holstered gun reloads itself (Tactical Swap); one whose heat
// would drain faster there does too, if it has a clip (Cool Holster).
bool reloads_holstered(const WeaponDef& def) {
    return def.rounds_per_clip > 0 && (def.holster_reload || def.holster_cooling > 1);
}

} // namespace

void reload_now(MoveState& state, const Loadout& loadout, int slot) {
    const WeaponDef* def = weapon_in_slot(loadout, slot);
    if (def == nullptr || def->rounds_per_clip <= 0) return;
    WeaponState& w = state.combat.weapons[size_t(slot)];
    refill(w, *def, has_backup_power(*def, loadout));
    sync_unified_pool(state.combat, loadout, def->ammo_class, w.reserve);
    w.reload = 0;
    if (state.combat.weapon == slot) state.combat.reload = 0;
}

void load_rounds(MoveState& state, const Loadout& loadout, int slot, int count) {
    const WeaponDef* def = weapon_in_slot(loadout, slot);
    if (def == nullptr || def->rounds_per_clip <= 0 || count <= 0) return;
    WeaponState& w = state.combat.weapons[size_t(slot)];
    // (Reloading: its clip comes full with that.)
    if (w.reload > 0 || (state.combat.weapon == slot && state.combat.reload > 0)) return;
    if (w.rounds < 0) {
        w.rounds = int16_t(std::max(-def->rounds_per_clip, w.rounds - count));
        return;
    }
    const int room = std::max(0, def->rounds_per_clip - w.rounds);
    const int loaded = std::min({count, room, w.reserve < 0 ? room : int(w.reserve)});
    w.rounds = int16_t(w.rounds + loaded);
    if (w.reserve >= 0) {
        w.reserve = int16_t(w.reserve - loaded);
        sync_unified_pool(state.combat, loadout, def->ammo_class, w.reserve);
    }
}

namespace {

bool add_ammo(MoveState& state, const Loadout& loadout, auto amount_for) {
    bool changed = false;
    for (int slot = 0; slot < weapon_slots; ++slot) {
        const WeaponDef* def = weapon_in_slot(loadout, slot);
        WeaponState& w = state.combat.weapons[size_t(slot)];
        if (def == nullptr || def->ammo <= 0 || w.reserve < 0) {
            continue;
        }
        // Unified-ammo slots consume carried player inventory stacks rather than regenerating from droids.
        if (def->ammo_class != AmmoClass::none && loadout.unified_ammo(def->ammo_class) >= 0) {
            continue;
        }
        const int given = amount_for(*def);
        if (given <= 0) {
            continue;
        }
        // Clip and spare together, up to the full load.
        const int full = def->ammo * def->rounds_per_clip;
        if (w.rounds + w.reserve >= full) {
            continue;  // full (or more: never cut back)
        }
        const int total = std::min(full, w.rounds + w.reserve + given);
        // Grenades go straight into the hand; a gun's come as spare rounds.
        const int rounds = slot == secondary_slot ? std::min(def->rounds_per_clip, total) : int(w.rounds);
        const int reserve = total - rounds;
        if (rounds != w.rounds || reserve != w.reserve) {
            w.rounds = int16_t(rounds);
            w.reserve = int16_t(reserve);
            changed = true;
        }
    }
    return changed;
}

} // namespace

std::vector<Vec3> cone_streaks(Vec3 aim, const WeaponDef& weapon) {
    const int streaks = weapon.cone_angle >= 30 ? 3 : 1;
    const double yaw = std::atan2(-aim.x, -aim.z);
    const double pitch = std::asin(std::clamp(aim.y, -1.0, 1.0));
    std::vector<Vec3> out;
    for (int i = 0; i < streaks; ++i) {
        const double spread = streaks == 1 ? 0.0 : (i - 1) * weapon.cone_angle * 0.25 * degrees;
        out.push_back(aim_direction(yaw + spread, pitch));
    }
    return out;
}

double bolt_damage(const WeaponDef& weapon, double flown) {
    if (weapon.damage_final < 0 || flown <= weapon.damage_transition_delay) {
        return weapon.damage;
    }
    const double period = weapon.damage_transition_period;
    const double f = period > 0 ? std::min(1.0, (flown - weapon.damage_transition_delay) / period) : 1.0;
    return weapon.damage + (weapon.damage_final - weapon.damage) * f;
}

bool resupply(MoveState& state, const Loadout& loadout, double fraction, bool include_standard) {
    if (fraction <= 0) {
        return false;
    }
    const auto amount_for = [&](const WeaponDef& def) {
        return std::max(1, int(std::ceil(fraction * def.ammo * def.rounds_per_clip)));
    };
    bool changed = add_ammo(state, loadout, amount_for);
    // Standard Tibanna Cells (plain standard unified pool, or empty Std Ammo
    // slot) come from an ammo droid too while under droid_standard_ammo_cap
    // (50 per tick at droid_ammo_step, up to 200); specialist effect cells and
    // heavy rounds never refill from droids.
    if (include_standard && loadout.unified_ammo(AmmoClass::standard) >= 0 && loadout.standard_ammo_plain) {
        for (int slot = 0; slot < weapon_slots; ++slot) {
            const WeaponDef* def = weapon_in_slot(loadout, slot);
            if (def == nullptr || def->ammo_class != AmmoClass::standard) {
                continue;
            }
            const int total = remaining_unified_ammo(state.combat, loadout, AmmoClass::standard);
            if (total < droid_standard_ammo_cap) {
                const int given = std::max(1, int(std::ceil(fraction * droid_standard_ammo_cap)));
                const int added = std::min(given, droid_standard_ammo_cap - total);
                const int reserve = std::max<int>(0, state.combat.weapons[size_t(slot)].reserve);
                sync_unified_pool(state.combat, loadout, AmmoClass::standard, reserve + added);
                changed = true;
            }
            break;  // (one pool, shared by them all)
        }
    }
    return changed;
}

bool resupply_clips(MoveState& state, const Loadout& loadout, int clips) {
    if (clips <= 0) {
        return false;
    }
    return add_ammo(state, loadout, [&](const WeaponDef& def) { return clips * def.rounds_per_clip; });
}

int remaining_unified_ammo(const CombatState& combat, const Loadout& loadout, AmmoClass ac) {
    if (ac != AmmoClass::none && loadout.ammo_spent[size_t(ac)]) {
        return 0;  // its effect stack ran dry: firing plain ammo now
    }
    if (ac == AmmoClass::none || loadout.unified_ammo(ac) < 0) {
        return -1;
    }
    int reserve = -1;
    int clip_sum = 0;
    for (int slot = 0; slot < weapon_slots; ++slot) {
        if (const WeaponDef* def = weapon_in_slot(loadout, slot); def && def->ammo_class == ac) {
            const WeaponState& w = combat.weapons[size_t(slot)];
            if (reserve < 0) reserve = std::max<int>(0, w.reserve);
            clip_sum += std::max<int>(0, w.rounds);
        }
    }
    // If no weapon of this AmmoClass is equipped in `loadout`, carry over the loadout's initial pool unchanged.
    return reserve < 0 ? loadout.unified_ammo(ac) : (reserve + clip_sum);
}

namespace {

std::optional<Shot> step_weapons(MoveState& state, const MoveInput& pressed, const Loadout& loadout, double dt,
                                 const BodySize& body) {
    // Rolling, staggered, or blocking: cannot fire, throw or reload (a
    // perk's weapon fires while rolling: Roll Shot, Teras Kasi Master).
    MoveInput input = pressed;
    CombatState& c = state.combat;
    if (state.stagger > 0 || state.blocking) {
        input.buttons &= uint8_t(~(MoveInput::fire | MoveInput::secondary | MoveInput::reload));
    } else if (state.rolling()) {
        const WeaponDef* in_hand = weapon_in_slot(loadout, c.weapon);
        const bool fires = in_hand != nullptr && in_hand->fire_rolling;
        input.buttons &= uint8_t(~(MoveInput::secondary | MoveInput::reload | (fires ? 0 : MoveInput::fire)));
    }
    // Its refire runs down, a part of a tick late carried to the next shot
    // (loadout.h, count_down_refire): exactly 1/ShotDelay on average.
    c.cooldown = count_down_refire(c.cooldown, dt);
    c.idle = std::min(60.0f, c.idle + float(dt));
    for (int i = 0; i < weapon_slots; ++i) {
        const WeaponDef* def = weapon_in_slot(loadout, i);
        WeaponState& w = c.weapons[size_t(i)];
        if (def == nullptr) {
            continue;
        }
        // Holstered: a perk's weapon cools faster (Cool Holster), or reloads
        // itself (Tactical Swap).
        const bool holstered = i < hand_slots && i != c.weapon;
        double cooling = holstered ? def->holster_cooling : 1.0;
        // A moment's quicker reload (Last Stand) clears an overheat on a gun
        // on heat as much sooner while it lasts (its reload is its overheat:
        // loadout.h, apply_heat_recovery), on top of its heat caps as
        // Overwatch is. Only while overheated: cooling faster between shots
        // without the heat a shot rescaled would leave some guns none net.
        if (w.overheated && def->rounds_per_clip == 0 && !loadout.triggered.empty()) {
            cooling /= std::max(0.1, perk_handling(loadout, state, i).reload);
        }
        w.heat = float(std::max(0.0, w.heat - def->heat_recover_rate * cooling * dt));
        if (w.overheated && w.heat <= def->heat_threshold) {
            w.overheated = false;
        }
        // A vehicle's weapon not in hand counts down its own refire (to 0:
        // not fired, it's owed nothing).
        if (i != c.weapon && w.cooldown > 0) {
            w.cooldown = float(std::max(0.0, double(w.cooldown) - dt));
        }
        if (holstered && w.reload > 0 && reloads_holstered(*def)) {
            w.reload = float(std::max(0.0, double(w.reload) - dt));
            if (w.reload <= 0) {
                refill(w, *def, has_backup_power(*def, loadout));
                sync_unified_pool(c, loadout, def->ammo_class, w.reserve);
            }
        }
    }

    // Switching between the held weapons (to one the loadout has) takes a
    // moment: the weapon brought up's swap time. A reload under way waits,
    // its clip empty, and goes on where it was once the gun's back in hand,
    // as in Battlefront II. (One that reloads itself holstered goes on
    // there, and starts there if its clip isn't full.)
    const uint8_t wanted = uint8_t(input.weapon);
    if (wanted != c.weapon && wanted < hand_slots && weapon_in_slot(loadout, wanted)) {
        if (const WeaponDef* old = weapon_in_slot(loadout, c.weapon); old != nullptr) {
            WeaponState& was = c.weapons[c.weapon];
            if (c.reload > 0) {
                was.reload = float(c.reload);
            } else if (reloads_holstered(*old) && was.rounds < old->rounds_per_clip && was.reserve != 0) {
                was.reload = float(old->reload_time);
            }
        }
        c.weapon = wanted;
        c.burst = 0;
        c.charge = 0;
        c.combo = -1;  // a combo starts over with each weapon brought up
        c.combo_held = 0;
        c.combo_buffered = 0;
        c.combo_pressed = {};
        WeaponState& brought = c.weapons[wanted];
        c.reload = brought.reload > 0 ? double(brought.reload) : 0.0;
        brought.reload = 0;
        c.cooldown = std::max(c.cooldown, weapon_in_slot(loadout, wanted)->swap_time *
                                              perk_handling(loadout, state, wanted).swap);
    }

    // The secondary (a throwable or a gadget) is used instead of firing,
    // when ready. A stealth field drains energy while it's on, and is gone
    // with it.
    const WeaponDef* thrown = weapon_in_slot(loadout, secondary_slot);
    const bool tactical_down = input.held(MoveInput::secondary);
    const bool tactical_press = tactical_down && !c.tactical_held;
    c.tactical_held = tactical_down;
    if (thrown != nullptr && thrown->projectile == Projectile::cloak && c.weapons[secondary_slot].out) {
        state.energy = std::max(0.0, state.energy - thrown->cloak_drain * dt);
        if (state.energy <= 0) {
            c.weapons[secondary_slot].out = false;
        }
    }
    // A press the held gun's refire or reload holds back waits for them (a
    // rifle's 0.17 s between shots ate it, and a TriggerSingle tactical then
    // never came while the button stayed down).
    if (thrown != nullptr && thrown->projectile != Projectile::jet && tactical_press &&
        (!refire_ready(c.cooldown) || c.reload > 0)) {
        c.tactical_held = false;
    }
    // Its own clip's ReloadTime between one and the next out of the pouch
    // (a wrist rocket's 2 s: RoundsPerClip 1 and ShotDelay 0, all three left
    // on three ticks running, bug report 334), counted in its slot's refire.
    if (thrown != nullptr && thrown->projectile != Projectile::jet && tactical_down && refire_ready(c.cooldown) &&
        c.reload <= 0 && refire_ready(double(c.weapons[secondary_slot].cooldown))) {
        WeaponState& throwables = c.weapons[secondary_slot];
        const Vec3 eye = state.position + Vec3{0, eye_height_of(state, body), 0};
        const double pitch = std::min(1.5, double(input.pitch) + thrown->shot_elevate);
        const bool toggles = thrown->remote_detonate || thrown->drone || thrown->projectile == Projectile::cloak;
        if (toggles && throwables.out) {
            // Its second press: set off, brought down, switched off.
            if (tactical_press) {
                throwables.out = false;
                c.cooldown = add_refire(c.cooldown, std::max(0.25, thrown->shot_delay), dt);
                Shot shot{eye, {aim_direction(input.yaw, pitch)}, secondary_slot};
                shot.release = true;
                return shot;
            }
        } else if (!thrown->trigger_single || tactical_press) {
            bool used = false;
            if (thrown->rounds_per_clip <= 0) {
                // On heat (the fusion cutter): used while it holds.
                if (!throwables.overheated) {
                    throwables.heat = float(std::min(1.0, throwables.heat + thrown->heat_per_shot));
                    throwables.overheated = thrown->heat_per_shot > 0 && throwables.heat >= 1;
                    used = true;
                }
            } else if (throwables.rounds > 0) {
                // An ammo saving's free one (from a pouch that runs out: one
                // with no end, the open world's, has nothing to save) still
                // takes as long to come out of the pouch.
                const bool last_in_hand = throwables.rounds == 1;
                const int spent = throwables.reserve >= 0 ? spend_ammo(c, loadout, 1) : 1;
                throwables.rounds = int16_t(throwables.rounds - spent);
                if (throwables.rounds == 0) {
                    refill(throwables, *thrown);  // the next one comes out of the pouch
                }
                if (last_in_hand && throwables.rounds > 0 && thrown->reload_time > 0) {
                    throwables.cooldown =
                        float(thrown->reload_time * perk_handling(loadout, state, secondary_slot).reload);
                }
                used = true;
            }
            if (used) {
                c.cooldown = add_refire(c.cooldown, thrown->shot_delay, dt);
                throwables.out = toggles;
                return Shot{eye, {aim_direction(input.yaw, pitch)}, secondary_slot};
            }
        }
    }

    const WeaponDef* held = weapon_in_slot(loadout, c.weapon);
    if (held == nullptr) {
        return std::nullopt;
    }
    const WeaponDef& def = *held;
    WeaponState& weapon = c.weapons[c.weapon];
    const PerkHandling perk = perk_handling(loadout, state, c.weapon);
    c.spread = std::max(0.0, c.spread - def.spread_recover_rate * perk.recovery * dt);
    if (def.projectile == Projectile::melee) {
        if (const ComboDef* combo = find_melee_combo(def.combo)) {
            // Its clock runs as fast as the weapon swings against its
            // archetype's (an item's RateMult, a grade) and as perks speed
            // it (Swift Strikes).
            const double base = def.anim_set == "melee_2h" ? melee_2h_shot_delay : melee_shot_delay;
            const double rate = base / std::max(0.05, def.shot_delay) / std::max(0.1, perk.speed);
            return step_melee_combo(state, input, def, *combo, dt * rate, body);
        }
        c.combo = -1;
        c.combo_held = 0;
        c.combo_buffered = 0;
        c.combo_pressed = {};
    }

    // Sprinting holds a reload where it is (a perk's weapon carries on: Combat Reload).
    if (c.reload > 0 && !(state.sprinting && !def.reload_sprinting)) {
        c.reload -= dt;
        if (c.reload <= 0) {
            c.reload = 0;
            refill(weapon, def, has_backup_power(def, loadout));
            sync_unified_pool(c, loadout, def.ammo_class, weapon.reserve);
        }
    }
    const bool uses_clip = def.rounds_per_clip > 0;
    const bool uses_unified = def.ammo_class != AmmoClass::none && loadout.unified_ammo(def.ammo_class) >= 0;
    // Standard-ammo ranged weapons can always fall back to infinite backup
    // power (80% damage) when completely out of Standard Tibanna Cells: a
    // gun with a clip loads clips of it, and reloads them as any other.
    const bool backup = has_backup_power(def, loadout);
    if (uses_clip && weapon.rounds < 0 && weapon.reserve != 0) {
        weapon.rounds = 0;  // (rounds again: it reloads with them)
    }
    // Battlefront II's reloads: by itself once the clip's empty and the last
    // shot's ShotDelay is over (or ammo's picked up with it empty), or on the
    // reload button with some of it gone. What was left in the clip goes back
    // to what's carried as the reload starts; the clip's filled at its end.
    // A reload that takes no time (Hoth's dish turret: ReloadTime 0, two
    // rounds a clip) is done at once; counted down from 0 it never was, and
    // the clip stayed empty for good.
    if (uses_clip && c.reload == 0) {
        const bool empties = weapon.rounds == 0 && (weapon.reserve != 0 || backup) && refire_ready(c.cooldown);
        const bool asked = input.held(MoveInput::reload) && c.burst == 0 && weapon.rounds != 0 &&
                           std::abs(weapon.rounds) < def.rounds_per_clip && (weapon.reserve != 0 || weapon.rounds < 0);
        if (empties || asked) {
            unload(weapon);
            // (Asked for with the last shot's ShotDelay still running: after it.)
            const double time = def.reload_time * perk.reload;
            c.reload = time > 0 ? time + std::max(0.0, c.cooldown) : 0;
            if (time <= 0) refill(weapon, def, backup);
            sync_unified_pool(c, loadout, def.ammo_class, weapon.reserve);
        }
    }
    const bool dry = uses_clip && weapon.rounds == 0;

    // A salvo under way fires on by itself, unless it can't (Battlefront's
    // SalvoCount: the trigger starts it). A charged weapon charges while
    // the trigger's held, ready to fire, and fires when it's let go.
    if (c.burst > 0 && (c.reload > 0 || weapon.overheated || dry)) {
        c.burst = 0;
    }
    bool trigger = input.held(MoveInput::fire) || c.burst > 0;
    double charge = 0;
    if (def.max_pressed_time > 0 && c.burst == 0) {
        const bool ready = refire_ready(c.cooldown) && c.reload <= 0 && !weapon.overheated && !dry;
        if (trigger && ready) {
            c.charge = float(std::min(def.max_pressed_time, double(c.charge) + dt));
            return std::nullopt;
        }
        if (!trigger && c.charge > 0) {
            trigger = true;
            charge = std::clamp(double(c.charge) / def.max_pressed_time, 0.0, 1.0);
        }
        c.charge = 0;
    }
    if (!trigger || !refire_ready(c.cooldown) || c.reload > 0 || dry) {
        return std::nullopt;
    }
    bool backup_shot = uses_clip && weapon.rounds < 0;
    if (!uses_clip && uses_unified && def.projectile != Projectile::melee && weapon.reserve <= 0) {
        if (!backup) {
            return std::nullopt;
        }
        backup_shot = true;
    }
    if (weapon.overheated) {
        return std::nullopt;
    }

    // Fire: melee swings lunge forward and sweep; ranged shots fire pellets.
    // (A "paused" perk saw the pause first: its handling is this shot's.)
    // Within a salvo, its shots are its salvo delay apart.
    if (c.burst > 0) {
        --c.burst;
    } else if (def.salvo_count > 1) {
        c.burst = uint8_t(std::min(63, def.salvo_count - 1));  // six bits on the wire
    }
    c.cooldown = add_refire(c.cooldown, (c.burst > 0 ? def.salvo_delay : def.shot_delay) * perk.speed, dt);
    c.idle = 0;
    // Firing gives a stealth field away.
    if (thrown != nullptr && thrown->projectile == Projectile::cloak) {
        c.weapons[secondary_slot].out = false;
    }
    if (def.projectile == Projectile::melee) {
        if (def.melee_lunge > 0) {
            const Vec3 fwd{-std::sin(double(input.yaw)), 0, -std::cos(double(input.yaw))};
            state.velocity.x += fwd.x * def.melee_lunge;
            state.velocity.z += fwd.z * def.melee_lunge;
            const double horiz = std::hypot(state.velocity.x, state.velocity.z);
            const double cap = std::max(12.0, def.melee_lunge * 1.4);
            if (horiz > cap) {
                state.velocity.x *= cap / horiz;
                state.velocity.z *= cap / horiz;
            }
        }
        return Shot{state.position + Vec3{0, eye_height_of(state, body), 0}, {aim_direction(input.yaw, input.pitch)},
                    c.weapon, input.aiming};
    }
    // Charged, a spread fires more of its pellets the longer it charged
    // (the bowcaster's one to seven).
    const int salvo = def.max_pressed_time > 0 && def.shots_per_salvo > 1
                          ? 1 + int(std::lround((def.shots_per_salvo - 1) * charge))
                          : def.shots_per_salvo;
    const int pellets = uses_clip     ? std::min<int>(salvo, std::abs(weapon.rounds))
                        : backup_shot ? salvo
                        : uses_unified ? std::min<int>(salvo, std::max<int>(0, weapon.reserve))
                                       : salvo;
    // Each pellet a charge; an ammo saving lets some go unspent, where the
    // ammo runs out (a clip refilled from no end saves nothing: a bigger
    // clip isn't what it's for). Backup power spends no rounds but its clip's.
    if (backup_shot) {
        if (uses_clip) weapon.rounds = int16_t(weapon.rounds + pellets);
    } else {
        if (uses_clip) {
            const int spent = uses_unified || weapon.reserve >= 0 ? spend_ammo(c, loadout, pellets) : pellets;
            weapon.rounds = int16_t(weapon.rounds - spent);
        } else if (uses_unified) {
            weapon.reserve = int16_t(std::max<int>(0, weapon.reserve - spend_ammo(c, loadout, pellets)));
            sync_unified_pool(c, loadout, def.ammo_class, weapon.reserve);
        }
    }
    if (uses_clip) {
        // A stance's or a moment's heat cut (Overwatch's 30%, Dead Man's
        // Draw's all of it) on a gun with a clip: that share of its shots'
        // rounds come from what's carried instead, so its clip lasts as much
        // longer. (Counted on the gun's shots, which client and server share.)
        if (perk.heat < 1 && (weapon.rounds != 0 || !backup_shot)) {
            const double share = 1.0 - std::max(0.0, perk.heat);
            const auto covered = [&](int shots) { return int(std::floor(shots * share + 1e-6)); };
            load_rounds(state, loadout, c.weapon, covered(weapon.shots + pellets) - covered(weapon.shots));
        }
        // Its last round fired triggers what an overheat does (Overclock: it's
        // reloaded at once).
        for (size_t i = 0; weapon.rounds == 0 && (weapon.reserve != 0 || backup) && i < loadout.triggered.size(); ++i) {
            const TriggeredPerk& p = loadout.triggered[i];
            if (p.trigger == PerkTrigger::overheat && p.cool > 0 &&
                (p.slots == 0 || (p.slots & (1u << c.weapon)) != 0) && start_perk(loadout, state, i)) {
                reload_now(state, loadout, c.weapon);
            }
        }
    }
    if (def.heat_per_shot > 0) {
        // A stance's or a moment's heat cut (Overwatch, Dead Man's Draw)
        // cuts what the shot adds beyond what cooling takes off between
        // shots, as an item's does (loadout.h, scaled_heat_per_shot).
        const double heat = perk.heat == 1 ? def.heat_per_shot : scaled_heat_per_shot(def, perk.heat, false);
        weapon.heat = float(std::min(1.0, weapon.heat + heat));
        weapon.overheated = weapon.heat >= 1;
        // An overheat triggers perks (Overclock: it vents at once; vented
        // only partly, it still cools to its threshold before firing again).
        for (size_t i = 0; weapon.overheated && i < loadout.triggered.size(); ++i) {
            const TriggeredPerk& p = loadout.triggered[i];
            if (p.trigger == PerkTrigger::overheat && (p.slots == 0 || (p.slots & (1u << c.weapon)) != 0) &&
                start_perk(loadout, state, i)) {
                weapon.heat = float(std::max(0.0, weapon.heat - p.cool));
                weapon.overheated = weapon.heat > def.heat_threshold;
            }
        }
    }
    Shot shot{state.position + Vec3{0, eye_height_of(state, body), 0}, {}, c.weapon, input.aiming};
    shot.charge = charge;
    shot.backup_ammo = backup_shot;
    // Which of a vehicle gun's fire points it leaves (bug report 265): the
    // next in turn, a pellet each.
    shot.muzzle = weapon.shots;
    weapon.shots = uint8_t((weapon.shots + std::max(1, pellets)) % muzzle_cycle);
    shot.assist = input.assist;
    for (int i = 0; i < pellets; ++i) {
        const auto [u, v] = random_pair(input.sequence ^ (uint64_t(i) << 32));
        const double aim = state.crouched ? 1 / crouch_aim_factor : 1.0;  // steadier crouched
        const double yaw = input.yaw + u * (def.yaw_spread * perk.spread + c.spread) * aim * degrees;
        const double pitch =
            input.pitch + def.shot_elevate + v * (def.pitch_spread * perk.spread + c.spread) * aim * degrees;
        shot.directions.push_back(aim_direction(yaw, pitch));
    }
    c.spread = std::min(def.spread_limit, c.spread + def.spread_per_shot * perk.spread * perk.bloom);
    return shot;
}

} // namespace

std::optional<Shot> simulate_weapons(MoveState& state, const MoveInput& input, const Loadout& loadout, double dt,
                                     const BodySize& body) {
    std::optional<Shot> shot = step_weapons(state, input, loadout, dt, body);
    // A gun ready that didn't fire this tick (not wanted, reloading,
    // overheated, charging) isn't owed a shot: its refire stops at 0
    // (loadout.h), so the next comes its whole delay after the one it fires.
    CombatState& c = state.combat;
    if (c.cooldown < 0 && !(shot && shot->weapon == c.weapon)) c.cooldown = 0;
    return shot;
}

void step_jetpack(MoveState& state, const MoveInput& input, const WeaponDef& jet, MoveParams& params, double dt) {
    WeaponState& tank = state.combat.weapons[secondary_slot];
    const bool down = input.held(MoveInput::secondary);
    const bool press = down && !state.combat.tactical_held;  // (simulate_weapons keeps it, after)
    const bool able = !state.rolling() && state.stagger <= 0 && !state.blocking;
    double fuel = 1.0 - double(tank.heat);
    bool burning = false;
    const double s = std::sin(double(input.yaw)), c = std::cos(double(input.yaw));
    const double f = input.forward / 127.0, r = input.right / 127.0;
    const bool steering = f * f + r * r > 0.09;
    if (press && able && fuel >= jet.jet_fuel_min) {
        // Lit: up (from the ground, on top of a jump: Battlefront's jump,
        // then jet), or a leap the way its stick points (else ahead).
        fuel -= jet.jet_fuel_initial;
        burning = true;
        if (jet.jet_hover) {
            state.velocity.y = std::max(0.0, state.velocity.y) + jet.jet_jump + (state.grounded ? params.jump_speed : 0.0);
        } else {
            Vec3 way{-s, 0, -c};
            if (steering) {
                way = Vec3{-s, 0, -c} * f + Vec3{c, 0, -s} * r;
                way = way * (1.0 / way.length());
            }
            state.velocity = way * (jet.jet_jump * 0.6);
            state.velocity.y = jet.jet_jump * 0.5;
        }
        state.grounded = false;
        state.crouched = false;
        state.sprinting = false;
    }
    const bool lit = burning || state.jetting;
    if (jet.jet_hover && lit && down && able && !state.grounded && fuel > 0) {
        // Held up: no gravity, its rise or fall eased to a stop, steered as
        // its class's ControlSpeed jet (1.5 a run's speed, 1.25 a strafe's)
        // at its JetAcceleration.
        burning = true;
        fuel -= jet.jet_fuel_cost * dt;
        params.gravity = 0;
        const double vy = state.velocity.y, ease = jet.jet_push * dt;
        state.velocity.y = vy > 0 ? std::max(0.0, vy - ease) : std::min(0.0, vy + ease);
        params.air_accel = std::max(params.air_accel, jet.jet_acceleration);
        params.run_speed *= 1.5;
        params.strafe_speed *= 1.25;
    } else if (!jet.jet_hover && lit && !state.grounded) {
        // Mid-leap: on at its speed, steered by its stick (let go, it flies on).
        burning = true;
        const double speed = std::hypot(state.velocity.x, state.velocity.z);
        params.run_speed = params.strafe_speed = std::max(params.run_speed, speed);
        params.air_accel = steering ? jet.jet_acceleration : 0.0;
    }
    if (!burning) fuel += jet.jet_fuel_recharge * dt;
    fuel = std::clamp(fuel, 0.0, 1.0);
    tank.heat = float(1.0 - fuel);
    tank.overheated = fuel < jet.jet_fuel_min;  // (too little to light: the HUD's)
    state.jetting = burning;
}

std::optional<Shot> simulate_character(MoveState& state, const MoveInput& input, bool alive, const World& world,
                                       const Loadout& loadout, const CharacterStats& stats, double dt,
                                       std::span<const VehicleClass> vehicles, const Battlefield* field,
                                       const BodySize* body) {
    for (float& t : state.perk_time) {
        t = std::max(0.0f, t - float(dt));
    }
    if (state.vehicle >= 0 && size_t(state.vehicle) < vehicles.size()) {
        state.stowed = false;  // a vehicle's guns are never put away
        state.scanner = 0;     // nor is a scanner held in one
    }
    if (state.vehicle >= 0 && size_t(state.vehicle) < vehicles.size() && state.seat > 0) {
        // A gunner: carried, its guns turned within the seat's limits.
        const VehicleSeat* seat = vehicle_seat(vehicles[size_t(state.vehicle)], state.seat);
        if (!alive || seat == nullptr) {
            return std::nullopt;
        }
        state.pitch = input.pitch;
        MoveInput aimed = input;
        const auto [yaw, pitch] = seat_aim(state, input, *seat);
        aimed.yaw = float(yaw);
        aimed.pitch = float(pitch);
        state.roll_yaw = float(yaw);  // the guns' way, for drawing them
        state.pitch = float(pitch);
        aimed.buttons &= uint8_t(~(MoveInput::secondary | MoveInput::crouch | MoveInput::jump | MoveInput::sprint));
        std::optional<Shot> shot = simulate_weapons(state, aimed, seat->loadout, dt);
        if (shot) {
            shot->origin = seat_muzzle(state, *seat);
        }
        return shot;
    }
    if (state.vehicle >= 0 && size_t(state.vehicle) < vehicles.size()) {
        const VehicleClass& vehicle = vehicles[size_t(state.vehicle)];
        MoveInput steer = input;
        if (!alive) {
            steer.forward = steer.right = 0;
            steer.buttons = 0;
            steer.yaw = state.yaw;
        }
        simulate_vehicle(state, steer, world, vehicle, dt, field, stats.vehicle_speed, stats.vehicle_boost_drain);
        if (!alive) {
            return std::nullopt;
        }
        MoveInput aimed = input;
        const auto [yaw, pitch] = vehicle_aim(state, input, vehicle);
        aimed.yaw = float(yaw);
        aimed.pitch = float(pitch);
        state.roll_yaw = float(yaw);  // the guns' way, for drawing them
        // Its second weapon (a starfighter's torpedoes, a gunship's
        // missiles) on the secondary button, its first on fire: each fires
        // its own, switching to it first. Each keeps its own refire timer,
        // heat and reload, as in Battlefront II, so firing one never holds
        // the other back. With both buttons held, the second fires whenever
        // it's ready and the first in between (one shot a tick). A salvo
        // under way finishes first.
        CombatState& c = state.combat;
        // Whether a slot's weapon can fire this tick (its timers counted down by it).
        const auto ready = [&](int slot) {
            const WeaponDef* def = weapon_in_slot(vehicle.loadout, slot);
            if (def == nullptr) {
                return false;
            }
            const WeaponState& w = c.weapons[size_t(slot)];
            const bool held = slot == c.weapon;
            const double wait = held ? c.cooldown : double(w.cooldown);
            const double reloading = held ? c.reload : double(w.reload);
            const bool spent = def->rounds_per_clip > 0 && w.rounds <= 0 && w.reserve == 0;
            return refire_ready(count_down_refire(wait, dt)) && reloading <= dt && !w.overheated && !spent;
        };
        const bool second = input.held(MoveInput::secondary) && weapon_in_slot(vehicle.loadout, 1) != nullptr;
        const bool first = input.held(MoveInput::fire);
        int slot = -1;
        if (c.burst > 0) {
            slot = c.weapon;
        } else if (second && first) {
            slot = ready(1) ? 1 : ready(0) ? 0 : c.weapon;
        } else if (second) {
            slot = 1;
        } else if (first) {
            slot = 0;
        }
        if (slot >= 0) {
            aimed.weapon = uint8_t(slot);
            if (slot == 1 ? second : first) {
                aimed.buttons |= MoveInput::fire;
            } else {
                aimed.buttons &= uint8_t(~MoveInput::fire);
            }
        }
        // At once: a soldier's swap time held the first shot back, so a
        // press of the button didn't drop a bomb (it had to be held). The
        // one put away goes on reloading and counting down its refire, as a
        // holstered gun reloads; the one brought up has its own left.
        if (aimed.weapon != c.weapon && aimed.weapon < hand_slots && weapon_in_slot(vehicle.loadout, aimed.weapon)) {
            WeaponState& put = c.weapons[c.weapon];
            put.reload = float(c.reload);
            put.cooldown = float(std::max(0.0, c.cooldown));  // (not fired now: owed nothing)
            c.weapon = uint8_t(aimed.weapon);
            WeaponState& brought = c.weapons[c.weapon];
            c.reload = double(brought.reload);
            c.cooldown = double(brought.cooldown);
            brought.reload = 0;
            brought.cooldown = 0;
            c.charge = 0;
        }
        aimed.buttons &= uint8_t(~(MoveInput::secondary | MoveInput::crouch | MoveInput::jump));
        std::optional<Shot> shot = simulate_weapons(state, aimed, vehicle.loadout, dt);
        if (shot) {
            shot->origin = vehicle_muzzle(state, vehicle);
        }
        return shot;
    }
    if (!alive) {
        MoveInput idle;
        idle.sequence = input.sequence;
        idle.yaw = state.yaw;
        state.jetting = false;
        state = simulate_move(state, idle, world, stats.move, dt);
        return std::nullopt;
    }
    MoveInput char_input = input;
    const WeaponDef* active_w = weapon_in_slot(loadout, state.combat.weapon);
    if (active_w == nullptr || active_w->projectile != Projectile::melee) {
        char_input.buttons &= uint8_t(~MoveInput::block);
    }
    // Its weapon put away, or the resource scanner in its hand instead:
    // nothing fired, thrown, reloaded or blocked with.
    state.stowed = input.stowed;
    state.scanner = input.scanner <= scanner_modes ? input.scanner : 0;
    if (state.stowed || state.scanner != 0) {
        char_input.buttons &= uint8_t(~(MoveInput::fire | MoveInput::secondary | MoveInput::reload | MoveInput::block));
    }
    // Active perks change how it moves (Pathfinder, Ghost Step...); a melee
    // weapon how it blocks and parries (Iron Guard, Riposte).
    const bool was_rolling = state.rolling();
    MoveParams params = loadout.triggered.empty() ? stats.move : perk_stats(stats, loadout, state).move;
    if (body != nullptr) fit_move(params, *body);  // (its own body's walls: body.h)
    if (active_w != nullptr && active_w->projectile == Projectile::melee) {
        params.block_cost = active_w->block_cost;
        params.parry_window *= active_w->parry_window;
    }
    if (const WeaponDef* jet = weapon_in_slot(loadout, secondary_slot); jet && jet->projectile == Projectile::jet) {
        step_jetpack(state, char_input, *jet, params, dt);
    } else {
        state.jetting = false;
    }
    state = simulate_move(state, char_input, world, params, dt);
    if (!loadout.triggered.empty()) {
        const bool planted = state.grounded && !state.rolling() && std::hypot(state.velocity.x, state.velocity.z) < 0.25;
        state.planted = planted ? std::min(60.0f, state.planted + float(dt)) : 0.0f;
        const bool still = state.crouched && state.grounded && std::hypot(state.velocity.x, state.velocity.z) < 0.25;
        state.still = still ? std::min(60.0f, state.still + float(dt)) : 0.0f;
        if (!was_rolling && state.rolling()) {
            for (size_t i = 0; i < loadout.triggered.size(); ++i) {
                if (loadout.triggered[i].trigger == PerkTrigger::roll) start_perk(loadout, state, i);
            }
        }
    }
    return simulate_weapons(state, char_input, loadout, dt, body != nullptr ? *body : human_body);
}

double explosion_push(const WeaponDef& weapon, Vec3 center, Vec3 feet) {
    if (weapon.explosion_push <= 0 || weapon.push_outer <= 0) {
        return 0;
    }
    const double distance = (feet + Vec3{0, 1.0, 0} - center).length();
    if (distance >= weapon.push_outer) {
        return distance <= weapon.push_inner ? weapon.explosion_push : 0;
    }
    if (distance <= weapon.push_inner) {
        return weapon.explosion_push;
    }
    return weapon.explosion_push * (weapon.push_outer - distance) / (weapon.push_outer - weapon.push_inner);
}

namespace {

// An explosion's damage at `distance` from a body.
double explosion_falloff(const WeaponDef& weapon, double distance) {
    if (distance <= weapon.explosion_inner) {
        return weapon.explosion_damage;
    }
    if (distance >= weapon.explosion_outer) {
        return 0;
    }
    return weapon.explosion_damage * (weapon.explosion_outer - distance) /
           (weapon.explosion_outer - weapon.explosion_inner);
}

}  // namespace

double explosion_damage(const WeaponDef& weapon, Vec3 center, Vec3 feet, double radius, double height) {
    if (weapon.explosion_damage <= 0 || weapon.explosion_outer <= 0) {
        return 0;
    }
    // Distance to the body's nearest point: out from its side, and up (or
    // down) from its top (or bottom).
    const double out = std::max(0.0, std::hypot(center.x - feet.x, center.z - feet.z) - radius);
    const double up = center.y - std::clamp(center.y, feet.y, feet.y + height);
    return explosion_falloff(weapon, std::hypot(out, up));
}

double explosion_damage(const WeaponDef& weapon, Vec3 center, Vec3 feet) {
    return explosion_damage(weapon, center, feet, human_body);
}

double explosion_damage(const WeaponDef& weapon, Vec3 center, Vec3 feet, const BodySize& body) {
    if (weapon.explosion_damage <= 0 || weapon.explosion_outer <= 0) {
        return 0;
    }
    // Distance to the body: its axis, less its radius.
    const double y = std::clamp(center.y, feet.y, feet.y + body.height);
    const double distance =
        std::max(0.0, std::sqrt((center.x - feet.x) * (center.x - feet.x) + (center.y - y) * (center.y - y) +
                                (center.z - feet.z) * (center.z - feet.z)) -
                          body.radius);
    return explosion_falloff(weapon, distance);
}

std::optional<double> segment_hits_body(Vec3 a, Vec3 b, Vec3 feet, double yaw, double radius, double height,
                                        double length) {
    const double reach = length * 0.5 - radius;  // from the middle to the end cylinders' middles
    if (reach <= 0) {
        return segment_hits_cylinder(a, b, feet, radius, height);
    }
    const Vec3 forward{-std::sin(yaw), 0, -std::cos(yaw)};
    // Overlapping (a cylinder each radius along): no gaps between them.
    const int count = 1 + int(std::ceil(2.0 * reach / radius));
    std::optional<double> nearest;
    for (int i = 0; i < count; ++i) {
        const double along = -reach + 2.0 * reach * double(i) / double(count - 1);
        if (const auto t = segment_hits_cylinder(a, b, feet + forward * along, radius, height);
            t && (!nearest || *t < *nearest)) {
            nearest = t;
        }
    }
    return nearest;
}

std::optional<double> segment_hits_cylinder(Vec3 a, Vec3 b, Vec3 feet, double radius, double height) {
    // The part of the segment inside the infinite cylinder, in XZ...
    const double dx = b.x - a.x, dz = b.z - a.z;
    const double fx = a.x - feet.x, fz = a.z - feet.z;
    double t0 = 0, t1 = 1;
    const double qa = dx * dx + dz * dz;
    const double qc = fx * fx + fz * fz - radius * radius;
    if (qa < 1e-12) {
        if (qc > 0) {
            return std::nullopt;  // straight up or down, outside
        }
    } else {
        const double qb = 2 * (fx * dx + fz * dz);
        const double disc = qb * qb - 4 * qa * qc;
        if (disc < 0) {
            return std::nullopt;
        }
        const double root = std::sqrt(disc);
        t0 = std::max(t0, (-qb - root) / (2 * qa));
        t1 = std::min(t1, (-qb + root) / (2 * qa));
    }
    // ...and between its bottom and top.
    const double dy = b.y - a.y;
    if (std::abs(dy) < 1e-12) {
        if (a.y < feet.y || a.y > feet.y + height) {
            return std::nullopt;
        }
    } else {
        double y0 = (feet.y - a.y) / dy;
        double y1 = (feet.y + height - a.y) / dy;
        if (y0 > y1) {
            std::swap(y0, y1);
        }
        t0 = std::max(t0, y0);
        t1 = std::min(t1, y1);
    }
    if (t0 > t1) {
        return std::nullopt;
    }
    return t0;
}

ShieldHitResult apply_shield_damage(double& shield, double mitigated_amount, DamageType type,
                                    double extra_shield_disrupt, double shield_factor) {
    ShieldHitResult out;
    if (mitigated_amount <= 0) {
        return out;
    }
    // Shield points a point of damage takes (a weapon's shield factor).
    const double f = std::max(0.05, shield_factor);
    if (type == DamageType::electro) {
        const double drain = mitigated_amount * 1.75 * f;
        if (shield <= 0) {
            out.health_damage = mitigated_amount;
        } else if (shield >= drain) {
            shield -= drain;
            out.shield_damage = drain;
        } else {
            out.overloaded = true;
            out.shield_damage = shield;
            out.disrupt_seconds = 3.0;
            out.health_damage = mitigated_amount * (1.0 - shield / drain);
            shield = 0;
        }
        return out;
    }
    if (type == DamageType::melee) {
        const double pierce = mitigated_amount * 0.5;
        const double shield_portion = mitigated_amount - pierce;
        const double absorbed = std::min(shield, shield_portion * f);
        shield -= absorbed;
        double extra = 0;
        if (extra_shield_disrupt > 2.5 && shield > 0) {
            extra = std::min(shield, shield_portion * 0.5 * f);
            shield -= extra;
        }
        out.shield_damage = absorbed + extra;
        out.health_damage = pierce + (shield_portion - absorbed / f);
        out.disrupt_seconds = std::max(2.5, extra_shield_disrupt);
        return out;
    }
    const double absorbed = std::min(shield, mitigated_amount * f);
    shield -= absorbed;
    out.shield_damage = absorbed;
    out.health_damage = mitigated_amount - absorbed / f;
    return out;
}

double hit_damage(const WeaponDef& weapon, double base, bool headshot, double roll) {
    double amount = base * (headshot ? weapon.headshot_multiplier : weapon.body_multiplier);
    if (weapon.crit_chance > 0 && roll < weapon.crit_chance) {
        amount *= weapon.crit_multiplier;
    }
    return amount;
}

void spend_pierce(WeaponDef& weapon) {
    weapon.damage *= weapon.pierced_damage;
    if (weapon.damage_final > 0) weapon.damage_final *= weapon.pierced_damage;
    weapon.pierced_damage = 1;
}

bool hit_effect_lands(const WeaponDef& weapon, double roll) {
    return weapon.hit_effect && weapon.hit_effect->duration > 0 && roll < weapon.hit_effect->chance;
}

} // namespace swbfo::core
