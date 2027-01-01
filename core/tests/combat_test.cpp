// Weapons (fire rate, clips, heat, switching, spread), weapon, gear and
// loadout files, character statistics and armor, bolt hits, explosives, and
// server-side combat with lag compensation over a simulated network.

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <numbers>
#include <optional>
#include <tuple>

#include "swbfo/core/body.h"
#include "swbfo/core/bot.h"
#include "swbfo/core/client.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/items.h"
#include "swbfo/core/melee_combo.h"
#include "swbfo/core/net/bytes.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

// A test player's full health: the base 400 and a human's own 15.
constexpr double player_hp = 415;  // (checked against species.cpp at the start of main)
using swbfo::test::near;

namespace {

constexpr double dt = 1.0 / 30;

// Holds `buttons` for `ticks` ticks; returns how many shots came out.
int hold(MoveState& state, const Loadout& loadout, uint8_t buttons, int ticks, uint32_t& sequence, int weapon = 0) {
    int shots = 0;
    for (int i = 0; i < ticks; ++i) {
        MoveInput input;
        input.sequence = ++sequence;
        input.buttons = buttons;
        input.weapon = uint8_t(weapon);
        shots += simulate_weapons(state, input, loadout, dt) ? 1 : 0;
    }
    return shots;
}

// Item files and a loadout naming them, from its Items folder.
std::filesystem::path write_items(const std::string& test) {
    const auto dir = std::filesystem::temp_directory_path() / ("swbfo_combat_test_" + test);
    std::filesystem::create_directories(dir / "items");
    std::filesystem::create_directories(dir / "loadouts");
    return dir;
}

void test_loadout_files() {
    const auto dir = write_items("files");
    std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\nShotDelay = 0.25\nRoundsPerClip = 30\n"
                                                  "MaxDamage = 50.0\nPersonScale = 0.5\nVelocity = 250\n";
    std::ofstream(dir / "items" / "pistol.ini") << "[weapon]\nName = pistol\nRoundsPerClip = 0\nHeatPerShot = 0.2\n"
                                                   "DamageType = ballistic\n";
    std::ofstream(dir / "items" / "plate.ini") << "[gear]\nName = plate\nSlot = chest\n"
                                                  "Modifier = mitigation + 0.1\nModifier = mitigation_laser + 0.5\n"
                                                  "Modifier = run_speed * 0.8\nModifier = max_health + 100\n"
                                                  "Modifier = jump_height * 0.5\n";
    std::ofstream(dir / "items" / "helmet.ini") << "[gear]\nName = helmet\nSlot = head\nModifier = run_speed * 0.5\n";
    std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nName = trooper\nPrimary = rifle\nSidearm = pistol\n"
                                                       "Gear = plate\nGear = helmet\n";
    const Loadout loadout = load_loadout(dir / "loadouts" / "trooper.ini");
    CHECK(loadout.name == "trooper" && loadout.gear.size() == 2 && !loadout.weapons[secondary_slot]);
    const WeaponDef* rifle = weapon_in_slot(loadout, primary_slot);
    const WeaponDef* pistol = weapon_in_slot(loadout, sidearm_slot);
    CHECK(rifle && rifle->name == "rifle" && rifle->damage == 25 && rifle->rounds_per_clip == 30);
    CHECK(rifle->bolt_speed == 250 && rifle->damage_type == DamageType::laser);
    CHECK(pistol && pistol->rounds_per_clip == 0 && pistol->heat_per_shot == 0.2 && pistol->damage_type == DamageType::ballistic);

    // Gear changes statistics: additions, then multipliers, all stacking.
    const CharacterStats base;
    const CharacterStats stats = stats_for(loadout, base);
    CHECK(stats.max_health == 500 && near(stats.move.run_speed, 7 * 0.8 * 0.5));
    CHECK(near(stats.move.jump_speed * stats.move.jump_speed / (2 * 9.8), base.move.jump_speed * base.move.jump_speed / (2 * 9.8) / 2));
    CHECK(near(stats.mitigation, 0.1) && near(stats.mitigation_by_type[size_t(DamageType::laser)], 0.5));
    // General mitigation, then by type: a 100-point laser hit does 45, a ballistic one 90.
    CHECK(near(mitigated_damage(stats, 100, DamageType::laser), 45));
    CHECK(near(mitigated_damage(stats, 100, DamageType::ballistic), 90));
    CHECK(near(mitigated_damage(base, 100, DamageType::explosive), 100));

    // Bad files say what's wrong.
    std::ofstream(dir / "loadouts" / "missing.ini") << "[loadout]\nPrimary = blaster_that_isnt_there\n";
    std::ofstream(dir / "items" / "odd.ini") << "[gear]\nName = odd\nModifier = luck + 1\n";
    std::ofstream(dir / "loadouts" / "odd.ini") << "[loadout]\nPrimary = rifle\nGear = odd\n";
    std::ofstream(dir / "loadouts" / "two_plates.ini") << "[loadout]\nPrimary = rifle\nGear = plate\nGear = plate\n";
    for (const char* bad : {"missing.ini", "odd.ini", "two_plates.ini"}) {
        bool threw = false;
        try {
            load_loadout(dir / "loadouts" / bad);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        CHECK(threw);
    }
    std::filesystem::remove_all(dir);
}

void test_rifle() {
    Loadout loadout;  // E-11: a shot every 0.166 s, 50-round clips
    loadout.weapons[0]->rounds_per_clip = 12;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    uint32_t sequence = 0;
    // Five ticks a shot at 30 Hz: six shots in a second.
    CHECK(hold(state, loadout, MoveInput::fire, 30, sequence) == 6);
    CHECK(state.combat.weapons[0].rounds == 6);
    // Each counted: which of a vehicle gun's fire points the next leaves (bug report 265).
    CHECK(state.combat.weapons[0].shots == 6);
    // Emptying the clip reloads, once the last shot's delay is over.
    CHECK(hold(state, loadout, MoveInput::fire, 35, sequence) == 6 && state.combat.reload > 0);
    // The reload started 4 ticks ago and takes 1.5 s (45 ticks).
    CHECK(hold(state, loadout, MoveInput::fire, 40, sequence) == 0);
    CHECK(hold(state, loadout, 0, 3, sequence) == 0 && state.combat.weapons[0].rounds == 12);
    // Reloading by hand, from a partial clip.
    hold(state, loadout, MoveInput::fire, 1, sequence);
    hold(state, loadout, 0, 10, sequence);
    hold(state, loadout, MoveInput::reload, 1, sequence);
    CHECK(state.combat.reload > 0);
    hold(state, loadout, 0, 46, sequence);
    CHECK(state.combat.weapons[0].rounds == 12 && state.combat.reload == 0);
}

// Battlefront II's clips and reloads (the owner, 2026-12-31: "when we brought
// back ammo we didnt bring back reloading"), as its own code has them: what's
// left in the clip goes back to what's carried as a reload starts, the clip's
// filled at its end; it starts by itself once the clip's empty and the last
// shot's delay is over, or on the button with some gone; put away, it waits,
// and goes on once the gun's drawn again.
void test_reloads() {
    WeaponDef gun;
    gun.ammo_class = AmmoClass::standard;
    gun.shot_delay = 0.2;
    gun.rounds_per_clip = 10;
    gun.reload_time = 1.0;
    WeaponDef pistol;
    pistol.rounds_per_clip = 0;
    Loadout lo;
    lo.weapons = {};
    lo.weapons[primary_slot] = gun;
    lo.weapons[sidearm_slot] = pistol;
    lo.unified_standard_ammo = 27;
    lo.standard_ammo_plain = true;
    const auto fresh = [&](MoveState& state) { reset_loadout(state, lo, stats_for(lo)); };
    uint32_t seq = 0;
    {
        MoveState state;
        fresh(state);
        const WeaponState& w = state.combat.weapons[primary_slot];
        CHECK(w.rounds == 10 && w.reserve == 17);
        // By hand, from a partial clip: its 7 go back at once, and it's full
        // in the reload time.
        while (w.rounds > 7) hold(state, lo, MoveInput::fire, 1, seq);
        hold(state, lo, 0, 10, seq);
        hold(state, lo, MoveInput::reload, 1, seq);
        CHECK(state.combat.reload > 0 && w.rounds == 0 && w.reserve == 24);
        CHECK(hold(state, lo, MoveInput::fire, 28, seq) == 0 && state.combat.reload > 0);
        hold(state, lo, 0, 4, seq);
        CHECK(state.combat.reload == 0 && w.rounds == 10 && w.reserve == 14);
        // A full clip isn't reloaded.
        hold(state, lo, MoveInput::reload, 2, seq);
        CHECK(state.combat.reload == 0 && w.rounds == 10);
        // Emptied, with the trigger let go: by itself, its last shot's delay over.
        while (w.rounds > 0) hold(state, lo, MoveInput::fire, 1, seq);
        CHECK(state.combat.reload == 0);
        hold(state, lo, 0, 8, seq);
        CHECK(state.combat.reload > 0);
        // Put away, it waits where it was; drawn again, it goes on.
        const double left = state.combat.reload;
        hold(state, lo, 0, 60, seq, sidearm_slot);
        CHECK(state.combat.weapon == sidearm_slot && state.combat.reload == 0 && w.rounds == 0 &&
              near(w.reload, left, 1e-4));
        hold(state, lo, 0, 1, seq);
        CHECK(near(state.combat.reload, left - dt, 1e-4) && w.reload == 0);
        hold(state, lo, 0, 32, seq);
        CHECK(w.rounds == 10 && w.reserve == 4);
        // The last clip is only what's left.
        while (w.rounds > 0) hold(state, lo, MoveInput::fire, 1, seq);
        hold(state, lo, 0, 40, seq);
        CHECK(w.rounds == 4 && w.reserve == 0);
        // Nothing to reload with: the button does nothing.
        hold(state, lo, MoveInput::reload, 2, seq);
        CHECK(state.combat.reload == 0 && w.rounds == 4);
        // Out altogether: backup power, in clips too, reloaded as any other.
        while (w.rounds > 0) hold(state, lo, MoveInput::fire, 1, seq);
        int shots = 0, backup = 0;
        for (int i = 0; i < 300; ++i) {  // 10 s: 10 shots in 2 s, then 1 s reloading
            MoveInput in;
            in.sequence = ++seq;
            in.buttons = MoveInput::fire;
            if (const auto shot = simulate_weapons(state, in, lo, dt)) ++shots, backup += shot->backup_ammo;
        }
        CHECK(shots == backup && shots >= 30 && shots <= 36);
        CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 0);
        // Rounds again (an ammo droid's): it reloads with them at once.
        CHECK(resupply(state, lo, droid_ammo_step));
        hold(state, lo, 0, 1, seq);
        hold(state, lo, 0, 40, seq);
        CHECK(w.rounds == 10 && w.reserve == 40);
    }
    // No end of spare rounds (a bot's, an outlaw's): a clip all the same.
    {
        Loadout endless = lo;
        endless.unified_standard_ammo = -1;
        endless.weapons[primary_slot]->ammo = 0;
        MoveState state;
        reset_loadout(state, endless, stats_for(endless));
        const int shots = hold(state, endless, MoveInput::fire, 300, seq);
        CHECK(shots >= 30 && shots <= 36 && state.combat.weapons[primary_slot].reserve == -1);
    }
    // What works on heat, on a clip. A stance's 30% less heat (Overwatch):
    // three of every ten rounds come from the spare ones; no heat at all
    // (Dead Man's Draw): all of them.
    for (const double heat : {0.7, 0.0}) {
        Loadout stance = lo;
        stance.unified_standard_ammo = 200;
        TriggeredPerk p;
        p.id = "test_stance";
        p.trigger = PerkTrigger::kill;
        p.duration = 1000;
        p.slots = 1;
        p.weapons.push_back({WeaponModifier::heat, heat});
        stance.triggered.push_back(p);
        MoveState state;
        reset_loadout(state, stance, stats_for(stance));
        state.perk_time[0] = 1000;
        const WeaponState& w = state.combat.weapons[primary_slot];
        int shots = 0;
        while (w.rounds > 0 && shots < 40) shots += hold(state, stance, MoveInput::fire, 1, seq);
        CHECK(heat == 0 ? shots == 40 && w.rounds == 10 : shots >= 13 && shots <= 15);
        CHECK(remaining_unified_ammo(state.combat, stance, AmmoClass::standard) == 200 - shots);
        // With one round in the clip too.
        if (heat == 0) {
            state.combat.weapons[primary_slot].rounds = 1;
            hold(state, stance, 0, 10, seq);
            CHECK(hold(state, stance, MoveInput::fire, 20, seq) >= 3 && w.rounds == 1 && state.combat.reload == 0);
        }
    }
    // An overheat's perk (Overclock): the clip's last round reloads it at
    // once, then not again till it's ready.
    {
        Loadout over = lo;
        over.unified_standard_ammo = 200;
        TriggeredPerk p;
        p.id = "test_overclock";
        p.trigger = PerkTrigger::overheat;
        p.cool = 1;
        p.cooldown = 20;
        p.slots = 1;
        over.triggered.push_back(p);
        MoveState state;
        reset_loadout(state, over, stats_for(over));
        const WeaponState& w = state.combat.weapons[primary_slot];
        int shots = 0;
        while (state.combat.reload <= 0 && shots < 60) shots += hold(state, over, MoveInput::fire, 1, seq);
        CHECK(shots == 20 && w.rounds == 0);
        CHECK(remaining_unified_ammo(state.combat, over, AmmoClass::standard) == 180);
    }
    // A chained hit's round back (Rhythm): out of the spare, never past full
    // nor into a clip being reloaded.
    {
        MoveState state;
        fresh(state);
        const WeaponState& w = state.combat.weapons[primary_slot];
        while (w.rounds > 8) hold(state, lo, MoveInput::fire, 1, seq);
        load_rounds(state, lo, primary_slot, 1);
        CHECK(w.rounds == 9 && w.reserve == 16);
        load_rounds(state, lo, primary_slot, 5);
        CHECK(w.rounds == 10 && w.reserve == 15);
        hold(state, lo, MoveInput::fire, 7, seq);
        hold(state, lo, MoveInput::reload, 1, seq);
        load_rounds(state, lo, primary_slot, 3);
        CHECK(state.combat.reload > 0 && w.rounds == 0);
    }
}

// The catalog's guns have Battlefront II's clips and reload times: every one
// whose class has a clip has one and no heat; what cuts heat grows it, in
// whole shots and never past max_heat_shots_gain times its stock; Mk leaves it.
void test_catalog_clips() {
    if (!std::filesystem::exists("game/imported_assets/items")) return;
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini", "game/imported_assets/items");
    const auto with = [&](const char* id, const std::string& mods, ItemGrade grade = ItemGrade::standard, int mark = 1) {
        ItemInstance inst{1, 1, id, grade, "", mods.empty() ? "{}" : "{\"mods\":\"" + mods + "\"}", 1, mark};
        return catalog.resolve_weapon(catalog.tuned(*catalog.find(id), inst), grade, mark);
    };
    const auto is = [&](const char* id, int clip, double reload) {
        const WeaponDef w = with(id, "");
        if (w.rounds_per_clip != clip || !near(w.reload_time, reload, 1e-6) || w.heat_per_shot != 0) {
            std::printf("%s: clip %d, reload %.2f s, heat %.3f\n", id, w.rounds_per_clip, w.reload_time, w.heat_per_shot);
            CHECK(false);
        }
    };
    is("wp_rifle_e11", 50, 1.5);
    is("wp_bf2_imp_shotgun", 40, 1.75);
    is("wp_bf2_imp_sniper_rifle", 8, 2.0);
    CHECK(with("wp_bf2_imp_pistol", "").rounds_per_clip == 0 && with("wp_bf2_imp_pistol", "").heat_per_shot > 0);
    CHECK(with("wp_rifle_e11", "mod_heat_sink").rounds_per_clip == 63);  // (50 / 0.8)
    CHECK(with("wp_rifle_e11", "mod_power_cell").rounds_per_clip == 65 &&
          near(with("wp_rifle_e11", "mod_power_cell").reload_time, 1.5 * 1.15, 1e-6));
    CHECK(with("wp_rifle_e11", "mod_heat_sink,mod_power_cell", ItemGrade::exceptional).rounds_per_clip == 75);  // (the cap)
    CHECK(with("wp_bf2_imp_shotgun", "mod_heat_sink,mod_heat_sink").rounds_per_clip == 56);  // (60 is 7 whole shots)
    CHECK(with("wp_bf2_imp_shotgun", "mod_heat_sink").rounds_per_clip == 48);  // (6 shots of 8)
    int clipped = 0, wrong = 0;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::weapon || !weapon_has_clip_or_heat(def.archetype)) continue;
        ItemDef plain = def;
        plain.heat_mult = plain.clip_mult = 1;
        const WeaponDef stock = catalog.resolve_weapon(plain);
        if (stock.rounds_per_clip <= 0) continue;
        ++clipped;
        const ItemInstance inst{1, 1, def.id, ItemGrade::exceptional, "", "{\"mods\":\"mod_heat_sink,mod_heat_sink\"}", 1, 10};
        const WeaponDef most = catalog.resolve_weapon(catalog.tuned(def, inst), ItemGrade::exceptional, 10);
        const WeaponDef mk0 = catalog.resolve_weapon(def), mkx = catalog.resolve_weapon(def, ItemGrade::standard, 10);
        const bool ok = stock.heat_per_shot == 0 && stock.reload_time > 0 && most.rounds_per_clip >= mk0.rounds_per_clip &&
                        most.rounds_per_clip <= stock.rounds_per_clip * max_heat_shots_gain &&
                        most.rounds_per_clip % std::max(1, most.shots_per_salvo) == 0 &&
                        mk0.rounds_per_clip == mkx.rounds_per_clip && !stock.reload_sound.empty();
        if (!ok) std::printf("  clip wrong: %s %d -> %d\n", def.id.c_str(), stock.rounds_per_clip, most.rounds_per_clip);
        wrong += !ok;
    }
    std::printf("catalog clips: %d guns with a clip, %d wrong\n", clipped, wrong);
    CHECK(clipped > 40 && wrong == 0);
}

void test_heat() {
    Loadout loadout;
    WeaponDef pistol;  // Battlefront's com_weap_inf_pistol: no clip, overheats
    pistol.rounds_per_clip = 0;
    pistol.shot_delay = 0.2;
    pistol.heat_per_shot = 0.175;
    pistol.heat_recover_rate = 0.3;
    pistol.heat_threshold = 0.25;
    loadout.weapons[0] = pistol;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    uint32_t sequence = 0;
    int shots = 0;
    int ticks = 0;
    while (!state.combat.weapons[0].overheated && ticks < 300) {
        shots += hold(state, loadout, MoveInput::fire, 1, sequence);
        ++ticks;
    }
    CHECK(state.combat.weapons[0].overheated && shots >= 7 && shots <= 10);
    // Overheated: no shots until it cools to the threshold (0.75 at 0.3/s: 2.5 s).
    CHECK(hold(state, loadout, MoveInput::fire, 70, sequence) == 0);
    CHECK(hold(state, loadout, MoveInput::fire, 10, sequence) >= 1 && !state.combat.weapons[0].overheated);
}

// Firing a gun non-stop from cold for a minute: shots before it first
// overheats (0: it never did), and shots a second over the minute.
struct HeatRun {
    int cold = 0;
    double sustained = 0;
    int lockout = 0;  // ticks from the shot that first overheats it to the next
};

// (perks: triggered perks held active throughout, Last Stand's way.)
HeatRun run_heat(WeaponDef w, const std::vector<TriggeredPerk>& perks = {}) {
    Loadout loadout;
    w.ammo = 0;  // (unlimited, as out in the world)
    w.ammo_class = AmmoClass::none;
    loadout.weapons = {};
    loadout.weapons[0] = w;
    loadout.triggered = perks;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    for (size_t i = 0; i < perks.size(); ++i) state.perk_time[i] = 1000;
    uint32_t sequence = 0;
    HeatRun run;
    int shots = 0;
    constexpr int minute = 60 * 30;
    int overheated_at = -1;
    for (int i = 0; i < minute; ++i) {
        const int fired = hold(state, loadout, MoveInput::fire, 1, sequence);
        shots += fired;
        if (fired > 0 && overheated_at >= 0 && run.lockout == 0) run.lockout = i - overheated_at;
        if (run.cold == 0 && state.combat.weapons[0].overheated) run.cold = shots, overheated_at = i;
    }
    run.sustained = shots / 60.0;
    return run;
}

// The server enforces overheating (bug report 213): an overheated gun
// fires nothing, however the trigger's held, until it cools to its
// threshold, and a heat-off perk (Rhythm's 0.03 a hit) doesn't end that.
void test_overheat_lockout() {
    WeaponDef gun;  // a slow gun on heat: 5 shots from cold
    gun.rounds_per_clip = 0;
    gun.shot_delay = 1.0;
    gun.heat_recover_rate = 0.75 / 1.75;
    gun.heat_per_shot = gun.heat_recover_rate * gun.shot_delay + (1 - gun.heat_recover_rate * gun.shot_delay) / 5;
    gun.heat_threshold = 0.25;
    gun.shots_per_salvo = 8;
    Loadout loadout;
    loadout.weapons = {};
    loadout.weapons[0] = gun;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    uint32_t sequence = 0;
    int shots = 0;
    while (!state.combat.weapons[0].overheated && sequence < 600) shots += hold(state, loadout, MoveInput::fire, 1, sequence);
    CHECK(state.combat.weapons[0].overheated && shots >= 5 && shots <= 6);
    // Locked out: 1 - 0.25 at 0.43 a second is 1.75 s (52 ticks).
    CHECK(hold(state, loadout, MoveInput::fire, 48, sequence) == 0 && state.combat.weapons[0].overheated);
    CHECK(hold(state, loadout, MoveInput::fire, 10, sequence) == 1);
}

void test_switch_and_spread() {
    Loadout loadout;
    WeaponDef pistol;
    pistol.rounds_per_clip = 0;
    loadout.weapons[sidearm_slot] = pistol;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    uint32_t sequence = 0;
    // Switching takes 0.4 s (12 ticks) before the next shot.
    CHECK(hold(state, loadout, MoveInput::fire, 12, sequence, 1) == 0 && state.combat.weapon == 1);
    CHECK(hold(state, loadout, MoveInput::fire, 2, sequence, 1) == 1);

    // A weapon's own swap time: this pistol comes up in 0.2 s (6 ticks).
    {
        Loadout quick = loadout;
        quick.weapons[sidearm_slot]->swap_time = 0.2;
        MoveState q;
        reset_loadout(q, quick, stats_for(quick));
        uint32_t seq = 0;
        CHECK(hold(q, quick, MoveInput::fire, 6, seq, 1) == 0 && q.combat.weapon == 1);
        CHECK(hold(q, quick, MoveInput::fire, 2, seq, 1) == 1);
    }

    // Spread is deterministic per input, and within the cone.
    MoveState a, b;
    reset_loadout(a, loadout, stats_for(loadout));
    reset_loadout(b, loadout, stats_for(loadout));
    MoveInput input;
    input.sequence = 77;
    input.buttons = MoveInput::fire;
    input.yaw = 0.5f;
    const auto shot_a = simulate_weapons(a, input, loadout, dt);
    const auto shot_b = simulate_weapons(b, input, loadout, dt);
    CHECK(shot_a && shot_b && shot_a->directions == shot_b->directions);
    const Vec3 aim = aim_direction(0.5, 0);
    const double off = std::acos(std::min(1.0, aim.dot(shot_a->directions[0])));
    CHECK(off < 0.33 * std::numbers::pi / 180);  // first shot: base spread only (0.225 degrees per axis)
    input.sequence = 78;
    MoveState c;
    reset_loadout(c, loadout, stats_for(loadout));
    CHECK(!(simulate_weapons(c, input, loadout, dt)->directions == shot_a->directions));
}

