#include "swbfo/core/items.h"
#include "swbfo/core/sabacc.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/ini.h"
#include "swbfo/core/profession.h"

namespace swbfo::core {

std::string city_mission_terminal_kind(std::string_view terminal) {
    if (terminal == "mission") return "general";
    for (const char* kind : {"artisan", "bounty", "entertainer", "scout"}) {
        if (terminal == std::string("mission_") + kind) return kind;
    }
    return {};
}

namespace {

const std::array<WeaponArchetypeInfo, 19> archetype_table{{
    {WeaponArchetype::rifle_auto, "rifle_auto", "imp_weap_inf_rifle", "rifle", "primary"},
    {WeaponArchetype::carbine_burst, "carbine_burst", "all_weap_inf_rifle", "rifle", "primary"},
    {WeaponArchetype::sniper, "sniper", "imp_weap_inf_sniper_rifle", "rifle", "primary"},
    {WeaponArchetype::scatter, "scatter", "imp_weap_inf_shotgun", "rifle", "primary"},
    {WeaponArchetype::pistol, "pistol", "imp_weap_inf_pistol", "pistol", "sidearm"},
    {WeaponArchetype::heavy_launcher, "heavy_launcher", "imp_weap_inf_rocket_launcher", "bazooka", "primary"},
    {WeaponArchetype::grenade, "grenade", "imp_weap_inf_thermaldetonator", "grenade", "secondary"},
    {WeaponArchetype::melee, "melee", "", "melee", "sidearm"},
    // Beams: Battlefront II's chaingun, the closest thing it has to a stream.
    {WeaponArchetype::beam, "beam", "rep_weap_inf_chaingun", "rifle", "primary"},
    {WeaponArchetype::beam_cannon, "beam_cannon", "rep_weap_inf_chaingun", "rifle", "primary"},
    {WeaponArchetype::flamer, "flamer", "all_weap_inf_incinerator", "rifle", "primary"},
    {WeaponArchetype::scatter_pistol, "scatter_pistol", "", "pistol", "sidearm"},
    {WeaponArchetype::melee_2h, "melee_2h", "", "melee_2h", "primary"},
    // Tactical: Battlefront II's landmine (com_weap_inf_landmine) has no
    // exported definition, and our numbers are our own (see below).
    {WeaponArchetype::placed, "placed", "", "grenade", "secondary"},
    {WeaponArchetype::utility, "utility", "", "grenade", "secondary"},
    {WeaponArchetype::medpack, "medpack", "", "grenade", "secondary"},
    {WeaponArchetype::jump_pack, "jump_pack", "", "grenade", "secondary"},
    {WeaponArchetype::gadget, "gadget", "", "grenade", "secondary"},
    {WeaponArchetype::lightsaber, "lightsaber", "", "melee", "primary"},
}};

} // namespace

WeaponDef default_archetype_weapon(WeaponArchetype a) {
    WeaponDef w;
    switch (a) {
    // The Battlefront II weapons the archetypes name (archetype_table), their
    // numbers as bf2tool export-weapon writes them (items_test checks they
    // match the import): Battlefront is the center of balance.
    case WeaponArchetype::rifle_auto:
        w.name = "imp_weap_inf_rifle";
        w.ammo = 4;
        w.zoom_min = 2.5;
        w.zoom_max = 2.5;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        w.damage_transition_delay = 0.4;
        w.damage_transition_period = 0.2;
        w.damage_final = 40;
        w.fuse = 0.8;
        w.ordnance_sound = "com_weap_inf_ord_hum_sm";
        break;
    case WeaponArchetype::carbine_burst:
        w.name = "all_weap_inf_rifle";
        w.ammo = 4;
        w.shot_delay = 0.2;
        w.zoom_min = 2.5;
        w.zoom_max = 2.5;
        w.damage = 75;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        w.damage_transition_delay = 0.2;
        w.damage_transition_period = 0.1;
        w.damage_final = 50;
        w.fuse = 0.8;
        w.fire_sound = "all_weap_inf_rifle_fire";
        w.ordnance_sound = "com_weap_inf_ord_hum_sm";
        break;
    case WeaponArchetype::sniper:
        w.name = "imp_weap_inf_sniper_rifle";
        w.ammo = 7;
        w.shot_delay = 0.8;
        w.rounds_per_clip = 8;
        w.reload_time = 2;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 1.1;
        w.spread_recover_rate = 4.8;
        w.spread_limit = 6;
        w.zoom_min = 2;
        w.zoom_max = 8;
        w.zoom_first_person = true;
        w.damage = 300;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        w.bolt_speed = 2000;
        w.bolt_life = 0.15;
        w.fuse = 0.15;
        w.fire_sound = "imp_weap_inf_sniper_rifle_fire";
        w.ordnance_sound = "com_weap_inf_ord_hum_sm";
        break;
    case WeaponArchetype::scatter:
        w.name = "imp_weap_inf_shotgun";
        w.ammo = 8;
        w.shot_delay = 1;
        w.rounds_per_clip = 40;
        w.reload_time = 1.75;
        w.yaw_spread = 4.5;
        w.pitch_spread = 3;
        w.spread_per_shot = 1.1;
        w.spread_recover_rate = 4.8;
        w.spread_limit = 6;
        w.shots_per_salvo = 8;
        w.zoom_min = 2;
        w.zoom_max = 2;
        w.damage = 65;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        shield_trade(w, 0.25);  // (Battlefront's ShieldScale)
        w.bolt_speed = 2000;
        w.bolt_life = 0.1;
        w.damage_transition_period = 0.1;
        w.damage_final = 15;
        w.fuse = 0.1;
        w.fire_sound = "imp_weap_inf_shotgun_fire";
        w.ordnance_sound = "com_weap_inf_ord_hum_sm";
        break;
    case WeaponArchetype::pistol:
        w.name = "imp_weap_inf_pistol";
        w.shot_delay = 0.2;
        w.rounds_per_clip = 0;
        w.reload_time = 2;
        w.heat_per_shot = 0.175;
        w.heat_recover_rate = 0.3;
        w.heat_threshold = 0.25;
        w.yaw_spread = 0.4;
        w.pitch_spread = 0.4;
        w.spread_per_shot = 1.1;
        w.spread_recover_rate = 4.8;
        w.spread_limit = 6;
        w.zoom_min = 2.5;
        w.zoom_max = 2.5;
        w.damage = 45;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        w.bolt_speed = 200;
        w.damage_transition_delay = 0.4;
        w.damage_transition_period = 0.2;
        w.damage_final = 40;
        w.fuse = 0.8;
        w.fire_sound = "imp_weap_inf_pistol_fire";
        w.fire_empty_sound = "com_weap_inf_weapon_empty";
        w.overheat_sound = "com_weap_energy_depleted";
        w.overheat_stop_sound = "com_weap_energy_refilled";
        w.weapon_change_sound = "com_weap_inf_equip_sm";
        w.ordnance_sound = "com_weap_inf_ord_hum_sm";
        break;
    case WeaponArchetype::heavy_launcher:
        w.name = "imp_weap_inf_rocket_launcher";
        w.ai_people = false;  // (its AITargetPerson)
        w.projectile = Projectile::missile;
        w.damage_type = DamageType::explosive;
        w.ammo = 4;
        w.shot_delay = 0;
        w.rounds_per_clip = 1;
        w.reload_time = 4;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 1.1;
        w.spread_recover_rate = 4.8;
        w.spread_limit = 6;
        w.zoom_min = 2;
        w.zoom_max = 2;
        w.damage = 500;
        w.explosion_vehicle_factor = 0;
        w.explosion_building_factor = 0.25;  // (its explosion's BuildingScale)
        w.bolt_speed = 100;
        w.bolt_gravity = 0;
        w.bolt_life = 10;
        w.damage_transition_period = 0.5;
        w.damage_final = 1500;
        w.bolt_acceleration = 80;
        w.fuse = 10;
        w.lock_on_range = 250;
        w.turn_rate = 2;
        w.explosion_damage = 400;
        w.explosion_inner = 1;
        w.explosion_outer = 3;
        w.explosion_push = 10;
        w.push_inner = 4;
        w.push_outer = 4;
        w.trail_effect = "com_sfx_weap_rockettrail_green";
        w.explosion_effect = "com_sfx_weap_flame_exp_md";
        w.fire_sound = "imp_weap_inf_rocket_launcher_fire";
        w.reload_sound = "com_weap_inf_reload_lg";
        w.weapon_change_sound = "com_weap_inf_equip_lg";
        w.ordnance_sound = "com_weap_inf_ord_hum_rocket";
        w.explosion_sound = "com_weap_rocket_small_exp";
        break;
    case WeaponArchetype::grenade:
        w.name = "imp_weap_inf_thermaldetonator";
        w.projectile = Projectile::grenade;
        w.damage_type = DamageType::explosive;
        w.ammo = 4;
        w.shot_delay = 1.3;
        w.rounds_per_clip = 1;
        w.reload_time = 0;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 0;
        w.spread_limit = 0;
        w.bolt_speed = 25;
        w.bolt_gravity = 1.25;
        w.bolt_life = 0.6;
        w.rebound = 0.2;
        w.friction = 2;
        w.explode_on_impact = false;
        w.fuse = 0.6;
        w.timer_on_contact = true;
        w.explosion_damage = 450;
        w.explosion_inner = 4.5;
        w.explosion_outer = 6.5;
        w.explosion_push = 10;
        w.push_inner = 6.5;
        w.push_outer = 6.5;
        w.shot_elevate = 0.21;
        w.trail_effect = "com_sfx_weap_grenade_red";
        w.impact_effect = "com_sfx_explosion_lg";
        w.explosion_effect = "com_sfx_explosion_lg";
        w.muzzle_flash = "";
        w.fire_sound = "com_weap_throw";
        w.reload_sound = "com_weap_inf_equip_sm";
        w.weapon_change_sound = "com_weap_inf_equip_sm";
        w.bounce_sound = "com_weap_inf_grenade_bounce";
        w.explosion_sound = "com_weap_thermaldetonator_exp";
        break;
    case WeaponArchetype::beam:
    case WeaponArchetype::beam_cannon:
        // Battlefront II's chaingun, the closest thing it has to a stream.
        w.name = "rep_weap_inf_chaingun";
        w.shot_delay = 0.05;
        w.rounds_per_clip = 0;
        w.reload_time = 0;
        w.heat_per_shot = 0.02;
        w.heat_recover_rate = 0.25;
        w.heat_threshold = 0.2;
        w.yaw_spread = 0.25;
        w.pitch_spread = 0.25;
        w.spread_per_shot = 0.125;
        w.spread_recover_rate = 1;
        w.spread_limit = 2.5;
        w.zoom_min = 2.5;
        w.zoom_max = 2.5;
        w.damage = 25;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        shield_trade(w, 0.25);  // (Battlefront's ShieldScale)
        w.bolt_speed = 20000;
        w.bolt_gravity = 0.1;
        w.bolt_life = 0.05;
        w.fuse = 0.05;
        w.reload_sound = "com_weap_inf_reload_lg";
        w.weapon_change_sound = "com_weap_inf_equip_lg";
        w.ordnance_sound = "com_weap_inf_ord_hum_sm";
        break;
    case WeaponArchetype::flamer:
        // Battlefront II's incinerator: a pull sends 15 bursts of flame, 0.1 s
        // apart, through a 10 m cone, each burning up to ten in it for 30.
        w.name = "all_weap_inf_incinerator";
        w.projectile = Projectile::cone;
        w.damage_type = DamageType::explosive;
        w.ammo = 10;
        w.shot_delay = 0.1;
        w.rounds_per_clip = 15;
        w.reload_time = 3;
        w.heat_recover_rate = 0.2;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 0;
        w.spread_limit = 0;
        w.salvo_count = 15;
        w.salvo_delay = 0.1;
        w.zoom_min = 2.5;
        w.zoom_max = 2.5;
        w.damage = 30;
        w.vehicle_factor = 0.1;
        w.building_factor = 0.1;  // (Battlefront's BuildingScale)
        w.fuse = 0.8;
        w.cone_length = 10;
        w.cone_angle = 45;
        w.max_targets = 10;
        w.cone_max_damage = 30;
        w.muzzle_flash = "med_muzzle_flash";
        w.fire_sound = "all_weap_inf_incinerator_fire";
        break;
    case WeaponArchetype::scatter_pistol:
        // Battlefront II has none: the shotgun's spread on the pistol's heat,
        // about a pistol's damage a second up close; its pellets spread wide
        // and die out at 24 m.
        w.name = "swg_scatter_pistol";
        w.shot_delay = 0.6;
        w.rounds_per_clip = 0;
        w.heat_per_shot = 0.3;
        w.heat_recover_rate = 0.45;
        w.heat_threshold = 0.35;
        w.shots_per_salvo = 5;
        w.damage = 28;
        w.bolt_speed = 240;
        w.bolt_life = 0.1;
        w.yaw_spread = 5;
        w.pitch_spread = 5;
        break;
    case WeaponArchetype::placed:
        // Battlefront II's landmine (com_weap_inf_landmine, its explosion
        // com_weap_inf_landmine_exp): it lies 60 s, with 200 health, and goes
        // off when an enemy comes within 1 m (TriggerRadius): 8000, full
        // within 4.5 m and nothing past 6.5, half again on vehicles. Three
        // carried (the heavy trooper's WeaponAmmo), 1.25 s apart (its
        // dispenser's ReloadTime). ASSUMPTION: it arms 1.5 s after it comes
        // to rest (the arming property isn't named in the game's files).
        w.name = "com_weap_inf_landmine";
        w.projectile = Projectile::grenade;
        w.damage_type = DamageType::explosive;
        w.shot_delay = 1.25;
        w.rounds_per_clip = 1;
        w.ammo = 3;
        w.reload_time = 0;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 0;
        w.explode_on_impact = false;
        w.fuse = 60;
        w.trigger_radius = 1.0;
        w.arm_time = 1.5;
        w.rebound = 0;
        w.friction = 1.0;
        w.bolt_speed = 6;
        w.bolt_gravity = 1.0;
        w.bolt_life = 60;
        w.damage = 40;  // a trap's bolt
        w.explosion_damage = 8000;
        w.explosion_inner = 4.5;
        w.explosion_outer = 6.5;
        w.explosion_push = 10.0;
        w.push_inner = 4.5;
        w.push_outer = 4.5;
        w.explosion_vehicle_factor = 1.5;
        w.explosion_building_factor = 0.1;
        w.fire_sound = "com_weap_throw";
        w.muzzle_flash.clear();
        break;
    case WeaponArchetype::utility:
        // A shot from the tactical slot, a few carried: a slow, lobbed bolt
        // whose effect is the point (a tangle's snare, a flare's fire).
        w.name = "swg_utility";
        w.shot_delay = 0.8;
        w.rounds_per_clip = 1;
        w.ammo = 3;
        w.reload_time = 0;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 0;
        w.damage = 20;
        w.bolt_speed = 60;
        w.bolt_gravity = 0.3;
        w.bolt_life = 0.8;
        break;
    case WeaponArchetype::medpack:
        // No shot: a heal (its item's HealAmount, HealTime), two a life (`ammo`,
        // in hand and in reserve), a second to use.
        w.name = "swg_medpack";
        w.projectile = Projectile::heal;
        w.shot_delay = 1.0;
        w.rounds_per_clip = 1;
        w.ammo = 2;
        w.reload_time = 0;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 0;
        w.damage = 0;
        w.fire_sound = "com_weap_throw";
        w.muzzle_flash.clear();
        break;
    case WeaponArchetype::jump_pack:
        // No shot: a hop (its item's Jump), three a life, a second and a half apart.
        w.name = "swg_jump_pack";
        w.projectile = Projectile::jump;
        w.jump = 11;
        w.shot_delay = 1.5;
        w.rounds_per_clip = 1;
        w.ammo = 3;
        w.reload_time = 0;
        w.yaw_spread = 0;
        w.pitch_spread = 0;
        w.spread_per_shot = 0;
        w.damage = 0;
        w.fire_sound.clear();
        w.muzzle_flash.clear();
        break;
    case WeaponArchetype::melee:
    case WeaponArchetype::melee_2h:
        // One-handed: a sidearm. Two-handed is a primary, so it outweighs
        // it: slower swings that hit harder, about a fifth more damage a
        // second, with more reach, a wider arc and more stagger, and a
        // shorter lunge.
        w.name = a == WeaponArchetype::melee ? "swg_melee" : "swg_melee_2h";
        w.projectile = Projectile::melee;
        w.damage_type = DamageType::melee;
        w.anim_set = a == WeaponArchetype::melee ? "melee" : "melee_2h";
        w.rounds_per_clip = 0;
        w.fire_sound = "com_weap_throw";
        w.impact_effect = "com_sfx_ord_exp";
        w.muzzle_flash.clear();
        if (a == WeaponArchetype::melee) {
            w.shot_delay = 0.55;
            w.damage = 115;
            w.melee_range = 2.6;
            w.melee_arc = 70.0;
            w.melee_lunge = 5.0;
            w.melee_stagger = 0.35;
            w.shield_disrupt = 2.5;
        } else {
            w.shot_delay = 0.65;
            w.damage = 165;
            w.melee_range = 3.2;
            w.melee_arc = 90.0;
            w.melee_lunge = 4.5;
            w.melee_stagger = 0.5;
            w.shield_disrupt = 3.0;
        }
        break;
    case WeaponArchetype::gadget:
        w = gadget_weapon("dispenser");
        break;
    case WeaponArchetype::lightsaber:
        // A blade that cuts through what a vibroblade only bites: harder
        // than a one-handed sword, a longer reach and a wider sweep,
        // Battlefront's heroes' (OptimalRange 2, MaxRange 4). Its damage is
        // the user's rule (docs/JEDI.md, J7): at Mk X (Force 100) only a
        // little harder than Melee 100's best, the hardest two-hander at
        // Mk X with Swift Strikes (about 5% over it; every combo deals 1.867
        // times its weapon's damage a second); at Mk 0 (Force 1) about half.
        w = default_archetype_weapon(WeaponArchetype::melee);
        w.name = "swg_lightsaber";
        w.anim_set = "melee";
        w.damage = 200;
        w.melee_range = 2.8;
        w.melee_arc = 100.0;
        w.melee_stagger = 0.4;
        w.shield_disrupt = 3.0;
        w.fire_sound.clear();  // its combo's states sound its swings
        w.weapon_change_sound = "com_inf_saber_on";
        break;
    }
    return w;
}

WeaponDef unarmed_weapon() {
    // A knuckler's quick punches (its RateMult), but weaker, shorter and
    // harder on no shield: ~150 damage a second to a knuckler's ~210.
    WeaponDef w = default_archetype_weapon(WeaponArchetype::melee);
    w.name = unarmed_weapon_name;
    w.model = "none";
    w.archetype = weapon_archetype_info(WeaponArchetype::melee).id;
    w.shot_delay = 0.4;
    w.damage = 60;
    w.melee_range = 2.0;
    w.melee_lunge = 4.5;
    w.melee_stagger = 0.25;
    w.shield_disrupt = 1.0;
    return w;
}

namespace {

StatModifier parse_catalog_modifier(const std::string& text, const std::string& where) {
    std::istringstream fields(text);
    std::string name, op;
    double value = 0;
    if (!(fields >> name >> op >> value)) {
        throw std::runtime_error(where + ": Modifier must be '<stat> +|-|* <n>', got '" + text + "'");
    }
    const auto stat = stat_from_name(name);
    if (!stat) {
        throw std::runtime_error(where + ": unknown stat '" + name + "'");
    }
    StatModifier m{*stat};
    if (op == "+") m.add = value;
    else if (op == "-") m.add = -value;
    else if (op == "*") m.multiply = value;
    else throw std::runtime_error(where + ": bad operator '" + op + "'");
    return m;
}

} // namespace

const WeaponArchetypeInfo& weapon_archetype_info(WeaponArchetype a) {
    const size_t i = size_t(a);
    return archetype_table[i < archetype_table.size() ? i : 0];
}

WeaponDef gadget_weapon(std::string_view kind) {
    // Battlefront II's numbers (their ODFs), where ours can use them; a
    // tactical slot's, a press each (TriggerSingle), none of them aimed.
    WeaponDef w;
    w.name = "bf2_" + std::string(kind);
    w.rounds_per_clip = 1;
    w.ammo = 2;
    w.reload_time = 0;
    w.yaw_spread = w.pitch_spread = w.spread_per_shot = 0;
    w.damage = 0;
    w.trigger_single = true;
    w.ammo_class = AmmoClass::none;
    w.muzzle_flash.clear();
    w.fire_sound = "com_weap_throw";
    w.reload_sound.clear();
    // Tossed down a few meters, where it stops dead (Rebound 0, Friction 1).
    const auto tossed = [&] {
        w.projectile = Projectile::grenade;
        w.damage_type = DamageType::explosive;
        w.explode_on_impact = false;
        w.rebound = 0;
        w.friction = 1;
        w.bolt_speed = 8;
        w.bolt_gravity = 1;
        w.shot_elevate = 0.25;
    };
    if (kind == "detpack") {
        // com_weap_inf_detpack: lies 60 s (then fizzles), set off by the
        // next press; its blast 3000 at 0.5 m to nothing at 3.5 m, 0.4 of it
        // on soldiers (VehicleScale 1). Shot to 20 health, it's destroyed.
        tossed();
        w.remote_detonate = true;
        w.shot_delay = 1.0;
        w.fuse = w.bolt_life = 60;
        w.explosion_damage = 1200;
        w.explosion_vehicle_factor = 2.5;
        w.explosion_building_factor = 0.75 / 0.4;  // (BuildingScale 0.75)
        w.explosion_inner = 0.5;
        w.explosion_outer = 3.5;
        w.explosion_push = 12;
        w.push_inner = 2;
        w.push_outer = 3.5;
        w.deploy_health = 20;
    } else if (kind == "timebomb") {
        // com_weap_inf_timebomb: goes off 5 s after it's placed (its
        // ExplosionExpire), 5000 within 3 m to nothing at 6 m. ASSUMPTION:
        // ours does 1500 to soldiers (still enough for any), the full 5000
        // to vehicles. ReloadTime 3 between bombs.
        tossed();
        w.shot_delay = 3.0;
        w.fuse = w.bolt_life = 5;
        w.timer_on_contact = false;
        w.explosion_damage = 1500;
        w.explosion_vehicle_factor = 5000.0 / 1500.0;
        w.explosion_building_factor = 2500.0 / 1500.0;  // (BuildingScale 0.5)
        w.explosion_inner = 3;
        w.explosion_outer = 6;
        w.explosion_push = 16;
        w.push_inner = 4;
        w.push_outer = 6;
        w.ammo = 1;
    } else if (kind == "turret") {
        // com_bldg_inf_autoturret: a turret of 50 health firing salvos of
        // four 100-damage bolts (SalvoDelay 0.15 to 0.3), ShotDelay 1.7
        // apart, at enemies within 20 m (its LockOnRange). ASSUMPTION: it
        // stands 60 s, and its four shots a salvo are spread even.
        tossed();
        w.bolt_speed = 5;
        w.shot_delay = 1.0;
        w.fuse = w.bolt_life = 60;
        w.trigger_radius = 20;
        w.arm_time = 1.0;
        w.trap_shots = 999;
        w.trap_interval = 1.7 / 4;
        w.damage = 100;
        w.damage_type = DamageType::laser;
        w.deploy_health = 50;
        w.deploy_rise = 0.8;  // (com_weap_inf_dropturret's mesh: 0.81 to 1.32 m up)
        w.explosion_damage = 50;  // com_bldg_inf_autoturret_exp
        w.explosion_outer = 2;
        w.ammo = 1;
    } else if (kind == "drone") {
        // com_weap_inf_remotedroid: a probe droid of 100 health hovering 2 m
        // up, its blaster's bolts 60 each at up to 32 m (MaxRange), its
        // energy lasting about a minute (EnergyAutoRestore -1.7); the next
        // press sets off its self-destruct (an incinerator that kills what
        // it reaches, 4.5 m to 6.5 m). Ours flies where its user looks
        // instead of being driven. ASSUMPTION: 800 damage, a shot every 0.5 s.
        w.projectile = Projectile::grenade;
        w.damage_type = DamageType::explosive;
        w.drone = true;
        w.shot_delay = 1.4;
        w.fuse = w.bolt_life = 60;
        w.trigger_radius = 32;
        w.arm_time = 0.5;
        w.trap_shots = 999;
        w.trap_interval = 0.5;
        w.damage = 60;
        w.deploy_health = 100;
        w.explosion_damage = 800;
        w.explosion_vehicle_factor = 0;
        w.explosion_inner = 4.5;
        w.explosion_outer = 6.5;
        w.ammo = 1;
        w.fire_sound = "com_weap_inf_remotedroid_fire";
    } else if (kind == "dispenser") {
        // all_weap_inf_powerup_dispenser: drops a health-and-ammo pickup
        // (com_item_powerup_dual), ReloadTime 1. ASSUMPTION: three a life.
        w.projectile = Projectile::dispense;
        w.dispense = 3;  // PickupKind::dual
        w.shot_delay = 1.0;
        w.ammo = 3;
    } else if (kind == "repair") {
        // com_weap_inf_fusioncutter: held, it mends what's within 4 m
        // (LockOnRange) every 0.5 s, on heat (0.06 a use, cooling 0.16 a
        // second, firing again at 0.7). ASSUMPTION: 100 health a use (its
        // ODF's unnamed rates run 50 to 200).
        w.projectile = Projectile::repair;
        w.trigger_single = false;
        w.rounds_per_clip = 0;
        w.ammo = 0;
        w.shot_delay = 0.5;
        w.heat_per_shot = 0.06;
        w.heat_recover_rate = 0.16;
        w.heat_threshold = 0.7;
        w.cone_length = 4;
        w.heal = 100;
        w.fire_sound.clear();
    } else if (kind == "cloak") {
        // all_weap_inf_invisibility: a toggle ("Invisibility Field"),
        // broken by firing. ASSUMPTION: it drains 20 energy a second (some
        // 10 s on the move, 20 standing), and ends when that runs out.
        w.projectile = Projectile::cloak;
        w.rounds_per_clip = 0;
        w.ammo = 0;
        w.shot_delay = 0.5;
        w.cloak_drain = 20;
        w.fire_sound.clear();
    } else if (kind == "jetpack" || kind == "hero_jetpack" || kind == "dark_jumppack") {
        // Not a weapon in Battlefront II but its class's (step_jetpack):
        // rep_inf_default_jettrooper's JetType hover, JetJump 5, JetPush 8,
        // JetAcceleration 30, JetFuelRechargeRate 0.12, JetFuelCost 0.16,
        // JetFuelInitialCost 0.25 and 0.24 to light it (JetFuelMinBorn's
        // place); the Fetts' (cis_hero_jangofett, imp_hero_bobafett) the same
        // but JetJump 7 and JetFuelCost 0.15; imp_inf_default_dark_trooper's
        // no hover (a leap), JetJump 21, JetAcceleration 10, recharging 0.075
        // and 0.5 a leap (0.49 to light). Its sounds are the classes' own
        // (TurnOnSound, TurnOffSound, EngineSound).
        w.projectile = Projectile::jet;
        w.rounds_per_clip = 0;
        w.ammo = 0;
        w.trigger_single = false;
        w.shot_delay = 0;
        w.fire_sound = "rep_weap_jetpack_turnon";
        if (kind == "dark_jumppack") {
            w.jet_jump = 21;
            w.jet_acceleration = 10;
            w.jet_fuel_recharge = 0.075;
            w.jet_fuel_initial = 0.5;
            w.jet_fuel_min = 0.49;
        } else {
            const bool hero = kind == "hero_jetpack";
            w.jet_hover = true;
            w.jet_jump = hero ? 7 : 5;
            w.jet_push = 8;
            w.jet_acceleration = 30;
            w.jet_fuel_recharge = 0.12;
            w.jet_fuel_cost = hero ? 0.15 : 0.16;
            w.jet_fuel_initial = 0.25;
            w.jet_fuel_min = 0.24;
        }
    } else {
        w.name.clear();
    }
    return w;
}

std::optional<WeaponArchetype> weapon_archetype_from_name(std::string_view name) {
    for (const auto& info : archetype_table) {
        if (info.id == name) {
            return info.archetype;
        }
    }
    return std::nullopt;
}

AmmoClass default_ammo_class(WeaponArchetype archetype, Projectile projectile) {
    if (archetype == WeaponArchetype::heavy_launcher) {
        return AmmoClass::heavy;
    }
    if (projectile == Projectile::melee || projectile == Projectile::heal || projectile == Projectile::jump ||
        archetype == WeaponArchetype::grenade || archetype == WeaponArchetype::placed ||
        archetype == WeaponArchetype::utility || archetype == WeaponArchetype::gadget) {
        return AmmoClass::none;
    }
    return AmmoClass::standard;
}

void restore_ammo_classes(Loadout& loadout) {
    for (std::optional<WeaponDef>& w : loadout.weapons) {
        if (!w || w->ammo_class != AmmoClass::none) continue;
        if (const auto archetype = weapon_archetype_from_name(w->archetype)) {
            w->ammo_class = default_ammo_class(*archetype, w->projectile);
        }
    }
}

std::optional<ItemKind> item_kind_from_name(std::string_view name) {
    if (name == "weapon") return ItemKind::weapon;
    if (name == "armor") return ItemKind::armor;
    if (name == "deflector_shield") return ItemKind::deflector_shield;
    if (name == "clothing") return ItemKind::clothing;
    if (name == "junk") return ItemKind::junk;
    if (name == "supply") return ItemKind::supply;
    if (name == "quest") return ItemKind::quest;
    if (name == "vehicle") return ItemKind::vehicle;
    if (name == "enhancement") return ItemKind::enhancement;
    if (name == "ammo") return ItemKind::ammo;
    if (name == "bodysuit") return ItemKind::bodysuit;
    if (name == "sabacc_card") return ItemKind::sabacc_card;
    if (name == "jewelry") return ItemKind::jewelry;
    if (name == "instrument") return ItemKind::instrument;
    if (name == "deed") return ItemKind::deed;
    if (name == "decor") return ItemKind::decor;
    if (name == "ship_chassis") return ItemKind::ship_chassis;
    if (name == "ship_part") return ItemKind::ship_part;
    if (name == "sabacc_emblem") return ItemKind::sabacc_emblem;
    return std::nullopt;
}

std::string_view item_kind_name(ItemKind k) {
    switch (k) {
    case ItemKind::weapon: return "weapon";
    case ItemKind::armor: return "armor";
    case ItemKind::deflector_shield: return "deflector_shield";
    case ItemKind::clothing: return "clothing";
    case ItemKind::junk: return "junk";
    case ItemKind::supply: return "supply";
    case ItemKind::quest: return "quest";
    case ItemKind::vehicle: return "vehicle";
    case ItemKind::enhancement: return "enhancement";
    case ItemKind::ammo: return "ammo";
    case ItemKind::bodysuit: return "bodysuit";
    case ItemKind::sabacc_card: return "sabacc_card";
    case ItemKind::jewelry: return "jewelry";
    case ItemKind::instrument: return "instrument";
    case ItemKind::deed: return "deed";
    case ItemKind::decor: return "decor";
    case ItemKind::ship_chassis: return "ship_chassis";
    case ItemKind::ship_part: return "ship_part";
    case ItemKind::sabacc_emblem: return "sabacc_emblem";
    }
    return "weapon";
}

namespace {

std::string ascii_lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return out;
}

} // namespace