// Battlefront's shotgun: 8 pellets a shot, each spread on its own, each a round.
void test_shotgun() {
    Loadout loadout;
    WeaponDef& shotgun = *loadout.weapons[0];
    shotgun.rounds_per_clip = 40;
    shotgun.shots_per_salvo = 8;
    shotgun.shot_delay = 1.0;
    shotgun.yaw_spread = 4.5;
    shotgun.pitch_spread = 3.0;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    MoveInput input;
    input.sequence = 1;
    input.buttons = MoveInput::fire;
    const auto shot = simulate_weapons(state, input, loadout, dt);
    CHECK(shot && shot->directions.size() == 8 && state.combat.weapons[0].rounds == 32);
    // Its pellets each take the next fire point (bug report 265): the next shot's is the ninth.
    CHECK(shot && shot->muzzle == 0 && state.combat.weapons[0].shots == 8);
    double widest = 0;
    for (const Vec3& d : shot->directions) {
        widest = std::max(widest, std::acos(std::min(1.0, d.dot(aim_direction(0, 0)))));
        CHECK(!(d == shot->directions[0]) || &d == &shot->directions[0]);
    }
    CHECK(widest > 1 * std::numbers::pi / 180 && widest < 5.5 * std::numbers::pi / 180);
}

void test_cylinder() {
    const Vec3 feet{0, 0, 0};
    CHECK(near(*segment_hits_cylinder({-10, 1, 0}, {10, 1, 0}, feet, 0.5, 1.8), 9.5 / 20));
    CHECK(!segment_hits_cylinder({-10, 2.5, 0}, {10, 2.5, 0}, feet, 0.5, 1.8));  // over the head
    CHECK(!segment_hits_cylinder({-10, 1, 0.6}, {10, 1, 0.6}, feet, 0.5, 1.8));  // beside
    CHECK(!segment_hits_cylinder({-10, 1, 0}, {-5, 1, 0}, feet, 0.5, 1.8));      // short of it
    CHECK(near(*segment_hits_cylinder({0, 5, 0}, {0, -5, 0}, feet, 0.5, 1.8), 3.2 / 10));  // from above

    // A long body (an eopie: 5.7 m nose to tail, 0.75 m round, 4.2 m tall),
    // facing -z (yaw 0): a shot across its head 2.5 m ahead of its middle,
    // or its rump behind, hits; one past its nose doesn't, nor (turned a
    // quarter, facing -x) across where its head was. Round, only its middle.
    const auto across = [&](double z, double yaw, double length) {
        return segment_hits_body({-10, 3, z}, {10, 3, z}, feet, yaw, 0.75, 4.2, length);
    };
    CHECK(across(-2.5, 0, 5.7) && across(2.5, 0, 5.7) && across(0, 0, 5.7));
    CHECK(!across(-3.2, 0, 5.7));
    CHECK(!across(-2.5, std::numbers::pi / 2, 5.7));
    CHECK(!across(-2.5, 0, 0) && across(0, 0, 0));
    CHECK(near(*across(0, 0, 5.7), *across(0, 0, 0)));  // its middle as before
}

// A server and two clients on flat ground, 12 m apart along x.
struct Arena {
    double now = 0;
    Heightfield ground{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    net::LoopbackLink a_raw{hub, {2, 1}};
    net::LoopbackLink b_link{hub, {3, 1}};
    net::ImpairedLink a_link;
    Loadout loadout;
    GameServer server;
    GameClient a{a_link, world, ClientConfig{.server = {1, 1}, .name = "a", .loadout = loadout}};
    GameClient b{b_link, world, ClientConfig{.server = {1, 1}, .name = "b", .loadout = loadout}};

    Arena(double latency, double max_rewind, BuildingCollision building = {}, Loadout carried = {},
          std::optional<ServerConfig::Instance> instance = {})
        : a_link(a_raw, {.latency = latency, .seed = 5}, [this] { return now; }),
          loadout(std::move(carried)),
          server(server_link, world, config(max_rewind, loadout, std::move(instance))) {
        world.add_building(building, {});
    }

    static ServerConfig config(double max_rewind, const Loadout& loadout, std::optional<ServerConfig::Instance> instance = {}) {
        ServerConfig c;
        c.loadout = loadout;
        c.instance = std::move(instance);
        c.spawn = {0, 0, 0};
        c.spawn_spacing = 12;
        c.max_rewind = max_rewind;
        return c;
    }

    template <typename Steer>
    void run(double seconds, Steer steer) {
        for (const double end = now + seconds; now < end; now += 1.0 / 120) {
            steer();
            server.update(now);
            a.update(now);
            b.update(now);
        }
    }

    // A aims at B's chest (or `height` up from its feet) where A sees B,
    // and fires.
    GameClient::Controls a_aims_at_b(bool fire, double height = 1.0) {
        GameClient::Controls controls;
        controls.fire = fire;
        const auto remotes = a.remotes();
        if (remotes.empty()) {
            return controls;
        }
        const Vec3 eye = a.predicted().position + Vec3{0, eye_height, 0};
        const Vec3 to = remotes[0].state.position + Vec3{0, height, 0} - eye;
        controls.yaw = std::atan2(-to.x, -to.z);
        controls.pitch = std::atan2(to.y, std::hypot(to.x, to.z));
        return controls;
    }
};

// Bug report 206: the open world's NPCs' ranged attacks do open_world_npc_ranged_damage_scale
// of their damage. A bandit's shot at a player is that share of what the same
// gun does fired by a player (a battle's bot is a player's kind of shooter:
// the same shot, whole); its melee is whole, and so is a dungeon enemy's shot.
void test_open_world_npc_ranged_damage() {
    CHECK(near(open_world_npc_ranged_damage_scale, 0.5));
    WeaponDef gun;
    gun.archetype = "rifle_auto";
    gun.damage = 20;
    gun.shot_delay = 5.0;  // (one shot in the time it takes to land)
    gun.yaw_spread = gun.pitch_spread = gun.spread_per_shot = 0;
    gun.bolt_gravity = 0;
    Loadout lo;
    lo.name = "Test";
    lo.weapons[primary_slot] = gun;
    // How much health B loses, to what `harm` does to it over a second.
    const auto lost = [&](Arena& arena, const auto& harm) {
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        const double whole = arena.server.health_of(b);
        harm(arena, b);
        arena.run(1.0, [] {});
        return whole - arena.server.health_of(b);
    };
    const auto bandit_shoots = [&](Arena& arena, uint32_t b) {
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 1000;
        spec.loadout = lo;
        const Vec3 at = arena.server.state_of(b)->position + Vec3{0, 0, 8};
        const uint32_t bandit = arena.server.add_combat_npc("Bandit", at, 0, 0, spec);
        MoveInput shoot;
        shoot.yaw = 0;  // at B, along -z
        shoot.pitch = -0.1f;  // (at the chest, not a headshot's double)
        shoot.buttons = MoveInput::fire;
        arena.server.steer_npc(bandit, shoot);
        arena.run(0.1, [] {});  // (one shot, then it stands down)
        arena.server.steer_npc(bandit, MoveInput{});
    };
    // What a player's shot of the same gun does (what a battle's bot's would).
    double player_shot = 0;
    {
        Arena arena(0, 0.5, {}, lo);
        player_shot = lost(arena, [&](Arena& a, uint32_t) {
            bool fired = false;
            a.run(1.0, [&] {
                a.a.set_input(a.a_aims_at_b(!fired));
                fired = true;
            });
        });
        std::printf("open-world NPC shots: a player's shot hurts %.1f\n", player_shot);
        CHECK(near(player_shot, 20, 0.5));
    }
    {
        Arena arena(0, 0.5, {}, lo);
        const double hurt = lost(arena, bandit_shoots);
        std::printf("open-world NPC shots: a bandit's shot hurts %.1f\n", hurt);
        CHECK(near(hurt, player_shot * open_world_npc_ranged_damage_scale, 0.5));
    }
    {
        // Its melee is not touched.
        Arena arena(0, 0.5, {}, lo);
        const double hurt = lost(arena, [&](Arena& a, uint32_t b) {
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 3;
            const uint32_t bandit = a.server.add_combat_npc("Bandit", {0, 0, -40}, 0, 0, spec);
            a.server.npc_melee(bandit, b, 20, DamageType::melee);
        });
        CHECK(near(hurt, 20, 0.5));
    }
    {
        // A dungeon's enemy keeps its own tuning.
        Arena arena(0, 0.5, {}, lo, ServerConfig::Instance{"test_dungeon", "Tatooine", {0, -1e9, 0}});
        const double hurt = lost(arena, bandit_shoots);
        std::printf("open-world NPC shots: an instance's enemy's shot hurts %.1f\n", hurt);
        CHECK(near(hurt, player_shot, 0.5));
    }
}

void test_kill_and_respawn() {
    Arena arena(0, 0.5);
    arena.run(0.5, [] {});
    CHECK(arena.a.spawned() && arena.b.spawned() && arena.a.health() == player_hp);
    const uint32_t b_id = arena.b.entity_id();
    const Vec3 b_spawn = arena.b.predicted().position;
    bool killed = false;
    int hits = 0;
    arena.run(3.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(arena.server.alive(b_id)));
        for (const auto& event : arena.a.take_events()) {
            hits += event.kind == net::CombatEvent::hit && event.victim == b_id;
            killed |= event.kind == net::CombatEvent::kill && event.victim == b_id &&
                      event.attacker == arena.a.entity_id();
        }
    });
    // 415 health at 60 a bolt: seven hits.
    CHECK(killed && hits == 7 && !arena.server.alive(b_id) && !arena.b.alive() && arena.b.health() == 0);
    // B's client knows who killed it, and that A was on foot (bug report 65:
    // a bot's next loadout goes by it), though no one took B's events.
    CHECK(arena.b.last_death().count == 1 && arena.b.last_death().killer == arena.a.entity_id() &&
          !arena.b.last_death().by_vehicle);
    CHECK(arena.a.stats().corrections == 0);  // A's ammo and cooldowns were predicted exactly
    CHECK(arena.a.take_shots().size() >= 7);
    // B walks away while dead: the dead stand still.
    const Vec3 dead_at = arena.b.predicted().position;
    arena.run(1.0, [&] { arena.b.set_input({.forward = 1}); });
    CHECK(arena.b.predicted().position == dead_at);
    // Respawn 5 s after dying, at full health, at its spawn point.
    arena.run(4.5, [&] { arena.b.set_input({}); });
    CHECK(arena.server.alive(b_id) && arena.b.alive() && arena.b.health() == player_hp);
    CHECK(near(arena.b.predicted().position.x, b_spawn.x) && near(arena.b.presented().position.x, b_spawn.x, 0.01));
}

// B strafes across A's view while A, 100 ms away from the server each way,
// shoots where it sees B. With rewinding, those shots land.
int strafing_hits(double max_rewind) {
    Arena arena(0.1, max_rewind);
    arena.run(1.0, [] {});
    const uint32_t b_id = arena.b.entity_id();
    int hits = 0;
    arena.run(2.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(true));
        arena.b.set_input({.right = 1, .yaw = float(-std::numbers::pi / 2)});  // facing +X, strafing toward -Z
        for (const auto& event : arena.a.take_events()) {
            hits += event.kind == net::CombatEvent::hit && event.victim == b_id;
        }
    });
    return hits;
}

void test_lag_compensation() {
    const int rewound = strafing_hits(0.5);
    const int raw = strafing_hits(0);
    CHECK(rewound >= 6 && raw <= 1);
    std::printf("lag compensation: %d hits with rewinding, %d without\n", rewound, raw);
}

// One shot in the head does double; one in the body, the bolt's damage.
// Bolts lose damage with flight time as their ordnance says.
void test_headshot_and_falloff() {
    for (const double height : {1.0, 1.7}) {
        Arena arena(0, 0.5);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        arena.run(1.0 / 30, [&] { arena.a.set_input(arena.a_aims_at_b(true, height)); });
        arena.run(0.5, [&] { arena.a.set_input(arena.a_aims_at_b(false, height)); });
        const double lost = player_hp - arena.server.health_of(b);
        std::printf("a shot %.1f m up: %.0f damage\n", height, lost);
        CHECK(near(lost, height > 1.5 ? 60 * headshot_multiplier : 60, 1e-6));
    }
    WeaponDef rifle;
    rifle.damage = 60;
    rifle.damage_transition_delay = 0.4;
    rifle.damage_transition_period = 0.2;
    rifle.damage_final = 40;
    CHECK(bolt_damage(rifle, 0.3) == 60 && near(bolt_damage(rifle, 0.5), 50, 1e-9) && bolt_damage(rifle, 0.7) == 40);
    rifle.damage_final = -1;
    CHECK(bolt_damage(rifle, 0.7) == 60);
}

// Each body shoots from its own eyes and is hit where it is (the owner,
// 2026-12-28: "have shots fire from each body's own eye height with hitboxes
// sized to match"). A human's is Battlefront's soldier's as before; a Yoda's
// eyes are 0.61 m up and he stands 0.77 m, a Wookiee's 1.98 and 2.14.
void test_body_sizes() {
    const std::string yoda = "override:characters/rep_inf_yoda/rep_inf_yoda.gltf?index_texture_1=2";
    const std::string wookiee = "override:characters/all_inf_wookie/all_inf_wookie.gltf";
    // A human's, and a human-sized bodysuit's, are as they were.
    CHECK(human_body.eye == 1.6 && human_body.crouched_eye == 1.1 && human_body.radius == 0.35 &&
          human_body.height == 1.8 && human_body.crouched_height == 1.3 && human_body.head == 0.3);
    CHECK(body_size(Species::human, Gender::male, "", "") == human_body);
    CHECK(body_size(Species::human, Gender::male, R"({"height":0.5,"sliders":{"height":1.0}})", "") == human_body);
    CHECK(body_size(Species::human, Gender::male, "", "armor/a_m.gltf,armor/b_m.gltf") == human_body);
    CHECK(body_size(Species::human, Gender::male, "",
                    "override:characters/imp_inf_stormtrooper/imp_inf_stormtrooper.gltf") == human_body);
    CHECK(human_body.at(1.2) == 1.2 && eye_height_of(MoveState{}) == 1.6);
    const BodySize small = body_size(Species::human, Gender::male, "", yoda);
    const BodySize big = body_size(Species::wookiee, Gender::female, "", wookiee);  // (the suit's, whatever wears it)
    CHECK(small.eye < 0.7 && small.crouched_eye < small.eye && small.height < 0.8 &&
          small.crouched_height < small.height && small.radius < 0.3 && near(small.at(1.8), small.height, 1e-12));
    // A Wookiee's head zone starts higher than a human's top-of-head zone.
    CHECK(big.eye > 1.9 && big.height > 2.1 && big.height - big.head > human_body.height - human_body.head);
    // A species by its height slider (its drawn size): a tall Wookiee's
    // eyes over a short one's, crouched lower.
    const BodySize tall = body_size(Species::wookiee, Gender::male, R"({"height":1.0})", "");
    const BodySize short_one = body_size(Species::wookiee, Gender::male, R"({"height":0.0})", "");
    CHECK(near(tall.eye, 1.98 * 1.12, 1e-9) && tall.eye > short_one.eye && tall.height > short_one.height &&
          tall.radius > short_one.radius && tall.crouched_eye < tall.eye && tall.crouched_height < tall.height);
    CHECK(near(tall.crouched_eye, species_body(Species::wookiee, Gender::male, 1.0).crouched_eye_height, 1e-12));
    CHECK(appearance_height(R"({"sliders":{"height":0.9},"height":0.25})") == 0.25 && appearance_height("{}") == 0.5);

    // Shots leave from the body's eyes, crouched from its crouched eyes.
    for (const bool crouched : {false, true}) {
        const Loadout lo;
        MoveState st;
        reset_loadout(st, lo, stats_for(lo, Species::human));
        st.crouched = crouched;
        MoveInput in;
        in.sequence = 1;
        in.buttons = MoveInput::fire;
        const auto shot = simulate_weapons(st, in, lo, dt, small);
        CHECK(shot && near(shot->origin.y, small.eye_at(crouched), 1e-9));
        MoveState human = {};
        reset_loadout(human, lo, stats_for(lo, Species::human));
        human.crouched = crouched;
        const auto theirs = simulate_weapons(human, in, lo, dt);
        CHECK(theirs && near(theirs->origin.y, crouched ? 1.1 : 1.6, 1e-12));
    }

    // On the server: B wears `b_worn` (crouched if asked) and A `a_worn`; A
    // fires one bolt at B, `height` up from its feet (or level, `level`).
    // What B lost.
    const auto shot_at = [&](const std::string& b_worn, double height, bool b_crouched = false,
                             const std::string& a_worn = "", bool level = false) {
        Arena arena(0, 0.5);
        arena.run(0.5, [] {});
        const uint32_t a = arena.a.entity_id();
        const uint32_t b = arena.b.entity_id();
        if (!b_worn.empty()) arena.server.set_player_loadouts(b, {arena.loadout}, {b_worn});
        if (!a_worn.empty()) arena.server.set_player_loadouts(a, {arena.loadout}, {a_worn});
        if (b_crouched) {
            arena.run(1.0 / 30, [&] {
                GameClient::Controls c;
                c.crouch = true;
                arena.b.set_input(c);
            });
            arena.run(0.3, [&] { arena.b.set_input({}); });
            CHECK(arena.server.state_of(b)->crouched);
        }
        arena.run(0.2, [] {});
        const auto aim = [&](bool fire) {
            GameClient::Controls c = arena.a_aims_at_b(fire, height);
            if (level) c.pitch = 0;
            return c;
        };
        arena.run(1.0 / 30, [&] { arena.a.set_input(aim(true)); });
        arena.run(0.5, [&] { arena.a.set_input(aim(false)); });
        return player_hp - arena.server.health_of(b);
    };
    const double body_hit = 60, head_hit = 60 * headshot_multiplier;
    // A bolt 1.2 m up hits a human in the body and passes over a Yoda's
    // head; 0.4 m up it hits him, 0.7 m up in the head.
    CHECK(near(shot_at("", 1.2), body_hit, 1e-6));
    CHECK(near(shot_at(yoda, 1.2), 0, 1e-6));
    CHECK(near(shot_at(yoda, 0.4), body_hit, 1e-6));
    CHECK(near(shot_at(yoda, 0.7), head_hit, 1e-6));
    // Crouched, he's lower still: 0.7 m up goes over him.
    CHECK(near(shot_at(yoda, 0.7, true), 0, 1e-6));
    CHECK(near(shot_at("", 1.4, true), 0, 1e-6) && near(shot_at("", 1.2, true), head_hit, 1e-6));
    // A Wookiee's head is higher: 1.7 m up is a human's head but his
    // chest; 1.95 m up goes over a human and into his head.
    CHECK(near(shot_at("", 1.7), head_hit, 1e-6) && near(shot_at(wookiee, 1.7), body_hit, 1e-6));
    CHECK(near(shot_at("", 1.95), 0, 1e-6) && near(shot_at(wookiee, 1.95), head_hit, 1e-6));
    // Fired level, a human's bolt (from 1.6 m) takes B in the head; a
    // Yoda's (from 0.61 m) in the legs.
    CHECK(near(shot_at("", 0, false, "", true), head_hit, 1e-6));
    CHECK(near(shot_at("", 0, false, yoda, true), body_hit, 1e-6));

    // A bot aims at a small target's chest, not where a human's would be.
    net::EntityState target;
    target.worn = yoda;
    CHECK(near(bot_aim_height(target), small.at(1.2), 1e-12) && bot_aim_height(target) < small.height - small.head);
    CHECK(bot_aim_height(net::EntityState{}) == 1.2);
    // A bandit's brain 10 m from a Yoda: its shot's line meets him in the middle.
    {
        Heightfield ground{41, 1.0, -20, -20, std::vector<float>(41 * 41, 0.0f)};
        const World world{ground};
        CombatBrain brain;
        MoveState me;
        BotSkill skill;
        skill.aim_error = 0;
        skill.reaction = 0;
        uint64_t rng = 3;
        const Loadout lo;
        const Vec3 at{0, 0, -10};
        for (const BodySize& body : {small, human_body}) {
            const MoveInput in = brain.step_combat(me, 1.0, lo, stats_for(lo, Species::human), 7, at, {}, world,
                                                   nullptr, skill, 1.0, rng, body);
            const Vec3 dir = aim_direction(in.yaw, in.pitch);
            const double y = eye_height_of(me) + dir.y * (10 / -dir.z);
            std::printf("a bandit at a %.2f m body aims %.2f m up its 10 m off\n", body.height, y);
            CHECK(dir.z < 0 && near(y, body.at(1.2), 0.03) && y < body.height - body.head);
        }
    }
}

// Each body walks into the world at its own size (the owner, 2026-12-28:
// fit_move), the server and its client's prediction alike.
void test_body_walls() {
    const std::string yoda = "override:characters/rep_inf_yoda/rep_inf_yoda.gltf";
    const std::string wookiee = "override:characters/all_inf_wookie/all_inf_wookie.gltf";
    const std::string droideka = "override:characters/cis_inf_droideka/cis_inf_droideka.gltf";
    const BodySize small = body_size(Species::human, Gender::male, "", yoda);
    const BodySize big = body_size(Species::human, Gender::male, "", wookiee);
    const BodySize dk = body_size(Species::human, Gender::male, "", droideka);
    // A human's walls are exactly as they were; a Wookiee's taller and
    // wider; a droideka's no wider than max_move_radius; a Yoda's no lower
    // than a crouched human's nor narrower than a human's.
    const MoveParams base;
    MoveParams p = base;
    fit_move(p, human_body);
    CHECK(p.radius == base.radius && p.height == base.height && p.headroom == base.headroom);
    p = base;
    fit_move(p, big);
    CHECK(near(p.height, big.height, 1e-12) && p.radius > base.radius && p.radius < max_move_radius &&
          p.headroom > base.headroom);
    p = base;
    fit_move(p, dk);
    CHECK(near(p.radius, max_move_radius, 1e-12));
    p = base;
    fit_move(p, small);
    CHECK(near(p.height, min_move_height, 1e-12) && p.radius == base.radius && p.headroom < base.headroom);
    const BodySize tall = body_size(Species::wookiee, Gender::male, R"({"height":1.0})", "");
    p = base;
    fit_move(p, tall);
    CHECK(near(p.height, tall.height, 1e-12) && p.height > 2.4);

    const auto fit_radius = [&](const BodySize& body) {
        MoveParams q;
        fit_move(q, body);
        return q.radius;
    };

    // Walking east 2 s at a wall from `bottom` to 3 m up at x 0 (or under a
    // floor `bottom` up from x 0 on): how far it got.
    const Heightfield ground{41, 1.0, -20, -20, std::vector<float>(41 * 41, 0.0f)};
    const auto walk = [&](const BodySize& body, double bottom, bool slab) {
        World world{ground};
        if (slab) {
            MapCollision m;  // (a map's floor overhead: Battlefront's, a cave's)
            const Vec3 a{0, bottom, -5}, b{10, bottom, -5}, c{10, bottom, 5}, d{0, bottom, 5};
            m.triangles.push_back({a, c, b, blocks_characters | blocks_shots});
            m.triangles.push_back({a, d, c, blocks_characters | blocks_shots});
            world.add_map_collision(m);
        } else {
            BuildingCollision b;
            b.walls.push_back({{0, bottom, -5}, {0, bottom, 5}, 3 - bottom});
            world.add_building(b, {});
        }
        const Loadout lo;
        const CharacterStats stats = stats_for(lo, Species::human);
        MoveState st;
        reset_loadout(st, lo, stats);
        st.position = {-3, 0, 0};
        st.grounded = true;
        MoveInput in;
        in.forward = 127;
        in.yaw = float(-std::numbers::pi / 2);
        for (int i = 0; i < 60; ++i) {
            in.sequence = uint32_t(i + 1);
            simulate_character(st, in, true, world, lo, stats, dt, {}, nullptr, &body);
        }
        return st.position.x;
    };
    // A beam 1.5 m up: a human (and a Yoda) walk under it, a Wookiee's
    // stopped short by his radius.
    CHECK(walk(human_body, 1.5, false) > 5 && walk(small, 1.5, false) > 5);
    CHECK(near(walk(big, 1.5, false), -fit_radius(big), 1e-6));
    // One 0.85 m up stops a human but not a Yoda (1.3 m: a crouched human's).
    CHECK(walk(human_body, 0.85, false) < 0 && walk(small, 0.85, false) > 5);
    // A ceiling 1.6 m up: a human walks under it, a Wookiee doesn't; one
    // 1.2 m up a Yoda does and a human doesn't.
    CHECK(walk(human_body, 1.6, true) > 5 && walk(big, 1.6, true) < 0);
    CHECK(walk(human_body, 1.2, true) < 0 && walk(small, 1.2, true) > 5);

    // On the server, its client predicting: B, a Wookiee, walks west at a
    // beam 1.5 m up at x 6 and is stopped there; its prediction agrees.
    {
        BuildingCollision beam;
        beam.walls.push_back({{6, 1.5, -5}, {6, 1.5, 5}, 1.5});
        for (const bool is_big : {true, false}) {
            Arena arena(0, 0.5, beam);
            arena.run(0.5, [] {});
            const uint32_t b = arena.b.entity_id();
            if (is_big) arena.server.set_player_loadouts(b, {arena.loadout}, {wookiee});
            arena.run(0.3, [] {});
            arena.run(1.5, [&] {
                GameClient::Controls c;
                c.forward = 1;
                c.yaw = std::numbers::pi / 2;  // west
                arena.b.set_input(c);
            });
            arena.run(0.3, [&] { arena.b.set_input({}); });
            const double x = arena.server.state_of(b)->position.x;
            std::printf("a %s walking at a beam 1.5 m up stops at x %.3f (predicted %.3f)\n", is_big ? "Wookiee" : "human",
                        x, arena.b.predicted().position.x);
            CHECK(is_big ? near(x, 6 + fit_radius(big), 1e-6) : x < 6);
            CHECK(near(arena.b.predicted().position.x, x, 1e-6));
        }
    }
}