std::string normalize_faction(std::string_view faction) {
    const std::string f = ascii_lower(faction);
    if (f == "rebel" || f == "rebellion" || f == "alliance") return "rebellion";
    if (f == "imp" || f == "empire" || f == "imperial") return "empire";
    if (f == "rep" || f == "republic") return "republic";
    if (f == "cis" || f == "sep" || f == "separatist" || f == "separatists") return "separatists";
    if (f == "neutral" || f.empty()) return "neutral";
    return f;
}

std::string opposing_faction(std::string_view faction) {
    const std::string f = normalize_faction(faction);
    if (f == "rebellion") return "empire";
    if (f == "empire") return "rebellion";
    if (f == "republic") return "separatists";
    if (f == "separatists") return "republic";
    return {};
}

int64_t clamp_reputation(int64_t reputation) {
    return std::clamp<int64_t>(reputation, -42000, 42999);
}

std::string town_reputation_key(std::string_view town) {
    // (A guild faction's quartermaster's "town" is its key already.)
    if (town.starts_with("group:")) return std::string(town);
    return "town:" + std::string(town);
}

std::string group_reputation_key(std::string_view group) {
    return "group:" + std::string(group);
}

std::string token_vendor_key(std::string_view vendor) {
    return std::string(token_vendor_prefix) + std::string(vendor);
}

bool is_token_vendor(std::string_view town) { return town.starts_with(token_vendor_prefix); }

bool item_unsellable(const ItemDef& def) {
    return def.kind == ItemKind::sabacc_emblem || def.kind == ItemKind::ship_chassis || def.kind == ItemKind::bodysuit;
}

// A Shipwright's chassis (a neutral one: every neutral chassis is a
// Shipwright recipe's) trades: a Shipwright builds ships for other
// players (the owner, 2026-12-28: "yes make crafted shipwright chassis
// tradeable"). It still can't be sold to a vendor or salvaged.
bool item_no_trade(const ItemDef& def) {
    if (def.kind == ItemKind::quest || def.no_trade) return true;
    if (def.kind == ItemKind::ship_chassis && def.faction == "neutral") return false;
    return item_unsellable(def);
}

std::string group_rank_key(std::string_view group) {
    return "rank:" + std::string(group);
}

int64_t quest_town_reputation(int quest_level, bool mission) {
    // ASSUMPTION: a starting point, to tune in play. A town's quest chain
    // (four to six quests) earns most of Friendly (3000); its missions the rest.
    const int64_t level = std::clamp(quest_level, 1, 100);
    return mission ? 75 + 15 * level : 150 + 50 * level;
}

bool id_glob_match(std::string_view pattern, std::string_view text) {
    if (pattern.empty()) return text.empty();
    if (pattern.front() == '*') {
        for (size_t i = 0; i <= text.size(); ++i) {
            if (id_glob_match(pattern.substr(1), text.substr(i))) return true;
        }
        return false;
    }
    return !text.empty() && pattern.front() == text.front() && id_glob_match(pattern.substr(1), text.substr(1));
}

bool is_smith_gear(const ItemDef& def) {
    if (def.kind == ItemKind::armor || def.kind == ItemKind::deflector_shield) return true;
    return def.kind == ItemKind::weapon && def.archetype != WeaponArchetype::medpack &&
           def.archetype != WeaponArchetype::jump_pack;
}

bool gear_vendor_sells(const ItemDef& def) {
    // (Sabacc cards and emblems come from the quartermasters that offer them. Decor is an
    // Architect's to make and sell, or a drop: docs/HOUSING.md, and
    // docs/BLUEPRINT_SOURCES.md, one source per thing.)
    // (A chassis for Credits is a flight instructor's to sell: docs/SHIPS.md Part 7.)
    // (A quartermaster's ware is its quartermaster's alone: the owner, 2026-12-28.)
    return def.cost_credits > 0 && def.town.empty() && !def.blueprint_taught && def.kind != ItemKind::sabacc_card &&
           def.kind != ItemKind::sabacc_emblem && def.kind != ItemKind::ship_chassis &&
           def.kind != ItemKind::decor && !def.quartermaster_ware;
}

bool ship_dealer_sells(const ItemDef& def) {
    return def.kind == ItemKind::ship_chassis && def.cost_credits > 0 && def.cost_faction_points <= 0;
}

const ItemDef::Offer* find_offer(const ItemDef& def, std::string_view town) {
    if (town.empty()) return nullptr;
    for (const ItemDef::Offer& o : def.offers) {
        if (o.town == town) return &o;
    }
    return nullptr;
}

std::vector<std::string> blueprint_teaches(const ItemDef& def) {
    std::vector<std::string> out;
    std::stringstream parts(def.teaches);
    for (std::string id; std::getline(parts, id, ',');) {
        id.erase(0, id.find_first_not_of(" \t"));
        id.erase(id.find_last_not_of(" \t") + 1);
        if (!id.empty()) out.push_back(id);
    }
    return out;
}

int64_t city_offer_cost(RepTier rank) {
    switch (rank) {
    case RepTier::hated:
    case RepTier::unfriendly:
    case RepTier::neutral: return 800;
    case RepTier::friendly: return 1500;
    case RepTier::honored: return 4000;
    case RepTier::revered: return 9000;
    case RepTier::exalted: return 20000;
    }
    return 1500;
}

int64_t city_blueprint_cost(RepTier rank, bool armor_set) {
    // ASSUMPTION: a starting point, to tune in play. Five times what it was
    // until 2026-12-28, so a city's gear no longer undercuts a war faction's
    // tenfold (the owner: "go ahead with your recommendations").
    const int64_t cost = city_offer_cost(rank) * 5;
    return armor_set ? cost * 2 : cost;
}

int64_t quartermaster_gear_cost(const ItemDef& bp, int mark) {
    // ASSUMPTION: a starting point, to tune in play (a Neutral city weapon:
    // 1,000 Cr at Mk 0, 2,000 at Mk X; an Exalted one 25,000 to 50,000; a
    // war faction's Honored set piece about 9,500 at Mk 0).
    const bool fp = bp.faction != "neutral";
    const int64_t whole = fp ? bp.cost_faction_points : bp.cost_credits;
    const double one = double(whole) / (blueprint_teaches(bp).size() > 1 ? 2.0 : 1.0) / 4.0;
    const int64_t price = std::max<int64_t>(10, int64_t(std::llround(one * mark_scale(mark) / 10.0)) * 10);
    return fp ? price * credits_per_faction_point : price;
}

RepTier reputation_tier(int64_t reputation) {
    if (reputation < -3000) return RepTier::hated;
    if (reputation < 0) return RepTier::unfriendly;
    if (reputation < 3000) return RepTier::neutral;
    if (reputation < 9000) return RepTier::friendly;
    if (reputation < 21000) return RepTier::honored;
    if (reputation < 42000) return RepTier::revered;
    return RepTier::exalted;
}