// A droideka rolling is hit as its ball (BodySize::posed; the owner,
// 2026-12-28).
void test_droideka_ball() {
    const std::string yoda = "override:characters/rep_inf_yoda/rep_inf_yoda.gltf";
    const std::string droideka = "override:characters/cis_inf_droideka/cis_inf_droideka.gltf";
    const BodySize small = body_size(Species::human, Gender::male, "", yoda);
    const BodySize dk = body_size(Species::human, Gender::male, "", droideka);
    // A droideka rolling (on foot, faster than ball_speed) is its ball, 0.55
    // m round and 1.1 m tall, with no head; walking or standing, itself.
    MoveState rolling;
    rolling.velocity = {0, 0, ball_speed + 0.5};
    MoveState walking;
    walking.velocity = {ball_speed - 0.5, 0, 0};
    const BodySize ball = dk.posed(rolling);
    CHECK(ball.radius == dk.ball && near(ball.height, 2 * dk.ball, 1e-12) && ball.head == 0 && ball.eye == dk.eye);
    CHECK(dk.posed(walking) == dk && human_body.posed(rolling) == human_body && small.posed(rolling) == small);
    MoveState riding = rolling;
    riding.vehicle = 0;
    CHECK(dk.posed(riding) == dk);
    // On the server: B, a droideka, running north (rolling) or standing; A
    // fires one bolt `height` up at it. What B lost.
    const auto shot_at = [&](bool running, double height) {
        Arena arena(0, 0.5);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        arena.server.set_player_loadouts(b, {arena.loadout}, {droideka});
        GameClient::Controls run;
        run.forward = running ? 1 : 0;
        run.yaw = std::numbers::pi;  // north (+z)
        arena.run(0.5, [&] { arena.b.set_input(run); });
        const MoveState* st = arena.server.state_of(b);
        CHECK(running == (std::hypot(st->velocity.x, st->velocity.z) > ball_speed));
        arena.run(1.0 / 30, [&] {
            arena.b.set_input(run);
            arena.a.set_input(arena.a_aims_at_b(true, height));
        });
        arena.run(0.4, [&] {
            arena.b.set_input(run);
            arena.a.set_input(arena.a_aims_at_b(false, height));
        });
        return player_hp - arena.server.health_of(b);
    };
    // 1.5 m up hits it standing and goes over its rolling ball; 0.6 m up
    // hits the ball, never in the head.
    CHECK(shot_at(false, 1.5) > 0);
    CHECK(near(shot_at(true, 1.5), 0, 1e-6));
    CHECK(near(shot_at(true, 0.6), 60, 1e-6));
}

void test_wall_blocks() {
    BuildingCollision wall;
    wall.walls.push_back({{6, 0, -5}, {6, 0, 5}, 3});  // between A (x 0) and B (x 12)
    Arena arena(0, 0.5, wall);
    arena.run(0.5, [] {});
    std::vector<net::Impact> impacts;
    arena.run(2.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(true));
        for (const auto& imp : arena.a.take_impacts()) {
            impacts.push_back(imp);
        }
    });
    CHECK(arena.a.take_shots().size() >= 10 && arena.server.health_of(arena.b.entity_id()) == player_hp);
    // Bolts stopping at the wall report surface impacts facing back toward A (-X).
    CHECK(impacts.size() >= 5 && !impacts[0].hit_character && near(impacts[0].position.x, 6.0, 0.05) &&
          near(impacts[0].normal.x, -1.0, 0.05));
}

// Battlefront's rocket launcher and thermal detonator, as export-loadout writes them.
Loadout rocketeer() {
    const auto dir = write_items("rocketeer");
    std::ofstream(dir / "items" / "launcher.ini")
        << "[weapon]\nName = launcher\nProjectile = missile\nWeaponAmmo = 3\nRoundsPerClip = 1\n"
           "ReloadTime = 4.0\nShotDelay = 0.0\nYawSpread = 0.0\nPitchSpread = 0.0\n"
           "MaxDamage = 500.0\nVelocity = 100.0\nAcceleration = 80.0\nGravity = 0.0\nLifeSpan = 10.0\n"
           "ExplosionDamage = 400.0\nExplosionRadiusInner = 1.0\nExplosionRadiusOuter = 3.0\n";
    std::ofstream(dir / "items" / "thermal.ini")
        << "[weapon]\nName = thermal\nProjectile = grenade\nWeaponAmmo = 4\nRoundsPerClip = 1\n"
           "ReloadTime = 0.0\nShotDelay = 1.3\nShotElevate = 0.21\nVelocity = 25.0\nGravity = 1.25\n"
           "Rebound = 0.2\nLifeSpan = 0.6\nFuse = 2.0\nExplosionImpact = 0\n"
           "ExplosionDamage = 450.0\nExplosionRadiusInner = 4.5\nExplosionRadiusOuter = 6.5\n";
    std::ofstream(dir / "loadouts" / "rocketeer.ini") << "[loadout]\nName = rocketeer\nPrimary = launcher\n"
                                                         "Secondary = thermal\n";
    Loadout loadout = load_loadout(dir / "loadouts" / "rocketeer.ini");
    std::filesystem::remove_all(dir);
    return loadout;
}

void test_explosives_file() {
    const Loadout loadout = rocketeer();
    CHECK(loadout.weapons[primary_slot] && !loadout.weapons[sidearm_slot] && loadout.weapons[secondary_slot]);
    const WeaponDef& launcher = *loadout.weapons[primary_slot];
    CHECK(launcher.projectile == Projectile::missile && launcher.bolt_acceleration == 80 && launcher.ammo == 3);
    CHECK(launcher.explode_on_impact && launcher.explosion_damage == 400 && launcher.explosion_outer == 3);
    CHECK(launcher.damage_type == DamageType::explosive);
    const WeaponDef& thermal = *loadout.weapons[secondary_slot];
    CHECK(thermal.projectile == Projectile::grenade && !thermal.explode_on_impact && thermal.fuse == 2.0);
    CHECK(thermal.yaw_spread == 0 && thermal.shot_elevate == 0.21 && weapon_in_slot(loadout, secondary_slot) == &thermal);
    // Clips carried: the launcher holds one rocket and carries two more.
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    CHECK(state.combat.weapons[0].rounds == 1 && state.combat.weapons[0].reserve == 2);
    CHECK(state.combat.weapons[secondary_slot].rounds == 1 && state.combat.weapons[secondary_slot].reserve == 3);
    // Without a sidearm, switching to it does nothing.
    MoveInput input;
    input.weapon = sidearm_slot;
    simulate_weapons(state, input, loadout, dt);
    CHECK(state.combat.weapon == primary_slot);
}

void test_grenades_and_ammo() {
    const Loadout loadout = rocketeer();
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    uint32_t sequence = 0;
    // Four grenades, one every 1.3 s (39 ticks), thrown above the crosshair.
    int thrown = 0;
    for (int i = 0; i < 300; ++i) {
        MoveInput input;
        input.sequence = ++sequence;
        input.buttons = MoveInput::secondary;
        if (auto shot = simulate_weapons(state, input, loadout, dt)) {
            CHECK(shot->weapon == secondary_slot && shot->directions.size() == 1);
            CHECK(near(std::asin(shot->directions[0].y), 0.21, 1e-6));
            ++thrown;
        }
    }
    CHECK(thrown == 4 && state.combat.weapons[secondary_slot].rounds == 0);
    // Three rockets, then the launcher is empty for good.
    int fired = 0;
    for (int i = 0; i < 30 * 20; ++i) {
        MoveInput input;
        input.sequence = ++sequence;
        input.buttons = MoveInput::fire;
        fired += simulate_weapons(state, input, loadout, dt) ? 1 : 0;
    }
    CHECK(fired == 3 && state.combat.weapons[0].rounds == 0 && state.combat.weapons[0].reserve == 0);
    CHECK(state.combat.reload == 0);
    // An ammo droid: a third of the rockets back, then all; the grenades'
    // clip refilled at once. Full, it gives nothing more.
    const WeaponDef& launcher = *weapon_in_slot(loadout, primary_slot);
    const WeaponDef& grenades = *weapon_in_slot(loadout, secondary_slot);
    CHECK(resupply(state, loadout, 0.34));
    CHECK(state.combat.weapons[0].reserve == int(std::ceil(0.34 * launcher.ammo * launcher.rounds_per_clip)) &&
          state.combat.weapons[secondary_slot].rounds == grenades.rounds_per_clip);
    CHECK(resupply(state, loadout, 1.0));
    CHECK(state.combat.weapons[0].reserve == launcher.ammo * launcher.rounds_per_clip &&
          state.combat.weapons[secondary_slot].reserve == (grenades.ammo - 1) * grenades.rounds_per_clip);
    CHECK(!resupply(state, loadout, 1.0));
    // Dropped ammo and dual packs give whole clips (SoldierAmmo: 1 or 2).
    state.combat.weapons[0].rounds = 0;
    state.combat.weapons[0].reserve = 0;
    state.combat.weapons[secondary_slot].rounds = 0;
    state.combat.weapons[secondary_slot].reserve = 0;
    CHECK(resupply_clips(state, loadout, 1));
    CHECK(state.combat.weapons[0].reserve == launcher.rounds_per_clip &&
          state.combat.weapons[secondary_slot].rounds == grenades.rounds_per_clip &&
          state.combat.weapons[secondary_slot].reserve == 0);
    CHECK(resupply_clips(state, loadout, 2));
    CHECK(state.combat.weapons[0].reserve == launcher.ammo * launcher.rounds_per_clip &&
          state.combat.weapons[secondary_slot].rounds == grenades.rounds_per_clip &&
          state.combat.weapons[secondary_slot].reserve == 2 * grenades.rounds_per_clip);
    CHECK(resupply_clips(state, loadout, 1));  // finishes the 4th grenade
    CHECK(!resupply_clips(state, loadout, 1));  // already full: nothing changed
}

// A super battle droid's Wrist Rocket in the tactical slot (bug report 334:
// "the wrist rockets all fired at once instead of one at a time"), as
// export-weapon writes cis_weap_inf_wrist_rocket: three rockets, one a
// clip, ShotDelay 0, ReloadTime 2 and TriggerSingle. One rocket a press,
// held or not, the next no sooner than 2 s after it; and an Ewok's rock
// (ReloadTime 0.5, ShotDelay 0, no TriggerSingle) one every 0.5 s held.
void test_wrist_rocket() {
    const auto dir = write_items("wrist_rocket");
    std::ofstream(dir / "items" / "rifle.ini")
        << "[weapon]\nName = rifle\nProjectile = bolt\nRoundsPerClip = 50\nReloadTime = 2.0\nShotDelay = 0.5\n";
    std::ofstream(dir / "items" / "wrist_rocket.ini")
        << "[weapon]\nName = wrist_rocket\nProjectile = missile\nWeaponAmmo = 3\nShotDelay = 0.0\n"
           "RoundsPerClip = 1\nReloadTime = 2.0\nTriggerSingle = 1\nLockOnRange = 64.0\nMaxDamage = 100.0\n"
           "Velocity = 80.0\nAcceleration = 80.0\nLifeSpan = 5.0\nExplosionDamage = 250.0\n";
    std::ofstream(dir / "items" / "rock.ini")
        << "[weapon]\nName = rock\nProjectile = grenade\nWeaponAmmo = 50\nShotDelay = 0\nRoundsPerClip = 1\n"
           "ReloadTime = 0.5\nVelocity = 25.0\nGravity = 1.0\nLifeSpan = 0.6\n";
    std::ofstream(dir / "loadouts" / "sbd.ini") << "[loadout]\nName = sbd\nPrimary = rifle\nSecondary = wrist_rocket\n";
    std::ofstream(dir / "loadouts" / "ewok.ini") << "[loadout]\nName = ewok\nPrimary = rifle\nSecondary = rock\n";
    const Loadout sbd = load_loadout(dir / "loadouts" / "sbd.ini");
    const Loadout ewok = load_loadout(dir / "loadouts" / "ewok.ini");
    std::filesystem::remove_all(dir);
    CHECK(sbd.weapons[secondary_slot] && sbd.weapons[secondary_slot]->trigger_single);
    CHECK(ewok.weapons[secondary_slot] && !ewok.weapons[secondary_slot]->trigger_single);

    MoveState state;
    reset_loadout(state, sbd, stats_for(sbd));
    const WeaponState& rockets = state.combat.weapons[secondary_slot];
    CHECK(rockets.rounds == 1 && rockets.reserve == 2);
    uint32_t sequence = 0;
    // Held 5 s: one rocket, not three (it fired one a tick, all three in 0.1 s).
    CHECK(hold(state, sbd, MoveInput::secondary, 150, sequence) == 1);
    CHECK(rockets.rounds + rockets.reserve == 2);
    // Pressed every other tick from the first: each rocket 2 s (60 ticks)
    // after the one before, a rocket each, until none are left.
    reset_loadout(state, sbd, stats_for(sbd));
    std::vector<int> fired_at;
    for (int i = 0; i < 300; ++i) {
        MoveInput input;
        input.sequence = ++sequence;
        input.buttons = i % 2 == 0 ? MoveInput::secondary : 0;
        if (const auto shot = simulate_weapons(state, input, sbd, dt)) {
            CHECK(shot->weapon == secondary_slot && shot->directions.size() == 1);
            fired_at.push_back(i);
            CHECK(rockets.rounds + rockets.reserve == 3 - int(fired_at.size()));
        }
    }
    CHECK(fired_at.size() == 3 && rockets.rounds == 0 && rockets.reserve == 0);
    for (size_t i = 1; i < fired_at.size(); ++i) {
        const int gap = fired_at[i] - fired_at[i - 1];
        CHECK(gap >= 60 && gap <= 62);
    }
    if (fired_at.size() == 3) {
        std::printf("wrist rocket: ticks %d, %d, %d\n", fired_at[0], fired_at[1], fired_at[2]);
    }
    // Pressed while the rifle's refire holds it back (fired the tick
    // before), it still comes once the rifle's ready, the button held.
    reset_loadout(state, sbd, stats_for(sbd));
    CHECK(hold(state, sbd, MoveInput::fire, 1, sequence) == 1 && !refire_ready(state.combat.cooldown));
    int rockets_out = 0;
    for (int i = 0; i < 30; ++i) {
        MoveInput input;
        input.sequence = ++sequence;
        input.buttons = MoveInput::secondary;
        if (const auto shot = simulate_weapons(state, input, sbd, dt)) rockets_out += shot->weapon == secondary_slot;
    }
    CHECK(rockets_out == 1 && rockets.rounds + rockets.reserve == 2);

    // The Ewok's rocks, held a little over 2 s: one now and one each 0.5 s
    // after (5, not 65: one a tick).
    reset_loadout(state, ewok, stats_for(ewok));
    const int rocks = hold(state, ewok, MoveInput::secondary, 65, sequence);
    CHECK(rocks == 5 && state.combat.weapons[secondary_slot].reserve == 50 - 1 - 5);
    std::printf("ewok rock: %d thrown in 65 ticks\n", rocks);
}

// Ammo savings (the owner, 2026-12-27: "make all things like that a
// reduction of ammo use, like -10% can be every tenth shot doesnt consume an
// ammo charge"): what raised the ammunition carried saves charges instead,
// exactly N in 100, the saving of every piece added, at most half, and a
// loadout carries its base load whatever it saves.
void test_ammo_saving() {
    const auto saving_gear = [](std::initializer_list<double> savings) {
        std::vector<Gear> gear;
        for (const double s : savings) gear.push_back({"belt", "belt", {{Stat::ammo_saving, s, 1}}});
        return gear;
    };
    // A rifle with a clip of 10 and 30 clips carried; reloads at once.
    WeaponDef rifle;
    rifle.ammo = 30;
    rifle.rounds_per_clip = 10;
    rifle.reload_time = 0;
    rifle.shot_delay = 0.1;
    const auto rifle_with = [&](std::initializer_list<double> savings) {
        Loadout lo;
        lo.weapons[primary_slot] = rifle;
        lo.gear = saving_gear(savings);
        return lo;
    };
    const auto carried = [](const MoveState& s, int slot) {
        const WeaponState& w = s.combat.weapons[size_t(slot)];
        return int(w.rounds) + std::max<int>(0, w.reserve);
    };
    uint32_t sequence = 0;
    // Fires `shots` shots (the trigger held until it has), each counted.
    const auto fire = [&](MoveState& state, const Loadout& lo, int shots) {
        int fired = 0;
        for (int i = 0; i < shots * 20 && fired < shots; ++i) {
            MoveInput input;
            input.sequence = ++sequence;
            input.buttons = MoveInput::fire;
            fired += simulate_weapons(state, input, lo, dt) ? 1 : 0;
        }
        return fired;
    };

    // -10%: every tenth shot uses no ammo, 9 spent over 10 shots, 90 over 100.
    const Loadout ten = rifle_with({0.10});
    CHECK(ammo_saving_permille(ten) == 100 && near(stats_for(ten).ammo_saving, 0.10, 1e-9));
    MoveState state;
    reset_loadout(state, ten, stats_for(ten));
    CHECK(carried(state, primary_slot) == 300);  // the base load, not 10% more
    std::vector<int> free_shots;
    for (int shot = 1; shot <= 100; ++shot) {
        const int before = carried(state, primary_slot);
        CHECK(fire(state, ten, 1) == 1);
        if (carried(state, primary_slot) == before) free_shots.push_back(shot);
        if (shot == 10) CHECK(carried(state, primary_slot) == 300 - 9);
    }
    CHECK(carried(state, primary_slot) == 300 - 90);
    CHECK(free_shots.size() == 10 && !free_shots.empty() && free_shots.front() == 10 && free_shots.back() == 100);
    std::printf("ammo saving 10%%: %zu free shots of 100, the first the %dth\n", free_shots.size(),
                free_shots.empty() ? 0 : free_shots.front());
    // None: every shot spends one.
    const Loadout none = rifle_with({});
    reset_loadout(state, none, stats_for(none));
    state.combat.ammo_credit = 0;
    CHECK(fire(state, none, 100) == 100 && carried(state, primary_slot) == 200);

    // Stacked, they add: -10% and -25% are -35%, 65 spent over 100 shots
    // (every fourth alone: 75).
    const Loadout stacked = rifle_with({0.10, 0.25});
    CHECK(ammo_saving_permille(stacked) == 350);
    reset_loadout(state, stacked, stats_for(stacked));
    state.combat.ammo_credit = 0;
    CHECK(fire(state, stacked, 100) == 100 && carried(state, primary_slot) == 300 - 65);
    const Loadout quarter = rifle_with({0.25});
    reset_loadout(state, quarter, stats_for(quarter));
    state.combat.ammo_credit = 0;
    CHECK(fire(state, quarter, 8) == 8 && carried(state, primary_slot) == 300 - 6);  // the 4th and 8th free

    // Capped at half: -30%, -30% and -25% save 50%, every other shot.
    const Loadout capped = rifle_with({0.30, 0.30, 0.25});
    CHECK(ammo_saving_permille(capped) == 500 && near(stats_for(capped).ammo_saving, max_ammo_saving, 1e-9));
    reset_loadout(state, capped, stats_for(capped));
    state.combat.ammo_credit = 0;
    CHECK(carried(state, primary_slot) == 300);
    CHECK(fire(state, capped, 100) == 100 && carried(state, primary_slot) == 300 - 50);

    // A scatter gun's pellets are a charge each: 10 shots of 6 at -10%, 54.
    Loadout scatter = rifle_with({0.10});
    scatter.weapons[primary_slot]->shots_per_salvo = 6;
    scatter.weapons[primary_slot]->rounds_per_clip = 60;  // (every shot its 6)
    reset_loadout(state, scatter, stats_for(scatter));
    state.combat.ammo_credit = 0;
    CHECK(carried(state, primary_slot) == 1800);
    CHECK(fire(state, scatter, 10) == 10 && carried(state, primary_slot) == 1800 - 54);

    // A counted stack (a player's Std Ammo slot): 100 shots at -10% take 90
    // rounds from it.
    Loadout pooled = rifle_with({0.10});
    pooled.weapons[primary_slot]->ammo_class = AmmoClass::standard;
    pooled.unified_standard_ammo = 1000;
    reset_loadout(state, pooled, stats_for(pooled));
    state.combat.ammo_credit = 0;
    CHECK(remaining_unified_ammo(state.combat, pooled, AmmoClass::standard) == 1000);
    CHECK(fire(state, pooled, 100) == 100 && remaining_unified_ammo(state.combat, pooled, AmmoClass::standard) == 910);

    // A clip refilled from no end (the open world's Battlefront guns) has
    // nothing to save: every shot comes out of the clip, and no credit.
    Loadout endless = rifle_with({0.10});
    endless.weapons[primary_slot]->ammo = 0;
    reset_loadout(state, endless, stats_for(endless));
    state.combat.ammo_credit = 0;
    CHECK(state.combat.weapons[primary_slot].reserve < 0);
    CHECK(fire(state, endless, 5) == 5 && state.combat.weapons[primary_slot].rounds == 5 &&
          state.combat.ammo_credit == 0);

    // Tacticals: a pouch of 4 grenades at -20% (Bandolier). The credit is
    // kept over a respawn, so the second pouch's first throw is free: 9
    // thrown from 8, as 20% of 9 rounds to 1.
    WeaponDef grenade;
    grenade.projectile = Projectile::grenade;
    grenade.ammo = 4;
    grenade.rounds_per_clip = 1;
    grenade.reload_time = 0;
    grenade.shot_delay = 0.5;
    Loadout thrower = rifle_with({0.20});
    thrower.weapons[secondary_slot] = grenade;
    reset_loadout(state, thrower, stats_for(thrower));
    state.combat.ammo_credit = 0;
    CHECK(carried(state, secondary_slot) == 4);  // the base pouch
    CHECK(hold(state, thrower, MoveInput::secondary, 300, sequence) == 4 && carried(state, secondary_slot) == 0);
    CHECK(state.combat.ammo_credit == 800);
    reset_loadout(state, thrower, stats_for(thrower));
    CHECK(state.combat.ammo_credit == 800 && carried(state, secondary_slot) == 4);
    CHECK(hold(state, thrower, MoveInput::secondary, 1, sequence) == 1 && carried(state, secondary_slot) == 4);
    CHECK(hold(state, thrower, MoveInput::secondary, 300, sequence) == 4 && carried(state, secondary_slot) == 0);
}

void test_explosion_falloff() {
    WeaponDef thermal;
    thermal.explosion_damage = 450;
    thermal.explosion_inner = 4.5;
    thermal.explosion_outer = 6.5;
    // Distances are to the body (radius 0.35), at chest height.
    CHECK(explosion_damage(thermal, {0, 1, 0}, {3, 0, 0}) == 450);
    CHECK(near(explosion_damage(thermal, {0, 1, 0}, {5.85, 0, 0}), 225));
    CHECK(explosion_damage(thermal, {0, 1, 0}, {7, 0, 0}) == 0);
    // A lair's den by its rocks (bug reports 163, 164): 9.1 m round, so a
    // blast 13 m from its middle, 3.9 m from its face, does it full damage;
    // over its top (8.7 m), by the distance up to it.
    CHECK(explosion_damage(thermal, {13, 1, 0}, {0, 0, 0}, 9.1, 8.7) == 450);
    CHECK(explosion_damage(thermal, {0, 16, 0}, {0, 0, 0}, 9.1, 8.7) == 0);
    CHECK(explosion_damage(thermal, {13, 1, 0}, {0, 0, 0}) == 0);  // (a soldier there: out of reach)
    WeaponDef blaster;
    CHECK(explosion_damage(blaster, {0, 0, 0}, {0, 0, 0}) == 0);
    // On flat ground, 45 degrees reaches farthest: v^2 / g.
    CHECK(near(*ballistic_pitch(10, 10, 10, 0), std::numbers::pi / 4, 1e-6));
    CHECK(!ballistic_pitch(10, 10, 10.5, 0));
}

void test_grenade_and_rocket_kills() {
    // A throws a thermal detonator at B, 12 m away: it lands, rests, and
    // explodes after its 2 s fuse. A, out of its reach, is unhurt.
    Arena arena(0, 0.5, {}, rocketeer());
    arena.run(0.5, [] {});
    const uint32_t b_id = arena.b.entity_id();
    const Vec3 b_spawn = arena.b.predicted().position;
    const double pitch = *ballistic_pitch(25, 1.25 * 9.8, 12.0, -eye_height) - 0.21;
    bool thrown = false;
    std::vector<net::Explosion> explosions;
    arena.run(3.0, [&] {
        GameClient::Controls controls;
        controls.yaw = -std::numbers::pi / 2;  // facing +X, toward B
        controls.pitch = pitch;
        controls.secondary = !thrown;
        thrown = true;
        arena.a.set_input(controls);
        for (const auto& e : arena.a.take_explosions()) {
            explosions.push_back(e);
        }
    });
    CHECK(explosions.size() == 1 && !arena.server.alive(b_id) && arena.server.health_of(arena.a.entity_id()) == player_hp);
    if (!explosions.empty()) {
        std::printf("grenade: exploded %.1f m from B\n", (explosions[0].position - b_spawn).length());
        CHECK(explosions[0].owner == arena.a.entity_id() && explosions[0].radius == 6.5f);
    }
    CHECK(arena.a.predicted().combat.weapons[secondary_slot].reserve == 2);

    // A rocket straight at B, after B respawns: 500 on impact.
    arena.run(5.0, [&] { arena.a.set_input({.yaw = -std::numbers::pi / 2}); });
    CHECK(arena.server.alive(b_id));
    arena.run(1.0, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
    CHECK(!arena.server.alive(b_id));
}

// Battlefront's thermal detonator as export-loadout now writes it: its
// timer (LifeSpan) starts when it lands, it bounces off what it hits by
// Rebound and Friction, and its explosion pushes. `damage` is its
// explosion's (small, to watch the push on someone who lives).
Loadout thermal_thrower(double damage) {
    const auto dir = write_items("thermal_" + std::to_string(int(damage)));
    std::ofstream(dir / "items" / "launcher.ini")
        << "[weapon]\nName = launcher\nProjectile = missile\nWeaponAmmo = 3\nRoundsPerClip = 1\n"
           "ReloadTime = 4.0\nShotDelay = 0.0\nYawSpread = 0.0\nPitchSpread = 0.0\n"
           "MaxDamage = 500.0\nVelocity = 100.0\nAcceleration = 80.0\nGravity = 0.0\nLifeSpan = 10.0\n"
           "ExplosionDamage = 400.0\nExplosionRadiusInner = 1.0\nExplosionRadiusOuter = 3.0\n";
    std::ofstream(dir / "items" / "thermal.ini")
        << "[weapon]\nName = thermal\nProjectile = grenade\nWeaponAmmo = 4\nRoundsPerClip = 1\n"
           "ReloadTime = 0.0\nShotDelay = 1.3\nShotElevate = 0.21\nVelocity = 25.0\nGravity = 1.25\n"
           "Rebound = 0.2\nFriction = 2.0\nLifeSpan = 0.6\nStartTimerOnContact = 1\nExplosionImpact = 0\n"
           "ExplosionDamage = "
        << damage
        << "\nExplosionRadiusInner = 4.5\nExplosionRadiusOuter = 6.5\n"
           "ExplosionPush = 10.0\nExplosionPushRadiusInner = 6.5\nExplosionPushRadiusOuter = 6.5\n";
    std::ofstream(dir / "loadouts" / "thrower.ini") << "[loadout]\nName = thrower\nPrimary = launcher\nSecondary = thermal\n";
    Loadout loadout = load_loadout(dir / "loadouts" / "thrower.ini");
    std::filesystem::remove_all(dir);
    return loadout;
}

// Walls: a grenade thrown at one bounces back off it (and goes off 0.6 s
// after it first touches something); a rocket into one right in front of
// someone doesn't hurt them behind it. An explosion throws people near it.
void test_walls_and_push() {
    {
        BuildingCollision wall;
        wall.walls.push_back({{6, 0, -5}, {6, 0, 5}, 3});
        Arena arena(0, 0.5, wall, thermal_thrower(450));
        arena.run(0.5, [] {});
        bool thrown = false;
        std::vector<net::Explosion> explosions;
        double thrown_at = arena.now, exploded_at = 0;
        arena.run(3.0, [&] {
            GameClient::Controls controls;
            controls.yaw = -std::numbers::pi / 2;  // facing +X, at the wall
            controls.pitch = -0.21;                // level
            controls.secondary = !thrown;
            thrown = true;
            arena.a.set_input(controls);
            for (const auto& e : arena.a.take_explosions()) {
                explosions.push_back(e);
                exploded_at = arena.now;
            }
        });
        CHECK(explosions.size() == 1);
        if (!explosions.empty()) {
            std::printf("grenade at a wall 6 m off: went off at x %.2f, %.2f s after the throw\n",
                        explosions[0].position.x, exploded_at - thrown_at);
            CHECK(explosions[0].position.x < 6 && exploded_at - thrown_at < 1.2);
        }
    }
    {
        // B 12 m off, a wall a meter before it: the rocket's blast stays this side.
        BuildingCollision wall;
        wall.walls.push_back({{11, 0, -5}, {11, 0, 5}, 3});
        Arena arena(0, 0.5, wall, thermal_thrower(450));
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        arena.run(1.0 / 30, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        arena.run(1.0, [&] { arena.a.set_input(arena.a_aims_at_b(false)); });
        CHECK(arena.server.health_of(b) == player_hp);
    }
    {
        // A grenade (all push, a scratch of damage) at B's feet throws B.
        Arena arena(0, 0.5, {}, thermal_thrower(1));
        arena.run(0.5, [] {});
        const double pitch = *ballistic_pitch(25, 1.25 * 9.8, 11.0, -eye_height) - 0.21;
        bool thrown = false;
        double fastest = 0;
        arena.run(3.0, [&] {
            GameClient::Controls controls;
            controls.yaw = -std::numbers::pi / 2;
            controls.pitch = pitch;
            controls.secondary = !thrown;
            thrown = true;
            arena.a.set_input(controls);
            arena.b.set_input({});
            fastest = std::max(fastest, arena.b.predicted().velocity.length());
        });
        std::printf("grenade's push: B up to %.1f m/s\n", fastest);
        CHECK(arena.server.alive(arena.b.entity_id()) && fastest > 5);
    }
    WeaponDef thermal;
    thermal.explosion_push = 10;
    thermal.push_inner = 2;
    thermal.push_outer = 6;
    CHECK(explosion_push(thermal, {0, 1, 0}, {1, 0, 0}) == 10 && near(explosion_push(thermal, {0, 1, 0}, {4, 0, 0}), 5) &&
          explosion_push(thermal, {0, 1, 0}, {7, 0, 0}) == 0);
}

// Bug report 80: a blast that kills throws the body as one that doesn't. A
// grenade (450 damage, all push within 6.5 m) at B's feet, B silent from
// the throw on (a dead bot sends no input): its body flies off away from
// the blast and lands, seen so by A, and by B again once it's heard from;
// B comes back at its spawn, not where its body went. An NPC killed by it
// is thrown too, its loot going where it lands. Against a wall, the body
// stops at it.
void test_lethal_blast_throws_body() {
    const double pitch = *ballistic_pitch(25, 1.25 * 9.8, 11.0, -eye_height) - 0.21;
    const auto throw_at_b = [&](Arena& arena, const auto& each) {
        bool thrown = false;
        for (const double end = arena.now + 4.0; arena.now < end; arena.now += 1.0 / 120) {
            GameClient::Controls controls;
            controls.yaw = -std::numbers::pi / 2;
            controls.pitch = pitch;
            controls.secondary = !thrown;
            thrown = true;
            arena.a.set_input(controls);
            arena.server.update(arena.now);
            arena.a.update(arena.now);  // (B: not a word)
            each();
        }
    };
    {
        Arena arena(0, 0.5, {}, thermal_thrower(450));
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        const Vec3 b_spawn = arena.server.state_of(b)->position;
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 50;
        const uint32_t npc = arena.server.add_combat_npc("Thug", b_spawn + Vec3{0, 0, 3}, 0.0, 1, spec);
        Vec3 npc_died{};
        arena.server.on_npc_killed = [&](uint32_t entity, uint32_t killer) {
            npc_died = arena.server.npc_info(entity)->state.position;
            arena.server.set_corpse_loot(entity, killer, "Thug", npc_died, {{0, "junk_broken_blaster"}});
        };
        std::optional<Vec3> died, blast;
        double highest = 0, seen_farthest = 0;
        throw_at_b(arena, [&] {
            for (const auto& e : arena.a.take_explosions()) blast = e.position;
            const MoveState& s = *arena.server.state_of(b);
            if (!arena.server.alive(b) && !died) died = s.position;
            if (!died) return;
            highest = std::max(highest, s.position.y);
            for (const auto& r : arena.a.remotes()) {
                if (r.id == b) seen_farthest = std::max(seen_farthest, std::hypot(r.state.position.x - died->x,
                                                                                      r.state.position.z - died->z));
            }
        });
        CHECK(died.has_value() && blast.has_value());
        if (!died || !blast) return;
        // Away from the blast (along the line from it, on the ground).
        const auto away = [&](Vec3 from, Vec3 to) {
            return (to.x - from.x) * (from.x - blast->x) + (to.z - from.z) * (from.z - blast->z) > 0;
        };
        const MoveState& s = *arena.server.state_of(b);
        const double went = std::hypot(s.position.x - died->x, s.position.z - died->z);
        std::printf("lethal grenade: B's body thrown %.1f m (up to %.1f m high), landed %s; A saw it go %.1f m\n", went,
                    highest, s.grounded && s.velocity.length() == 0 ? "and still" : "NOT still", seen_farthest);
        CHECK(!arena.server.alive(b) && went > 2 && went < 12 && highest > 0.3);
        CHECK(away(*died, s.position));
        CHECK(s.grounded && s.velocity.length() == 0 && near(s.position.y, 0, 0.01));
        CHECK(seen_farthest > went - 0.5);
        const auto info = arena.server.npc_info(npc);
        CHECK(info && info->life == Life::dead);
        if (info) {
            const double npc_went = std::hypot(info->state.position.x - npc_died.x, info->state.position.z - npc_died.z);
            std::printf("lethal grenade: the NPC's body thrown %.1f m\n", npc_went);
            CHECK(npc_went > 2 && info->state.grounded && info->state.velocity.length() == 0);
            CHECK(away(npc_died, info->state.position));
            // Its loot where it lies (A sees it there, and takes it there).
            bool at_body = false;
            for (const auto& c : arena.a.corpses()) {
                at_body |= c.entity_id == npc && (c.position - info->state.position).length() < 0.01;
            }
            CHECK(at_body);
        }
        // B heard from again (a player's client, dead): its own view of its body is the server's.
        arena.run(0.5, [&] { arena.b.set_input({}); });
        CHECK((arena.b.predicted().position - arena.server.state_of(b)->position).length() < 0.05);
        // Back at its spawn after the respawn delay, not where the body went.
        arena.run(5.0, [&] { arena.b.set_input({}); });
        CHECK(arena.server.alive(b) && near(arena.server.state_of(b)->position.x, b_spawn.x, 0.01) &&
              near(arena.server.state_of(b)->position.z, b_spawn.z, 0.01));
    }
    {
        // A rocket straight into B's chest: its hit (500) kills before its
        // blast goes off, and the blast throws the body all the same (the
        // report's own case); then one into an NPC's.
        const auto dir = write_items("rocket_push");
        std::ofstream(dir / "items" / "launcher.ini")
            << "[weapon]\nName = launcher\nProjectile = missile\nWeaponAmmo = 3\nRoundsPerClip = 1\n"
               "ReloadTime = 1.0\nShotDelay = 0.0\nYawSpread = 0.0\nPitchSpread = 0.0\n"
               "MaxDamage = 500.0\nVelocity = 100.0\nAcceleration = 80.0\nGravity = 0.0\nLifeSpan = 10.0\n"
               "ExplosionDamage = 400.0\nExplosionRadiusInner = 1.0\nExplosionRadiusOuter = 3.0\n"
               "ExplosionPush = 10.0\nExplosionPushRadiusInner = 4.0\nExplosionPushRadiusOuter = 4.0\n";
        std::ofstream(dir / "loadouts" / "rocketeer.ini") << "[loadout]\nName = rocketeer\nPrimary = launcher\n";
        Loadout launcher = load_loadout(dir / "loadouts" / "rocketeer.ini");
        std::filesystem::remove_all(dir);
        Arena arena(0, 0.5, {}, launcher);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        const Vec3 died = arena.server.state_of(b)->position;
        bool fired = false;
        arena.run(3.0, [&] {
            arena.a.set_input(arena.a_aims_at_b(!fired));
            fired = true;
        });
        const MoveState& s = *arena.server.state_of(b);
        std::printf("lethal rocket hit: B's body thrown %.1f m along x (from A)\n", s.position.x - died.x);
        CHECK(!arena.server.alive(b) && s.position.x - died.x > 1.5 && s.grounded && s.velocity.length() == 0);
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 50;
        const Vec3 npc_at{0, 0, -15};
        const uint32_t npc = arena.server.add_combat_npc("Thug", npc_at, 0.0, 1, spec);
        arena.run(0.5, [] {});
        fired = false;
        arena.run(3.0, [&] {
            const Vec3 to = npc_at + Vec3{0, 1.0, 0} - (arena.a.predicted().position + Vec3{0, eye_height, 0});
            arena.a.set_input({.yaw = float(std::atan2(-to.x, -to.z)), .pitch = float(std::atan2(to.y, std::hypot(to.x, to.z))),
                               .fire = fired && arena.server.npc_info(npc)->life == Life::alive, .reload = !fired});
            fired = true;
        });
        const auto info = arena.server.npc_info(npc);
        CHECK(info && info->life == Life::dead);
        if (info) {
            std::printf("lethal rocket hit: the NPC's body thrown %.1f m along -z (from A)\n", npc_at.z - info->state.position.z);
            CHECK(npc_at.z - info->state.position.z > 1.5 && info->state.grounded);
        }
    }
    {
        // A wall 1.6 m past an NPC beside B (away from the blast, off the
        // grenade's way): its body stops at it, this side.
        BuildingCollision wall;
        wall.walls.push_back({{4, 0, 4.6}, {20, 0, 4.6}, 3});
        Arena arena(0, 0.5, wall, thermal_thrower(450));
        arena.run(0.5, [] {});
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 50;
        const uint32_t npc = arena.server.add_combat_npc("Thug", arena.server.state_of(arena.b.entity_id())->position + Vec3{0, 0, 3},
                                                         0.0, 1, spec);
        throw_at_b(arena, [] {});
        const auto info = arena.server.npc_info(npc);
        CHECK(info && info->life == Life::dead);
        if (info) {
            std::printf("lethal grenade by a wall at z 4.6: the NPC's body came to rest at z %.2f\n", info->state.position.z);
            CHECK(info->state.position.z > 3.2 && info->state.position.z < 4.6 && info->state.grounded);
        }
    }
}

void test_rocket_splash() {
    // A rocket into the ground 2 m short of B: only the explosion reaches it.
    Arena arena(0, 0.5, {}, rocketeer());
    arena.run(0.5, [] {});
    const uint32_t b_id = arena.b.entity_id();
    const Vec3 eye = arena.a.predicted().position + Vec3{0, eye_height, 0};
    const Vec3 ground = arena.b.predicted().position - Vec3{2, 0, 0};
    const Vec3 to = ground - eye;
    bool fired = false;
    arena.run(1.0, [&] {
        arena.a.set_input({.yaw = std::atan2(-to.x, -to.z), .pitch = std::atan2(to.y, std::hypot(to.x, to.z)),
                           .fire = !fired});
        fired = true;
    });
    // 2 m from the impact: 1.65 m from the body, between 1 m and 3 m.
    const double expected = player_hp - 400 * (3 - 1.65) / (3 - 1);
    std::printf("rocket splash: B at %.0f health (expected about %.0f)\n", arena.server.health_of(b_id), expected);
    CHECK(near(arena.server.health_of(b_id), expected, 25));
}

// Armor that absorbs half of all laser damage: B takes 14 E-11 hits to kill
// instead of 7.
void test_armor_in_combat() {
    Loadout armored;
    armored.gear.push_back({"vest", "chest", {{Stat::mitigation_laser, 0.5}}});
    Arena arena(0, 0.5, {}, armored);
    arena.run(0.5, [] {});
    const uint32_t b_id = arena.b.entity_id();
    int hits = 0;
    bool killed = false;
    arena.run(5.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(arena.server.alive(b_id)));
        for (const auto& event : arena.a.take_events()) {
            if (event.victim == b_id) {
                hits += event.kind == net::CombatEvent::hit;
                killed |= event.kind == net::CombatEvent::kill;
                CHECK(event.kind != net::CombatEvent::hit || event.damage == 30);
            }
        }
    });
    CHECK(killed && hits == 14);
}