std::string_view reputation_tier_name(RepTier tier) {
    switch (tier) {
    case RepTier::hated: return "Hated";
    case RepTier::unfriendly: return "Unfriendly";
    case RepTier::neutral: return "Neutral";
    case RepTier::friendly: return "Friendly";
    case RepTier::honored: return "Honored";
    case RepTier::revered: return "Revered";
    case RepTier::exalted: return "Exalted";
    }
    return "Neutral";
}

std::optional<RepTier> reputation_tier_from_name(std::string_view name) {
    const std::string low = ascii_lower(name);
    if (low == "hated") return RepTier::hated;
    if (low == "unfriendly") return RepTier::unfriendly;
    if (low == "neutral") return RepTier::neutral;
    if (low == "friendly") return RepTier::friendly;
    if (low == "honored") return RepTier::honored;
    if (low == "revered") return RepTier::revered;
    if (low == "exalted") return RepTier::exalted;
    return std::nullopt;
}

int64_t reputation_threshold(RepTier tier) {
    switch (tier) {
    case RepTier::hated: return -42000;
    case RepTier::unfriendly: return -3000;
    case RepTier::neutral: return 0;
    case RepTier::friendly: return 3000;
    case RepTier::honored: return 9000;
    case RepTier::revered: return 21000;
    case RepTier::exalted: return 42000;
    }
    return 0;
}

namespace {

// A BoltColor item's bolt, and with it the bolt's light and the muzzle flash
// and its light: bug report 142 (a blue Laser Carbine's flash was red, its
// archetype's). Flash tints follow Battlefront's pairing, e.g. the Republic
// rifle's FlashColor 100 100 255 and FlashLightColor 220 220 255 against its
// blue bolt, with the red rifle's 255 100 100 / 255 220 220.
void apply_bolt_color(WeaponDef& target, std::string_view color_name) {
    std::array<double, 3> flash{};
    std::array<double, 3> flash_light{};
    if (color_name == "blue") {
        target.bolt_color = {0.25, 0.55, 1.0, 0.85};
        target.bolt_texture = "com_sfx_laser_blue";
        flash = {100 / 255.0, 100 / 255.0, 1.0};
        flash_light = {220 / 255.0, 220 / 255.0, 1.0};
    } else if (color_name == "green") {
        target.bolt_color = {0.25, 0.95, 0.35, 0.85};
        target.bolt_texture = "com_sfx_laser_green";
        flash = {100 / 255.0, 1.0, 100 / 255.0};
        flash_light = {220 / 255.0, 1.0, 220 / 255.0};
    } else if (color_name == "yellow") {
        target.bolt_color = {1.0, 0.85, 0.2, 0.85};
        target.bolt_texture = "com_sfx_laser_yellow";
        flash = {1.0, 1.0, 100 / 255.0};
        flash_light = {1.0, 1.0, 220 / 255.0};
    } else if (color_name == "red") {
        target.bolt_color = {1.0, 0.25, 0.25, 0.85};
        target.bolt_texture = "com_sfx_laser_red";
        flash = {1.0, 100 / 255.0, 100 / 255.0};
        flash_light = {1.0, 220 / 255.0, 220 / 255.0};
    } else {
        return;
    }
    for (int i = 0; i < 3; ++i) {
        target.light_color[i] = target.bolt_color[i];  // the bolt's own light (alpha stays)
        target.flash_color[i] = flash[i];
        target.flash_light_color[i] = flash_light[i];
    }
}

void scale_damage(WeaponDef& w, double v) {
    w.damage *= v;
    if (w.damage_final > 0) w.damage_final *= v;
    w.explosion_damage *= v;
    w.cone_max_damage *= v;
}

using Knob = WeaponKnob;
using Combine = WeaponKnob::Combine;
// In the order resolve_weapon applies them: what's set outright first (a
// Spread before SpreadMult scales it, a MeleeRange before RangeMult).
const std::array knobs{
    Knob{"Spread", "Spread (degrees)", &ItemDef::spread, Combine::set, -1, 0, false,
         [](WeaponDef& w, double v) { w.yaw_spread = w.pitch_spread = std::max(0.0, v); }},
    Knob{"SpreadPerShot", "Spread per shot (degrees)", &ItemDef::spread_per_shot, Combine::set, -1, 0, false,
         [](WeaponDef& w, double v) { w.spread_per_shot = std::max(0.0, v); }},
    Knob{"MeleeRange", "Reach (m)", &ItemDef::melee_range, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) { w.melee_range = v; }},
    Knob{"MeleeArc", "Swing arc (degrees)", &ItemDef::melee_arc, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) { w.melee_arc = v; }},
    Knob{"MeleeLunge", "Lunge (m)", &ItemDef::melee_lunge, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) { w.melee_lunge = v; }},
    Knob{"MeleeStagger", "Stagger (s)", &ItemDef::melee_stagger, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) { w.melee_stagger = v; }},
    Knob{"ShieldDisrupt", "Shield disruption (s)", &ItemDef::shield_disrupt, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) { w.shield_disrupt = v; }},
    Knob{"CritMult", "Critical damage", &ItemDef::crit_mult, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) { w.crit_multiplier = v; }},
    Knob{"Recoil", "Recoil (degrees)", &ItemDef::recoil, Combine::set, -1, 0, false,
         [](WeaponDef& w, double v) { w.recoil = std::max(0.0, v); }},
    Knob{"DamageMult", "Damage", &ItemDef::damage_mult, Combine::multiply, 1, 1, true, scale_damage},
    Knob{"RateMult", "Fire rate", &ItemDef::rate_mult, Combine::multiply, 1, 1, true,
         [](WeaponDef& w, double v) {
             w.shot_delay /= std::max(0.1, v);
             enforce_heat_cap(w);  // (slower, it cools more between shots)
         }},
    // A cut to what each shot adds beyond what cooling takes off between
    // shots (loadout.h, scaled_heat_per_shot), within its heat_shots_cap.
    Knob{"HeatMult", "Heat per shot", &ItemDef::heat_mult, Combine::multiply, 1, -0.3, false,
         [](WeaponDef& w, double v) { w.heat_per_shot = scaled_heat_per_shot(w, v, true); }},
    Knob{"SpreadMult", "Spread", &ItemDef::spread_mult, Combine::multiply, 1, -0.35, false,
         [](WeaponDef& w, double v) {
             w.yaw_spread *= v;
             w.pitch_spread *= v;
             w.spread_per_shot *= v;
         }},
    Knob{"RangeMult", "Range", &ItemDef::range_mult, Combine::multiply, 1, 0.35, true,
         [](WeaponDef& w, double v) {
             if (w.projectile == Projectile::grenade) {
                 // A thrown or placed explosive goes off by its fuse or
                 // trigger: its range is its blast's.
                 w.explosion_inner *= v;
                 w.explosion_outer *= v;
                 w.push_inner *= v;
                 w.push_outer *= v;
             } else if (w.projectile == Projectile::cone) {
                 w.cone_length *= v;  // a cone's reach
             } else {
                 w.bolt_life *= v;
             }
             if (w.projectile == Projectile::melee) w.melee_range *= v;
             w.damage_transition_delay *= v;
         }},
    // Its clip; on a gun on heat in Battlefront II too (a pistol, a beam), as
    // many times its shots from cold, as a converted gun's clip gives it
    // (within its heat_shots_cap).
    Knob{"ClipMult", "Clip", &ItemDef::clip_mult, Combine::multiply, 1, 0.15, true,
         [](WeaponDef& w, double v) {
             if (w.rounds_per_clip > 0) {
                 w.rounds_per_clip = std::max(1, int(std::lround(w.rounds_per_clip * v)));
             } else if (const double shots = w.heat_per_shot > 0 ? heat_shots_exact(w) : 0; shots > 0) {
                 const double more = std::max(1.0, std::round(shots * v));
                 w.heat_per_shot = heat_for_shots(w, w.heat_shots_cap > 0 ? std::min(more, w.heat_shots_cap) : more);
                 enforce_heat_cap(w);
             }
         }},
    // Its reload time; on a gun on heat, how fast it cools (loadout.h,
    // apply_heat_recovery). A gun converted to heat is still on its clip
    // here, and resolve_weapon makes its reload time its cooling.
    Knob{"ReloadMult", "Reload time", &ItemDef::reload_mult, Combine::multiply, 1, -0.15, false,
         [](WeaponDef& w, double v) {
             w.reload_time *= v;
             apply_heat_recovery(w, v);
         }},
    Knob{"VelocityMult", "Bolt speed", &ItemDef::velocity_mult, Combine::multiply, 1, 0.1, true,
         [](WeaponDef& w, double v) {
             if (w.projectile == Projectile::grenade || w.projectile == Projectile::melee) return;
             v = std::max(0.1, v);  // faster bolts, as far
             w.bolt_speed *= v;
             w.bolt_life /= v;
             w.damage_transition_delay /= v;
             w.damage_transition_period /= v;
         }},
    Knob{"HeadshotMult", "Headshots", &ItemDef::headshot_mult, Combine::multiply, 1, 0.25, true,
         [](WeaponDef& w, double v) { w.headshot_multiplier *= std::max(0.0, v); }},
    Knob{"CritChance", "Critical chance", &ItemDef::crit_chance, Combine::add, 0, 0, true,
         [](WeaponDef& w, double v) { w.crit_chance = std::clamp(w.crit_chance + v, 0.0, 1.0); }},
    Knob{"VehicleMult", "Vs vehicles", &ItemDef::vehicle_mult, Combine::multiply, 1, 0.1, true,
         [](WeaponDef& w, double v) {
             w.vehicle_factor *= std::max(0.0, v);
             w.explosion_vehicle_factor *= std::max(0.0, v);
         }},
    Knob{"ShieldMult", "Vs shields", &ItemDef::shield_mult, Combine::multiply, 1, 0.15, true,
         [](WeaponDef& w, double v) { w.shield_factor *= std::max(0.0, v); }},
    Knob{"ArmorMult", "Vs armor", &ItemDef::armor_mult, Combine::multiply, 1, 0.15, true,
         [](WeaponDef& w, double v) { w.armor_factor *= std::max(0.0, v); }},
    Knob{"SwapMult", "Swap time", &ItemDef::swap_mult, Combine::multiply, 1, -0.05, false,
         [](WeaponDef& w, double v) { w.swap_time *= std::max(0.0, v); }},
    Knob{"AimSpeedMult", "Aim speed", &ItemDef::aim_speed_mult, Combine::multiply, 1, 0.05, true,
         [](WeaponDef& w, double v) { w.aim_speed *= std::max(0.1, v); }},
    // Signatures' (docs/WEAPONS.md): a bolt that goes on through bodies, and
    // a rocket its firer steers, at one speed all the way, homing on nothing.
    Knob{"Pierces", "Pierced bodies", &ItemDef::pierces, Combine::add, 0, 0, true,
         [](WeaponDef& w, double v) { w.pierces = std::clamp(w.pierces + int(std::lround(v)), 0, 8); }},
    Knob{"PiercedDamage", "Damage past the first body", &ItemDef::pierced_damage, Combine::multiply, 1, 0, true,
         [](WeaponDef& w, double v) { w.pierced_damage *= std::clamp(v, 0.0, 1.0); }},
    Knob{"Guided", "Steered rocket (m/s)", &ItemDef::guided, Combine::set, 0, 0, true,
         [](WeaponDef& w, double v) {
             if (w.projectile != Projectile::missile) return;
             w.guided = true;
             w.bolt_speed = std::max(10.0, v);
             w.bolt_acceleration = 0;
         }},
};

} // namespace

// A piece's modifiers: its perks, then its slot's share of its class's
// budget, the typed part spread as its Resist says.
void apply_armor_budget(ItemDef& def);