void test_deflector_shield() {
    // 1. Unit tests for apply_shield_damage: standard, electro overload, melee pierce.
    {
        double shield = 100.0;
        const auto h1 = apply_shield_damage(shield, 60.0, DamageType::laser);
        CHECK(near(shield, 40.0) && near(h1.shield_damage, 60.0) && near(h1.health_damage, 0.0) && !h1.overloaded);
        const auto h2 = apply_shield_damage(shield, 70.0, DamageType::ballistic);
        CHECK(near(shield, 0.0) && near(h2.shield_damage, 40.0) && near(h2.health_damage, 30.0));
    }
    {
        double shield = 100.0;
        const auto e1 = apply_shield_damage(shield, 40.0, DamageType::electro);
        CHECK(near(shield, 30.0) && near(e1.shield_damage, 70.0) && near(e1.health_damage, 0.0) && !e1.overloaded);
        const auto e2 = apply_shield_damage(shield, 40.0, DamageType::electro);
        CHECK(near(shield, 0.0) && e2.overloaded && near(e2.disrupt_seconds, 3.0) && e2.health_damage > 0.0);
    }
    {
        double shield = 100.0;
        const auto m1 = apply_shield_damage(shield, 80.0, DamageType::melee);
        CHECK(near(shield, 60.0) && near(m1.shield_damage, 40.0) && near(m1.health_damage, 40.0) &&
              near(m1.disrupt_seconds, 2.5));
    }

    // 2. Server shield recharge after delay.
    {
        Loadout shielded;
        shielded.gear.push_back({"psg", "deflector_shield", {{Stat::shield_capacity, 100}, {Stat::shield_recharge, 40}, {Stat::shield_delay, -4.0}}});
        Arena arena(0, 0.5, {}, shielded);
        arena.run(0.5, [] {});
        CHECK(near(arena.b.self().shield, 100.0) && near(arena.b.self().max_shield, 100.0));
        arena.run(1.0 / 30, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        arena.run(0.3, [&] { arena.a.set_input(arena.a_aims_at_b(false)); });
        CHECK(arena.b.self().shield < 100.0 && near(arena.b.self().health, player_hp));
        const double after_hit = arena.b.self().shield;
        arena.run(0.4, [] {});
        CHECK(near(arena.b.self().shield, after_hit));  // still within 1.0s recharge delay
        arena.run(1.2, [] {});
        CHECK(arena.b.self().shield > after_hit + 10.0);
    }

    // 3. Heavy armor explosion_push_resist reduces blast knockback.
    {
        Loadout braced = thermal_thrower(1);
        braced.gear.push_back({"heavy", "chest", {{Stat::explosion_push_resist, 0.8}}});
        Arena arena(0, 0.5, {}, braced);
        arena.run(0.5, [] {});
        const double pitch = *ballistic_pitch(25, 1.25 * 9.8, 11.0, -eye_height) - 0.21;
        bool thrown = false;
        double fastest = 0;
        arena.run(3.0, [&] {
            GameClient::Controls controls;
            controls.yaw = -std::numbers::pi / 2;
            controls.pitch = pitch;
            controls.secondary = !thrown;
            thrown = true;
            arena.a.set_input(controls);
            arena.b.set_input({});
            fastest = std::max(fastest, arena.b.predicted().velocity.length());
        });
        CHECK(fastest < 2.5);
    }
}

// Headshots and crits by the weapon; damage to shields by its factor.
void test_hit_damage_and_shield_factor() {
    WeaponDef w;
    CHECK(near(hit_damage(w, 60, false, 0.0), 60) && near(hit_damage(w, 60, true, 0.0), 120));
    w.headshot_multiplier = 3;
    w.crit_chance = 0.25;
    w.crit_multiplier = 2;
    CHECK(near(hit_damage(w, 60, true, 0.5), 180));   // no crit (0.5 >= 0.25)
    CHECK(near(hit_damage(w, 60, false, 0.1), 120));  // a crit
    CHECK(near(hit_damage(w, 60, true, 0.1), 360));   // both
    CHECK(!hit_effect_lands(w, 0.0));
    w.hit_effect = HitEffect{"burning", "Burning", 0.5, 3, 12, DamageType::laser, {}};
    CHECK(hit_effect_lands(w, 0.4) && !hit_effect_lands(w, 0.6));

    // A shield-breaker (x2): 60 damage takes 120 shield points.
    double shield = 100;
    const auto h1 = apply_shield_damage(shield, 40.0, DamageType::laser, 0.0, 2.0);
    CHECK(near(shield, 20.0) && near(h1.shield_damage, 80.0) && near(h1.health_damage, 0.0));
    const auto h2 = apply_shield_damage(shield, 40.0, DamageType::laser, 0.0, 2.0);  // 20 points stop 10 damage
    CHECK(near(shield, 0.0) && near(h2.shield_damage, 20.0) && near(h2.health_damage, 30.0));
    shield = 100;  // half as good against shields
    const auto h3 = apply_shield_damage(shield, 60.0, DamageType::laser, 0.0, 0.5);
    CHECK(near(shield, 70.0) && near(h3.health_damage, 0.0));

    // New character statistics, by name, through gear.
    CHECK(stat_from_name("healing_received") == Stat::healing_received);
    CHECK(stat_from_name("ability_cooldown") == Stat::ability_cooldown);
    CHECK(stat_from_name("effect_resistance") == Stat::effect_resistance);
    Loadout geared;
    geared.gear.push_back({"medkit", "belt",
                           {{Stat::healing_received, 0, 1.25}, {Stat::ability_cooldown, 0, 0.8}, {Stat::effect_resistance, 2.0}}});
    const CharacterStats s = stats_for(geared);
    CHECK(near(s.healing_received, 1.25) && near(s.ability_cooldown, 0.8) && near(s.effect_resistance, max_mitigation));
    CHECK(near(stats_for(Loadout{}).healing_received, 1) && near(stats_for(Loadout{}).effect_resistance, 0));
}

// A hit's effect on a character: burning (12 a second for 3 s) after a
// 60-damage bolt, its time halved by effect resistance. The arena's server
// has no professions' abilities: effects tick anyway.
void test_hit_effects() {
    for (const double resist : {0.0, 0.5}) {
        WeaponDef rifle;
        rifle.hit_effect = HitEffect{"burning", "Burning", 1.0, 3.0, 12.0, DamageType::laser, {}};
        Loadout carried;
        carried.weapons[primary_slot] = rifle;
        if (resist > 0) carried.gear.push_back({"suit", "chest", {{Stat::effect_resistance, resist}}});
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        arena.run(1.0 / 30, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        arena.run(0.3, [&] { arena.a.set_input(arena.a_aims_at_b(false)); });
        const double early = player_hp - arena.server.health_of(b);
        CHECK(early > 60 && early < 60 + 12 * 3 * (1 - resist));  // the bolt, and burning under way
        arena.run(4.0, [&] { arena.a.set_input(arena.a_aims_at_b(false)); });
        const double lost = player_hp - arena.server.health_of(b);
        std::printf("burning with %.0f%% resistance: %.1f damage\n", resist * 100, lost);
        CHECK(near(lost, 60 + 12 * 3 * (1 - resist), 0.5));
    }
}

// Placed mines and traps (docs/WEAPONS.md): A tosses one down in front of
// itself; it arms, and waits. B, walking up from 12 m, sets a mine off (and
// the blast takes B); a trap fires its bolts at B instead. A mine that's lain
// its time is gone, harmlessly. Shot to nothing, or disarmed by B (the use
// button, from just outside its trigger), a mine is gone without a blast.
void test_placed_mines_and_traps() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_placed_test_catalog.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = mine\nKind = weapon\nArchetype = placed\n"
            << "[item]\nId = trap\nKind = weapon\nArchetype = placed\nTrapShots = 6\nDamageType = laser\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    std::filesystem::remove(ini);
    const WeaponDef mine = catalog.resolve_weapon(*catalog.find("mine"));
    const WeaponDef trap = catalog.resolve_weapon(*catalog.find("trap"));
    CHECK(mine.projectile == Projectile::grenade && mine.trigger_radius > 0 && mine.trap_shots == 0);
    CHECK(trap.trap_shots == 6 && trap.trigger_radius > mine.trigger_radius && mine.ammo_class == AmmoClass::none);

    enum class Run { mine, trap, expired, shot, disarmed };
    for (const Run run : {Run::mine, Run::trap, Run::expired, Run::shot, Run::disarmed}) {
        Loadout carried;
        carried.weapons[primary_slot] = WeaponDef{};  // B's rifle, to shoot it
        WeaponDef placed = run == Run::trap ? trap : mine;
        if (run == Run::expired) placed.fuse = 2;
        carried.weapons[secondary_slot] = placed;
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        const double full = player_hp;
        std::vector<net::Explosion> explosions;
        const auto watch = [&] {
            for (const auto& e : arena.a.take_explosions()) explosions.push_back(e);
        };
        // Down in front of A (facing +X, toward B), A backing off out of its
        // blast; 3 s for it to settle, arm, and (the short-lived one) run
        // out. Nobody near: nothing.
        bool tossed = false;
        int ticks = 0;
        arena.run(3.0, [&] {
            const bool back = ++ticks > 60 && ticks < 300;
            arena.a.set_input({.forward = back ? -1.0 : 0.0, .yaw = -std::numbers::pi / 2, .pitch = -0.6,
                               .secondary = !tossed});
            tossed = true;
            watch();
        });
        CHECK(explosions.empty() && arena.server.health_of(b) == full);
        CHECK(arena.server.mine_count() == (run == Run::expired ? 0u : 1u));
        Vec3 lies;
        for (const net::BoltState& bolt : arena.b.bolts(arena.now)) {
            if (bolt.kind == Projectile::grenade) lies = bolt.position;
        }
        if (run == Run::shot) {
            // B shoots it from where B stands.
            arena.run(2.0, [&] {
                const Vec3 to = lies - (arena.b.predicted().position + Vec3{0, eye_height, 0});
                arena.b.set_input({.yaw = std::atan2(-to.x, -to.z), .pitch = std::atan2(to.y, std::hypot(to.x, to.z)),
                                   .fire = true});
                watch();
            });
            CHECK(arena.server.mine_count() == 0);
        } else if (run == Run::disarmed) {
            // B walks up to 2.6 m from it, and disarms it.
            int held = 0;  // frames at it: a press, held a moment
            double stood = 0;
            arena.run(3.0, [&] {
                const Vec3 d = lies - arena.b.predicted().position;
                const bool there = held > 0 || std::hypot(d.x, d.z) < 2.6;
                if (there && held == 0) stood = std::hypot(d.x, d.z);
                held += there ? 1 : 0;
                arena.b.set_input({.forward = there ? 0.0 : 1.0, .yaw = std::numbers::pi / 2,
                                   .use = held > 0 && held < 20});
                watch();
            });
            std::printf("  disarmed from %.1f m\n", stood);
            CHECK(arena.server.mine_count() == 0);
        }
        // B walks toward A (facing -X), past where it lies.
        arena.run(2.5, [&] {
            arena.b.set_input({.forward = 1, .yaw = std::numbers::pi / 2});
            watch();
        });
        const double lost = full - arena.server.health_of(b);
        const char* names[] = {"mine", "trap", "expired", "shot", "disarmed"};
        std::printf("placed (%s): %zu explosions, B lost %.0f\n", names[int(run)], explosions.size(), lost);
        if (run == Run::mine) {
            // Heavy, not certain death: B is at the trigger's edge.
            CHECK(explosions.size() == 1 && lost > 250);
        } else if (run == Run::trap) {
            CHECK(explosions.empty() && arena.server.alive(b) && lost >= 40 && lost <= 6 * 40 + 1e-6);
        } else if (run == Run::shot) {
            // Destroyed: a small, harmless burst.
            CHECK(explosions.size() == 1 && explosions[0].radius < 1.5f && lost == 0);
        } else {
            CHECK(explosions.empty() && lost == 0);
        }
        CHECK(arena.server.health_of(arena.a.entity_id()) == full);
    }
}

// The beam and flamer archetypes (docs/WEAPONS.md), as the catalog makes
// them without Battlefront's files: a beam is near-instant and runs on heat;
// a flamer's cone dies out short of 12 m, and burns what it reaches.
void test_beam_and_flamer() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_beam_test_catalog.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = beam\nKind = weapon\nArchetype = beam\n"
            << "[item]\nId = flame\nKind = weapon\nArchetype = flamer\nOnHit = burn\n"
            << "[item]\nId = long_flame\nKind = weapon\nArchetype = flamer\nOnHit = burn\nVelocityMult = 3\n"
            << "RangeMult = 3\n"
            << "[hit_effect]\nId = burn\nName = Burning\nDuration = 3\nDamagePerSecond = 12\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    std::filesystem::remove(ini);

    const WeaponDef beam = catalog.resolve_weapon(*catalog.find("beam"));
    CHECK(beam.rounds_per_clip == 0 && beam.heat_per_shot > 0 && beam.bolt_speed >= 10000);
    {
        Loadout carried;
        carried.weapons[primary_slot] = beam;
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        arena.run(2.0 / 30, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        CHECK(arena.server.health_of(b) < player_hp);  // already: 12 m in a tick
        arena.run(0.5, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        std::printf("beam: %.0f damage in 0.57 s\n", player_hp - arena.server.health_of(b));
        CHECK(arena.server.health_of(b) < player_hp - 100);
    }

    const WeaponDef flame = catalog.resolve_weapon(*catalog.find("flame"));
    // Battlefront II's incinerator: 15 bursts to a pull through a 10 m cone.
    CHECK(flame.projectile == Projectile::cone && flame.salvo_count == 15 && flame.rounds_per_clip == 15 &&
          flame.cone_length == 10 && flame.hit_effect);
    for (const bool reach : {false, true}) {
        Loadout carried;
        carried.weapons[primary_slot] = catalog.resolve_weapon(*catalog.find(reach ? "long_flame" : "flame"));
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        arena.run(0.5, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        arena.run(1.5, [&] { arena.a.set_input(arena.a_aims_at_b(false)); });
        const double lost = player_hp - arena.server.health_of(b);
        std::printf("flamer at 12 m%s: %.0f damage\n", reach ? " (three times the reach)" : "", lost);
        CHECK(reach ? lost > 12 * 1.5 : lost == 0);  // burning still going after the stream stops
    }
}

// A stowed weapon (the player's toggle) can't fire, throw, reload or block;
// drawn again it fires. Stowed rides the wire both ways, never in a vehicle.
void test_stowed() {
    Heightfield ground{51, 2.0, -50, -50, std::vector<float>(51 * 51, 0.0f)};
    World world{ground};
    Loadout loadout;
    loadout.weapons[0]->rounds_per_clip = 12;
    const CharacterStats stats = stats_for(loadout);
    MoveState state;
    reset_loadout(state, loadout, stats);
    MoveInput input;
    input.stowed = true;
    input.buttons = MoveInput::fire | MoveInput::secondary | MoveInput::reload;
    int shots = 0;
    for (int i = 0; i < 30; ++i) {
        input.sequence++;
        shots += simulate_character(state, input, true, world, loadout, stats, dt) ? 1 : 0;
    }
    CHECK(shots == 0 && state.stowed && state.combat.reload == 0);
    CHECK(state.combat.weapons[0].rounds == 12);
    input.stowed = false;
    input.buttons = MoveInput::fire;
    for (int i = 0; i < 30; ++i) {
        input.sequence++;
        shots += simulate_character(state, input, true, world, loadout, stats, dt) ? 1 : 0;
    }
    CHECK(shots > 0 && !state.stowed);

    net::InputBatch batch;
    MoveInput sent;
    sent.weapon = 1;
    sent.stowed = true;
    sent.aiming = true;
    batch.inputs = {sent};
    const auto got = std::get<net::InputBatch>(net::decode(net::encode(batch)));
    CHECK(got.inputs.size() == 1 && got.inputs[0].weapon == 1 && got.inputs[0].stowed && got.inputs[0].aiming);
    sent.stowed = false;
    batch.inputs = {sent};
    const auto plain = std::get<net::InputBatch>(net::decode(net::encode(batch)));
    CHECK(plain.inputs.size() == 1 && !plain.inputs[0].stowed && plain.inputs[0].weapon == 1);
    net::Snapshot snapshot;
    net::EntityState own;
    own.id = 1;
    own.full_state = true;
    own.state.stowed = true;
    net::EntityState other = own;
    other.id = 2;
    other.full_state = false;
    snapshot.entities = {own, other};
    const auto seen = std::get<net::Snapshot>(net::decode(net::encode(snapshot)));
    CHECK(seen.entities.size() == 2 && seen.entities[0].state.stowed && seen.entities[1].state.stowed);
}

// The resource scanner out (its mode) is held instead of the weapon: nothing
// fired, thrown or reloaded until it's put away. Its mode rides the wire both
// ways; one out of range is refused.
void test_scanner_holds_fire() {
    Heightfield ground{51, 2.0, -50, -50, std::vector<float>(51 * 51, 0.0f)};
    World world{ground};
    Loadout loadout;
    loadout.weapons[0]->rounds_per_clip = 12;
    const CharacterStats stats = stats_for(loadout);
    MoveState state;
    reset_loadout(state, loadout, stats);
    MoveInput input;
    input.scanner = 3;  // gas
    input.buttons = MoveInput::fire | MoveInput::secondary | MoveInput::reload;
    int shots = 0;
    for (int i = 0; i < 30; ++i) {
        input.sequence++;
        shots += simulate_character(state, input, true, world, loadout, stats, dt) ? 1 : 0;
    }
    CHECK(shots == 0 && state.scanner == 3 && !state.stowed && state.combat.reload == 0);
    CHECK(state.combat.weapons[0].rounds == 12);
    input.scanner = 0;
    input.buttons = MoveInput::fire;
    for (int i = 0; i < 30; ++i) {
        input.sequence++;
        shots += simulate_character(state, input, true, world, loadout, stats, dt) ? 1 : 0;
    }
    CHECK(shots > 0 && state.scanner == 0);

    net::InputBatch batch;
    MoveInput sent;
    sent.weapon = 1;
    sent.scanner = scanner_modes;
    batch.inputs = {sent};
    const auto got = std::get<net::InputBatch>(net::decode(net::encode(batch)));
    CHECK(got.inputs.size() == 1 && got.inputs[0].scanner == scanner_modes && got.inputs[0].weapon == 1);
    sent.scanner = scanner_modes + 1;
    batch.inputs = {sent};
    bool refused = false;
    try {
        net::decode(net::encode(batch));
    } catch (const net::PacketError&) {
        refused = true;
    }
    CHECK(refused);
    net::Snapshot snapshot;
    net::EntityState own;
    own.id = 1;
    own.full_state = true;
    own.state.scanner = 2;
    net::EntityState other = own;
    other.id = 2;
    other.full_state = false;
    snapshot.entities = {own, other};
    const auto seen = std::get<net::Snapshot>(net::decode(net::encode(snapshot)));
    CHECK(seen.entities.size() == 2 && seen.entities[0].state.scanner == 2 && seen.entities[1].state.scanner == 2);
}

void test_melee_combat() {
    WeaponDef blade;
    blade.name = "vibroblade";
    blade.projectile = Projectile::melee;
    blade.damage_type = DamageType::melee;
    blade.damage = 100;
    blade.shot_delay = 0.5;
    blade.rounds_per_clip = 0;
    blade.melee_range = 2.6;
    blade.melee_arc = 70.0;
    blade.melee_lunge = 5.0;
    blade.melee_stagger = 0.35;
    blade.shield_disrupt = 2.5;
    Loadout melee_lo;
    melee_lo.weapons = {blade, std::nullopt, std::nullopt};
    Arena arena(0, 0.5, {}, melee_lo);
    arena.run(0.3, [] {});
    const uint32_t b_id = arena.b.entity_id();

    // Walk A into melee range (within 2 m of B).
    arena.run(1.8, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        const double dist = std::hypot(delta.x, delta.z);
        GameClient::Controls c;
        c.yaw = std::atan2(-delta.x, -delta.z);
        c.forward = dist > 1.7 ? 1.0 : 0.0;
        arena.a.set_input(c);
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z)});
    });

    // Unblocked swing hits and staggers B.
    arena.run(0.08, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z), .fire = true});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z)});
    });
    arena.run(0.2, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z)});
    });
    CHECK(near(arena.server.health_of(b_id), player_hp - 100));
    CHECK(arena.b.predicted().stagger > 0.0f);

    // Wait out cooldown and parry window while B holds block: regular block reduces damage to 45%.
    arena.run(0.55, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = true});
    });
    arena.run(0.08, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z), .fire = true});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = true});
    });
    arena.run(0.15, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = true});
    });
    CHECK(near(arena.server.health_of(b_id), player_hp - 145));

    // Release block, wait out cooldown, then start a fresh block (parry window) right before A swings.
    arena.run(0.55, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = false});
    });
    arena.run(0.05, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = true});
    });
    arena.run(0.08, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z), .fire = true});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = true});
    });
    arena.run(0.15, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z), .block = true});
    });
    CHECK(near(arena.server.health_of(b_id), player_hp - 160));
    CHECK(arena.a.predicted().stagger > 0.0f);
}

// A melee weapon with a combo (core/melee_combo.h, docs/JEDI.md J2): a press
// starts its first swing, whose attacks hit as their windows open, at their
// share of its damage; a second press in the chain window, the next swing.
const char* kTestCombo = R"(
ClipFrames("swing1", 12, "human_sabre_stand_attack1a_full");
ClipFrames("swing2", 12, "human_sabre_stand_attack1b_full");
State("IDLE")
{
    Duration(0);
    Transition("SWING1") { If() { Break(); Posture("Stand", "Crouch"); Button("Fire", "Press"); } }
    Transition("GUARD") { If() { Break(); Button("FireSecondary", "Press"); } }
}
State("SWING1")
{
    Animation("swing1");
    Attack() { DamageTime(2, 5, "Frames"); Damage(400); DamageLength(1.5); }
    Attack() { DamageTime(8, 10, "Frames"); Damage(300); DamageLength(3); }
    Transition("SWING2") { If() { TimeStart(4, "Frames"); TimeEnd(16, "Frames"); Button("Fire", "Press"); } }
}
State("SWING2")
{
    Animation("swing2");
    Attack() { DamageTime(3, 6, "Frames"); Damage(150); }
}
State("GUARD")
{
    Duration(0);
    Deflect() { DeflectAngle(-110, 110); }
    Transition("IDLE") { If() { Break(); Button("FireSecondary", "Press"); } }
}
)";

WeaponDef combo_blade() {
    WeaponDef blade = default_archetype_weapon(WeaponArchetype::melee);
    blade.name = "combo_blade";
    blade.damage = 100;
    blade.combo = "test_combo";
    return blade;
}

void test_melee_combo_swings() {
    add_melee_combo("test_combo", parse_combo(kTestCombo));
    Loadout lo;
    lo.weapons = {combo_blade(), std::nullopt, std::nullopt};
    MoveState state;
    reset_loadout(state, lo, stats_for(lo));
    constexpr double dt = 1.0 / 30.0;  // 0.55 s swings: the combo's clock at its own pace
    std::vector<Shot> shots;
    std::vector<int> at;
    const auto tick = [&](bool fire, int frame) {
        MoveInput in;
        in.buttons = fire ? MoveInput::fire : 0;
        if (auto s = simulate_weapons(state, in, lo, dt)) {
            shots.push_back(*s);
            at.push_back(frame);
        }
    };
    tick(true, 0);
    CHECK(state.combat.combo == 1);  // SWING1
    for (int f = 1; f < 14; ++f) tick(false, f);
    CHECK(shots.size() == 2);
    if (shots.size() == 2) {
        CHECK(near(shots[0].melee_scale, 400.0 / 300.0) && near(shots[0].melee_reach, 1.5));
        CHECK(near(shots[1].melee_scale, 1.0) && near(shots[1].melee_reach, 3.0));
        CHECK(at[0] == 2 && at[1] == 8);
    }
    CHECK(state.combat.combo == 0);  // back to IDLE, unchained

    // Held fire is one press: one swing, not a chain.
    shots.clear();
    for (int f = 0; f < 30; ++f) tick(true, f);
    CHECK(shots.size() == 2);
    // Pressed again in the window: the second swing follows.
    shots.clear();
    tick(false, 0);
    for (int f = 0; f < 14; ++f) tick(f == 0 || f == 6, f);
    CHECK(state.combat.combo == 2);  // SWING2
    for (int f = 14; f < 30; ++f) tick(false, f);
    CHECK(shots.size() == 3);
    if (shots.size() == 3) CHECK(near(shots[2].melee_scale, 0.5));

    // The guard up (movement's blocking) is the combo's deflect stance,
    // held while it's up; down, the combo leaves it.
    state.blocking = true;
    tick(false, 0);
    CHECK(state.combat.combo == 3);  // GUARD
    tick(false, 1);
    CHECK(state.combat.combo == 3);
    state.blocking = false;
    tick(false, 2);
    CHECK(state.combat.combo == 0);

    // A weapon whose combo isn't loaded swings the old way.
    Loadout plain = lo;
    plain.weapons[0]->combo = "not_loaded";
    MoveState p;
    reset_loadout(p, plain, stats_for(plain));
    MoveInput fire;
    fire.buttons = MoveInput::fire;
    const auto shot = simulate_weapons(p, fire, plain, dt);
    CHECK(shot.has_value() && shot->melee_scale == 0 && p.combat.combo == -1);

    // The server deals a combo hit's share: 400/300 of 100, then 300/300.
    Arena arena(0, 0.5, {}, lo);
    arena.run(0.3, [] {});
    const uint32_t b_id = arena.b.entity_id();
    arena.run(1.8, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        const double dist = std::hypot(delta.x, delta.z);
        GameClient::Controls c;
        c.yaw = std::atan2(-delta.x, -delta.z);
        c.forward = dist > 1.4 ? 1.0 : 0.0;
        arena.a.set_input(c);
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z)});
    });
    const double before = arena.server.health_of(b_id);
    arena.run(0.05, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z), .fire = true});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z)});
    });
    arena.run(0.6, [&] {
        const Vec3 delta = arena.b.predicted().position - arena.a.predicted().position;
        arena.a.set_input({.yaw = std::atan2(-delta.x, -delta.z)});
        arena.b.set_input({.yaw = std::atan2(delta.x, delta.z)});
    });
    CHECK(near(before - arena.server.health_of(b_id), 100.0 * 400.0 / 300.0 + 100.0));
}

// A tactical is thrown with a melee weapon out as with a gun (bug report
// 331: a baton held, the Use Tactical button threw nothing): idle, and
// pressed during a swing. Only the guard (the Block button's own) holds it.
void test_tactical_with_melee_out() {
    add_melee_combo("test_combo", parse_combo(kTestCombo));
    Heightfield ground{51, 2.0, -50, -50, std::vector<float>(51 * 51, 0.0f)};
    World world{ground};
    Loadout loadout;
    loadout.weapons = {combo_blade(), std::nullopt, rocketeer().weapons[secondary_slot]};
    CHECK(loadout.weapons[secondary_slot] && loadout.weapons[secondary_slot]->projectile == Projectile::grenade);
    const CharacterStats stats = stats_for(loadout);
    MoveState state;
    reset_loadout(state, loadout, stats);
    CHECK(state.combat.weapon == primary_slot);
    uint32_t sequence = 0;
    const auto run = [&](uint8_t buttons, int ticks) {
        int thrown = 0;
        for (int i = 0; i < ticks; ++i) {
            MoveInput input;
            input.sequence = ++sequence;
            input.buttons = buttons;
            if (auto shot = simulate_character(state, input, true, world, loadout, stats, dt)) {
                thrown += shot->weapon == secondary_slot ? 1 : 0;
            }
        }
        return thrown;
    };
    const int carried = state.combat.weapons[secondary_slot].rounds + state.combat.weapons[secondary_slot].reserve;
    // Idle with the blade: the press throws one.
    CHECK(run(MoveInput::secondary, 1) == 1);
    CHECK(state.combat.weapon == primary_slot);
    CHECK(state.combat.weapons[secondary_slot].rounds + state.combat.weapons[secondary_slot].reserve == carried - 1);
    run(0, 60);  // its 1.3 s refire
    // Mid-swing: a swing started, the tactical pressed on its next tick.
    run(MoveInput::fire, 1);
    CHECK(state.combat.combo == 1);
    CHECK(run(MoveInput::secondary, 1) == 1);
    run(0, 60);
    // Guarding (the Block button) holds the throw; let go, it's thrown.
    CHECK(run(MoveInput::block | MoveInput::secondary, 10) == 0);
    CHECK(state.blocking);
    run(0, 2);
    CHECK(run(MoveInput::secondary, 1) == 1);
}

// Bots with a blade (MeleeTactics): a press each other step within reach,
// none beyond it; on into the next hit as often as their skill chains; the
// guard up a moment against a swing they see begin.
// A double blade's two edges swinging together (Edge 0 and 1 at the same
// frames, as Maul's combo has them) cut as one hit with both their damage;
// and each combo loaded is scaled to the same damage a second (ComboDef::
// damage_scale, combo_reference_rate), so a combo whose hits are smaller
// (Maul's beside Vader's) doesn't make its weapons weaker.
void test_combo_double_edges() {
    const auto combo = [](const char* attacks) {
        return std::string(R"(
ClipFrames("swing", 12, "human_sabre_stand_attack1a_full");
State("IDLE")
{
    Duration(0);
    Transition("SWING") { If() { Break(); Posture("Stand"); Button("Fire", "Press"); } }
}
State("SWING")
{
    Animation("swing");
)") + attacks + "\n}\n";
    };
    const std::string twin = combo(R"(Attack() { Edge(0); DamageTime(2, 5, "Frames"); Damage(150); DamageLength(1.5); }
    Attack() { Edge(1); DamageTime(2, 5, "Frames"); Damage(150); DamageLength(2); })");
    const std::string single = combo(R"(Attack() { DamageTime(2, 5, "Frames"); Damage(300); })");
    const std::string half = combo(R"(Attack() { DamageTime(2, 5, "Frames"); Damage(150); })");
    add_melee_combo("twin_combo", parse_combo(twin));
    WeaponDef blade = combo_blade();
    blade.combo = "twin_combo";
    Loadout lo;
    lo.weapons = {blade, std::nullopt, std::nullopt};
    MoveState state;
    reset_loadout(state, lo, stats_for(lo));
    std::vector<Shot> shots;
    for (int f = 0; f < 14; ++f) {
        MoveInput in;
        in.buttons = f == 0 ? MoveInput::fire : 0;
        if (auto s = simulate_weapons(state, in, lo, 1.0 / 30)) shots.push_back(*s);
    }
    CHECK(shots.size() == 1);
    if (shots.size() == 1) CHECK(near(shots[0].melee_scale, 1.0) && near(shots[0].melee_reach, 2.0));

    const double twin_rate = combo_damage_rate(parse_combo(twin));
    CHECK(twin_rate > 0 && near(twin_rate, combo_damage_rate(parse_combo(single))));
    CHECK(near(combo_damage_rate(parse_combo(half)), twin_rate / 2));
    // Loaded, each is scaled to the reference rate.
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_combo_scale_test";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "single.combo") << single;
    std::ofstream(dir / "half.combo") << half;
    CHECK(load_melee_combos(dir) == 2);
    const ComboDef* s = find_melee_combo("single");
    const ComboDef* h = find_melee_combo("half");
    CHECK(s && h && near(h->damage_scale, 2 * s->damage_scale) &&
          near(combo_damage_rate(*s) * s->damage_scale, combo_reference_rate));
    std::filesystem::remove_all(dir);
    add_melee_combo("test_combo", parse_combo(kTestCombo));  // (loading replaced them all)
}

void test_bot_melee_tactics() {
    add_melee_combo("test_combo", parse_combo(kTestCombo));
    const WeaponDef blade = combo_blade();
    BotSkill skill;
    MoveState me;
    me.combat.combo = 0;  // IDLE
    MeleeTactics t;
    CHECK(!t.step(me, blade, 10.0, false, skill, 0.0, 0.9, 0.9).fire);  // out of reach
    CHECK(t.step(me, blade, 1.0, false, skill, 0.1, 0.9, 0.9).fire);
    me.combat.combo_held = combo_bit(ComboButton::fire);
    CHECK(!t.step(me, blade, 1.0, false, skill, 0.2, 0.9, 0.9).fire);  // released a step: a press, not a hold
    me.combat.combo_held = 0;
    // Into a swing: chained (the roll under its skill), it presses on;
    // not, it lets the swing end.
    me.combat.combo = 1;
    skill.chain = 1.0;
    CHECK(t.step(me, blade, 1.0, false, skill, 0.3, 0.9, 0.5).fire);
    MeleeTactics u;
    u.step(me, blade, 1.0, false, skill, 0.0, 0.9, 0.9);
    skill.chain = 0.0;
    me.combat.combo = 2;
    CHECK(!u.step(me, blade, 1.0, false, skill, 0.4, 0.9, 0.5).fire);
    // A foe's swing begins: from its stance it guards a moment, then fights
    // on; the same swing going on raises no guard again.
    me.combat.combo = 0;
    skill.guard = 1.0;
    MeleeTactics g;
    const auto up = g.step(me, blade, 1.5, true, skill, 1.0, 0.1, 0.5);
    CHECK(up.block && !up.fire);
    CHECK(g.step(me, blade, 1.5, true, skill, 1.2, 0.9, 0.9).block);
    const auto after = g.step(me, blade, 1.5, true, skill, 2.0, 0.1, 0.9);
    CHECK(!after.block && after.fire);
    // A blade without a combo: fire held within reach (the old swing).
    WeaponDef plain = blade;
    plain.combo = "not_loaded";
    MeleeTactics p;
    me.combat.combo_held = combo_bit(ComboButton::fire);
    CHECK(p.step(me, plain, 1.0, false, skill, 0.0, 0.9, 0.9).fire);
    CHECK(combo_attacking(MoveState{.combat = {.combo = 1}}, "test_combo") &&
          !combo_attacking(MoveState{.combat = {.combo = 0}}, "test_combo") &&
          !combo_attacking(MoveState{.combat = {.combo = 1}}, ""));

    // An open-world fighter with a blade (CombatBrain) runs straight in,
    // sprinting, and swings once there.
    Heightfield ground{41, 1.0, -20, -20, std::vector<float>(41 * 41, 0.0f)};
    World world{ground};
    Loadout lo;
    lo.weapons = {blade, std::nullopt, std::nullopt};
    MoveState fighter;
    reset_loadout(fighter, lo, stats_for(lo));
    fighter.combat.combo = 0;
    CombatBrain brain;
    uint64_t rng = 7;
    BotSkill bandit;
    bandit.guard = 0;
    const MoveInput far = brain.step_combat(fighter, 1.0, lo, stats_for(lo), 5, {0, 0, -12}, {}, world, nullptr,
                                            bandit, 1.0, rng);
    CHECK(far.forward > 100 && std::abs(far.right) < 10 && far.held(MoveInput::sprint) && !far.held(MoveInput::fire));
    const MoveInput close = brain.step_combat(fighter, 1.0, lo, stats_for(lo), 5, {0, 0, -1.2}, {}, world, nullptr,
                                              bandit, 2.0, rng);
    CHECK(close.held(MoveInput::fire) && !close.held(MoveInput::sprint));

    // A bot with the blade, 12 m from someone standing: it closes in and
    // lands its combo's hits, chained (more than its first swing's two).
    Arena arena(0, 0.5, {}, lo);
    arena.run(0.3, [] {});
    const uint32_t b_id = arena.b.entity_id();
    Bot bot(3, BotSkill::preset());
    double last = arena.server.health_of(b_id), dealt = 0, closest = 1e9;
    int hits = 0;
    arena.run(4.0, [&] {
        bot.update(arena.a, arena.world, arena.now);
        arena.b.set_input({});
        const double h = arena.server.health_of(b_id);
        if (h < last) {
            ++hits;
            dealt += last - h;
        }
        last = h;
        const Vec3 d = arena.b.predicted().position - arena.a.predicted().position;
        closest = std::min(closest, std::hypot(d.x, d.z));
    });
    std::printf("bot blade: closest %.2f m, %d hits, %.0f dealt\n", closest, hits, dealt);
    CHECK(closest < blade.melee_range && hits >= 3);
}

// A melee kit's bot (a blade first, a gun at its sidearm; docs/JEDI.md:
// melee bots): someone on foot within its rush, it runs at them with the gun
// out; near, it has the blade out, charging in.
void test_bot_blade_or_gun() {
    add_melee_combo("test_combo", parse_combo(kTestCombo));
    Loadout lo;
    lo.weapons = {combo_blade(), WeaponDef{}, std::nullopt};
    Arena arena(0, 0.5, {}, lo);
    arena.run(0.3, [] {});
    const uint32_t b_id = arena.b.entity_id();
    const auto apart = [&] {
        const Vec3 d = arena.b.predicted().position - arena.a.predicted().position;
        return std::hypot(d.x, d.z);
    };
    // B runs (A standing) well past the bot's charge.
    const auto b_runs = [&](bool away) {
        const Vec3 d = arena.a.predicted().position - arena.b.predicted().position;
        GameClient::Controls c;
        c.yaw = away ? std::atan2(d.x, d.z) : std::atan2(-d.x, -d.z);
        c.forward = 1;
        c.sprint = true;
        arena.b.set_input(c);
    };
    arena.run(8.0, [&] {
        arena.a.set_input({});
        if (apart() < 42) {
            b_runs(true);
        } else {
            arena.b.set_input({});
        }
    });
    const double start = apart();
    CHECK(start > 38);
    Bot bot(3, BotSkill::preset());
    arena.run(1.0, [&] {
        bot.update(arena.a, arena.world, arena.now);
        arena.b.set_input({});
    });
    const double far = apart();
    const int far_hand = arena.a.predicted().combat.weapon;
    // B comes back: up close the bot has its blade out and lands it.
    double last = arena.server.health_of(b_id), closest = 1e9;
    int blade_hits = 0, near_ticks = 0, near_blade = 0;
    arena.run(6.0, [&] {
        bot.update(arena.a, arena.world, arena.now);
        if (apart() > 3) {
            b_runs(false);
        } else {
            arena.b.set_input({});
        }
        const double h = arena.server.health_of(b_id);
        const int hand = arena.a.predicted().combat.weapon;
        if (apart() < 6 && h > 0) {  // (dead, it puts the blade away)
            ++near_ticks;
            near_blade += hand == primary_slot;
            blade_hits += h < last && hand == primary_slot;
        }
        last = h;
        closest = std::min(closest, apart());
    });
    std::printf("bot blade or gun: %.0f m off holds slot %d; near %d of %d ticks with the blade, %d hits, closest %.2f m\n",
                far, far_hand, near_blade, near_ticks, blade_hits, closest);
    CHECK(far > 25 && far < start - 3 && far_hand == sidearm_slot);  // closing in, the gun out
    CHECK(near_ticks > 0 && near_blade * 10 >= near_ticks * 8 && blade_hits >= 1);
}

// A lightsaber in its combo's deflect stance (docs/JEDI.md J3c): bolts from
// ahead go back at their shooter and harm them, not the deflector; from
// behind they hit as ever.
void test_saber_deflects_bolts() {
    add_melee_combo("test_combo", parse_combo(kTestCombo));
    Loadout lo;  // the E-11, and a lightsaber at the sidearm
    WeaponDef saber = combo_blade();
    saber.saber_color = "green";
    lo.weapons[sidearm_slot] = saber;
    Arena arena(0, 0.5, {}, lo);
    arena.run(0.3, [] {});
    const uint32_t a_id = arena.a.entity_id(), b_id = arena.b.entity_id();
    // B draws the saber and raises its guard, facing A (or turned away).
    const auto b_guards = [&](bool facing) {
        const Vec3 d = arena.a.predicted().position - arena.b.predicted().position;
        GameClient::Controls c;
        c.yaw = std::atan2(-d.x, -d.z) + (facing ? 0.0 : std::numbers::pi);
        c.block = true;
        c.weapon = 1;
        arena.b.set_input(c);
    };
    // Turned away, the guard is no help.
    arena.run(1.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(false));
        b_guards(false);
    });
    const double b_before = arena.server.health_of(b_id);
    arena.run(0.6, [&] {
        arena.a.set_input(arena.a_aims_at_b(true));
        b_guards(false);
    });
    CHECK(arena.server.health_of(b_id) < b_before);
    arena.run(1.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(false));
        b_guards(true);
    });
    arena.a.take_events();
    const double a_whole = arena.server.health_of(a_id), b_whole = arena.server.health_of(b_id);
    arena.run(1.0, [&] {
        arena.a.set_input(arena.a_aims_at_b(true));
        b_guards(true);
    });
    arena.run(0.5, [&] {  // (the last ones home)
        arena.a.set_input(arena.a_aims_at_b(false));
        b_guards(true);
    });
    int deflected = 0;
    for (const net::CombatEvent& e : arena.a.take_events()) {
        if (e.kind == net::CombatEvent::deflected && e.attacker == b_id && e.victim == a_id) ++deflected;
    }
    std::printf("saber: %d bolts sent back, shooter %.0f -> %.0f, deflector %.0f -> %.0f\n", deflected, a_whole,
                arena.server.health_of(a_id), b_whole, arena.server.health_of(b_id));
    CHECK(deflected >= 3);
    CHECK(near(arena.server.health_of(b_id), b_whole));
    CHECK(arena.server.health_of(a_id) < a_whole);
}

// A Dark Jedi (docs/JEDI.md): an NPC holding a lightsaber is seen holding it,
// its blade's colour and its combo sent as a player's are; an NPC with
// another melee weapon sends neither.
void test_npc_sabers_seen() {
    Arena arena(0, 0.5, {}, Loadout{});
    WeaponDef saber = combo_blade();
    saber.saber_color = "red";
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 3;
    spec.max_health = 500;
    spec.loadout.weapons[primary_slot] = saber;
    spec.weapon_model = "weapons/bf2/all_weap_inf_lightsabre.gltf";
    spec.anim_set = "melee";
    const uint32_t jedi = arena.server.add_combat_npc("a Dark Jedi Acolyte", {30, 0, 30}, 0, 0, spec);
    GameServer::NpcCombatSpec plain = spec;
    plain.loadout.weapons[primary_slot] = combo_blade();
    const uint32_t thug = arena.server.add_combat_npc("a thug", {32, 0, 30}, 0, 0, plain);
    // A ward holding one (Echo Base's Vader): seen too.
    GameServer::NpcCombatSpec ward = spec;
    ward.actor_kind = 4;
    const uint32_t vader = arena.server.add_combat_npc("Darth Vader", {34, 0, 30}, 0, 0, ward);
    arena.run(0.5, [] {});
    int seen = 0;
    for (const GameClient::Remote& r : arena.a.remotes()) {
        if (r.id == jedi || r.id == vader) {
            ++seen;
            CHECK(r.saber == "red" && r.combo == saber.combo && !saber.combo.empty());
            CHECK(r.weapon_model == spec.weapon_model);
        } else if (r.id == thug) {
            ++seen;
            CHECK(r.saber.empty() && r.combo.empty());
        }
    }
    CHECK(seen == 3);
}

void test_unified_ammo() {
    Loadout lo;
    lo.weapons[primary_slot]->ammo_class = AmmoClass::standard;
    lo.weapons[primary_slot]->rounds_per_clip = 10;
    WeaponDef pistol;
    pistol.ammo_class = AmmoClass::standard;
    pistol.rounds_per_clip = 0;
    pistol.shot_delay = 0.2;
    pistol.heat_per_shot = 0.0;
    lo.weapons[sidearm_slot] = pistol;
    WeaponDef gren;
    gren.ammo_class = AmmoClass::none;
    gren.ammo = 2;
    gren.rounds_per_clip = 1;
    lo.weapons[secondary_slot] = gren;
    lo.unified_standard_ammo = 25;

    MoveState state;
    reset_loadout(state, lo, stats_for(lo));
    CHECK(state.combat.weapons[primary_slot].rounds == 10);
    CHECK(state.combat.weapons[primary_slot].reserve == 15);
    CHECK(state.combat.weapons[sidearm_slot].reserve == 15);
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 25);

    uint32_t seq = 0;
    // Switch (12 ticks) + 3 shots at 0.2s (~7 ticks each) = 28 ticks -> 3 shots fired, 12 reserve left.
    CHECK(hold(state, lo, MoveInput::fire, 28, seq, sidearm_slot) == 3);
    CHECK(state.combat.weapons[sidearm_slot].reserve == 12);
    CHECK(state.combat.weapons[primary_slot].reserve == 12);
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 22);

    // Expend grenade and check ammo droid resupply: refills the grenade, and
    // standard rounds carried (under droid_standard_ammo_cap) as a rifle's own.
    state.combat.weapons[secondary_slot].rounds = 0;
    CHECK(resupply(state, lo, 0.5));
    CHECK(state.combat.weapons[secondary_slot].rounds == 1);
    const int given = int(std::ceil(0.5 * droid_standard_ammo_cap));  // half a full load (the cap)
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == std::min(droid_standard_ammo_cap, 22 + given));
    CHECK(state.combat.weapons[primary_slot].reserve == state.combat.weapons[sidearm_slot].reserve);  // one pool
    // Up to the cap, and no further.
    for (int i = 0; i < 100; ++i) resupply(state, lo, 0.5);
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == droid_standard_ammo_cap);
    CHECK(!resupply(state, lo, 0.5));
    // More than the cap carried: none taken away.
    {
        Loadout rich = lo;
        rich.unified_standard_ammo = 450;
        MoveState s2;
        reset_loadout(s2, rich, stats_for(rich));
        resupply(s2, rich, 0.5);
        CHECK(remaining_unified_ammo(s2.combat, rich, AmmoClass::standard) == 450);
    }
    // Heavy rounds carried don't come from a droid.
    {
        Loadout heavy = lo;
        heavy.weapons[primary_slot]->ammo_class = AmmoClass::heavy;
        heavy.weapons[sidearm_slot] = std::nullopt;
        heavy.unified_standard_ammo = -1;
        heavy.unified_heavy_ammo = 5;
        MoveState s3;
        reset_loadout(s3, heavy, stats_for(heavy));
        resupply(s3, heavy, 0.5);
        CHECK(remaining_unified_ammo(s3.combat, heavy, AmmoClass::heavy) == 5);
    }

    // Specialist standard ammo (non-plain) does not refill from a droid.
    {
        Loadout spec = lo;
        spec.standard_ammo_plain = false;
        spec.unified_standard_ammo = 20;
        MoveState s_spec;
        reset_loadout(s_spec, spec, stats_for(spec));
        s_spec.combat.weapons[secondary_slot].rounds = 0;
        CHECK(resupply(s_spec, spec, droid_ammo_step));
        CHECK(s_spec.combat.weapons[secondary_slot].rounds == 1);  // tactical still recharges
        CHECK(remaining_unified_ammo(s_spec.combat, spec, AmmoClass::standard) == 20);  // specialist ammo untouched
    }

    // Exhaust standard ammo completely (sidearm reserve + primary clip): gun
    // keeps firing on infinite backup power (backup_ammo = true) at 0 rounds.
    state.combat.weapons[primary_slot].rounds = 0;
    hold(state, lo, MoveInput::fire, 1600, seq, sidearm_slot);  // (200 rounds, a shot each 0.2 s)
    CHECK(state.combat.weapons[sidearm_slot].reserve == 0);
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 0);
    {
        MoveInput in;
        in.weapon = sidearm_slot;
        in.buttons = MoveInput::fire;
        int backup_shots = 0;
        for (int i = 0; i < 30; ++i) {
            in.sequence = ++seq;
            if (auto shot = simulate_weapons(state, in, lo, 1.0 / 30.0)) {
                CHECK(shot->backup_ammo);
                ++backup_shots;
            }
        }
        CHECK(backup_shots >= 2);
        CHECK(state.combat.weapons[sidearm_slot].reserve == 0);
    }
    // Droid step from 0: +50 Standard Tibanna Cells per recharge up to 200.
    CHECK(resupply(state, lo, droid_ammo_step));
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 50);
    CHECK(resupply(state, lo, droid_ammo_step));
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 100);
    CHECK(resupply(state, lo, droid_ammo_step));
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 150);
    CHECK(resupply(state, lo, droid_ammo_step));
    CHECK(remaining_unified_ammo(state.combat, lo, AmmoClass::standard) == 200);
    CHECK(!resupply(state, lo, droid_ammo_step));
}

// Eyvarr Kresh, 2026-12-27: "went into a battle with loads on ammo, left the
// battle with ammo still and now i have none". Going straight on from one
// queued battle to the next, the hub hands on the loadouts they first
// brought; carry_ammo_left sets them to what the last battle left, so the
// next starts there (not back at the first count, nor from a stack the last
// one spent), and the results line says what the inventory now holds.
void test_battle_ammo_carried() {
    Loadout brought;
    WeaponDef pistol;
    pistol.ammo_class = AmmoClass::standard;
    pistol.rounds_per_clip = 0;
    pistol.shot_delay = 0.2;
    brought.weapons[sidearm_slot] = pistol;
    brought.unified_standard_ammo = 25;

    // Battle one: 3 rounds fired, 22 left.
    MoveState first;
    reset_loadout(first, brought, stats_for(brought));
    uint32_t seq = 0;
    CHECK(hold(first, brought, MoveInput::fire, 28, seq, sidearm_slot) == 3);
    const int left = remaining_unified_ammo(first.combat, brought, AmmoClass::standard);
    CHECK(left == 22);

    // Battle two, from the carried loadout: 22, not 25.
    Loadout carried = brought;
    CHECK(!carry_ammo_left(carried, left, -1));
    CHECK(carried.unified_standard_ammo == 22 && carried.unified_heavy_ammo == -1);
    MoveState second;
    reset_loadout(second, carried, stats_for(carried));
    CHECK(remaining_unified_ammo(second.combat, carried, AmmoClass::standard) == 22);
    // Fire some more: what's left is what the inventory keeps.
    CHECK(hold(second, carried, MoveInput::fire, 28, seq, sidearm_slot) == 3);
    CHECK(remaining_unified_ammo(second.combat, carried, AmmoClass::standard) == 19);

    // All spent in battle one (their stack gone): none carried, so the
    // next battle's free rounds (issue_free_standard_ammo), not the first count.
    Loadout dry = brought;
    carry_ammo_left(dry, 0, -1);
    CHECK(dry.unified_standard_ammo == 0);
    CHECK(issue_free_standard_ammo(dry, free_battle_standard_ammo) && dry.unified_standard_ammo == free_battle_standard_ammo);
    // A pool not counted (a bot's, plain warheads) stays as it is.
    Loadout uncounted = brought;
    uncounted.unified_standard_ammo = -1;
    carry_ammo_left(uncounted, 10, 10);
    CHECK(uncounted.unified_standard_ammo == -1 && uncounted.unified_heavy_ammo == -1);
    // An effect heavy ammo spent falls back to plain warheads, as at a respawn.
    Loadout heavy = brought;
    WeaponDef launcher;
    launcher.ammo_class = AmmoClass::heavy;
    launcher.rounds_per_clip = 1;
    launcher.ammo = 4;
    heavy.weapons[secondary_slot] = launcher;
    heavy.plain_weapons[secondary_slot] = launcher;
    heavy.unified_heavy_ammo = 6;
    CHECK(!carry_ammo_left(heavy, -1, 2) && heavy.unified_heavy_ammo == 2);
    CHECK(carry_ammo_left(heavy, -1, 0) && heavy.ammo_spent[size_t(AmmoClass::heavy)]);
    CHECK(heavy.unified_standard_ammo == 25);  // (-1: standard left as it was)

    // Loadouts on their own stacks keep their own counts: fought with B's
    // stack, A's isn't touched (nor credited with B's rounds), and each
    // stack's leftovers go back to it alone.
    {
        constexpr size_t std_ac = size_t(AmmoClass::standard);
        Loadout a = brought;
        a.ammo_stack[std_ac] = 11;
        a.unified_standard_ammo = 300;
        Loadout b = brought;
        b.ammo_stack[std_ac] = 22;
        b.unified_standard_ammo = 200;
        const Loadout a_too = a;  // (another loadout on A's stack)
        CHECK(shares_ammo_pool(a, a_too, AmmoClass::standard) && !shares_ammo_pool(a, b, AmmoClass::standard));
        const std::vector<Loadout> los{a, b, a_too};
        MoveState fought;
        reset_loadout(fought, los[1], stats_for(los[1]));
        CHECK(hold(fought, los[1], MoveInput::fire, 28, seq, sidearm_slot) == 3);
        const std::vector<StackAmmoLeft> stacks = stack_ammo_left(los, 1, fought.combat);
        CHECK(stacks.size() == 2);  // (A's once, though two loadouts hold it)
        if (stacks.size() == 2) {
            CHECK(stacks[0].stack == 22 && stacks[0].left == 197 && stacks[0].ammo_class == AmmoClass::standard);
            CHECK(stacks[1].stack == 11 && stacks[1].left == 300);
        }
        Loadout next_a = a, next_b = b;
        carry_stack_ammo_left(next_a, stacks);
        carry_stack_ammo_left(next_b, stacks);
        CHECK(next_a.unified_standard_ammo == 300 && next_b.unified_standard_ammo == 197);
        // B run dry, on the battle's free rounds: none of them go back to its stack.
        Loadout dry_b = b;
        dry_b.unified_standard_ammo = 0;
        CHECK(issue_free_standard_ammo(dry_b, free_battle_standard_ammo) && dry_b.free_standard_ammo);
        CHECK(!shares_ammo_pool(dry_b, b, AmmoClass::standard) && !shares_ammo_pool(a, dry_b, AmmoClass::standard));
        const std::vector<Loadout> on_free{a, dry_b};
        MoveState free_life;
        reset_loadout(free_life, on_free[1], stats_for(on_free[1]));
        const std::vector<StackAmmoLeft> after = stack_ammo_left(on_free, 1, free_life.combat);
        CHECK(after.size() == 2 && after[0].stack == 22 && after[0].left == 0 && after[1].left == 300);
        // No stack (a bot's, a guest's): nothing listed.
        CHECK(stack_ammo_left({brought}, 0, first.combat).empty());
    }

    // The results line's end.
    CHECK(battle_ammo_left_text(19) == "; 19 standard rounds left");
    CHECK(battle_ammo_left_text(1) == "; 1 standard round left");
    CHECK(battle_ammo_left_text(0).find("no standard ammo left") != std::string::npos);
    CHECK(battle_ammo_left_text(-1).empty());
}

} // namespace