void ItemCatalog::load(const std::filesystem::path& catalog_ini, const std::filesystem::path& bf2_items_dir) {
    items_.clear();
    index_.clear();
    bf2_bases_.clear();
    hit_effects_.clear();
    signatures_.clear();
    species_looks_.clear();
    dyes_.clear();
    dye_palettes_.clear();
    item_sets_.clear();
    retired_.clear();

    // The file, then each [include]d one after it, read as one.
    const std::string where = catalog_ini.string();
    const auto file_text = [](const std::filesystem::path& p) {
        std::ifstream file(p, std::ios::binary);
        if (!file) throw std::runtime_error("cannot open " + p.string());
        return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    };
    std::string text = file_text(catalog_ini);
    {
        const Ini own = Ini::parse(text);
        std::string more;
        for (const Ini::Section& s : own.sections()) {
            if (s.name != "include") continue;
            const auto path = s.get("Path");
            if (!path) throw std::runtime_error(where + ": an [include] needs a Path");
            more += "\n" + file_text(catalog_ini.parent_path() / *path);
        }
        text += more;
    }
    const Ini ini = Ini::parse(text);
    std::vector<const Ini::Section*> basics, blueprints, card_offers, dye_sections, dye_items;

    for (const Ini::Section& s : ini.sections()) {
        // Dyes (docs/CRAFTING.md, Dyes): the colors, which palette entry is
        // which, and each dyeable item's own colors (after the items).
        if (s.name == "dye") {
            dye_sections.push_back(&s);
            continue;
        }
        if (s.name == "dye_item") {
            dye_items.push_back(&s);
            continue;
        }
        if (s.name == "dye_palette") {
            const std::string path = s.get("Path").value_or("");
            std::vector<std::string> ids;
            std::istringstream in(s.get("Colors").value_or(""));
            for (std::string id; in >> id;) ids.push_back(std::move(id));
            if (path.empty() || ids.empty()) throw std::runtime_error(where + ": a [dye_palette] needs a Path and Colors");
            dye_palettes_[path] = std::move(ids);
            continue;
        }
        if (s.name == "basic") {
            basics.push_back(&s);
            continue;
        }
        if (s.name == "retired") {
            // A shipped id no longer in the catalog (RetiredItem; checked after the items).
            RetiredItem r;
            r.id = s.get("Id").value_or("");
            r.name = s.get("Name").value_or(r.id);
            r.reason = s.get("Reason").value_or("");
            r.replaced_by = s.get("ReplacedBy").value_or("");
            r.refund_credits = int64_t(s.number("RefundCredits", 0));
            r.refund_faction_points = int64_t(s.number("RefundFactionPoints", 0));
            if (r.id.empty() || std::any_of(retired_.begin(), retired_.end(),
                                            [&](const RetiredItem& o) { return o.id == r.id; })) {
                throw std::runtime_error(where + ": a [retired] needs an Id of its own");
            }
            if (r.refund_credits < 0 || r.refund_faction_points < 0 ||
                (!r.replaced_by.empty() && (r.refund_credits > 0 || r.refund_faction_points > 0))) {
                throw std::runtime_error(where + ": [retired] " + r.id +
                                         " is either ReplacedBy an item or refunded (RefundCredits, "
                                         "RefundFactionPoints), not both");
            }
            retired_.push_back(std::move(r));
            continue;
        }
        if (s.name == "group") {
            ReputationGroup g;
            g.id = s.get("Id").value_or("");
            g.name = s.get("Name").value_or(g.id);
            g.description = s.get("Description").value_or("");
            for (const auto& [k, v] : s.values) {
                if (k == "Rank") g.ranks.push_back(v);
            }
            if (g.id.empty() || group(g.id) != nullptr) {
                throw std::runtime_error(where + ": a [group] needs an Id of its own");
            }
            groups_.push_back(std::move(g));
            continue;
        }
        if (s.name == "blueprint") {
            blueprints.push_back(&s);
            continue;
        }
        if (s.name == "set") {
            // An item set (docs/DUNGEONS.md, E5): "Bonus = <pieces>: <modifier>".
            ItemSet set;
            set.id = s.get("Id").value_or("");
            set.name = s.get("Name").value_or(set.id);
            if (set.id.empty() || item_set(set.id) != nullptr) {
                throw std::runtime_error(where + ": a [set] needs an Id of its own");
            }
            for (const auto& [k, v] : s.values) {
                if (k != "Bonus") continue;
                const size_t colon = v.find(':');
                ItemSetBonus bonus;
                try {
                    bonus.pieces = colon == std::string::npos ? 0 : std::stoi(v.substr(0, colon));
                } catch (const std::exception&) {
                    bonus.pieces = 0;
                }
                if (bonus.pieces < 2) {
                    throw std::runtime_error(where + ": [set] " + set.id + "'s Bonus is '<pieces, 2 or more>: <modifier>'");
                }
                bonus.modifier = parse_catalog_modifier(v.substr(colon + 1), where + " ([set] " + set.id + ")");
                set.bonuses.push_back(bonus);
            }
            if (set.bonuses.empty()) throw std::runtime_error(where + ": [set] " + set.id + " has no Bonus");
            item_sets_.push_back(std::move(set));
            continue;
        }
        if (s.name == "sabacc_offer" || s.name == "offer") {
            card_offers.push_back(&s);
            continue;
        }
        if (s.name == "species_armor") {
            SpeciesArmorLook look;
            const std::string sp = s.get("Species").value_or("");
            const auto species = species_from_name(sp);
            look.armor_class = s.get("ArmorClass").value_or("");
            look.slot = s.get("Slot").value_or("");
            look.set_name = s.get("Name").value_or("");
            look.model_path = s.get("Model").value_or("");
            look.swg_template = s.get("Template").value_or("");
            if (!species ||
                (look.armor_class != "light" && look.armor_class != "medium" && look.armor_class != "heavy") ||
                !is_worn_slot(look.slot) ||
                look.model_path.empty()) {
                throw std::runtime_error(where + ": [species_armor] " + look.set_name + " " + look.slot +
                                         " needs a Species, an ArmorClass (light, medium or heavy), a worn Slot "
                                         "and a Model");
            }
            look.species = *species;
            species_looks_.push_back(std::move(look));
            continue;
        }
        if (s.name == "signature") {
            WeaponSignature sig;
            sig.id = s.get("Id").value_or("");
            if (sig.id.empty() || signature(sig.id) != nullptr) {
                throw std::runtime_error(where + ": a [signature] needs an Id of its own (" + sig.id + ")");
            }
            sig.name = s.get("Name").value_or(sig.id);
            sig.description = s.get("Description").value_or("");
            if (s.get("Trigger")) {
                const std::string at = where + " ([signature] " + sig.id + ")";
                const ProfessionPerk changes = parse_perk_changes(s, at);
                TriggeredPerk t = parse_triggered_perk(s, "sig_" + sig.id, sig.name, changes, at);
                t.stats = changes.stats;
                t.weapons = changes.weapons;
                t.signature = true;
                sig.perk = std::move(t);
            }
            signatures_.push_back(std::move(sig));
            continue;
        }
        if (s.name == "hit_effect") {
            HitEffect e;
            e.id = s.get("Id").value_or("");
            if (e.id.empty()) {
                throw std::runtime_error(where + ": [hit_effect] missing Id");
            }
            e.name = s.get("Name").value_or(e.id);
            e.chance = std::clamp(s.number("Chance", 1.0), 0.0, 1.0);
            e.duration = std::max(0.0, s.number("Duration", 0.0));
            e.damage_per_second = std::max(0.0, s.number("DamagePerSecond", 0.0));
            if (const auto dt = s.get("DamageType")) {
                const auto type = damage_type_from_name(*dt);
                if (!type) throw std::runtime_error(where + ": unknown DamageType '" + *dt + "' on " + e.id);
                e.damage_type = *type;
            }
            for (const auto& [k, v] : s.values) {
                if (k == "Modifier") e.modifiers.push_back(parse_catalog_modifier(v, where + " (" + e.id + ")"));
            }
            hit_effects_.push_back(std::move(e));
            continue;
        }
        if (s.name != "item") {
            continue;
        }
        ItemDef def;
        def.id = s.get("Id").value_or("");
        if (def.id.empty()) {
            throw std::runtime_error(where + ": [item] missing Id");
        }
        def.display_name = s.get("Name").value_or(def.id);
        def.description = s.get("Description").value_or("");
        const std::string kind_str = s.get("Kind").value_or("weapon");
        const auto kind = item_kind_from_name(kind_str);
        if (!kind) {
            throw std::runtime_error(where + ": unknown Kind '" + kind_str + "' on " + def.id);
        }
        def.kind = *kind;

        if (const auto ac_str = s.get("AmmoClass")) {
            const auto ac = ammo_class_from_name(*ac_str);
            if (!ac) throw std::runtime_error(where + ": unknown AmmoClass '" + *ac_str + "' on " + def.id);
            def.ammo_class = *ac;
        }
        def.ammo_batch = std::max(1, int(s.number("AmmoBatch", def.ammo_class == AmmoClass::heavy ? 12 : 100)));
        if (def.kind == ItemKind::weapon) {
            const std::string arch_str = s.get("Archetype").value_or("rifle_auto");
            const auto arch = weapon_archetype_from_name(arch_str);
            if (!arch) {
                throw std::runtime_error(where + ": unknown Archetype '" + arch_str + "' on " + def.id);
            }
            def.archetype = *arch;
            const auto& info = weapon_archetype_info(def.archetype);
            def.slot = s.get("Slot").value_or(info.default_slot);
            def.anim_set = s.get("AnimSet").value_or(info.anim_set);
            def.combo = s.get("Combo").value_or("");
            def.blade_color = s.get("BladeColor").value_or(def.archetype == WeaponArchetype::lightsaber ? "blue" : "");
            def.bf2_base = s.get("Bf2Base").value_or(info.bf2_weapon_base);
            // (Battlefront = yes: Battlefront's but no weapon there, so neither key: a
            // class's jetpack.)
            def.battlefront = def.bf2_base != info.bf2_weapon_base || s.get("Bf2Weapon").has_value() ||
                              ascii_lower(s.get("Battlefront").value_or("no")) == "yes";
        } else {
            const char* default_slot = "chest";
            if (def.kind == ItemKind::deflector_shield) default_slot = "deflector_shield";
            else if (def.kind == ItemKind::junk) default_slot = "junk";
            else if (def.kind == ItemKind::supply) default_slot = "supply";
            else if (def.kind == ItemKind::quest) default_slot = "quest";
            else if (def.kind == ItemKind::enhancement) default_slot = "enhancement";
            else if (def.kind == ItemKind::vehicle) default_slot = "vehicle";
            else if (def.kind == ItemKind::sabacc_card) default_slot = "sabacc";
            else if (def.kind == ItemKind::sabacc_emblem) default_slot = "emblem";  // (not gear: bug report 291)
            else if (def.kind == ItemKind::instrument) default_slot = "instrument";
            else if (def.kind == ItemKind::deed) default_slot = "deed";
            else if (def.kind == ItemKind::decor) default_slot = "decor";
            else if (def.kind == ItemKind::ship_chassis) default_slot = "chassis";
            else if (def.kind == ItemKind::ammo) {
                if (def.ammo_class == AmmoClass::none) def.ammo_class = AmmoClass::standard;
                default_slot = def.ammo_class == AmmoClass::heavy ? "ammo_heavy" : "ammo_standard";
            }
            def.slot = s.get("Slot").value_or(default_slot);
            def.anim_set.clear();
            // A bodysuit has the override's one slot of its own; armor and
            // clothing, a worn slot.
            if (def.kind == ItemKind::bodysuit) {
                def.slot = std::string(full_body_slot);
            } else if ((def.kind == ItemKind::armor || def.kind == ItemKind::clothing) && !is_worn_slot(def.slot)) {
                throw std::runtime_error(where + " (" + def.id + "): Slot " + def.slot +
                                         " isn't a worn slot (a whole-body look is a bodysuit)");
            } else if (def.kind == ItemKind::jewelry && def.slot != "neck" && def.slot != "wrist" && def.slot != "ring") {
                throw std::runtime_error(where + " (" + def.id + "): jewelry's Slot is neck, wrist or ring");
            } else if (def.kind == ItemKind::ship_part &&
                       std::find(ship_part_slots.begin(), ship_part_slots.end(), def.slot) == ship_part_slots.end()) {
                throw std::runtime_error(where + " (" + def.id +
                                         "): a ship part's Slot is weapon, ordnance, engine, booster, shield, armor or turret");
            }
        }

        def.faction = normalize_faction(s.get("Faction").value_or("neutral"));
        if (const auto rank_str = s.get("RequiredRank")) {
            const auto parsed_rank = reputation_tier_from_name(*rank_str);
            if (!parsed_rank) {
                throw std::runtime_error(where + ": unknown RequiredRank '" + *rank_str + "' on " + def.id);
            }
            def.required_rank = *parsed_rank;
        }
        def.cost_faction_points = int64_t(s.number("CostFactionPoints", 0));
        def.cost_credits = int64_t(s.number("CostCredits", 0));
        def.quartermaster_ware = ascii_lower(s.get("Quartermaster").value_or("no")) == "yes";
        if (def.quartermaster_ware && (def.faction == "neutral" || def.cost_credits <= 0 || def.cost_faction_points > 0)) {
            throw std::runtime_error(where + " (" + def.id + "): Quartermaster = yes needs a playable Faction and a "
                                     "CostCredits (no CostFactionPoints): its faction's quartermaster sells it for credits");
        }
        if (s.get("SellValue")) {
            def.sell_value = int64_t(s.number("SellValue", 0));
        } else {
            def.sell_value = def.cost_credits > 0 ? std::max<int64_t>(1, def.cost_credits / 4) : 0;
        }
        if (item_unsellable(def)) def.sell_value = 0;
        def.heal_amount = s.number("HealAmount", 0.0);
        def.heal_time = std::max(0.0, s.number("HealTime", 0.0));
        def.carried = std::max(0, int(s.number("Carried", 0)));
        def.jump = std::max(0.0, s.number("Jump", 0.0));
        def.teaches = s.get("Teaches").value_or("");
        if (def.kind == ItemKind::sabacc_card) {
            def.sabacc_card = s.get("Card").value_or("");
            if (!sabacc_card_from_spec(def.sabacc_card)) {
                throw std::runtime_error(where + " (" + def.id + "): a sabacc_card needs Card = a side card "
                                         "(plus 3, minus 3, flip 3, flip_2_4, flip_3_6, flip_5_7, double, "
                                         "tiebreaker or variable)");
            }
        }
        if (def.kind == ItemKind::sabacc_emblem) {
            // (Its quartermaster's offer, a town's or guild's, is made with the
            // other offers below, once the guild factions are known.)
            def.emblem_reputation = s.get("Reputation").value_or("");
            const std::string& rep = def.emblem_reputation;
            const bool place = (rep.starts_with("town:") && rep.size() > 5) || (rep.starts_with("group:") && rep.size() > 6);
            if (!place && opposing_faction(rep).empty()) {
                throw std::runtime_error(where + " (" + def.id + "): an emblem's Reputation is town:<id>, group:<id> or "
                                         "a war faction (empire, rebellion, republic, separatists)");
            }
            if (!place && (def.faction != normalize_faction(rep) || !def.quartermaster_ware)) {
                throw std::runtime_error(where + " (" + def.id + "): a war faction's emblem needs Faction = " + rep +
                                         ", Quartermaster = yes and CostCredits");
            }
            if (place && def.cost_credits <= 0) {
                throw std::runtime_error(where + " (" + def.id + "): a town's or guild's emblem needs CostCredits");
            }
            if (!place) def.emblem_reputation = normalize_faction(rep);
            def.emblem_reputation_name = s.get("ReputationName").value_or(rep);
            if (const auto color = s.get("Color")) {
                std::istringstream in(*color);
                for (double& c : def.emblem_color) in >> c;
            }
            const auto yes = [&](const char* key) { return ascii_lower(s.get(key).value_or("no")) == "yes"; };
            def.emblem_voice = yes("Voice");
            def.emblem_flourish = yes("Flourish") || def.emblem_voice;
            if (!s.get("RequiredRank")) def.required_rank = RepTier::friendly;
        }
        def.vehicle = s.get("Vehicle").value_or("");
        if ((def.kind == ItemKind::vehicle || def.kind == ItemKind::ship_chassis) && def.vehicle.empty()) {
            throw std::runtime_error(where + " (" + def.id + "): a vehicle needs Vehicle = its class");
        }
        if (def.kind == ItemKind::ship_chassis) {
            def.ship_role = s.get("Role").value_or("fighter");
            if (std::find(ship_roles.begin(), ship_roles.end(), def.ship_role) == ship_roles.end()) {
                throw std::runtime_error(where + " (" + def.id + "): a chassis's Role is fighter, interceptor, "
                                         "bomber or transport");
            }
            // (Its Faction is whose quartermaster sells it: it flies for whichever
            // side its pilot fights on. A neutral one, a Galaxies starter or a
            // Shipwright's, comes from no quartermaster: docs/SHIPS.md Part 7.)
        }
        if (def.kind == ItemKind::ship_part) {
            ShipMods& m = def.ship;
            m.damage = s.number("Damage", 1);
            m.fire_rate = s.number("FireRate", 1);
            m.heat = s.number("Heat", 1);
            m.ordnance_damage = s.number("OrdnanceDamage", 1);
            m.ordnance_reload = s.number("OrdnanceReload", 1);
            m.rounds = int(s.number("Rounds", 0));
            m.speed = s.number("Speed", 1);
            m.turn = s.number("Turn", 1);
            m.boost = s.number("Boost", 1);
            m.energy = s.number("Energy", 1);
            m.hull = s.number("Hull", 1);
            m.shield = std::clamp(s.number("Shield", 0), 0.0, 1.0);
            m.shield_recharge = s.number("ShieldRecharge", 1);
            m.turret_damage = s.number("TurretDamage", 1);
            m.turret_fire_rate = s.number("TurretFireRate", 1);
            m.turret_heat = s.number("TurretHeat", 1);
            m.cannons = def.slot == "weapon";
            m.ordnance = def.slot == "ordnance";
        }
        if (def.kind == ItemKind::armor) {
            def.armor_class = s.get("ArmorClass").value_or("medium");  // a soldier's, unless it says
            if (def.armor_class != "light" && def.armor_class != "medium" && def.armor_class != "heavy") {
                throw std::runtime_error(where + " (" + def.id + "): ArmorClass is light, medium or heavy");
            }
        }
        def.swg_template = s.get("Template").value_or("");
        // (An instrument's Galaxies model goes with the instruments.)
        def.model_path = s.get("Model").value_or(
            def.swg_template.empty() ? ""
            : def.kind == ItemKind::instrument ? "instruments/" + def.id + "/" + def.id + ".gltf"
                                               : "weapons/" + def.id + "/" + def.id + ".gltf");
        def.ordnance_model = s.get("OrdnanceModel").value_or("");
        if (const auto f = s.get("ModelForward")) {
            if (*f == "+y") def.model_forward = 1;
            else if (*f == "-y") def.model_forward = -1;
            else throw std::runtime_error(where + " (" + def.id + "): ModelForward is +y or -y");
        }
        if (const auto m = s.get("ModelMuzzle")) {
            if (*m != "front") throw std::runtime_error(where + " (" + def.id + "): ModelMuzzle is front");
            def.model_add_muzzle = true;
        }
        for (const WeaponKnob& k : knobs) def.*k.field = s.number(k.key, k.neutral);  // (weapon_knobs)
        def.trap_shots = std::max(0, int(s.number("TrapShots", 0)));
        def.gadget = s.get("Gadget").value_or("");
        def.back_prop = s.get("Back").value_or("");
        if (!def.back_prop.empty() && !is_jetpack(def)) {
            throw std::runtime_error(where + " (" + def.id + "): Back is a jetpack's (Gadget = jetpack, hero_jetpack or dark_jumppack)");
        }
        if (def.kind == ItemKind::weapon && def.archetype == WeaponArchetype::gadget &&
            gadget_weapon(def.gadget).name.empty()) {
            throw std::runtime_error(where + " (" + def.id + "): a gadget needs Gadget = detpack, timebomb, turret, "
                                     "drone, dispenser, repair, cloak, jetpack, hero_jetpack or dark_jumppack");
        }
        def.hit_effect = s.get("OnHit").value_or("");
        def.signature = s.get("Signature").value_or("");
        if (!def.signature.empty() && def.kind != ItemKind::weapon) {
            throw std::runtime_error(where + " (" + def.id + "): only a weapon has a Signature");
        }
        if (const auto sp = s.get("Species")) {
            std::stringstream names(*sp);
            std::string name;
            while (std::getline(names, name, ',')) {
                name.erase(0, name.find_first_not_of(" \t"));
                name.erase(name.find_last_not_of(" \t") + 1);
                if (name.empty()) continue;
                const auto found = species_from_name(name);
                if (!found) throw std::runtime_error(where + " (" + def.id + "): unknown Species " + name);
                def.species.push_back(*found);
            }
        }
        if (const auto dt = s.get("DamageType")) {
            def.damage_type = damage_type_from_name(*dt);
        }
        def.bolt_color_name = s.get("BoltColor").value_or("");
        if (const auto g = s.get("Grade")) {
            def.grade = item_grade_from_name(*g);
            if (!def.grade) throw std::runtime_error(where + " (" + def.id + "): unknown Grade " + *g);
        }
        def.companion = s.get("Companion").value_or("");  // (a familiar: docs/COMPANIONS.md, 7)
        def.companion_module = s.get("CompanionModule").value_or("");
        for (const auto& [k, v] : s.values) {
            if (k == "Modifier") {
                def.modifiers.push_back(parse_catalog_modifier(v, where + " (" + def.id + ")"));
            }
            if (k == "Buff") def.buff.push_back(parse_catalog_modifier(v, where + " (" + def.id + ")"));
        }
        def.buff_minutes = s.number("BuffMinutes", 0.0);
        def.buff_id = s.get("BuffId").value_or("");
        def.use_label = s.get("UseLabel").value_or("");
        def.structure = s.get("Structure").value_or("");
        def.structure_radius = s.number("StructureRadius", 0.0);
        def.structure_minutes = s.number("StructureMinutes", 0.0);
        def.structure_heal = s.number("StructureHeal", 0.0);
        def.structure_cover = std::clamp(s.number("StructureCover", 0.0), 0.0, 0.9);
        if (!def.structure.empty() && (def.structure_radius <= 0 || def.structure_minutes <= 0)) {
            throw std::runtime_error(where + " (" + def.id + "): a Structure needs StructureRadius and StructureMinutes");
        }
        if (!def.buff.empty() && def.buff_minutes <= 0) {
            throw std::runtime_error(where + " (" + def.id + "): a Buff needs BuffMinutes");
        }
        if (def.kind == ItemKind::instrument) {
            def.slot = std::string(instrument_slot);
            def.perform_clip = s.get("Perform").value_or("bandfill");
            static constexpr std::string_view clips[] = {"guitar", "sax", "bandfill", "organ", "ommni_box"};
            if (std::find(std::begin(clips), std::end(clips), def.perform_clip) == std::end(clips)) {
                throw std::runtime_error(where + " (" + def.id + "): unknown Perform '" + def.perform_clip + "'");
            }
            def.placed = ascii_lower(s.get("Placed").value_or("no")) == "yes";
            def.audience_radius = std::clamp(s.number("AudienceRadius", 0.0), 0.0, 20.0);
            def.inspire_mult = std::clamp(s.number("InspireMult", 1.0), 0.5, 2.0);
            def.tips_mult = std::clamp(s.number("TipsMult", 1.0), 0.5, 3.0);
        }
        if (def.kind == ItemKind::deed) {
            def.deed = s.get("Deed").value_or("");
            if (def.deed.empty()) throw std::runtime_error(where + " (" + def.id + "): a deed needs Deed = a structure type");
        }
        if (def.kind == ItemKind::decor) {
            if (def.swg_template.empty()) {
                throw std::runtime_error(where + " (" + def.id + "): decor needs Template = its look");
            }
            def.decor_container = std::clamp(int(s.number("Container", 0)), 0, 500);
            def.decor_station = s.get("Station").value_or("");
            if (!def.decor_station.empty() && def.decor_station != "weapon" && def.decor_station != "clothing" &&
                def.decor_station != "food" && def.decor_station != "structure") {
                throw std::runtime_error(where + " (" + def.id + "): Station is weapon, clothing, food or structure");
            }
            if (def.decor_container > 0 && !def.decor_station.empty()) {
                throw std::runtime_error(where + " (" + def.id + "): decor is a container or a station, not both");
            }
            def.decor_terminal = s.get("Terminal").value_or("");
            if (!def.decor_terminal.empty() && def.decor_terminal != "network" && def.decor_terminal != "vendor" &&
                def.decor_terminal != "city_quests" && def.decor_terminal != "war" &&
                city_mission_terminal_kind(def.decor_terminal).empty()) {
                throw std::runtime_error(where + " (" + def.id + "): Terminal is network, vendor, city_quests, war, "
                                         "mission or mission_<artisan|bounty|entertainer|scout>");
            }
        }
        // A token quartermaster's ware (docs/DUNGEONS.md, E5): its tokens,
        // "<token id> <count>", comma-separated or a line each.
        if (const auto vendor = s.get("TokenVendor")) def.town = token_vendor_key(*vendor);
        for (const auto& [k, v] : s.values) {
            if (k != "CostTokens") continue;
            std::stringstream parts(v);
            for (std::string part; std::getline(parts, part, ',');) {
                std::istringstream in(part);
                std::string token;
                int count = 0;
                if (!(in >> token)) continue;
                if (!(in >> count) || count <= 0) {
                    throw std::runtime_error(where + " (" + def.id + "): CostTokens is '<token id> <count>, ...'");
                }
                def.cost_tokens.emplace_back(token, count);
            }
        }
        if (is_token_vendor(def.town) != !def.cost_tokens.empty()) {
            throw std::runtime_error(where + " (" + def.id + "): a token quartermaster's ware has both a TokenVendor "
                                     "and CostTokens");
        }
        def.no_trade = ascii_lower(s.get("NoTrade").value_or("no")) == "yes";
        def.no_destroy = ascii_lower(s.get("NoDestroy").value_or("no")) == "yes";
        def.item_set = s.get("Set").value_or("");
        if (!def.item_set.empty() && def.kind != ItemKind::jewelry) {
            throw std::runtime_error(where + " (" + def.id + "): only jewelry is a piece of a Set");
        }
        // What drops from foes: an instrument, or a boss's jewelry.
        if (def.kind == ItemKind::instrument || def.kind == ItemKind::jewelry) {
            def.drop_level = std::max(0, int(s.number("DropLevel", 0)));
        }
        for (const auto& [k, v] : s.values) {
            if (k != "Paint") continue;
            // "<scheme>: <variable>=<index>, ...", kept as a query string.
            const size_t colon = v.find(':');
            std::string scheme = v.substr(0, colon == std::string::npos ? 0 : colon);
            scheme.erase(0, scheme.find_first_not_of(" \t"));
            scheme.erase(scheme.find_last_not_of(" \t") + 1);
            std::string query;
            std::stringstream parts(colon == std::string::npos ? "" : v.substr(colon + 1));
            std::string part;
            while (std::getline(parts, part, ',')) {
                part.erase(0, part.find_first_not_of(" \t"));
                part.erase(part.find_last_not_of(" \t") + 1);
                if (part.empty()) continue;
                if (part.find('=') == std::string::npos) {
                    throw std::runtime_error(where + " (" + def.id + "): Paint is '<scheme>: <variable>=<index>, ...'");
                }
                query += (query.empty() ? "" : "&") + part;
            }
            if (scheme.empty() || query.empty()) {
                throw std::runtime_error(where + " (" + def.id + "): Paint is '<scheme>: <variable>=<index>, ...'");
            }
            def.paints[normalize_faction(scheme)] = query;  // a faction's, or "neutral"
        }
        for (const auto& [k, v] : s.values) {
            if (k != "Covers") continue;
            std::stringstream names(v);
            for (std::string name; std::getline(names, name, ',');) {
                name.erase(0, name.find_first_not_of(" \t"));
                name.erase(name.find_last_not_of(" \t") + 1);
                if (!is_worn_slot(name)) {
                    throw std::runtime_error(where + " (" + def.id + "): Covers names worn slots, got " + name);
                }
                def.covers.push_back(name);
            }
        }
        // A Tailor's garb (docs/TAILORING.md): trade garb's effect, or the
        // profession line it's for. No clothing gives health or general
        // mitigation, and a line's garb resists only its own narrow type.
        def.garb = s.get("Garb").value_or("");
        def.garb_line = s.get("GarbLine").value_or("");
        if ((!def.garb.empty() || !def.garb_line.empty()) && def.kind != ItemKind::clothing) {
            throw std::runtime_error(where + " (" + def.id + "): only clothing is a Tailor's garb");
        }
        if (!def.garb.empty() && !def.garb_line.empty()) {
            throw std::runtime_error(where + " (" + def.id + "): trade garb (Garb) or a line's (GarbLine), not both");
        }
        if (!def.garb.empty() && garb_effect(def.garb) == nullptr) {
            throw std::runtime_error(where + " (" + def.id + "): unknown Garb " + def.garb);
        }
        if (!def.garb_line.empty() && def.garb_line != "doctor" && def.garb_line != "force") {
            throw std::runtime_error(where + " (" + def.id + "): GarbLine is doctor or force");
        }
        if (def.kind == ItemKind::clothing) {
            const Stat narrow = def.garb_line == "doctor" ? Stat::mitigation_bio : Stat::mitigation_electro;
            for (const StatModifier& m : def.modifiers) {
                if (m.stat == Stat::max_health || m.stat == Stat::mitigation || m.stat == Stat::damage_taken ||
                    m.stat == Stat::healing_received) {
                    throw std::runtime_error(where + " (" + def.id +
                                             "): clothing gives no health or general mitigation (docs/TAILORING.md)");
                }
                const bool typed = m.stat >= Stat::mitigation_ballistic && m.stat <= Stat::mitigation_melee;
                if (typed && (def.garb_line.empty() || m.stat != narrow)) {
                    throw std::runtime_error(where + " (" + def.id + "): only Doctor's garb resists (bio) and Force "
                                             "garb (electro) among clothing");
                }
            }
        }
        def.module_for = s.get("ModuleFor").value_or("");
        if (!def.module_for.empty() && def.module_for != "ranged" && def.module_for != "melee" &&
            def.module_for != "armor" && def.module_for != "shield" && def.module_for != "droid" &&
            def.module_for != "companion") {
            throw std::runtime_error(where + " (" + def.id +
                                     "): ModuleFor is ranged, melee, armor, shield, droid or companion");
        }
        if (def.kind == ItemKind::armor || def.kind == ItemKind::enhancement) {
            // Its perk is what it lists; its slot's share of its class's
            // budget comes on top, the typed part spread as Resist says (an
            // armor module's Resist: where it moves a piece's).
            def.perks = def.modifiers;
            if (const auto r = s.get("Resist")) {
                std::stringstream parts(*r);
                std::string part;
                double total = 0;
                while (std::getline(parts, part, ',')) {
                    const size_t colon = part.find(':');
                    std::string name = part.substr(0, colon);
                    name.erase(0, name.find_first_not_of(" \t"));
                    name.erase(name.find_last_not_of(" \t") + 1);
                    const auto type = damage_type_from_name(name);
                    if (!type || colon == std::string::npos) {
                        throw std::runtime_error(where + " (" + def.id + "): Resist is '<type>:<share>, ...', got '" +
                                                 *r + "'");
                    }
                    const double share = std::stod(part.substr(colon + 1));
                    def.resist.emplace_back(*type, share);
                    total += share;
                }
                if (std::abs(total - 1.0) > 0.01) {
                    throw std::runtime_error(where + " (" + def.id + "): Resist's shares add up to 1");
                }
            }
            if (def.kind == ItemKind::armor) apply_armor_budget(def);
        }

        if (def.kind == ItemKind::weapon && !def.bf2_base.empty() && !bf2_bases_.contains(def.bf2_base) &&
            !bf2_items_dir.empty()) {
            const auto p = bf2_items_dir / (def.bf2_base + ".ini");
            if (std::filesystem::exists(p)) {
                bf2_bases_[def.bf2_base] = load_weapon(p);
            }
        }

        index_[def.id] = items_.size();
        items_.push_back(std::move(def));
    }
    // Id globs, comma-separated.
    const auto globs_of = [](std::string_view list) {
        std::vector<std::string> out;
        std::stringstream parts{std::string(list)};
        for (std::string g; std::getline(parts, g, ',');) {
            g.erase(0, g.find_first_not_of(" \t"));
            g.erase(g.find_last_not_of(" \t") + 1);
            if (!g.empty()) out.push_back(g);
        }
        return out;
    };
    const auto matching = [&](const std::vector<std::string>& globs) {
        std::vector<size_t> out;
        for (size_t i = 0; i < items_.size(); ++i) {
            for (const std::string& g : globs) {
                if (id_glob_match(g, items_[i].id)) {
                    out.push_back(i);
                    break;
                }
            }
        }
        return out;
    };
    for (const Ini::Section* s : basics) {
        std::vector<std::string> globs;  // (Items, repeatable)
        for (const auto& [k, v] : s->values) {
            if (k != "Items") continue;
            for (std::string& g : globs_of(v)) globs.push_back(std::move(g));
        }
        for (const std::string& g : globs) {
            if (matching({g}).empty()) throw std::runtime_error(where + ": [basic] " + g + " matches no item");
        }
        for (const size_t i : matching(globs)) items_[i].basic = true;
    }
    // City quartermasters' blueprints (after the items they teach).
    for (const Ini::Section* s : blueprints) {
        const std::vector<std::string> globs = globs_of(s->get("Items").value_or(""));
        std::string town = s->get("Town").value_or("");
        if (const auto group_id = s->get("Group")) {
            // A guild faction's quartermaster's, at a standing with it.
            if (group(*group_id) == nullptr) {
                throw std::runtime_error(where + ": [blueprint] names Group " + *group_id + ", no [group] of that Id");
            }
            town = group_reputation_key(*group_id);
        }
        // A faction quartermaster's (Faction = empire): for Faction Points, at
        // a standing with the faction.
        const std::string faction = normalize_faction(s->get("Faction").value_or("neutral"));
        // One that only drops (Drop = yes: Force garb's, docs/TAILORING.md):
        // no quartermaster sells it, so it has none of those.
        const bool drop_only = ascii_lower(s->get("Drop").value_or("no")) == "yes";
        if (drop_only && (!town.empty() || faction != "neutral" || globs.empty())) {
            throw std::runtime_error(where + ": a Drop = yes [blueprint] has Items and no Town, Group or Faction");
        }
        if (!drop_only && (globs.empty() || (town.empty() == (faction == "neutral")))) {
            throw std::runtime_error(where + ": a [blueprint] needs one Town, Group or Faction, and Items");
        }
        const std::vector<size_t> taught = matching(globs);
        if (taught.empty()) throw std::runtime_error(where + ": [blueprint] " + globs[0] + " matches no item");
        ItemDef def;
        std::string stem = globs[0];
        if (const size_t star = stem.find('*'); star != std::string::npos) stem = stem.substr(0, star);
        while (!stem.empty() && stem.back() == '_') stem.pop_back();
        def.id = s->get("Id").value_or("bp_" + stem);
        if (index_.contains(def.id)) throw std::runtime_error(where + ": duplicate blueprint " + def.id);
        const bool set = taught.size() > 1;
        const std::string what = s->get("Name").value_or(items_[taught[0]].display_name);
        def.display_name = "Blueprint: " + what;
        def.kind = ItemKind::supply;
        def.slot = "supply";
        def.anim_set.clear();
        def.town = town;
        const auto rank = reputation_tier_from_name(s->get("Rank").value_or("friendly"));
        if (!rank) throw std::runtime_error(where + ": [blueprint] " + def.id + " has an unknown Rank");
        def.required_rank = *rank;
        def.required_quest = s->get("RequiredQuest").value_or("");
        if (faction != "neutral") {
            def.faction = faction;
            def.cost_faction_points = int64_t(s->number("Cost", 0));
            if (def.cost_faction_points <= 0) {
                throw std::runtime_error(where + ": [blueprint] " + def.id + " needs a Cost (Faction Points)");
            }
        } else if (!drop_only) {
            def.cost_credits = int64_t(s->number("Cost", double(city_blueprint_cost(*rank, set))));
        }
        def.sell_value = 0;
        def.drop_only = drop_only;
        def.grandfather = ascii_lower(s->get("Grandfather").value_or("no")) == "yes";
        for (const size_t i : taught) {
            if (items_[i].basic) {
                throw std::runtime_error(where + ": [blueprint] " + def.id + " teaches a basic item, " + items_[i].id);
            }
            def.teaches += (def.teaches.empty() ? "" : ",") + ("sch_" + items_[i].id);
            items_[i].blueprint_taught = true;
            // Combat gear is sold finished where its blueprint is (not
            // clothing: a Tailor's; nor decor: docs/HOUSING.md); nowhere for a
            // blueprint that only drops (docs/BLUEPRINT_SOURCES.md).
            const ItemKind k = items_[i].kind;
            if (!drop_only && (k == ItemKind::weapon || k == ItemKind::armor || k == ItemKind::deflector_shield)) {
                items_[i].sold_with_blueprint = def.id;
            }
        }
        def.description = set ? std::format("Teaches a crafter to make the {} ({} pieces).", what, taught.size())
                              : std::format("Teaches a crafter to make the {}.", what);
        index_[def.id] = items_.size();
        items_.push_back(std::move(def));
    }
    // Dye colors, and each one's formula (dye_item_id): a supply that teaches
    // it (dye_learned_id), its faction quartermaster's if it has a Faction.
    for (const Ini::Section* s : dye_sections) {
        DyeColor dye;
        dye.id = s->get("Id").value_or("");
        dye.name = s->get("Name").value_or(dye.id);
        std::istringstream rgb(s->get("Color").value_or(""));
        int r = -1, g = -1, b = -1;
        rgb >> r >> g >> b;
        if (dye.id.empty() || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255 || this->dye(dye.id)) {
            throw std::runtime_error(where + ": a [dye] needs an Id of its own and a Color (r g b, 0-255)");
        }
        dye.rgb = {uint8_t(r), uint8_t(g), uint8_t(b)};
        const auto yes = [&](std::string_view key) {
            const std::string v = s->get(key).value_or("no");
            return v == "yes" || v == "Yes" || v == "true" || v == "1";
        };
        dye.neutral = yes("Neutral");
        dye.known = yes("Known");
        ItemDef def;
        def.id = dye_item_id(dye.id);
        if (index_.contains(def.id)) throw std::runtime_error(where + ": " + def.id + " is made by the [dye] " + dye.id);
        def.display_name = "Dye Formula: " + dye.name;
        def.description = std::format("Teaches a Tailor or an Armorsmith to dye with {}{}.", dye.name,
                                      dye.neutral ? ", a plain shade" : "");
        def.kind = ItemKind::supply;
        def.slot = "supply";
        def.anim_set.clear();
        def.teaches = dye_learned_id(dye.id);
        def.sell_value = dye.neutral ? 15 : 60;
        if (const auto faction = s->get("Faction")) {
            def.faction = normalize_faction(*faction);
            def.cost_faction_points = int64_t(s->number("CostFactionPoints", 0));
            const auto rank = reputation_tier_from_name(s->get("Rank").value_or("neutral"));
            if (def.faction == "neutral" || def.cost_faction_points <= 0 || !rank) {
                throw std::runtime_error(where + ": the [dye] " + dye.id +
                                         " needs a playable Faction, a CostFactionPoints and a known Rank");
            }
            def.required_rank = *rank;
        }
        index_[def.id] = items_.size();
        items_.push_back(std::move(def));
        dyes_.push_back(std::move(dye));
    }
    for (const auto& [path, ids] : dye_palettes_) {
        for (const std::string& id : ids) {
            if (!dye(id)) throw std::runtime_error(where + ": [dye_palette] " + path + " names " + id + ", no [dye]");
        }
    }
    for (const Ini::Section* s : dye_items) {
        const std::string id = s->get("Item").value_or("");
        const auto it = index_.find(id);
        if (it == index_.end()) continue;  // (an item since taken out: tools/assets/dye_palettes.py rewrites it)
        ItemDef& item = items_[it->second];
        item.dye_variables.clear();
        for (const auto& [k, v] : s->values) {
            if (k != "Variable") continue;
            std::istringstream in(v);
            DyeVariable var;
            if (!(in >> var.variable >> var.palette >> var.default_index)) {
                throw std::runtime_error(where + ": [dye_item] " + id + "'s Variable takes a variable, a palette and an index");
            }
            item.dye_variables.push_back(std::move(var));
        }
    }
    // City (or guild) quartermasters' wares besides blueprints: Town (or
    // Group), Rank, optionally Cost. A [sabacc_offer]'s Cards (id globs) are
    // Sabacc cards (default Cost: the card's CostCredits); an [offer]'s Items
    // anything (default: its CostCredits, else what a blueprint at that
    // standing costs): the natives' bodysuits.
    for (const Ini::Section* s : card_offers) {
        const bool cards = s->name == "sabacc_offer";
        const std::string tag = "[" + s->name + "]";
        std::string town = s->get("Town").value_or("");
        if (const auto group_id = s->get("Group")) {
            if (group(*group_id) == nullptr) {
                throw std::runtime_error(where + ": " + tag + " names Group " + *group_id + ", no [group] of that Id");
            }
            town = group_reputation_key(*group_id);
        }
        const std::vector<std::string> globs = globs_of(s->get(cards ? "Cards" : "Items").value_or(""));
        if (town.empty() || globs.empty()) {
            throw std::runtime_error(where + ": a " + tag + " needs a Town (or a Group) and " + (cards ? "Cards" : "Items"));
        }
        const auto rank = reputation_tier_from_name(s->get("Rank").value_or("neutral"));
        if (!rank) throw std::runtime_error(where + ": a " + tag + " for " + town + " has an unknown Rank");
        const std::vector<size_t> sold = matching(globs);
        if (sold.empty()) throw std::runtime_error(where + ": " + tag + " " + globs[0] + " matches no item");
        for (const size_t i : sold) {
            ItemDef& item = items_[i];
            if (cards && item.kind != ItemKind::sabacc_card) {
                throw std::runtime_error(where + ": [sabacc_offer] offers " + item.id + ", which isn't a sabacc_card");
            }
            const auto same = [&](const ItemDef::Offer& o) { return o.town == town; };
            if (std::any_of(item.offers.begin(), item.offers.end(), same)) {
                throw std::runtime_error(where + ": " + item.id + " is offered twice by " + town);
            }
            // (A look's default: city_offer_cost, not a blueprint's since 2026-12-28.)
            const int64_t fallback = cards || item.cost_credits > 0 ? item.cost_credits : city_offer_cost(*rank);
            const int64_t cost = int64_t(s->number("Cost", double(fallback)));
            if (!cards && cost <= 0) throw std::runtime_error(where + ": " + tag + " sells " + item.id + " for nothing");
            item.offers.push_back({town, *rank, cost});
        }
    }
    // A town's or guild's Sabacc emblem: its own reputation's quartermaster
    // sells it (docs/SABACC.md, Emblems), for its CostCredits at its RequiredRank.
    for (ItemDef& item : items_) {
        if (item.kind != ItemKind::sabacc_emblem) continue;
        const std::string& rep = item.emblem_reputation;
        if (rep.starts_with("group:") && group(rep.substr(6)) == nullptr) {
            throw std::runtime_error(where + " (" + item.id + "): its Reputation names " + rep + ", no [group] of that Id");
        }
        if (!rep.starts_with("town:") && !rep.starts_with("group:")) continue;
        item.offers = {{rep.starts_with("town:") ? rep.substr(5) : rep, item.required_rank, item.cost_credits}};
    }
    // Sabacc cards are Flawed, and each has its finer copies (sabacc_finishes),
    // made after the offers so no quartermaster sells them.
    for (size_t i = 0, cards_end = items_.size(); i < cards_end; ++i) {
        if (items_[i].kind != ItemKind::sabacc_card || items_[i].grade) continue;
        items_[i].grade = ItemGrade::flawed;
        const ItemDef base = items_[i];
        for (const SabaccFinish& finish : sabacc_finishes) {
            ItemDef copy = base;
            copy.id = std::format("{}_{}", base.id, finish.suffix);
            copy.display_name = std::format("{} {}", finish.name, base.display_name);
            copy.description = std::format("{}{}{} at the table; it plays like any other.", base.description,
                                           base.description.empty() ? "Its face " : " Its face ", finish.look);
            copy.grade = finish.grade;
            copy.offers.clear();
            if (index_.contains(copy.id)) {
                throw std::runtime_error(where + ": " + copy.id + " is a Sabacc card's " + std::string(finish.name) +
                                         " copy, made by the catalog: no item of its own may take that Id");
            }
            index_[copy.id] = items_.size();
            items_.push_back(std::move(copy));
        }
    }
    for (const ItemDef& def : items_) {
        if (!def.hit_effect.empty() && hit_effect(def.hit_effect) == nullptr) {
            throw std::runtime_error(where + ": " + def.id + " has OnHit = " + def.hit_effect + ", no [hit_effect] of that Id");
        }
        if (!def.signature.empty() && signature(def.signature) == nullptr) {
            throw std::runtime_error(where + ": " + def.id + " has Signature = " + def.signature +
                                     ", no [signature] of that Id");
        }
        for (const auto& [token, count] : def.cost_tokens) {
            const ItemDef* t = find(token);
            if (t == nullptr || t->kind != ItemKind::quest) {
                throw std::runtime_error(where + ": " + def.id + " costs " + token + ", which isn't a quest item (a token)");
            }
        }
        if (!def.item_set.empty() && item_set(def.item_set) == nullptr) {
            throw std::runtime_error(where + ": " + def.id + " has Set = " + def.item_set + ", no [set] of that Id");
        }
    }
    for (const RetiredItem& r : retired_) {
        if (!r.replaced_by.empty() && find(r.replaced_by) == nullptr) {
            throw std::runtime_error(where + ": [retired] " + r.id + " is ReplacedBy " + r.replaced_by +
                                     ", which isn't in the catalog");
        }
    }
}

const RetiredItem* ItemCatalog::retired(std::string_view id) const {
    if (find(id) != nullptr) return nullptr;
    const auto it = std::find_if(retired_.begin(), retired_.end(), [&](const RetiredItem& r) { return r.id == id; });
    return it == retired_.end() ? nullptr : &*it;
}

std::string dye_learned_id(std::string_view dye_id) { return std::string(dye_learned_prefix) + std::string(dye_id); }

std::string dye_item_id(std::string_view dye_id) { return "dye_" + std::string(dye_id); }

const DyeColor* ItemCatalog::dye(std::string_view id) const {
    for (const DyeColor& d : dyes_) {
        if (d.id == id) return &d;
    }
    return nullptr;
}

const std::vector<std::string>* ItemCatalog::dye_palette(std::string_view palette) const {
    const auto it = dye_palettes_.find(palette);
    return it == dye_palettes_.end() ? nullptr : &it->second;
}

const DyeColor* ItemCatalog::dye_at(std::string_view palette, int index) const {
    const std::vector<std::string>* ids = dye_palette(palette);
    if (ids == nullptr || index < 0 || size_t(index) >= ids->size()) return nullptr;
    return dye((*ids)[size_t(index)]);
}

bool dye_allowed(const ItemCatalog& catalog, const ItemDef& piece, std::string_view dye,
                 std::span<const std::string> learned, const DyeColor** refused) {
    for (size_t at = 0; at < dye.size();) {
        const size_t amp = std::min(dye.find('&', at), dye.size());
        const std::string_view pair = dye.substr(at, amp - at);
        at = amp + 1;
        const size_t eq = pair.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view variable = pair.substr(0, eq);
        const int index = std::atoi(std::string(pair.substr(eq + 1)).c_str());
        const auto var = std::find_if(piece.dye_variables.begin(), piece.dye_variables.end(),
                                      [&](const DyeVariable& v) { return v.variable == variable; });
        if (var == piece.dye_variables.end() || index == var->default_index) continue;
        const DyeColor* color = catalog.dye_at(var->palette, index);
        if (color == nullptr || color->known) continue;
        const std::string id = dye_learned_id(color->id);
        if (std::find(learned.begin(), learned.end(), id) != learned.end()) continue;
        if (refused != nullptr) *refused = color;
        return false;
    }
    return true;
}