// Medpacks (docs/PROFESSIONS.md, Support Scopes): tactical gear used from
// the secondary slot. Nothing is fired; its user is healed, at once or over
// its HealTime, as many times a life as it's Carried. Its grade moves its heal.
void test_medpacks() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_medpack_test_catalog.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = stim\nKind = weapon\nArchetype = medpack\nSlot = secondary\nHealAmount = 100\n"
            << "[item]\nId = infusion\nKind = weapon\nArchetype = medpack\nSlot = secondary\nHealAmount = 240\n"
            << "HealTime = 8\nCarried = 1\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    std::filesystem::remove(ini);
    const WeaponDef stim = catalog.resolve_weapon(*catalog.find("stim"));
    const WeaponDef infusion = catalog.resolve_weapon(*catalog.find("infusion"));
    CHECK(stim.projectile == Projectile::heal && near(stim.heal, 100) && stim.heal_time == 0 && stim.ammo == 2);
    CHECK(infusion.projectile == Projectile::heal && near(infusion.heal, 240) && near(infusion.heal_time, 8) &&
          infusion.ammo == 1 && infusion.ammo_class == AmmoClass::none);
    CHECK(catalog.resolve_weapon(*catalog.find("stim"), ItemGrade::fine).heal > stim.heal);

    for (const bool over_time : {false, true}) {
        Loadout carried;
        carried.weapons[primary_slot] = WeaponDef{};  // A's rifle, to wound B
        carried.weapons[secondary_slot] = over_time ? infusion : stim;
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        // Three bolts into B.
        arena.run(0.4, [&] { arena.a.set_input(arena.a_aims_at_b(true)); });
        arena.run(0.5, [&] { arena.a.set_input({}); });
        const double wounded = arena.server.health_of(b);
        CHECK(wounded < 300 && wounded > 0);
        // B uses its medpack (a tap of the secondary).
        // (Held a few client ticks; its second of use keeps it to one.)
        int steps = 0;
        arena.run(1.0, [&] {
            arena.a.set_input({});
            arena.b.set_input({.secondary = ++steps <= 6});
        });
        const double after = arena.server.health_of(b);
        if (!over_time) {
            CHECK(near(after, std::min(player_hp, wounded + 100), 0.5));
            CHECK(arena.b.predicted().combat.weapons[secondary_slot].rounds == 1);  // one left this life
        } else {
            CHECK(after > wounded + 15 && after < wounded + 60);  // about 30 a second so far
            arena.run(8.0, [&] { arena.b.set_input({}); });
            CHECK(near(arena.server.health_of(b), std::min(player_hp, wounded + 240), 1.0));
        }
        std::printf("medpack (%s): %.0f -> %.0f\n", over_time ? "over time" : "at once", wounded, after);
    }
}

// Battlefront II's jetpacks in the Tactical slot (step_jetpack): a hover
// pack's tap lifts its user (a jump and its JetJump), held it holds them up
// until the tank's spent, unlit it fills again; the dark trooper's leaps
// ahead, twice on a full tank.
void test_jetpacks() {
    Heightfield flat{201, 1.0, -100, -100, std::vector<float>(201 * 201, 0.0f)};
    World world(flat);
    const CharacterStats stats;
    const auto fuel = [](const MoveState& s) { return 1.0 - double(s.combat.weapons[secondary_slot].heat); };
    struct Flight {
        double peak = 0;
        double airborne = 0;
        bool jetted = false;
    };
    // `hold` s with the button down (0: a tick's press), then let go until
    // landed (or `seconds` in all).
    const auto fly = [&](MoveState& s, const Loadout& lo, double hold, double seconds, int8_t forward = 0) {
        Flight out;
        const double from = s.position.y;
        for (double t = 0; t < seconds; t += dt) {
            MoveInput in;
            in.forward = forward;
            if (t < std::max(hold, dt / 2)) in.buttons = MoveInput::secondary;
            simulate_character(s, in, true, world, lo, stats, dt);
            out.peak = std::max(out.peak, s.position.y - from);
            out.jetted = out.jetted || s.jetting;
            if (!s.grounded) out.airborne += dt;
            if (s.grounded && t > hold + dt) break;
        }
        return out;
    };
    Loadout hover;
    hover.weapons[secondary_slot] = gadget_weapon("jetpack");
    CHECK(hover.weapons[secondary_slot]->projectile == Projectile::jet && hover.weapons[secondary_slot]->jet_hover);
    MoveState s;
    reset_loadout(s, hover, stats);
    CHECK(near(fuel(s), 1));
    // A tap: a jump and the pack's 5 m/s at once, (5.9 + 5)^2 / 2g up.
    const double tap_peak = (5.9 + 5) * (5.9 + 5) / (2 * 9.8);
    const Flight tap = fly(s, hover, 0, 5);
    std::printf("jetpack: a tap lifts %.2f m (expected %.2f), %.2f s up\n", tap.peak, tap_peak, tap.airborne);
    CHECK(std::abs(tap.peak - tap_peak) < 0.4 && tap.jetted);
    // Held 3 s: higher (no gravity, its rise eased off at 8 m/s^2: 10.9^2 / 16), and held there.
    reset_loadout(s, hover, stats);
    MoveState held = s;
    double at_one = 0, at_three = 0;
    for (double t = 0; t < 3.0; t += dt) {
        MoveInput in;
        in.buttons = MoveInput::secondary;
        simulate_character(held, in, true, world, hover, stats, dt);
        if (std::abs(t - 1.5) < dt / 2) at_one = held.position.y;
        at_three = held.position.y;
    }
    const double hover_peak = 10.9 * 10.9 / 16;
    std::printf("jetpack: held, %.2f m at 1.5 s, %.2f m at 3 s (expected %.2f), tank %.2f\n", at_one, at_three,
                hover_peak, fuel(held));
    CHECK(std::abs(at_three - hover_peak) < 0.5 && std::abs(at_three - at_one) < 0.3 && held.jetting);
    CHECK(std::abs(fuel(held) - (1 - 0.25 - 0.16 * 3)) < 0.03);
    // Held on: out of fuel it falls (the tank filling as it does), and
    // won't light again until there's 0.24 in it.
    double emptied = -1;
    for (double t = 0; t < 4.0 && !(emptied >= 0 && held.grounded); t += dt) {
        MoveInput in;
        in.buttons = MoveInput::secondary;
        simulate_character(held, in, true, world, hover, stats, dt);
        if (emptied < 0 && !held.jetting) emptied = t;
    }
    const double landed_with = fuel(held);
    std::printf("jetpack: empty %.2f s on, landed with %.2f of a tank\n", emptied, landed_with);
    CHECK(emptied > 1.0 && emptied < 2.0 && held.grounded && landed_with < 0.24);
    MoveInput press;
    press.buttons = MoveInput::secondary;
    simulate_character(held, MoveInput{}, true, world, hover, stats, dt);
    simulate_character(held, press, true, world, hover, stats, dt);
    CHECK(held.grounded && !held.jetting);
    for (double t = 0; t < 1.0; t += dt) simulate_character(held, MoveInput{}, true, world, hover, stats, dt);
    simulate_character(held, press, true, world, hover, stats, dt);
    CHECK(!held.grounded && held.jetting);
    // A Mk X pack fills twice as fast (its grade's on top).
    ItemCatalog catalog;
    ItemDef item;
    item.id = "pack";
    item.kind = ItemKind::weapon;
    item.archetype = WeaponArchetype::gadget;
    item.gadget = "jetpack";
    const WeaponDef plain = catalog.resolve_weapon(item, ItemGrade::standard, 0);
    const WeaponDef marked = catalog.resolve_weapon(item, ItemGrade::standard, 10);
    CHECK(near(marked.jet_fuel_recharge, plain.jet_fuel_recharge * 2, 1e-9) && near(plain.jet_fuel_recharge, 0.12));

    // The dark trooper's: a leap ahead (21 m/s: 0.6 of it on, 0.5 up), two on a full tank.
    Loadout dark;
    dark.weapons[secondary_slot] = gadget_weapon("dark_jumppack");
    MoveState d;
    reset_loadout(d, dark, stats);
    const double leap_range = 21 * 0.6 * (2 * 21 * 0.5 / 9.8);
    const Flight first = fly(d, dark, 0, 5);
    const double went = std::hypot(d.position.x, d.position.z);
    std::printf("dark trooper's jump pack: %.1f m on (expected %.1f), %.2f m up, tank %.2f\n", went, leap_range,
                first.peak, fuel(d));
    CHECK(std::abs(went - leap_range) < 2 && std::abs(first.peak - 10.5 * 10.5 / 19.6) < 0.4);
    const Flight second = fly(d, dark, 0, 5);
    const Flight third = fly(d, dark, 0, 1);
    CHECK(second.jetted && second.peak > 4 && !third.jetted && third.peak < 0.01);
}

// A jump pack: a tap of the Tactical slot lifts its user, Carried times a life.
void test_jump_pack() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_jump_pack_test_catalog.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = pack\nKind = weapon\nArchetype = jump_pack\nSlot = secondary\nJump = 12\nCarried = 2\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    std::filesystem::remove(ini);
    const WeaponDef pack = catalog.resolve_weapon(*catalog.find("pack"));
    CHECK(pack.projectile == Projectile::jump && near(pack.jump, 12) && pack.ammo == 2 && pack.ammo_class == AmmoClass::none);
    Loadout carried;
    carried.weapons[secondary_slot] = pack;
    Arena arena(0, 0.5, {}, carried);
    arena.run(0.5, [] {});
    const uint32_t b = arena.b.entity_id();
    const double ground = arena.server.state_of(b) ? arena.server.state_of(b)->position.y : 0;
    int steps = 0;
    double highest = ground;
    arena.run(0.8, [&] {
        arena.b.set_input({.secondary = ++steps <= 6});
        if (const MoveState* s = arena.server.state_of(b)) highest = std::max(highest, s->position.y);
    });
    CHECK(highest > ground + 2.0);  // up some metres
    CHECK(arena.b.predicted().combat.weapons[secondary_slot].rounds == 1);  // one hop left this life
    std::printf("jump pack: up %.1f m\n", highest - ground);
}

// Battlefront II's bursts and charging (SalvoCount, MaxPressedTime): a pull
// starts a salvo that fires on by itself; a charged spread fires when let
// go, more pellets the longer it charged.
void test_bursts_and_charge() {
    {
        Loadout loadout;
        WeaponDef rifle;  // an award rifle's: three shots 0.1 s apart, 0.5 s between salvos
        rifle.salvo_count = 3;
        rifle.salvo_delay = 0.1;
        rifle.shot_delay = 0.5;
        rifle.rounds_per_clip = 30;
        loadout.weapons[0] = rifle;
        MoveState state;
        reset_loadout(state, loadout, stats_for(loadout));
        uint32_t sequence = 0;
        int shots = hold(state, loadout, MoveInput::fire, 1, sequence);  // a tap
        shots += hold(state, loadout, 0, 9, sequence);                   // the salvo goes on
        CHECK(shots == 3 && state.combat.weapons[0].rounds == 27 && state.combat.burst == 0);
        // Held a second more: the next salvo, 0.5 s after the last one's end.
        CHECK(hold(state, loadout, MoveInput::fire, 30, sequence) == 3);
        // An empty clip ends a salvo.
        state.combat.weapons[0].rounds = 1;
        state.combat.cooldown = 0;
        state.combat.burst = 0;
        CHECK(hold(state, loadout, MoveInput::fire, 1, sequence) == 1 && hold(state, loadout, 0, 6, sequence) == 0 &&
              state.combat.burst == 0);
    }
    {
        Loadout loadout;
        WeaponDef bowcaster;  // charged up to 1.25 s: one bolt tapped, seven fully charged
        bowcaster.max_pressed_time = 1.25;
        bowcaster.shots_per_salvo = 7;
        bowcaster.shot_delay = 1.0;
        bowcaster.rounds_per_clip = 35;
        loadout.weapons[0] = bowcaster;
        MoveState state;
        reset_loadout(state, loadout, stats_for(loadout));
        uint32_t sequence = 0;
        CHECK(hold(state, loadout, MoveInput::fire, 45, sequence) == 0 && state.combat.charge > 1.2f);
        MoveInput let_go;
        let_go.sequence = ++sequence;
        const auto full = simulate_weapons(state, let_go, loadout, dt);
        CHECK(full && full->directions.size() == 7 && near(full->charge, 1.0) && state.combat.charge == 0);
        hold(state, loadout, 0, 40, sequence);
        hold(state, loadout, MoveInput::fire, 1, sequence);
        let_go.sequence = ++sequence;
        const auto tap = simulate_weapons(state, let_go, loadout, dt);
        CHECK(tap && tap->directions.size() == 1 && tap->charge < 0.1);
    }
}

// Battlefront II's gadgets in the tactical slot: a detpack is tossed by one
// press and set off by the next; a stealth field is on until the next
// press, firing, or its drain running the energy out.
void test_tactical_toggles() {
    CHECK(gadget_weapon("nothing").name.empty());
    for (const std::string_view kind : gadget_kinds) {
        CHECK(!gadget_weapon(kind).name.empty());
    }
    const auto press = [](MoveState& state, const Loadout& loadout, uint32_t& sequence, uint8_t buttons) {
        MoveInput input;
        input.sequence = ++sequence;
        input.buttons = buttons;
        return simulate_weapons(state, input, loadout, dt);
    };
    {
        Loadout loadout;
        loadout.weapons[secondary_slot] = gadget_weapon("detpack");
        MoveState state;
        reset_loadout(state, loadout, stats_for(loadout));
        uint32_t sequence = 0;
        const auto toss = press(state, loadout, sequence, MoveInput::secondary);
        CHECK(toss && !toss->release && toss->weapon == secondary_slot && state.combat.weapons[secondary_slot].out);
        // Held on, nothing more; let go, and the next press sets it off.
        CHECK(hold(state, loadout, MoveInput::secondary, 60, sequence) == 0);
        hold(state, loadout, 0, 2, sequence);
        const auto boom = press(state, loadout, sequence, MoveInput::secondary);
        CHECK(boom && boom->release && boom->directions.size() == 1 && !state.combat.weapons[secondary_slot].out);
        CHECK(state.combat.weapons[secondary_slot].rounds + state.combat.weapons[secondary_slot].reserve == 1);
    }
    {
        Loadout loadout;  // a rifle, and the stealth field
        loadout.weapons[secondary_slot] = gadget_weapon("cloak");
        MoveState state;
        reset_loadout(state, loadout, stats_for(loadout));
        uint32_t sequence = 0;
        CHECK(press(state, loadout, sequence, MoveInput::secondary) && state.combat.weapons[secondary_slot].out);
        hold(state, loadout, 0, 30, sequence);
        CHECK(state.combat.weapons[secondary_slot].out && state.energy < 85);  // drained 20 a second
        CHECK(hold(state, loadout, MoveInput::fire, 1, sequence) == 1 && !state.combat.weapons[secondary_slot].out);
        // On again, then off by a press.
        hold(state, loadout, 0, 20, sequence);
        press(state, loadout, sequence, MoveInput::secondary);
        hold(state, loadout, 0, 20, sequence);
        const auto off = press(state, loadout, sequence, MoveInput::secondary);
        CHECK(off && off->release && !state.combat.weapons[secondary_slot].out);
        // Run dry, it's off.
        press(state, loadout, sequence, MoveInput::secondary);
        state.energy = 1;
        hold(state, loadout, 0, 3, sequence);
        CHECK(!state.combat.weapons[secondary_slot].out);
    }
}

// Battlefront II's weapons on the server: a cone hits at once (and no one
// behind its first targets past MaxTargets), a detpack goes off at the
// second press, the stealth field hides its user until they fire, a
// dispenser drops a pickup, an auto-turret shoots enemies near it, and a
// recon droid hovers until it's brought down.
void test_bf2_weapons_on_server() {
    const auto tap = [](int& steps, int from) { return steps >= from && steps < from + 6; };
    {
        WeaponDef cone;  // an arc caster's: 25 m, 40 degrees, three targets
        cone.projectile = Projectile::cone;
        cone.damage = 100;
        cone.cone_length = 25;
        cone.cone_angle = 40;
        cone.max_targets = 3;
        cone.shot_delay = 1.0;
        cone.rounds_per_clip = 5;
        Loadout carried;
        carried.weapons[primary_slot] = cone;
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t b = arena.b.entity_id();
        int steps = 0;
        arena.run(0.5, [&] { arena.a.set_input(arena.a_aims_at_b(steps++ < 6)); });
        CHECK(near(arena.server.health_of(b), player_hp - 100, 0.5));
        std::printf("cone: B at %.0f\n", arena.server.health_of(b));
    }
    for (const std::string_view kind : {"detpack", "cloak", "dispenser", "turret", "drone"}) {
        Loadout carried;
        carried.weapons[primary_slot] = WeaponDef{};
        carried.weapons[secondary_slot] = gadget_weapon(kind);
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        const uint32_t a = arena.a.entity_id();
        const uint32_t b = arena.b.entity_id();
        std::vector<net::Explosion> explosions;
        const size_t pickups = arena.server.pickup_count();
        // A faces B (+X) and uses it once.
        int steps = 0;
        arena.run(2.5, [&] {
            arena.a.set_input({.yaw = -std::numbers::pi / 2, .pitch = -0.3, .secondary = tap(steps, 0)});
            ++steps;
            for (const auto& e : arena.a.take_explosions()) explosions.push_back(e);
        });
        const bool out = arena.a.predicted().combat.weapons[secondary_slot].out;
        if (kind == "detpack") {
            CHECK(out && explosions.empty());
            steps = 0;
            arena.run(0.5, [&] {
                arena.a.set_input({.yaw = -std::numbers::pi / 2, .secondary = tap(steps, 0)});
                ++steps;
                for (const auto& e : arena.a.take_explosions()) explosions.push_back(e);
            });
            CHECK(explosions.size() == 1 && !arena.a.predicted().combat.weapons[secondary_slot].out);
        } else if (kind == "cloak") {
            CHECK(out && arena.server.cloaked(a));
            arena.run(0.3, [&] { arena.a.set_input({.yaw = -std::numbers::pi / 2, .fire = true}); });
            CHECK(!arena.server.cloaked(a));
        } else if (kind == "dispenser") {
            CHECK(arena.server.pickup_count() == pickups + 1);
        } else if (kind == "turret") {
            // Within its 20 m, B is shot at, salvo after salvo.
            CHECK(arena.server.mine_count() == 1);
            arena.run(2.0, [&] { arena.a.set_input({}); });
            CHECK(arena.server.health_of(b) < player_hp);
            std::printf("auto-turret: B at %.0f\n", arena.server.health_of(b));
        } else if (kind == "drone") {
            CHECK(out && arena.server.mine_count() == 1);
            double height = 0;
            for (const net::BoltState& bolt : arena.b.bolts(arena.now)) {
                if (bolt.kind == Projectile::grenade) height = bolt.position.y;
            }
            CHECK(height > 1.5 && height < 2.5);  // hovering 2 m up
            CHECK(arena.server.health_of(b) < player_hp);  // and shooting B
            steps = 0;
            arena.run(0.5, [&] {
                arena.a.set_input({.secondary = tap(steps, 0)});
                ++steps;
                for (const auto& e : arena.a.take_explosions()) explosions.push_back(e);
            });
            CHECK(arena.server.mine_count() == 0 && explosions.size() == 1);
            std::printf("recon droid: hovered at %.1f m, B at %.0f\n", height, arena.server.health_of(b));
        }
    }
    {
        // Bug report 339: the auto-turret floats (its model's 0.8 to 1.32 m
        // up), so it's shot there, not on the floor under it. (Its bolts do
        // next to nothing here, so B lives to shoot it.)
        Loadout carried;
        carried.weapons[primary_slot] = WeaponDef{};
        carried.weapons[secondary_slot] = gadget_weapon("turret");
        carried.weapons[secondary_slot]->damage = 1;
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        int steps = 0;
        arena.run(2.5, [&] {
            arena.a.set_input({.yaw = -std::numbers::pi / 2, .pitch = -0.3, .secondary = tap(steps, 0)});
            ++steps;
        });
        std::optional<Vec3> turret;
        for (const net::BoltState& bolt : arena.b.bolts(arena.now)) {
            if (bolt.kind == Projectile::grenade) turret = bolt.position;
        }
        CHECK(arena.server.mine_count() == 1 && turret && std::abs(turret->y) < 0.1);
        if (turret) {
            // At the floor under it first: missed. Then at its body.
            const auto shoot = [&](double height) {
                const Vec3 from = arena.b.predicted().position + Vec3{0, 1.6, 0};
                const Vec3 d = *turret + Vec3{0, height, 0} - from;
                const double pitch = std::atan2(d.y, std::hypot(d.x, d.z));
                arena.run(1.5, [&] {
                    arena.b.set_input({.yaw = std::atan2(-d.x, -d.z), .pitch = pitch, .fire = true});
                });
            };
            shoot(0.1);
            CHECK(arena.server.mine_count() == 1);
            shoot(1.06);
            CHECK(arena.server.mine_count() == 0);
            std::printf("auto-turret: shot down, hovering over (%.1f, %.1f)\n", turret->x, turret->z);
        }
    }
}

// On a server (bug report 213): A holds the trigger of a gun that fires 10
// times a second but overheats after 5 shots and takes 2 s to cool; B, in
// front of it, is hit only as often as the heat lets it fire. With a
// Rhythm-like perk (heat off each hit) its landing bolts don't end the
// lockout.
void test_server_overheat_lockout() {
    for (const bool rhythm : {false, true}) {
        WeaponDef gun;
        gun.rounds_per_clip = 0;
        gun.ammo = 0;
        gun.shot_delay = 0.1;
        gun.heat_recover_rate = 0.375;
        gun.heat_threshold = 0.25;
        gun.heat_per_shot = 0.0375 + (1 - 0.0375) / 5;
        gun.damage = 1;
        gun.damage_final = 1;
        gun.yaw_spread = gun.pitch_spread = gun.spread_per_shot = 0;
        Loadout carried;
        carried.weapons = {};
        carried.weapons[0] = gun;
        if (rhythm) {
            TriggeredPerk p;
            p.id = "test_rhythm";
            p.trigger = PerkTrigger::hit;
            p.cool = 0.03;
            p.slots = 1;
            carried.triggered.push_back(p);
        }
        Arena arena(0, 0.5, {}, carried);
        arena.run(0.5, [] {});
        CHECK(arena.a.spawned() && arena.b.spawned());
        const uint32_t a_id = arena.a.entity_id(), b_id = arena.b.entity_id();
        int hits = 0;
        bool locked = false;
        arena.run(3.0, [&] {
            arena.a.set_input(arena.a_aims_at_b(true));
            for (const auto& event : arena.a.take_events()) hits += event.kind == net::CombatEvent::hit && event.victim == b_id;
            if (const MoveState* s = arena.server.state_of(a_id)) locked |= s->combat.weapons[0].overheated;
        });
        // 3 s: 5 shots, 2 s locked out, then a few more (30 with no heat).
        // Rhythm's heat off each hit lets 7 out before the lockout, not
        // through it (it was 22 when a hit ended the overheat).
        std::printf("server overheat lockout%s: %d hits in 3 s\n", rhythm ? " (heat off a hit)" : "", hits);
        CHECK(locked && hits >= 5 && hits <= (rhythm ? 12 : 10));
        CHECK(arena.server.alive(b_id));
    }
}