const ReputationGroup* ItemCatalog::group(std::string_view id) const {
    for (const ReputationGroup& g : groups_) {
        if (g.id == id) return &g;
    }
    return nullptr;
}

const ItemSet* ItemCatalog::item_set(std::string_view id) const {
    for (const ItemSet& set : item_sets_) {
        if (set.id == id) return &set;
    }
    return nullptr;
}

void apply_armor_budget(ItemDef& def) {
    def.modifiers = def.perks;
    const ArmorBudget& b = armor_budget(def.armor_class);
    const double share = armor_slot_share(def.slot);
    if (share <= 0) return;
    def.modifiers.push_back({Stat::mitigation, b.mitigation * share});
    for (const auto& [type, part] : def.resist) {
        const Stat stat = Stat(size_t(Stat::mitigation_ballistic) + size_t(type));
        def.modifiers.push_back({stat, b.typed * share * part});
    }
    def.modifiers.push_back({Stat::max_health, b.health * share});
    const auto mult = [&](Stat stat, double full) {
        if (full != 1.0) def.modifiers.push_back({stat, 0, std::pow(full, share)});
    };
    mult(Stat::run_speed, b.run_speed);
    mult(Stat::sprint_factor, b.sprint_factor);
    mult(Stat::energy_restore, b.energy_restore);
}

ItemGrade clamp_grade(int grade) { return ItemGrade(std::clamp(grade, 0, item_grade_count - 1)); }

std::string_view item_grade_name(ItemGrade grade) {
    static constexpr std::array<std::string_view, item_grade_count> names{"Flawed", "Standard", "Fine", "Exceptional",
                                                                          "Legendary"};
    return names[size_t(clamp_grade(int(grade)))];
}

std::optional<ItemGrade> item_grade_from_name(std::string_view name) {
    for (int g = 0; g < item_grade_count; ++g) {
        const std::string_view n = item_grade_name(ItemGrade(g));
        if (n.size() == name.size() &&
            std::equal(n.begin(), n.end(), name.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            })) {
            return ItemGrade(g);
        }
    }
    return std::nullopt;
}

double grade_stat_mult(ItemGrade grade) {
    static constexpr std::array<double, item_grade_count> mults{0.92, 1.0, 1.08, 1.16, 1.16};
    return mults[size_t(clamp_grade(int(grade)))];
}

ItemGrade grade_from_quality(double quality) {
    // Quality moved stats by (q - 0.5) x 16%: 0 was -8% (Flawed), 1 +8% (Fine).
    return quality < 0.25 ? ItemGrade::flawed : quality >= 0.75 ? ItemGrade::fine : ItemGrade::standard;
}

ItemGrade saved_grade(std::string_view text) {
    const std::string s(text);
    if (s.find('.') != std::string::npos) return grade_from_quality(std::atof(s.c_str()));
    return s.empty() ? ItemGrade::standard : clamp_grade(std::atoi(s.c_str()));
}

bool item_takes_grade(const ItemDef& def) {
    return def.kind == ItemKind::weapon || def.kind == ItemKind::armor || def.kind == ItemKind::deflector_shield ||
           def.kind == ItemKind::clothing || def.kind == ItemKind::vehicle || def.kind == ItemKind::ship_part ||
           is_meal(def) || is_structure_kit(def) || def.kind == ItemKind::deed || is_graded_decor(def) ||
           item_takes_quality(def) || is_graded_remedy(def);
}

bool is_graded_decor(const ItemDef& def) {
    return def.kind == ItemKind::decor && (def.decor_container > 0 || !def.decor_station.empty());
}

bool item_takes_quality(const ItemDef& def) {
    return def.kind == ItemKind::decor && def.decor_container <= 0 && def.decor_station.empty() &&
           def.decor_terminal.empty();
}

int decor_quality(ItemGrade grade, double material_score, double unit_roll) {
    const int g = int(clamp_grade(int(grade)));
    if (g >= int(ItemGrade::legendary)) return max_quality;
    const double at = 0.6 * std::clamp(material_score, 0.0, 1.0) + 0.4 * std::clamp(unit_roll, 0.0, 1.0);
    return 25 * g + 1 + int(std::lround(24.0 * at));
}

int item_quality(const ItemDef& def, ItemGrade grade, std::string_view color_json) {
    if (!item_takes_quality(def)) return 0;
    const ItemGrade g = def.grade.value_or(grade);
    const std::string kept = item_json_field(color_json, "quality");
    if (kept.empty()) return decor_quality(g, 0.5, 0.5);
    return std::clamp(std::atoi(kept.c_str()), decor_quality(g, 0, 0), decor_quality(g, 1, 1));
}

bool is_graded_remedy(const ItemDef& def) {
    return def.kind == ItemKind::supply && (def.id == "doc_antidote" || def.id == "doc_performance_stim" ||
                                            def.id == "droid_repair_kit" || def.id == "droid_repair_kit_advanced");
}

double antidote_resistance_seconds(ItemGrade grade) {
    return 5.0 * std::min(int(clamp_grade(int(grade))), int(ItemGrade::exceptional));
}

double vehicle_hull_factor(ItemGrade grade) { return 1.0 / grade_stat_mult(grade); }

bool is_structure_kit(const ItemDef& def) { return def.kind == ItemKind::supply && !def.structure.empty(); }

bool is_meal(const ItemDef& def) { return def.kind == ItemKind::supply && !def.buff.empty(); }

double food_grade_duration(ItemGrade grade) {
    switch (grade) {
    case ItemGrade::flawed: return 0.75;
    case ItemGrade::standard: return 1.0;
    case ItemGrade::fine: return 1.25;
    default: return 1.5;
    }
}

bool crafted_grade_only(const ItemDef& def) {
    return def.kind == ItemKind::clothing || def.kind == ItemKind::vehicle || def.kind == ItemKind::ship_part ||
           is_meal(def) || is_structure_kit(def) || def.kind == ItemKind::deed || is_graded_decor(def) ||
           item_takes_quality(def) || is_graded_remedy(def);
}

double clothing_stamina_mult(ItemGrade grade, bool couture) {
    const int steps = std::clamp(int(grade), 0, int(ItemGrade::exceptional)) - int(ItemGrade::standard);
    const double each = couture && grade >= ItemGrade::exceptional ? 2.0 * clothing_grade_stamina : clothing_grade_stamina;
    return 1.0 + each * double(steps);
}

namespace {

constexpr std::array<GarbEffect, 14> garb_table{{
    {"field_workshop", "Field Workshop",
     "Craft anywhere but droids, out of combat, with no station (the inventory's Field Workshop button): "
     "what you make so comes out no better than Standard"},
    {"steady_hands", "Steady Hands", "A craft that comes out Flawed is made again, once"},
    {"apprentice_share", "Apprentice's Share",
     "Group members within 10 m trained in the same craft get a quarter of the experience for what you make"},
    {"prospector_eye", "Prospector's Eye",
     "Pinning a resource on the scanner sets a waypoint at its richest spot within 250 m"},
    {"heads_down", "Heads Down",
     "While you extract, harvest or salvage, creatures and outlaws notice you only from 5 m"},
    {"beast_friend", "Beast Friend",
     "Creatures up to your highest profession level (90 at most) don't attack you first"},
    {"travellers_cloak", "Traveller's Cloak", "Shuttle and starport tickets cost you nothing"},
    {"courier", "Courier", "One more terminal mission at a time"},
    {"parade", "Parade", "Moving doesn't stop your performance (sprinting still does)"},
    {"holo_star", "Holo-Star", "A holo-emitter records your performance at full speed"},
    {"fixers_suit", "Fixer's Suit", "Any vendor buys your junk, at a junk dealer's price"},
    {"banquet", "Banquet",
     "Dishes you cook are platters: eaten, one feeds its Well Fed to the eater's group within 15 m"},
    {"card_sharp", "Card Sharp", "Playing the house at Sabacc, you see its next draw"},
    {"civic_office", "Civic Office",
     "Your city hall's page opens from the datapad's Structures tab anywhere inside the city"},
}};

} // namespace

std::span<const GarbEffect> garb_effects() { return garb_table; }

const GarbEffect* garb_effect(std::string_view id) {
    for (const GarbEffect& e : garb_table) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

bool is_line_garb(const ItemDef& def) { return def.kind == ItemKind::clothing && !def.garb_line.empty(); }

std::optional<ItemGrade> shown_grade(const ItemDef& def, ItemGrade instance_grade) {
    if (def.grade) return def.grade;
    if (item_takes_grade(def)) return instance_grade;
    return std::nullopt;
}

int clamp_mark(int mark) { return std::clamp(mark, 0, max_mark); }

int mark_level(int mark) { return std::max(1, clamp_mark(mark) * 10); }

double mark_scale(int mark) { return 1.0 + 0.1 * clamp_mark(mark); }

std::string mark_name(int mark) {
    static constexpr std::array<const char*, max_mark + 1> numerals{"",   "I",   "II", "III", "IV", "V",
                                                                    "VI", "VII", "VIII", "IX", "X"};
    const int m = clamp_mark(mark);
    return m == 0 ? std::string() : std::string("Mk ") + numerals[size_t(m)];
}

std::string item_display_name(const ItemDef& def, int mark) {
    const std::string name = def.display_name.empty() ? def.id : def.display_name;
    const std::string mk = mark_name(mark);
    return mk.empty() ? name : name + " " + mk;
}

double defense_mark_weight(std::string_view slot) {
    if (slot == "deflector_shield") return 0.30;
    if (slot == "chest") return 0.20;
    if (slot == "leggings") return 0.14;
    if (slot == "helmet") return 0.10;
    if (slot == "boots") return 0.06;
    if (slot == "gloves" || slot == "biceps" || slot == "bracers" || slot == "belt") return 0.05;
    return 0.0;
}

double mark_health_weight(std::string_view slot) {
    if (slot == "deflector_shield") return 0.30;
    if (slot == "chest") return 0.15;
    if (slot == "leggings") return 0.11;
    if (slot == "helmet") return 0.08;
    if (slot == "boots") return 0.06;
    if (slot == "gloves" || slot == "biceps" || slot == "bracers" || slot == "belt") return 0.075;
    return 0.0;
}

double armor_mark_reference(std::string_view armor_class) {
    return mark_reference_base_health + armor_budget(armor_class).health;
}

double mark_health(std::string_view slot, int mark, double reference) {
    return mark_health_weight(slot) * (mark_scale(mark) - 1.0) * std::max(0.0, reference);
}

int64_t item_sell_value(const ItemDef& def, ItemGrade grade, int mark) {
    if (def.sell_value <= 0 || item_unsellable(def)) return 0;
    const std::optional<ItemGrade> g = shown_grade(def, grade);
    const double scale = mark_scale(mark) * (g ? grade_stat_mult(*g) : 1.0);
    return std::max<int64_t>(1, std::llround(double(def.sell_value) * scale));
}

bool is_worn_slot(std::string_view slot) {
    return std::find(worn_slots.begin(), worn_slots.end(), slot) != worn_slots.end();
}

const ArmorBudget& armor_budget(std::string_view armor_class) {
    // docs/ARMOR.md, Balance. ASSUMPTION: a starting point, to tune in play.
    static const ArmorBudget none{};
    static const ArmorBudget light{0.12, 0.10, 60, 1.02, 1.0, 1.05};
    static const ArmorBudget medium{0.20, 0.12, 100, 0.96, 1.0, 1.0};
    static const ArmorBudget heavy{0.28, 0.15, 140, 0.92, 0.95, 1.0};
    if (armor_class == "light") return light;
    if (armor_class == "medium") return medium;
    if (armor_class == "heavy") return heavy;
    return none;
}

double armor_slot_share(std::string_view slot) {
    if (!is_worn_slot(slot)) return 0.0;
    double all = 0;
    for (const std::string_view s : worn_slots) all += defense_mark_weight(s);
    return defense_mark_weight(slot) / all;
}

std::string item_json_field(std::string_view json, std::string_view key) {
    const std::string quoted = "\"" + std::string(key) + "\"";
    const size_t at = json.find(quoted);
    if (at == std::string::npos) return {};
    const size_t colon = json.find(':', at + quoted.size());
    const size_t open = colon == std::string::npos ? std::string::npos : json.find('"', colon + 1);
    const size_t close = open == std::string::npos ? std::string::npos : json.find('"', open + 1);
    return close == std::string::npos ? std::string() : std::string(json.substr(open + 1, close - open - 1));
}

std::string with_item_json_field(std::string_view json, std::string_view key, std::string_view value) {
    // The fields kept, in order, without this one; then it, if set.
    std::vector<std::pair<std::string, std::string>> fields;
    for (size_t at = json.find('"'); at != std::string::npos;) {
        const size_t name_end = json.find('"', at + 1);
        if (name_end == std::string::npos) break;
        const std::string name(json.substr(at + 1, name_end - at - 1));
        const size_t open = json.find('"', json.find(':', name_end) + 1);
        const size_t close = open == std::string::npos ? std::string::npos : json.find('"', open + 1);
        if (close == std::string::npos) break;
        if (name != key) fields.emplace_back(name, std::string(json.substr(open + 1, close - open - 1)));
        at = json.find('"', close + 1);
    }
    if (!value.empty()) fields.emplace_back(std::string(key), std::string(value));
    std::string out = "{";
    for (const auto& [name, v] : fields) {
        if (out.size() > 1) out += ',';
        out += "\"" + name + "\":\"" + v + "\"";
    }
    return out + "}";
}

std::string item_paint(const ItemInstance& inst) { return item_json_field(inst.color_json, "paint"); }

std::vector<std::string> item_modules(const ItemInstance& inst) {
    std::vector<std::string> out;
    std::stringstream ids(item_json_field(inst.color_json, "mods"));
    for (std::string id; std::getline(ids, id, ',');) {
        if (!id.empty()) out.push_back(id);
    }
    return out;
}

bool item_takes_sockets(const ItemDef& def) {
    if (def.kind == ItemKind::armor || def.kind == ItemKind::deflector_shield) return true;
    if (def.kind != ItemKind::weapon) return false;
    switch (def.archetype) {
    case WeaponArchetype::grenade:
    case WeaponArchetype::placed:
    case WeaponArchetype::utility:
    case WeaponArchetype::medpack:
    case WeaponArchetype::jump_pack:
    case WeaponArchetype::gadget: return false;
    default: return true;
    }
}

bool item_takes_emblems(const ItemDef& def) { return def.kind == ItemKind::sabacc_card; }

std::string emblem_fit_problem(const ItemCatalog& catalog, const ItemDef& emblem, const ItemDef& card, int slots,
                               const std::vector<std::string>& emblems, int slot) {
    if (emblem.kind != ItemKind::sabacc_emblem) return emblem.display_name + " isn't an emblem.";
    if (!item_takes_emblems(card) || slots <= 0) return card.display_name + " has no emblem slots.";
    if (slot < 0 || slot >= slots) return card.display_name + " has no such slot.";
    if (emblem.emblem_voice) {
        for (size_t i = 0; i < emblems.size(); ++i) {
            const ItemDef* other = catalog.find(emblems[i]);
            if (int(i) != slot && other != nullptr && other->emblem_voice) {
                return std::format("{} already has a voice emblem ({}): one to a card.", card.display_name,
                                   other->display_name);
            }
        }
    }
    return "";
}

int item_sockets(const ItemInstance& inst) {
    const std::string field = item_json_field(inst.color_json, "sockets");
    int n = 0;
    if (!field.empty() && field.size() <= 2 &&
        std::all_of(field.begin(), field.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
        n = std::stoi(field);
    }
    return std::clamp(std::max(n, int(item_modules(inst).size())), 0, max_sockets);
}

std::string sockets_json(int sockets) {
    const int n = std::clamp(sockets, 0, max_sockets);
    return n > 0 ? with_item_json_field("{}", "sockets", std::to_string(n)) : std::string("{}");
}

std::array<double, 4> socket_odds(int focus_pct, double extra, double share) {
    const double m = 1.0 + 9.0 * double(std::clamp(focus_pct, 0, 100)) / 100.0;
    std::array<double, 3> at_least{};
    double cap = 1.0;
    for (size_t k = 0; k < at_least.size(); ++k) {
        at_least[k] = std::min(cap, socket_base_odds[k] * std::pow(m, socket_focus_power[k]));
        cap = at_least[k];
    }
    std::array<double, 4> p{1.0 - at_least[0], at_least[0] - at_least[1], at_least[1] - at_least[2], at_least[2]};
    // A Socket Craft's: one more, sometimes, for a craft with any.
    const double e = std::clamp(extra, 0.0, 1.0);
    p = {p[0], p[1] * (1.0 - e), p[2] * (1.0 - e) + p[1] * e, p[3] + p[2] * e};
    const double s = std::clamp(share, 0.0, 1.0);
    return {1.0 - s * (1.0 - p[0]), p[1] * s, p[2] * s, p[3] * s};
}

int roll_sockets(const std::array<double, 4>& odds, double unit_roll) {
    const double r = std::clamp(unit_roll, 0.0, 0.999999);
    if (r < odds[3]) return 3;
    if (r < odds[3] + odds[2]) return 2;
    if (r < odds[3] + odds[2] + odds[1]) return 1;
    return 0;
}

bool module_fits(const ItemDef& module, const ItemDef& item) {
    if (module.kind != ItemKind::enhancement) return false;
    if (module.module_for == "armor") return item.kind == ItemKind::armor;
    if (module.module_for == "shield") return item.kind == ItemKind::deflector_shield;
    if (item.kind != ItemKind::weapon) return false;
    const bool melee = is_melee_archetype(item.archetype);
    return module.module_for == (melee ? "melee" : "ranged");
}

ItemDef ItemCatalog::tuned(const ItemDef& def, const ItemInstance& inst) const {
    ItemDef out = def;
    std::vector<const ItemDef*> mods;
    for (const std::string& id : item_modules(inst)) {
        if (const ItemDef* m = find(id); m && module_fits(*m, def) && int(mods.size()) < max_sockets) mods.push_back(m);
    }
    if (mods.empty()) return out;
    // Its filled sockets (docs/AUGMENTS.md): a little more of what its grade scales.
    if (item_takes_sockets(def)) out.socket_bonus = augment_socket_bonus * double(mods.size());
    if (def.kind == ItemKind::weapon) {
        for (const ItemDef* m : mods) combine_knobs(out, *m);
    } else if (def.kind == ItemKind::armor) {
        // Each module moves a share of the piece's typed resistance to its
        // own spread: the class budget stays whole.
        std::map<DamageType, double> spread;
        const double kept = std::max(0.0, 1.0 - module_resist_share * double(mods.size()));
        for (const auto& [type, part] : def.resist) spread[type] += part * kept;
        for (const ItemDef* m : mods) {
            for (const auto& [type, part] : m->resist) spread[type] += part * module_resist_share;
        }
        out.resist.assign(spread.begin(), spread.end());
        apply_armor_budget(out);
    } else if (def.kind == ItemKind::deflector_shield) {
        for (const ItemDef* m : mods) {
            out.modifiers.insert(out.modifiers.end(), m->modifiers.begin(), m->modifiers.end());
        }
    }
    return out;
}

std::string painted_color_json(const ItemDef& def, std::string_view faction) {
    const std::string scheme = normalize_faction(faction);
    return def.paints.contains(scheme) ? "{\"paint\":\"" + scheme + "\"}" : "{}";
}

bool item_fits_slot(const ItemDef& def, std::string_view slot, bool appearance) {
    switch (def.kind) {
    case ItemKind::armor:
    case ItemKind::clothing: return is_worn_slot(slot) && def.slot == slot;
    case ItemKind::weapon:
    case ItemKind::deflector_shield:
    case ItemKind::ammo: return !appearance && def.slot == slot;
    case ItemKind::vehicle: return !appearance && slot == "mount";
    case ItemKind::bodysuit: return appearance && slot == full_body_slot;
    case ItemKind::jewelry:
        return !appearance && (def.slot == slot || (def.slot == "ring" && (slot == "ring1" || slot == "ring2")));
    case ItemKind::instrument: return !appearance && slot == instrument_slot;
    default: return false;
    }
}

std::string default_melee_combo(WeaponArchetype archetype, std::string_view swg_template) {
    if (!is_melee_archetype(archetype) || swg_template.find("/melee/special/") != std::string_view::npos) {
        return "";
    }
    if (archetype == WeaponArchetype::lightsaber) {
        return "all_hero_luke_jedi";  // (a saber's item names its own: Combo)
    }
    if (swg_template.find("/melee/polearm/") != std::string_view::npos) {
        return "cis_hero_darthmaul.human_doublesabre";
    }
    return archetype == WeaponArchetype::melee_2h ? "imp_hero_darthvader" : "all_hero_luke_jedi";
}

bool is_melee_archetype(WeaponArchetype a) {
    return a == WeaponArchetype::melee || a == WeaponArchetype::melee_2h || a == WeaponArchetype::lightsaber;
}

bool species_can_use(const ItemDef& def, Species species) {
    return def.species.empty() || std::find(def.species.begin(), def.species.end(), species) != def.species.end();
}

std::span<const WeaponKnob> weapon_knobs() { return knobs; }

const WeaponKnob& weapon_knob(std::string_view key) {
    for (const WeaponKnob& k : knobs) {
        if (k.key == key) return k;
    }
    throw std::runtime_error("no weapon knob " + std::string(key));
}

bool knob_set(const ItemDef& def, const WeaponKnob& knob) { return def.*knob.field != knob.neutral; }

void combine_knobs(ItemDef& into, const ItemDef& layer) {
    for (const WeaponKnob& k : knobs) {
        switch (k.combine) {
        case WeaponKnob::Combine::multiply: into.*k.field *= layer.*k.field; break;
        case WeaponKnob::Combine::add: into.*k.field += layer.*k.field; break;
        case WeaponKnob::Combine::set:
            if (knob_set(layer, k)) into.*k.field = layer.*k.field;
            break;
        }
    }
}

void apply_knobs(WeaponDef& weapon, const ItemDef& def) {
    for (const WeaponKnob& k : knobs) {
        if (knob_set(def, k)) k.apply(weapon, def.*k.field);
    }
}

void apply_weapon_knob(WeaponDef& weapon, std::string_view key, double value) {
    const WeaponKnob& k = weapon_knob(key);
    if (value != k.neutral) k.apply(weapon, value);
}

bool is_generic_ammo(const ItemDef& def) {
    return def.kind == ItemKind::ammo && def.hit_effect.empty() && !def.damage_type && def.bolt_color_name.empty() &&
           std::none_of(knobs.begin(), knobs.end(), [&](const WeaponKnob& k) { return knob_set(def, k); });
}

bool is_counted_ammo(const ItemDef& def) {
    return def.kind == ItemKind::ammo && (def.ammo_class == AmmoClass::standard || !is_generic_ammo(def));
}

double sidegrade_score(const ItemDef& d) {
    const auto pw = [](double v, double e) { return std::pow(std::max(v, 0.01), e); };
    double s = 1;
    for (const WeaponKnob& k : knobs) {
        if (k.score_weight != 0) s *= pw(d.*k.field, k.score_weight);
    }
    const double crit_mult = d.crit_mult > 0 ? d.crit_mult : WeaponDef{}.crit_multiplier;
    s *= 1 + d.crit_chance * (crit_mult - 1);
    if (d.recoil > 0) s /= 1 + 0.1 * d.recoil;
    if (!d.hit_effect.empty()) s *= 1.1;
    if (is_melee_archetype(d.archetype)) {  // its overrides, against the archetype's
        const WeaponDef base = default_archetype_weapon(d.archetype);
        const auto vs = [](double v, double b) { return v > 0 && b > 0 ? v / b : 1.0; };
        s *= pw(vs(d.melee_range, base.melee_range), 0.5) * pw(vs(d.melee_arc, base.melee_arc), 0.15);
        s *= pw(vs(d.melee_lunge, base.melee_lunge), 0.15) * pw(vs(d.melee_stagger, base.melee_stagger), 0.25);
        s *= pw(vs(d.shield_disrupt, base.shield_disrupt), 0.15);
    }
    for (const StatModifier& m : d.modifiers) {  // a carry penalty (or a boon)
        if (m.stat == Stat::run_speed || m.stat == Stat::sprint_factor) s *= pw(m.multiply, 1.5);
    }
    return s;
}

double sidegrade_budget(const ItemDef& def) { return def.species.empty() ? 1.0 : 1.0 + species_weapon_bonus; }

const HitEffect* ItemCatalog::hit_effect(std::string_view id) const {
    for (const HitEffect& e : hit_effects_) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

const WeaponSignature* ItemCatalog::signature(std::string_view id) const {
    for (const WeaponSignature& s : signatures_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const ItemDef* ItemCatalog::find(std::string_view id) const {
    const auto it = index_.find(id);
    return it == index_.end() ? nullptr : &items_[it->second];
}

WeaponDef ItemCatalog::resolve_weapon(const ItemDef& def, ItemGrade grade, int mark) const {
    WeaponDef w = def.archetype == WeaponArchetype::gadget ? gadget_weapon(def.gadget)
                                                           : default_archetype_weapon(def.archetype);
    if (const auto it = bf2_bases_.find(def.bf2_base); it != bf2_bases_.end() && def.archetype != WeaponArchetype::gadget) {
        w = it->second;
    }
    w.name = def.id;
    w.model = def.model_path;
    w.anim_set = def.anim_set;
    w.combo = def.combo == "none" ? std::string() : !def.combo.empty() ? def.combo
                                                                       : default_melee_combo(def.archetype, def.swg_template);
    w.archetype = weapon_archetype_info(def.archetype).id;
    w.saber_color = def.blade_color;

    // Rifles, carbines, snipers and shotguns run on heat as Battlefront II's
    // pistols do, not clips (below); a gun on heat fires at most
    // max_heat_shots_gain times its stock shots from cold before it
    // overheats, however it's cooled (its stock: a clip's shots, or its own
    // heat's at its own fire rate), and keeps up at most as many times its
    // stock's shots a second on heat (a faster reload cools it faster).
    const auto clip_shots = [](const WeaponDef& x) {
        return std::max(1.0, double(x.rounds_per_clip) / std::max(1, x.shots_per_salvo));
    };
    const bool converts = weapon_runs_on_heat(def.archetype) && w.rounds_per_clip > 0;
    WeaponDef paced = w;
    apply_weapon_knob(paced, "RateMult", def.rate_mult);
    const double stock_shots = converts ? clip_shots(w) : heat_shots_exact(paced);
    w.heat_shots_cap = stock_shots > 0 ? stock_shots * max_heat_shots_gain : 0;
    if (stock_shots > 0 && converts) {
        paced.heat_threshold = heat_converted_threshold;
        paced.heat_recover_rate = (1.0 - paced.heat_threshold) / std::max(0.25, paced.reload_time);
        paced.heat_per_shot = heat_for_shots(paced, stock_shots);
    }
    if (stock_shots > 0 && paced.heat_recover_rate > 0 && paced.heat_per_shot > 0) {
        w.heat_rate_cap = max_heat_shots_gain * paced.heat_recover_rate / paced.heat_per_shot;
    }

    apply_knobs(w, def);
    // Its grade moves damage by -8% to +16% within its level (and cools it a
    // little: half its step off the heat a shot adds); its mark scales damage
    // along the level curve (x1 at Mk 0 to x2 at Mk X), and nothing else.
    // (Its filled augment sockets add to what the grade scales, but not to
    // its cooling: docs/AUGMENTS.md.)
    const double grade_only = grade_stat_mult(def.grade.value_or(grade));
    const double grade_heat = 1.0 / (1.0 + (grade_only - 1.0) * 0.5);
    const double g_mult = grade_only * (1.0 + std::max(0.0, def.socket_bonus));
    scale_damage(w, g_mult * mark_scale(mark));
    w.heat_per_shot = scaled_heat_per_shot(w, grade_heat, true);
    // A converted gun: a cold one fires its clip's worth of shots non-stop
    // before it overheats (fewer with HeatMult over 1, more under, up to its
    // cap), and cools from overheated to firing again in its reload time
    // (heat drains while firing too, so short bursts last longer). Its clip
    // and reload modifiers still count.
    if (converts) {
        w.heat_threshold = heat_converted_threshold;
        w.heat_recover_rate = (1.0 - w.heat_threshold) / std::max(0.25, w.reload_time);
        const double heat = std::max(0.01, def.heat_mult * grade_heat);
        w.heat_per_shot = heat_for_shots(w, std::min(clip_shots(w) / heat, w.heat_shots_cap));
        enforce_heat_cap(w);  // (a quicker reload: cooled faster, it keeps up more)
        w.rounds_per_clip = 0;
        w.ammo = 0;
        if (w.overheat_sound.empty()) w.overheat_sound = "com_weap_energy_depleted";
        if (w.overheat_stop_sound.empty()) w.overheat_stop_sound = "com_weap_energy_refilled";
    }
    if (def.trap_shots > 0 && w.trigger_radius > 0) {
        // A trap: it covers more ground than a mine (some 8 m), firing a
        // bolt every 0.3 s instead of exploding.
        w.trap_shots = def.trap_shots;
        w.trap_interval = 0.3;
        w.trigger_radius = 8.0 * def.range_mult;
    }
    if (w.projectile == Projectile::heal) {
        // A medpack's heal moves with its grade and mark as a weapon's damage does.
        w.heal = std::max(0.0, def.heal_amount) * g_mult * mark_scale(mark);
        w.heal_time = def.heal_time;
        if (def.carried > 0) w.ammo = def.carried;
    }
    if (w.projectile == Projectile::jump) {
        if (def.jump > 0) w.jump = def.jump;
        if (def.carried > 0) w.ammo = def.carried;
    }
    if (def.archetype == WeaponArchetype::gadget) {
        if (def.carried > 0 && w.rounds_per_clip > 0) w.ammo = def.carried;
        w.heal *= g_mult * mark_scale(mark);  // (a fusion cutter's mending, as a weapon's damage)
        // A jetpack's tank fills faster with its grade and mark (how long it
        // burns and how high it lifts stay Battlefront's).
        w.jet_fuel_recharge *= g_mult * mark_scale(mark);
    }
    // (A client works it out again the same way: restore_ammo_classes.)
    w.ammo_class = def.ammo_class != AmmoClass::none ? def.ammo_class : default_ammo_class(def.archetype, w.projectile);
    if (def.damage_type) {
        w.damage_type = *def.damage_type;
    }
    // Thrown or placed, it's drawn as its own model, unless its Battlefront
    // class names another (a detpack's, a mine dispenser's mine): OrdnanceModel.
    if (!def.ordnance_model.empty()) {
        w.ordnance_model = def.ordnance_model;
    } else if (w.projectile == Projectile::grenade && !def.model_path.empty() && !w.ordnance_model.ends_with(".gltf")) {
        w.ordnance_model = def.model_path;
    }
    apply_bolt_color(w, def.bolt_color_name);
    if (const HitEffect* effect = def.hit_effect.empty() ? nullptr : hit_effect(def.hit_effect)) w.hit_effect = *effect;
    w.modifiers = def.modifiers;
    return w;
}

Gear ItemCatalog::resolve_gear(const ItemDef& def, ItemGrade grade, int mark, bool couture,
                               double shield_reference) const {
    Gear g;
    g.name = def.id;
    g.slot = def.slot;
    // (Its filled augment sockets add to what the grade scales: docs/AUGMENTS.md.)
    const double g_mult = grade_stat_mult(def.grade.value_or(grade)) * (1.0 + std::max(0.0, def.socket_bonus));
    if (is_line_garb(def)) {
        // Doctor's and Force garb (docs/TAILORING.md): every number its grade
        // and Mk grow, a multiplier's part over 1 as an add (x1.05 at Mk 0 is
        // x1.10 at Mk X); a Couturier's Exceptional piece has its grade's
        // step twice.
        const double step = couture && grade >= ItemGrade::exceptional ? 2.0 * (g_mult - 1.0) : g_mult - 1.0;
        const double scale = (1.0 + step) * mark_scale(mark);
        for (StatModifier m : def.modifiers) {
            m.add *= scale;
            m.multiply = std::max(0.05, 1.0 + (m.multiply - 1.0) * scale);
            g.modifiers.push_back(m);
        }
        return g;
    }
    if (def.kind == ItemKind::clothing) {
        g.modifiers = def.modifiers;
        return g;
    }
    for (StatModifier m : def.modifiers) {
        // (An ammo saving is what it says at any grade: 10% is every tenth.)
        if (m.add > 0 && m.stat != Stat::ammo_saving) {
            m.add *= g_mult;
            // A Deflector Shield's mark grows its capacity and recharge (and
            // its Mk health, below).
            if (def.kind == ItemKind::deflector_shield &&
                (m.stat == Stat::shield_capacity || m.stat == Stat::shield_recharge)) {
                m.add *= mark_scale(mark);
            }
        }
        g.modifiers.push_back(m);
    }
    // Mk health (docs/GEAR_SCALING.md, Option B): flat health on the piece,
    // its slot's share of the reference health a Mk step, times its grade,
    // on its Max Health line (the budget's, or a faction shield's +40) so
    // the tooltip shows one line that rises at every Mk.
    if ((def.kind == ItemKind::armor || def.kind == ItemKind::deflector_shield) && clamp_mark(mark) > 0) {
        const double reference = def.kind == ItemKind::armor ? armor_mark_reference(def.armor_class)
                                 : shield_reference > 0     ? shield_reference
                                                            : shield_default_mark_reference;
        const double hp = g_mult * mark_health(def.slot, mark, reference);
        if (hp > 0) {
            const auto line = std::find_if(g.modifiers.rbegin(), g.modifiers.rend(), [](const StatModifier& m) {
                return m.stat == Stat::max_health && m.add > 0 && m.multiply == 1.0;
            });
            if (line != g.modifiers.rend()) {
                line->add += hp;
            } else {
                g.modifiers.push_back({Stat::max_health, hp});
            }
        }
    }
    return g;
}

Loadout ItemCatalog::build_loadout(const CharacterLoadout& cl, std::span<const ItemInstance> inventory,
                                   Species species) const {
    Loadout out;
    out.name = cl.name;
    out.weapons = {};

    const auto find_inst = [&](uint64_t id) -> const ItemInstance* {
        if (id == 0) return nullptr;
        for (const ItemInstance& inst : inventory) {
            if (inst.id == id) return &inst;
        }
        return nullptr;
    };

    // Ammo stacks (standard & heavy): a counted ammo (every standard one,
    // plain too since bug report 189; an effect or sidegrade heavy one) is
    // spent from its stack (the pool), and it's part of every gun firing it
    // (its knobs folded into the gun's, its damage type, bolts and hit
    // effect in place of the gun's); plain heavy warheads, or none, aren't
    // counted (-1).
    out.unified_standard_ammo = -1;
    out.unified_heavy_ammo = -1;
    const auto ammo_in = [&](std::string_view slot_key, AmmoClass expected_ac) -> const ItemDef* {
        const auto git = cl.gear_ids.find(std::string(slot_key));
        if (git == cl.gear_ids.end() || git->second == 0) return nullptr;
        const ItemInstance* inst = find_inst(git->second);
        if (inst == nullptr) return nullptr;
        const ItemDef* adef = find(inst->def_id);
        if (adef == nullptr || adef->kind != ItemKind::ammo || adef->ammo_class != expected_ac ||
            !is_counted_ammo(*adef)) {
            return nullptr;
        }
        out.set_unified_ammo(expected_ac,
                             std::clamp(inst->quantity, 0, int(max_ammo_for(expected_ac) * max_old_ammo_stack)));
        out.ammo_stack[size_t(expected_ac)] = inst->id;  // (its leftovers go back to this one)
        return adef;
    };
    const ItemDef* standard_ammo = ammo_in("ammo_standard", AmmoClass::standard);
    const ItemDef* heavy_ammo = ammo_in("ammo_heavy", AmmoClass::heavy);
    out.standard_ammo_plain = standard_ammo == nullptr || is_generic_ammo(*standard_ammo);

    const std::array<uint64_t, weapon_slots> w_ids{cl.primary_id, cl.sidearm_id, cl.secondary_id};
    // Each only where it fits now: one saved in a slot it has since left (a
    // wrist rocket, a primary until bug report 105 made it tactical) is out.
    constexpr std::array<std::string_view, weapon_slots> w_slots{"primary", "sidearm", "secondary"};
    for (size_t s = 0; s < weapon_slots; ++s) {
        if (const ItemInstance* inst = find_inst(w_ids[s])) {
            if (const ItemDef* def = find(inst->def_id);
                def && species_can_use(*def, species) && item_fits_slot(*def, w_slots[s], false)) {
                ItemDef item = tuned(*def, *inst);
                WeaponDef w = resolve_weapon(item, inst->grade, inst->mark);
                const ItemDef* ammo = w.ammo_class == AmmoClass::standard ? standard_ammo
                                      : w.ammo_class == AmmoClass::heavy  ? heavy_ammo
                                                                          : nullptr;
                if (ammo != nullptr) {
                    combine_knobs(item, *ammo);
                    if (ammo->damage_type) item.damage_type = ammo->damage_type;
                    if (!ammo->bolt_color_name.empty()) item.bolt_color_name = ammo->bolt_color_name;
                    if (!ammo->hit_effect.empty()) item.hit_effect = ammo->hit_effect;
                    w = resolve_weapon(item, inst->grade, inst->mark);
                }
                // Its signature, for its slot alone (docs/WEAPONS.md, Signatures).
                if (const WeaponSignature* sig = def->signature.empty() ? nullptr : signature(def->signature);
                    sig != nullptr && sig->perk) {
                    out.triggered.push_back(*sig->perk);
                    out.triggered.back().slots = uint8_t(1u << s);
                }
                out.weapons[s] = std::move(w);
            }
        }
    }

    // What the armor worn adds (its classes' budgets, before grade or Mk):
    // the armor weight below, and the health a Deflector Shield's Mk health
    // is a share of (with the base 400: a whole kit's class health, so every
    // whole Standard kit has its class's health x mark_scale).
    double armor_health = 0;
    for (const auto& [slot, item_id] : cl.gear_ids) {
        if (const ItemInstance* inst = find_inst(item_id)) {
            if (const ItemDef* def = find(inst->def_id);
                def && def->kind == ItemKind::armor && item_fits_slot(*def, slot, false)) {
                armor_health += armor_budget(def->armor_class).health * armor_slot_share(slot);
            }
        }
    }
    const double shield_reference = mark_reference_base_health + armor_health;
    std::vector<std::string> armor_classes;
    for (const auto& [slot, item_id] : cl.gear_ids) {
        if (const ItemInstance* inst = find_inst(item_id)) {
            if (const ItemDef* def = find(inst->def_id); def && item_fits_slot(*def, slot, false)) {
                // Armor and Deflector Shields: their stats at their grade,
                // their Mk health on them (resolve_gear).
                if (def->kind == ItemKind::armor || def->kind == ItemKind::deflector_shield) {
                    out.gear.push_back(
                        resolve_gear(tuned(*def, *inst), inst->grade, inst->mark, false, shield_reference));
                }
                // Jewelry: its modifiers, as they are (no grade or Mk).
                if (def->kind == ItemKind::jewelry && !def->modifiers.empty()) {
                    out.gear.push_back(Gear{def->id, slot, def->modifiers});
                }
                // Worn non-line clothing with its own modifiers (backpacks,
                // Unarmored signature pieces, iconic species pieces): as they
                // are, alongside its Tailor's grade (below).
                if (def->kind == ItemKind::clothing && !def->modifiers.empty() && !is_line_garb(*def)) {
                    out.gear.push_back(Gear{def->id, slot, def->modifiers});
                }
                // Clothing is worn too: it counts toward being unarmored.
                if (def->kind == ItemKind::armor) {
                    armor_classes.push_back(def->armor_class);
                } else if (def->kind == ItemKind::clothing) {
                    if (slot != back_slot) armor_classes.emplace_back("none");
                    const bool couture = item_json_field(inst->color_json, "couture") == "1";
                    if (is_line_garb(*def)) {
                        // Doctor's or Force garb: its stats at its grade and Mk
                        // (a Force piece's are dropped for a wearer the Force
                        // isn't open to: force_garb_gear).
                        Gear g = resolve_gear(*def, inst->grade, inst->mark, couture);
                        if (def->garb_line == "force") g.name = std::string(force_garb_gear) + def->id;
                        if (!g.modifiers.empty()) out.gear.push_back(std::move(g));
                    } else {
                        // A Tailor's graded clothing (trade garb too): stamina back faster (or slower).
                        const double m = clothing_stamina_mult(inst->grade, couture);
                        if (m != 1.0) out.gear.push_back(Gear{def->id, slot, {{Stat::energy_restore, 0, m}}});
                    }
                    // Trade garb: its effect, once however many pieces have it.
                    if (!def->garb.empty() && std::find(out.garb.begin(), out.garb.end(), def->garb) == out.garb.end()) {
                        out.garb.push_back(def->garb);
                    }
                }
            }
        }
    }
    out.armor_class = loadout_armor_class(armor_classes);
    out.armor_pieces = armor_classes;
    out.armor_weight = std::clamp(armor_health / armor_budget("heavy").health, 0.0, 1.0);

    // Item sets (docs/DUNGEONS.md, E5): the different pieces of each worn,
    // and every bonus that many reach.
    std::map<std::string, std::vector<std::string>, std::less<>> set_pieces;
    for (const auto& [slot, item_id] : cl.gear_ids) {
        const ItemInstance* inst = find_inst(item_id);
        const ItemDef* def = inst ? find(inst->def_id) : nullptr;
        if (def == nullptr || def->item_set.empty() || !item_fits_slot(*def, slot, false)) continue;
        std::vector<std::string>& ids = set_pieces[def->item_set];
        if (std::find(ids.begin(), ids.end(), def->id) == ids.end()) ids.push_back(def->id);
    }
    for (const auto& [set_id, ids] : set_pieces) {
        const ItemSet* set = item_set(set_id);
        if (set == nullptr) continue;
        Gear bonus{"set:" + set_id, "", {}};
        for (const ItemSetBonus& b : set->bonuses) {
            if (int(ids.size()) >= b.pieces) bonus.modifiers.push_back(b.modifier);
        }
        if (!bonus.modifiers.empty()) out.gear.push_back(std::move(bonus));
    }

    // An empty primary or sidearm slot: fists.
    for (const size_t s : {size_t(primary_slot), size_t(sidearm_slot)}) {
        if (!out.weapons[s]) out.weapons[s] = unarmed_weapon();
    }

    return out;
}

namespace {

BattleReward battle_reward(BattleReward r, uint16_t kills, uint16_t captures) {
    r.units += double(captures) * battle_capture_units;  // (its kills: paid in the match)
    r.faction_points += int64_t(kills) * 10 + int64_t(captures) * battle_capture_points;
    r.credits += int64_t(kills) * 15 + int64_t(captures) * 40;
    // Gear-Matters rules always award +15% faction points & credits.
    r.faction_points = int64_t(std::llround(double(r.faction_points) * 1.15));
    r.credits = int64_t(std::llround(double(r.credits) * 1.15));
    return r;
}

} // namespace

BattleReward compute_battle_reward(bool won, bool draw, uint16_t kills, uint16_t captures) {
    if (won) {
        return battle_reward({0, 100, 200, battle_win_units}, kills, captures);
    }
    if (draw) {
        return battle_reward({0, 60, 120, battle_draw_units}, kills, captures);
    }
    return battle_reward({0, 40, 80, battle_loss_units}, kills, captures);
}

BattleReward compute_left_battle_reward(uint16_t kills, uint16_t captures) {
    return battle_reward({}, kills, captures);
}

namespace {

std::string substitute_gender(std::string path, Gender gender) {
    const std::string rep = gender == Gender::female ? "f" : "m";
    size_t pos = 0;
    while ((pos = path.find("{g}", pos)) != std::string::npos) {
        path.replace(pos, 3, rep);
        pos += rep.size();
    }
    return path;
}

} // namespace

bool is_jetpack(const ItemDef& def) {
    return def.kind == ItemKind::weapon && def.archetype == WeaponArchetype::gadget &&
           (def.gadget == "jetpack" || def.gadget == "hero_jetpack" || def.gadget == "dark_jumppack");
}

std::string resolve_worn_models(const ItemCatalog& catalog, const CharacterLoadout& cl,
                                std::span<const ItemInstance> inventory, Species species, Gender gender) {
    // A layer's worn things by slot: only what fits there (a mount's model is
    // the vehicle it summons; it isn't worn).
    struct Worn {
        const ItemDef* def;
        const ItemInstance* inst;
    };
    const auto layer = [&](const std::map<std::string, uint64_t>& ids, bool appearance) {
        std::map<std::string, Worn> by_slot;
        for (const auto& [slot, item_id] : ids) {
            if (item_id == 0 || (!is_worn_slot(slot) && slot != full_body_slot)) continue;
            for (const ItemInstance& inst : inventory) {
                if (inst.id != item_id) continue;
                if (const ItemDef* def = catalog.find(inst.def_id); def && item_fits_slot(*def, slot, appearance)) {
                    by_slot[slot] = {def, &inst};
                }
                break;
            }
        }
        return by_slot;
    };
    const auto gear = layer(cl.gear_ids, false);
    const auto look = layer(cl.appearance_ids, true);
    // A worn thing's paint: its own scheme, else its neutral one, then its
    // dye (its values after the paint's: they win). A query string.
    const auto paint_of = [](const Worn& worn) {
        const ItemDef* def = worn.def;
        std::string paint;
        if (const auto own = def->paints.find(item_paint(*worn.inst)); own != def->paints.end()) {
            paint = own->second;
        } else if (const auto neutral = def->paints.find("neutral"); neutral != def->paints.end()) {
            paint = neutral->second;
        }
        if (const std::string dye = item_json_field(worn.inst->color_json, "dye"); !dye.empty()) {
            paint += (paint.empty() ? "" : "&") + dye;
        }
        return paint;
    };

    // A bodysuit shows in place of everything, in its paint (a Galaxies
    // body's scheme: "override:<path>?index_texture_1=3&...").
    // (Hidden: no bodysuit, the pieces show; bug report 318.)
    if (const auto it = look.find(std::string(full_body_slot));
        it != look.end() && !it->second.def->model_path.empty() &&
        !cl.appearance_hidden.contains(std::string(full_body_slot))) {
        const std::string paint = paint_of(it->second);
        return "override:" + substitute_gender(it->second.def->model_path, gender) + (paint.empty() ? "" : "?" + paint);
    }

    std::map<std::string, Worn> shown = gear;
    for (const auto& [slot, worn] : look) shown[slot] = worn;
    // A slot hidden in the override shows nothing, the gear's piece or the
    // override's: the body under it shows (a hidden robe covers nothing).
    for (const std::string& slot : cl.appearance_hidden) shown.erase(slot);
    // A jetpack in the tactical slot takes the back: nothing else shows there.
    const ItemDef* jetpack = nullptr;
    if (cl.secondary_id != 0) {
        for (const ItemInstance& inst : inventory) {
            if (inst.id != cl.secondary_id) continue;
            if (const ItemDef* def = catalog.find(inst.def_id); def != nullptr && is_jetpack(*def)) jetpack = def;
            break;
        }
    }
    if (jetpack != nullptr) shown.erase(std::string(back_slot));
    // Whether the body shows a piece: any where it shows the slot; one cut for
    // this species (a Wookiee's own shirt) anywhere.
    const auto body_shows = [&](const ItemDef& def, const std::string& slot) {
        return species_shows_slot(species, slot) || (!def.species.empty() && species_can_use(def, species));
    };
    std::set<std::string> covered;  // under a robe or a dress
    for (const auto& [slot, worn] : shown) {
        if (body_shows(*worn.def, slot)) covered.insert(worn.def->covers.begin(), worn.def->covers.end());
    }
    std::string out;
    for (const auto& [slot, worn] : shown) {
        if (covered.contains(slot)) continue;
        const ItemDef* def = worn.def;
        std::string path = def->model_path;
        std::string paint = paint_of(worn);  // (on each model)
        // A body that doesn't show the piece: its species' own of its class.
        if (!body_shows(*def, slot)) {
            const SpeciesArmorLook* own =
                def->kind == ItemKind::armor ? catalog.species_look(species, def->armor_class, slot) : nullptr;
            path = own ? own->model_path : "";
            paint.clear();
        }
        if (path.empty()) continue;
        std::stringstream models(substitute_gender(path, gender));
        for (std::string model; std::getline(models, model, ',');) {
            if (!out.empty()) out += ',';
            out += paint.empty() ? model : model + "?" + paint;
        }
    }
    if (jetpack != nullptr && !jetpack->back_prop.empty()) {
        out += (out.empty() ? "prop:" : ",prop:") + jetpack->back_prop;
    }
    return out;
}

const SpeciesArmorLook* ItemCatalog::species_look(Species species, std::string_view armor_class,
                                                  std::string_view slot) const {
    for (const SpeciesArmorLook& look : species_looks_) {
        if (look.species == species && look.armor_class == armor_class && look.slot == slot) return &look;
    }
    return nullptr;
}

std::vector<std::string_view> starter_clothes(Species species) {
    switch (species) {
    case Species::wookiee: return {"cloth_shirt_wke_s01", "cloth_skirt_wke_s01"};
    case Species::ithorian: return {"cloth_shirt_ith_s01", "cloth_pants_ith_s01"};
    default: return {"cloth_shirt_tunic", "cloth_pants_cargo", "cloth_boots_leather"};
    }
}

const std::vector<StarterOption>& starter_primaries() {
    static const std::vector<StarterOption> options{
        {"carbine", "Carbine", {{"primary", "wp_rifle_e11"}}},
        {"rifle", "Rifle", {{"primary", "wp_rifle_laser_light"}}},
        {"scattergun", "Scattergun", {{"primary", "wp_rifle_sg82"}}},
        {"sniper", "Sniper Rifle", {{"primary", "wp_rifle_dlt20a"}}},
        {"launcher", "Rocket Launcher", {{"primary", "wp_heavy_shoulder_launcher"}}},
        {"melee", "Melee", {{"primary", "wp_melee_vibrolance"}}},
    };
    return options;
}

const std::vector<StarterOption>& starter_armors() {
    static const std::vector<StarterOption> options{
        {"unarmored", "Unarmored", {}},
        // The basic set of each weight (city_quartermasters.ini [basic]):
        // Padded, Bone and Chitin since 2026-12-24.
        {"light", "Light Armor",
         {{"helmet", "armor_padded_helmet"}, {"chest", "armor_padded_chest"}, {"leggings", "armor_padded_leggings"},
          {"boots", "armor_padded_boots"}, {"gloves", "armor_padded_gloves"}, {"biceps", "armor_padded_biceps"},
          {"bracers", "armor_padded_bracers"}, {"belt", "armor_padded_belt"}}},
        {"medium", "Medium Armor",
         {{"helmet", "armor_bone_helmet"}, {"chest", "armor_bone_chest"}, {"leggings", "armor_bone_leggings"},
          {"boots", "armor_bone_boots"}, {"gloves", "armor_bone_gloves"}, {"biceps", "armor_bone_biceps"},
          {"bracers", "armor_bone_bracers"}}},
        {"heavy", "Heavy Armor",
         {{"helmet", "armor_chitin_helmet"}, {"chest", "armor_chitin_chest"}, {"leggings", "armor_chitin_leggings"},
          {"boots", "armor_chitin_boots"}, {"gloves", "armor_chitin_gloves"}, {"biceps", "armor_chitin_biceps"},
          {"bracers", "armor_chitin_bracers"}}},
    };
    return options;
}

const std::vector<StarterOption>& starter_sidearms() {
    static const std::vector<StarterOption> options{
        {"pistol", "Pistol", {{"sidearm", "wp_pistol_dh17"}}},
        {"vibroblade", "Vibroblade", {{"sidearm", "wp_melee_vibroblade"}}},
    };
    return options;
}

namespace {
bool has_option(const std::vector<StarterOption>& options, std::string_view id) {
    return std::any_of(options.begin(), options.end(), [&](const StarterOption& o) { return o.id == id; });
}
} // namespace

StarterChoice parse_starter_choice(std::string_view text) {
    StarterChoice out;
    std::vector<std::string> parts;
    std::string part;
    for (const char c : text) {
        if (c == ',') {
            parts.push_back(std::move(part));
            part.clear();
        } else if (c != ' ') {
            part += char(std::tolower(uint8_t(c)));
        }
    }
    parts.push_back(std::move(part));
    if (parts.size() > 0 && has_option(starter_primaries(), parts[0])) out.primary = parts[0];
    if (parts.size() > 1 && has_option(starter_armors(), parts[1])) out.armor = parts[1];
    if (parts.size() > 2 && has_option(starter_sidearms(), parts[2])) out.sidearm = parts[2];
    out.chosen = !text.empty();
    return out;
}

std::string format_starter_choice(const StarterChoice& choice) {
    return choice.primary + "," + choice.armor + "," + choice.sidearm;
}

std::string take_starter_choice(std::string& appearance) {
    // The creator writes it as JSON.stringify does: "starter":"a,b,c", with
    // a comma before or after it. Only those characters, so no escapes.
    static constexpr std::string_view key = "\"starter\":\"";
    const size_t at = appearance.find(key);
    if (at == std::string::npos) return {};
    const size_t from = at + key.size();
    const size_t end = appearance.find('"', from);
    if (end == std::string::npos) return {};
    std::string text = appearance.substr(from, end - from);
    if (text.find_first_not_of("abcdefghijklmnopqrstuvwxyz,") != std::string::npos) return {};
    // Out with it, and one comma beside it.
    size_t cut_from = at, cut_to = end + 1;
    if (cut_to < appearance.size() && appearance[cut_to] == ',') {
        ++cut_to;
    } else if (cut_from > 0 && appearance[cut_from - 1] == ',') {
        --cut_from;
    }
    appearance.erase(cut_from, cut_to - cut_from);
    return text;
}

std::string plain_clothes(const ItemCatalog& catalog, Species species, Gender gender) {
    std::string out;
    for (const std::string_view id : starter_clothes(species)) {
        const ItemDef* def = catalog.find(id);
        if (def == nullptr || def->model_path.empty()) continue;
        if (!species_shows_slot(species, def->slot) && def->species.empty()) continue;
        if (!out.empty()) out += ',';
        out += substitute_gender(def->model_path, gender);
    }
    return out;
}

} // namespace swbfo::core