// Shots a second, a trigger held a minute with no heat or clip to stop it:
// whole cycles of its salvo (one shot for most), first shot to first shot.
double measured_rate(WeaponDef w) {
    w.heat_per_shot = 0;
    w.rounds_per_clip = 0;
    w.ammo = 0;
    w.ammo_class = AmmoClass::none;
    w.max_pressed_time = 0;
    Loadout loadout;
    loadout.weapons = {};
    loadout.weapons[0] = w;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    uint32_t sequence = 0;
    std::vector<int> at;
    for (int i = 0; i < 60 * 30; ++i) {
        if (hold(state, loadout, MoveInput::fire, 1, sequence)) at.push_back(i);
    }
    const size_t cycle = size_t(std::max(1, w.salvo_count));
    if (at.size() <= cycle) return 0;
    const size_t whole = (at.size() - 1) / cycle * cycle;
    return double(whole) / ((at[whole] - at[0]) * dt);
}

// Every gun fires at its Battlefront II rate (bug report 213, "match BF2
// fire rates"): 1/ShotDelay, an item's RateMult in it, a salvo's shots
// SalvoDelay apart, within 1% over a minute, now that its refire timer
// carries the part of a tick a shot was late by to the next (loadout.h,
// count_down_refire). Rounded up to whole ticks and one more, a 0.2 s rifle
// fired 4.3 shots a second for Battlefront's 5, and a RateMult under a tick's
// worth did nothing. The catalog's guns, and every vehicle's, starship's and
// turret's. (A delay under a tick fires every tick: one shot a tick at most.)
void test_fire_rates() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) {
        std::printf("fire rates: run from the repo root\n");
        CHECK(false);
        return;
    }
    int checked = 0, off = 0, sub_tick = 0, rate_mults = 0;
    double worst = 0;
    std::string worst_name;
    std::map<std::string, std::tuple<double, double, double>> seen;  // a Battlefront weapon: delay, expected, measured
    const auto check = [&](const std::string& name, const std::string& bf2, const WeaponDef& w, double expected) {
        const double rate = measured_rate(w);
        const double miss = std::abs(rate / expected - 1);
        ++checked;
        if (std::min(w.shot_delay, w.salvo_count > 1 ? w.salvo_delay : 1.0) < weapon_tick) ++sub_tick;
        if (miss > 0.01) {
            ++off;
            std::printf("  OFF: %s %.3f a second, expected %.3f\n", name.c_str(), rate, expected);
        }
        if (miss > worst) worst = miss, worst_name = name;
        if (!bf2.empty()) seen.try_emplace(bf2, w.shot_delay, expected, rate);
    };
    // Its delays' average, one shot a tick at most.
    const auto expected_rate = [](const WeaponDef& w, double delay) {
        const int shots = std::max(1, w.salvo_count);
        return shots / std::max(shots * weapon_tick, (shots - 1) * w.salvo_delay + delay);
    };
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini", "game/imported_assets/items");
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::weapon || is_melee_archetype(def.archetype) ||
            (def.slot != "primary" && def.slot != "sidearm")) {
            continue;
        }
        ItemDef plain = def;
        plain.rate_mult = 1;
        const WeaponDef stock = catalog.resolve_weapon(plain);
        const WeaponDef w = catalog.resolve_weapon(def);
        // 1/(ShotDelay / RateMult): the item's own RateMult on its Battlefront delay.
        check(def.id, def.rate_mult == 1 ? def.bf2_base : "", w, expected_rate(w, stock.shot_delay / std::max(0.1, def.rate_mult)));
        rate_mults += def.rate_mult != 1;
    }
    const auto vehicles_dir = std::filesystem::path("game") / "imported_assets" / "vehicles";
    if (std::filesystem::exists(vehicles_dir)) {
        std::vector<VehicleClass> vehicles;
        for (const auto& entry : std::filesystem::directory_iterator(vehicles_dir)) {
            const auto file = entry.path() / (entry.path().filename().string() + ".ini");
            if (entry.is_directory() && std::filesystem::exists(file)) vehicles.push_back(load_vehicle_class(file));
        }
        for (const VehicleClass& v : vehicles) {
            std::vector<const Loadout*> loadouts{&v.loadout};
            for (const VehicleSeat& seat : v.seats) loadouts.push_back(&seat.loadout);
            for (const Loadout* lo : loadouts) {
                for (int slot = 0; slot < weapon_slots; ++slot) {
                    const WeaponDef* w = weapon_in_slot(*lo, slot);
                    if (w == nullptr || w->projectile == Projectile::melee) continue;
                    check(v.name + "/" + w->name, w->name, *w, expected_rate(*w, w->shot_delay));
                }
            }
        }
    } else {
        std::printf("fire rates: no exported vehicles (tools/assets/rebuild_imported_assets.py)\n");
        CHECK(false);
    }
    std::printf("fire rates (ShotDelay: Battlefront II's shots a second / ours):\n");
    for (const auto& [name, numbers] : seen) {
        const auto& [delay, expected, rate] = numbers;
        std::printf("  %-34s %5.3f s: %6.3f / %6.3f\n", name.c_str(), delay, expected, rate);
    }
    std::printf("fire rates: %d guns (%d with an item's RateMult, %d a delay under a tick), %d off by over 1%%, worst %.2f%% (%s)\n",
                checked, rate_mults, sub_tick, off, worst * 100, worst_name.c_str());
    CHECK(checked > 200 && rate_mults > 0 && off == 0);
}

// Every gun on heat in the catalog, at every grade and Mk, and with the
// most a player can cool it (two Heat Sink or Power Cell modules, Cryo
// ammo, every lasting perk of its profession, a Master Slicer's slice):
// it still overheats firing non-stop, after at most max_heat_shots_gain
// (1.5) times its stock shots, and fires no faster over a minute than
// the stock gun by more than its fire-rate changes allow (bug report 213).
void test_heat_progression() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) {
        std::printf("heat progression: run from the repo root\n");
        CHECK(false);
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini", "game/imported_assets/items");
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    SpecialistBook specialists;
    specialists.load("game/professions/specialists.ini");
    std::vector<ProfessionProgress> progress;
    for (const ProfessionDef& p : book.all()) {
        if (p.category != ProfessionCategory::weapon) continue;
        ProfessionProgress mine{p.id, book.xp_for_level(100)};
        for (const ProfessionPerkDef& perk : p.perks) {
            if (!perk.trigger) mine.perks.push_back(perk.id);  // (both choices: more than anyone has)
        }
        progress.push_back(std::move(mine));
    }
    // An item at a grade and Mk with modules, ammo, a Master Slicer's slice
    // and (perks) every lasting perk of its profession; nullopt if it can't.
    const auto build = [&](const ItemDef& def, ItemGrade grade, int mark, const std::string& mods, const std::string& ammo,
                           const std::string& slice, bool perks) -> std::optional<WeaponDef> {
        const bool primary = def.slot == "primary";
        std::vector<ItemInstance> inv{{1, 1, def.id, grade, "", mods.empty() ? "{}" : "{\"mods\":\"" + mods + "\"}", 1, mark}};
        CharacterLoadout cl;
        (primary ? cl.primary_id : cl.sidearm_id) = 1;
        if (!ammo.empty()) {
            inv.push_back({2, 1, ammo, ItemGrade::standard, "", "{}", 500, 0});
            cl.gear_ids["ammo_standard"] = 2;
        }
        Loadout lo = catalog.build_loadout(cl, inv, def.species.empty() ? Species::human : def.species.front());
        if (perks) apply_profession_perks(lo, book, progress);
        if (!lo.weapons[primary ? primary_slot : sidearm_slot]) return std::nullopt;
        WeaponDef w = *lo.weapons[primary ? primary_slot : sidearm_slot];
        if (!slice.empty()) apply_slice(w, scaled_slice(*specialists.slice(slice), 1.5));
        return w;
    };
    // The owner's table: a few guns, Mk I and Mk X, plain to most cooled.
    std::printf("heat table (shots from cold / shots a second over a minute):\n");
    for (const char* id : {"wp_bf2_cis_commando_pistol", "wp_bf2_hero_han_pistol", "wp_pistol_scatter",
                           "wp_pistol_dl44", "wp_bf2_imp_pistol", "wp_pistol_cdef", "wp_rifle_beam"}) {
        const ItemDef* def = catalog.find(id);
        if (def == nullptr) continue;
        std::printf("  %-24s", id);
        for (const int mark : {1, 10}) {
            for (const auto& [grade, mods, ammo, slice, perks] :
                 {std::tuple{ItemGrade::standard, "", "", "", false}, std::tuple{ItemGrade::exceptional, "", "", "", false},
                  std::tuple{ItemGrade::exceptional, "mod_heat_sink", "", "", false},
                  std::tuple{ItemGrade::exceptional, "mod_heat_sink,mod_heat_sink", "ammo_cryo_standard", "", false},
                  std::tuple{ItemGrade::exceptional, "mod_heat_sink,mod_heat_sink", "ammo_cryo_standard", "slice_long_coil", true}}) {
                const auto w = build(*def, grade, mark, mods, ammo, slice, perks);
                const HeatRun r = w ? run_heat(*w) : HeatRun{};
                std::printf(" | %3d %4.2f", r.cold, r.sustained);
            }
            if (mark == 1) std::printf("  ||");
        }
        std::printf("\n");
    }
    std::printf("  (each Mk: Standard; Exceptional; +1 Heat Sink; +2 Heat Sinks, Cryo ammo; all that, every perk, Long Coil)\n");
    const std::array<std::string, 4> module_sets{"", "mod_heat_sink,mod_heat_sink", "mod_power_cell,mod_power_cell",
                                                 "mod_heat_sink,mod_power_cell"};
    const std::array<std::string, 2> ammos{"", "ammo_cryo_standard"};
    const std::array<std::string, 4> slices{"", "slice_overclock", "slice_long_coil", "slice_quick_mag"};
    const std::array<ItemGrade, 3> grades{ItemGrade::flawed, ItemGrade::standard, ItemGrade::exceptional};
    struct Worst {
        int guns = 0;
        double cold_gain = 0, sustained_gain = 0;
        std::string cold_gun, sustained_gun;
    };
    std::map<std::string, Worst> by_archetype;
    int checked = 0, endless = 0, over_cap = 0, too_fast = 0, mk_moves = 0;
    std::printf("heat progression (shots from cold / shots a second over a minute): stock -> most cooled\n");
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::weapon || is_melee_archetype(def.archetype) ||
            (def.slot != "primary" && def.slot != "sidearm")) {
            continue;
        }
        ItemDef plain = def;  // stock: its own fire rate, no heat or clip changes
        plain.heat_mult = 1;
        plain.clip_mult = 1;
        const WeaponDef stock_w = catalog.resolve_weapon(plain);
        if (stock_w.heat_per_shot <= 0 || stock_w.rounds_per_clip > 0) continue;  // (a clip: it reloads)
        const HeatRun stock = run_heat(stock_w);
        if (stock.cold == 0) continue;  // (never overheats firing non-stop even in Battlefront: the fusion cutter's kind)
        // Mk moves damage, never heat.
        const WeaponDef mk0 = catalog.resolve_weapon(def);
        for (int mk = 1; mk <= max_mark; ++mk) {
            const WeaponDef m = catalog.resolve_weapon(def, ItemGrade::standard, mk);
            if (m.heat_per_shot != mk0.heat_per_shot || m.heat_recover_rate != mk0.heat_recover_rate ||
                m.heat_threshold != mk0.heat_threshold || m.shot_delay != mk0.shot_delay) {
                ++mk_moves;
            }
        }
        HeatRun worst_cold = stock, worst_rate = stock;
        double rate_allow = 1;
        for (const ItemGrade grade : grades) {
            for (const std::string& mods : module_sets) {
                for (const std::string& ammo : ammos) {
                    for (const std::string& slice : slices) {
                        const std::optional<WeaponDef> w = build(def, grade, 1, mods, ammo, slice, true);
                        if (!w) continue;
                        // (its fire rate against the stock gun's, as the simulation fires them)
                        const double rate = full_rate_shot_time(stock_w) / full_rate_shot_time(*w);
                        const HeatRun r = run_heat(*w);
                        ++checked;
                        if (r.cold == 0) {
                            ++endless;
                            std::printf("  ENDLESS: %s %s mods [%s] ammo [%s] slice [%s]\n", def.id.c_str(),
                                        std::string(item_grade_name(grade)).c_str(), mods.c_str(), ammo.c_str(), slice.c_str());
                        }
                        if (r.cold == 0 || r.cold > worst_cold.cold) worst_cold = r.cold == 0 ? HeatRun{1 << 20, r.sustained} : r;
                        if (r.sustained / std::max(1.0, rate) > worst_rate.sustained / std::max(1.0, rate_allow)) {
                            worst_rate = r;
                            rate_allow = rate;
                        }
                    }
                }
            }
        }
        const double cold_gain = double(worst_cold.cold) / stock.cold;
        // Faster fire (a slice's) may raise it as much as it does the stock
        // gun's; past that, no more than the heat cap's gain (more shots a
        // cycle, the same lockout: towards 1.5x for a gun locked out long).
        const double sustained_gain = worst_rate.sustained / stock.sustained / std::max(1.0, rate_allow);
        const bool over = worst_cold.cold > std::ceil(stock.cold * max_heat_shots_gain) + 1;
        const bool fast = sustained_gain > max_heat_shots_gain + 0.02;
        over_cap += over;
        too_fast += fast;
        std::printf("  %-34s %-14s %3d / %5.2f  ->  %3d / %5.2f%s\n", def.id.c_str(), weapon_archetype_info(def.archetype).id.data(),
                    stock.cold, stock.sustained, worst_cold.cold, worst_rate.sustained, over || fast ? "  <-- over" : "");
        Worst& w = by_archetype[std::string(weapon_archetype_info(def.archetype).id)];
        ++w.guns;
        if (cold_gain > w.cold_gain) w.cold_gain = cold_gain, w.cold_gun = def.id;
        if (sustained_gain > w.sustained_gain) w.sustained_gain = sustained_gain, w.sustained_gun = def.id;
    }
    for (const auto& [archetype, w] : by_archetype) {
        std::printf("  %-14s %3d guns: most shots from cold x%.2f (%s), most sustained x%.2f (%s)\n", archetype.c_str(), w.guns,
                    w.cold_gain, w.cold_gun.c_str(), w.sustained_gain, w.sustained_gun.c_str());
    }
    std::printf("heat progression: %d builds, %d endless, %d over the shots cap, %d too fast sustained, %d Mk heat changes\n",
                checked, endless, over_cap, too_fast, mk_moves);
    CHECK(checked > 1000 && by_archetype.contains("beam") && by_archetype.contains("pistol") &&
          by_archetype.contains("rifle_auto"));
    CHECK(endless == 0 && over_cap == 0 && too_fast == 0 && mk_moves == 0);
}

// A quicker reload on a gun on heat: Battlefront II's reload for a gun on
// heat is its overheat, so the Quick-Release Power Cell slice (Reload 0.8,
// a Master Slicer's 0.7), a Power Cell module (ReloadMult 1.15) and Last
// Stand's moment (reload x0.8) change how fast it cools. It fires as many
// shots from cold, clears an overheat in that much of the time, and keeps
// up more over a minute, within the heat caps (Last Stand on top while it
// lasts). A Power Cell's clip (x1.3) gives any gun on heat 30% more shots
// from cold (a pistol's 9 to 12), within the shots cap.
void test_heat_recovery() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) {
        std::printf("heat recovery: run from the repo root\n");
        CHECK(false);
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini", "game/imported_assets/items");
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    SpecialistBook specialists;
    specialists.load("game/professions/specialists.ini");
    const SliceDef* quick = specialists.slice("slice_quick_mag");
    std::optional<TriggeredPerk> last_stand;
    for (const ProfessionDef& p : book.all()) {
        for (const ProfessionPerkDef& perk : p.perks) {
            if (perk.id == "heavy_last_stand" && perk.trigger) {
                last_stand = *perk.trigger;
                last_stand->weapons = perk.perk.weapons;
            }
        }
    }
    CHECK(quick != nullptr && quick->reload < 1 && last_stand && !last_stand->weapons.empty());
    if (quick == nullptr || !last_stand) return;
    // Standard, Mk I, with modules.
    const auto build = [&](const char* id, const std::string& mods) -> std::optional<WeaponDef> {
        const ItemDef* def = catalog.find(id);
        if (def == nullptr) return std::nullopt;
        ItemInstance inst{1, 1, id, ItemGrade::standard, "", mods.empty() ? "{}" : "{\"mods\":\"" + mods + "\"}", 1, 1};
        return catalog.resolve_weapon(catalog.tuned(*def, inst), ItemGrade::standard, 1);
    };
    std::printf("heat recovery (shots from cold, s to clear an overheat, shots a second over a minute):\n");
    std::printf("  %-24s %-18s | %-18s | %-18s | %-18s | %s\n", "", "plain", "Quick-Release", "Master Slicer's", "Last Stand",
                "Power Cell");
    int guns = 0;
    for (const char* id : {"wp_bf2_cis_commando_pistol", "wp_bf2_hero_han_pistol", "wp_pistol_scatter",
                           "wp_pistol_dl44", "wp_bf2_imp_pistol", "wp_pistol_cdef", "wp_rifle_beam"}) {
        const std::optional<WeaponDef> plain = build(id, "");
        if (!plain || plain->heat_per_shot <= 0 || plain->rounds_per_clip > 0) continue;
        const HeatRun p = run_heat(*plain);
        if (p.cold == 0) continue;
        ++guns;
        const double recovery = heat_recovery_time(*plain);
        std::printf("  %-24s %3d %4.2fs %5.2f/s", id, p.cold, recovery, p.sustained);
        // The slice, at its own strength and a Master Slicer's.
        for (const double power : {1.0, 1.5}) {
            WeaponDef q = *plain;
            apply_slice(q, scaled_slice(*quick, power));
            const double mult = 1.0 + (quick->reload - 1.0) * power;
            const HeatRun r = run_heat(q);
            const double ratio = heat_recovery_time(q) / recovery;
            // (At its heat_rate_cap it cools only as much faster as that leaves room for.)
            const bool capped = ratio > mult + 0.005;
            std::printf(" | %3d %4.2fs %5.2f/s%s", r.cold, heat_recovery_time(q), r.sustained, capped ? "*" : " ");
            CHECK(ratio > mult - 0.005 && ratio < 1);           // an overheat clears in that much of the time...
            CHECK(!capped || q.heat_recover_rate / q.heat_per_shot > q.heat_rate_cap * 0.98);  // ...or the cap's
            CHECK(r.cold == p.cold);                            // as many shots from cold
            CHECK(r.lockout < p.lockout && r.lockout <= int(std::ceil(p.lockout * ratio)) + 1);
            CHECK(r.sustained > p.sustained);                   // it keeps up more...
            CHECK(r.sustained <= p.sustained * max_heat_shots_gain + 0.02);  // ...within the cap
        }
        // Last Stand: an overheat clears in 0.8 of the time while it lasts.
        {
            const HeatRun r = run_heat(*plain, {*last_stand});
            std::printf(" | %3d %4.2fs %5.2f/s ", r.cold, recovery * 0.8, r.sustained);
            CHECK(r.cold == p.cold && r.sustained > p.sustained);
            CHECK(r.lockout < p.lockout && r.lockout <= int(std::ceil(p.lockout * 0.8)) + 1);
        }
        // A Power Cell: 30% more shots from cold (within the cap), and its
        // slower reload: an overheat takes 15% longer to clear.
        if (const std::optional<WeaponDef> cell = build(id, "mod_power_cell")) {
            const HeatRun r = run_heat(*cell);
            const int more = std::min(int(std::lround(p.cold * 1.3)), int(std::floor(plain->heat_shots_cap)));
            std::printf(" | %3d %4.2fs %5.2f/s", r.cold, heat_recovery_time(*cell), r.sustained);
            CHECK(std::abs(heat_recovery_time(*cell) / recovery - 1.15) < 0.005);
            CHECK(r.cold >= std::max(p.cold, more - 1) && r.cold <= std::max(p.cold, more) + 1);
        }
        std::printf("\n");
    }
    CHECK(guns >= 6);

    // A quicker reload never lifts a gun past either cap, nor costs it shots
    // from cold: a native pistol cut to its shots cap, then the strongest
    // reload there is (it cools only as much faster as the rate cap allows),
    // then cut again (held at the cap).
    {
        WeaponDef pistol;
        pistol.rounds_per_clip = 0;
        pistol.shot_delay = 0.2;
        pistol.heat_recover_rate = 0.3;
        pistol.heat_threshold = 0.25;
        pistol.heat_per_shot = heat_for_shots(pistol, 9);
        const HeatRun stock = run_heat(pistol);
        pistol.heat_shots_cap = heat_shots_exact(pistol) * max_heat_shots_gain;
        pistol.heat_rate_cap = max_heat_shots_gain * pistol.heat_recover_rate / pistol.heat_per_shot;
        pistol.heat_per_shot = scaled_heat_per_shot(pistol, 0.1, true);  // (cut to its shots cap)
        const HeatRun cut = run_heat(pistol);
        apply_heat_recovery(pistol, 0.25);
        const HeatRun quicker = run_heat(pistol);
        pistol.heat_per_shot = scaled_heat_per_shot(pistol, 0.1, true);
        const HeatRun again = run_heat(pistol);
        std::printf("heat recovery: a pistol at both caps: %d / %.2f, cut %d / %.2f, quicker %d / %.2f, cut again %d / %.2f\n",
                    stock.cold, stock.sustained, cut.cold, cut.sustained, quicker.cold, quicker.sustained, again.cold,
                    again.sustained);
        CHECK(quicker.cold == cut.cold && quicker.sustained > cut.sustained && quicker.lockout < cut.lockout);
        for (const HeatRun& r : {cut, quicker, again}) {
            CHECK(r.cold > 0 && r.cold <= int(std::ceil(stock.cold * max_heat_shots_gain)));
            CHECK(r.sustained <= stock.sustained * max_heat_shots_gain + 0.02);
        }
        CHECK(pistol.heat_recover_rate / pistol.heat_per_shot <= pistol.heat_rate_cap * 1.0001);
    }
}

int main() {
    CHECK(stats_for(Loadout{}, Species::human).max_health == player_hp);
    test_fire_rates();
    test_heat_progression();
    test_heat_recovery();
    test_server_overheat_lockout();
    test_overheat_lockout();
    test_open_world_npc_ranged_damage();
    test_bot_melee_tactics();
    test_bot_blade_or_gun();
    test_saber_deflects_bolts();
    test_npc_sabers_seen();
    test_placed_mines_and_traps();
    test_beam_and_flamer();
    test_hit_damage_and_shield_factor();
    test_hit_effects();
    test_loadout_files();
    test_rifle();
    test_reloads();
    test_catalog_clips();
    test_heat();
    test_switch_and_spread();
    test_shotgun();
    test_cylinder();
    test_kill_and_respawn();
    test_lag_compensation();
    test_wall_blocks();
    test_headshot_and_falloff();
    test_body_sizes();
    test_body_walls();
    test_droideka_ball();
    test_walls_and_push();
    test_explosives_file();
    test_grenades_and_ammo();
    test_wrist_rocket();
    test_ammo_saving();
    test_explosion_falloff();
    test_grenade_and_rocket_kills();
    test_rocket_splash();
    test_lethal_blast_throws_body();
    test_armor_in_combat();
    test_deflector_shield();
    test_melee_combat();
    test_melee_combo_swings();
    test_combo_double_edges();
    test_stowed();
    test_tactical_with_melee_out();
    test_scanner_holds_fire();
    test_unified_ammo();
    test_battle_ammo_carried();
    test_medpacks();
    test_jump_pack();
    test_jetpacks();
    test_bursts_and_charge();
    test_tactical_toggles();
    test_bf2_weapons_on_server();
    return swbfo::test::finish("combat_test");
}
