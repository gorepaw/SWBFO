// Weapon signatures (docs/WEAPONS.md, Signatures): what makes Battlefront II's
// award, hero and special unit weapons their own now that they hit about as
// hard as standard issue. Each weapon's damage a second against its kind's
// standard issue, the shipped [signature]s doing what they say on a server,
// a trainer's perks leaving them be, and a loadout carrying them over the wire.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

const ItemCatalog& catalog() {
    static const ItemCatalog loaded = [] {
        ItemCatalog c;
        c.load("game/items/swg_catalog.ini", "game/imported_assets/items");
        return c;
    }();
    return loaded;
}

// (A server with one keeps timed effects.)
const SpecialistBook& specialists() {
    static const SpecialistBook loaded = [] {
        SpecialistBook b;
        b.load("game/professions/specialists.ini");
        return b;
    }();
    return loaded;
}

// The shipped signature `id`, for the primary's slot.
TriggeredPerk shipped(std::string_view id, int slot = primary_slot) {
    const WeaponSignature* s = catalog().signature(id);
    CHECK(s != nullptr && s->perk.has_value());
    TriggeredPerk p = s && s->perk ? *s->perk : TriggeredPerk{};
    p.slots = uint8_t(1u << slot);
    return p;
}

// A second of firing, every pellet landing (the wiki's figure).
double dps(const WeaponDef& w) {
    const double hit = w.damage * std::max(1, w.shots_per_salvo) + w.explosion_damage;
    double delay = full_rate_shot_time(w);
    if (w.rounds_per_clip > 0 && w.rounds_per_clip < 3) delay += w.reload_time / w.rounds_per_clip;
    return hit * (1 + w.crit_chance * (w.crit_multiplier - 1)) / delay;
}

// Award and unit weapons within 10% of standard issue, heroes' within 20%
// (the owner, 2026-12-30).
void test_near_standard() {
    if (!std::filesystem::exists("game/imported_assets/items")) return;  // (an install's export: not in the repo)
    struct Case {
        const char* id;
        const char* standard;
        double over;
    };
    std::vector<Case> cases{
        {"wp_bf2_cis_award_wrist_blaster", "wp_bf2_all_rifle", 1.10}, {"wp_bf2_hero_boba_rifle", "wp_bf2_all_rifle", 1.20},
        {"wp_bf2_hero_jango_pistol", "wp_bf2_imp_pistol", 1.20},      {"wp_bf2_hero_han_pistol", "wp_bf2_imp_pistol", 1.20},
        {"wp_bf2_hero_leia_pistol", "wp_bf2_imp_pistol", 1.20},       {"wp_bf2_gar_targetpistol", "wp_bf2_imp_pistol", 1.12},
        {"wp_bf2_hero_chewbacca_launcher", "wp_bf2_imp_rocket_launcher", 1.0}};
    std::vector<std::string> ids;
    ids.reserve(20);
    for (const char* side : {"rep", "cis", "imp", "all"}) {
        const std::string award = std::string("wp_bf2_") + side + "_award_";
        for (const auto& [kind, standard] : {std::pair{"pistol", "wp_bf2_imp_pistol"}, {"rifle", "wp_bf2_all_rifle"},
                                             {"sniper_rifle", "wp_bf2_imp_sniper_rifle"}, {"shotgun", "wp_bf2_imp_shotgun"},
                                             {"rocket_launcher", "wp_bf2_imp_rocket_launcher"}}) {
            cases.push_back({ids.emplace_back(award + kind).c_str(), standard, 1.10});
        }
    }
    for (const Case& c : cases) {
        const ItemDef* def = catalog().find(c.id);
        const ItemDef* std_def = catalog().find(c.standard);
        CHECK(def != nullptr && std_def != nullptr);
        if (def == nullptr || std_def == nullptr) continue;
        const double mine = dps(catalog().resolve_weapon(*def, ItemGrade::standard, 0));
        const double theirs = dps(catalog().resolve_weapon(*std_def, ItemGrade::standard, 0));
        const bool ok = mine <= theirs * c.over + 0.5 && mine >= theirs * 0.75;
        std::printf("%-34s %6.1f a second, %.2f of %s%s\n", c.id, mine, mine / theirs, c.standard, ok ? "" : "  OVER/UNDER");
        CHECK(ok);
        CHECK(!def->signature.empty() || std::string_view(c.id) == "wp_bf2_gar_targetpistol");
    }
    // The droideka's near the heavy repeaters'; the steered rockets steer, and
    // blow up as their side's own do.
    const auto resolved = [&](const char* id) { return catalog().resolve_weapon(*catalog().find(id), ItemGrade::standard, 0); };
    CHECK(near(dps(resolved("wp_bf2_cis_droideka_repeater")), 440, 1));
    const WeaponDef steered = resolved("wp_bf2_imp_award_rocket_launcher"), plain = resolved("wp_bf2_imp_rocket_launcher");
    CHECK(steered.guided && !plain.guided && near(steered.damage, plain.damage) &&
          near(steered.explosion_damage, plain.explosion_damage) && steered.explosion_damage > 0 &&
          near(steered.bolt_speed, 45) && steered.bolt_acceleration == 0);
    const WeaponDef beam = resolved("wp_bf2_imp_award_sniper_rifle");
    CHECK(beam.pierces >= 2 && near(beam.pierced_damage, 0.5) && beam.damage < 500);  // (no longer kills in one body shot)
    // The Bulldog: less to soldiers, the same to vehicles.
    const WeaponDef dog = resolved("wp_bf2_cis_bulldog");
    CHECK(near(dog.damage * dog.vehicle_factor, 100, 0.1));
}

// A trainer's perks are put on a loadout again and again: its weapons' own stay.
void test_kept_with_perks() {
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    Loadout lo;
    WeaponDef rifle;
    rifle.archetype = "rifle_auto";
    lo.weapons = {rifle, std::nullopt, std::nullopt};
    lo.triggered = {shipped("focused_burst")};
    ProfessionProgress known{"rifles", book.xp_for_level(100)};
    known.perks = {"rifles_braced", "rifles_rhythm"};
    for (int i = 0; i < 2; ++i) {
        apply_profession_perks(lo, book, std::vector<ProfessionProgress>{known});
        CHECK(lo.triggered.size() == 3);
        CHECK(std::count_if(lo.triggered.begin(), lo.triggered.end(),
                            [](const TriggeredPerk& p) { return p.id == "sig_focused_burst"; }) == 1);
    }
    apply_profession_perks(lo, book, std::vector<ProfessionProgress>{});  // all unlearned
    CHECK(lo.triggered.size() == 1 && lo.triggered[0].signature);
}

// Planted (the droideka's): standing still tightens it, a step loosens it.
void test_planted() {
    WeaponDef gun;
    gun.yaw_spread = gun.pitch_spread = 1;
    Loadout lo;
    lo.weapons = {gun, gun, std::nullopt};
    lo.triggered = {shipped("planted")};
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    const CharacterStats base;
    MoveState st;
    reset_loadout(st, lo, base);
    uint32_t seq = 0;
    const auto hold = [&](double seconds, int forward) {
        for (int i = 0; i < int(seconds * 30 + 0.5); ++i) {
            MoveInput in;
            in.sequence = ++seq;
            in.forward = int8_t(forward);
            simulate_character(st, in, true, world, lo, base, 1.0 / 30.0);
        }
    };
    hold(0.3, 0);
    CHECK(near(perk_handling(lo, st, 0).spread, 1));
    hold(0.4, 0);
    CHECK(near(perk_handling(lo, st, 0).spread, 0.4) && near(perk_handling(lo, st, 0).bloom, 0.4));
    CHECK(near(perk_handling(lo, st, 1).spread, 1));  // its own slot alone
    hold(0.2, 127);
    CHECK(near(perk_handling(lo, st, 0).spread, 1));
}

void test_on_a_server() {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, {2, 1}};
    ServerConfig config;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    config.specialists = &specialists();
    GameServer server(srv_link, world, config);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Tester"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.6);
    CHECK(client.status() == GameClient::Status::connected);
    const uint32_t me = client.entity_id();
    const auto health = [&](uint32_t npc) {
        const auto info = server.npc_info(npc);
        return info ? info->health : -1.0;
    };
    GameServer::NpcCombatSpec dummy;
    dummy.actor_kind = 2;
    dummy.passive = true;
    dummy.max_health = 1000;
    const auto along = [&](double yaw, double distance) {
        const Vec3 at = server.state_of(me)->position;
        return Vec3{at.x - std::sin(yaw) * distance, at.y, at.z - std::cos(yaw) * distance};
    };
    const auto fire_once = [&](double yaw, double pitch = -0.05, int weapon = 0) {
        GameClient::Controls c;
        c.yaw = yaw;
        c.pitch = pitch;
        c.fire = true;
        c.weapon = uint8_t(weapon);
        client.set_input(c);
        run(2.0 / 30.0);
        c.fire = false;
        client.set_input(c);
        run(1.0);
    };
    WeaponDef gun;
    gun.archetype = "pistol";
    gun.damage = 30;
    gun.shot_delay = 1.0;
    gun.yaw_spread = gun.pitch_spread = gun.spread_per_shot = 0;
    gun.bolt_gravity = 0;
    const auto arm = [&](Loadout lo, std::vector<TriggeredPerk> perks, std::vector<StatModifier> gear = {}) {
        lo.name = "Test";
        lo.triggered = std::move(perks);
        if (!gear.empty()) lo.gear.push_back({"gear", "", std::move(gear)});
        server.set_player_loadouts(me, {lo});
        run(0.2);
    };
    Loadout one;
    one.weapons[primary_slot] = gun;
    const auto effect = [&](std::string_view id) {
        const auto& all = client.specialist().effects;
        return std::any_of(all.begin(), all.end(), [&](const net::EffectStatus& e) { return e.id == id; });
    };

    // Shoots First: the opening shot half again as hard, those after it not.
    arm(one, {shipped("shoots_first")});
    // (The loadout's own client has it, its HUD's name with it.)
    CHECK(!client.custom_loadouts().empty() && client.custom_loadouts()[0].triggered.size() == 1 &&
          client.custom_loadouts()[0].triggered[0].name == "Shoots First" &&
          client.custom_loadouts()[0].triggered[0].signature);
    const uint32_t greedo = server.add_combat_npc("Greedo", along(0.5, 6), 0, 0, dummy);
    fire_once(0.5);
    CHECK(near(health(greedo), 955, 1e-6));
    fire_once(0.5);
    CHECK(near(health(greedo), 925, 1e-6));
    const uint32_t quicker = server.add_combat_npc("Quicker", along(1.0, 6), 0, 0, dummy);
    server.npc_melee(quicker, me, 5, DamageType::laser);
    fire_once(1.0);
    CHECK(near(health(quicker), 970, 1e-6));  // (they hurt it first)
    run(10.5);
    fire_once(1.0);
    CHECK(near(health(quicker), 925, 1e-6));  // (long enough since)

    // Quick Draw: the first shot once it's drawn, and 5 s until the next.
    {
        Loadout two = one;
        two.weapons[1] = gun;
        arm(two, {shipped("quick_draw", 1)});
        const uint32_t t = server.add_combat_npc("Drawn on", along(-0.5, 6), 0, 0, dummy);
        double left = 1000;
        const auto shot = [&](int weapon) {
            GameClient::Controls c;
            c.yaw = -0.5;
            c.weapon = uint8_t(weapon);
            client.set_input(c);
            run(1.0);  // (swapped to)
            fire_once(-0.5, -0.05, weapon);
            const double did = left - health(t);
            left = health(t);
            return did;
        };
        CHECK(near(shot(0), 30, 1e-6));
        CHECK(near(shot(1), 30 * gun.crit_multiplier, 1e-6));
        CHECK(near(shot(1), 30, 1e-6));  // already in hand
        CHECK(near(shot(0), 30, 1e-6));  // another weapon's draw isn't
        run(5);
        CHECK(near(shot(1), 30 * gun.crit_multiplier, 1e-6));
        shot(0);
        CHECK(near(shot(1), 30, 1e-6));  // drawn again too soon
    }
    // Focused Burst: all three on one target mark it.
    {
        WeaponDef burst = gun;
        burst.salvo_count = 3;
        burst.salvo_delay = 0.08;
        Loadout lo;
        lo.weapons[primary_slot] = burst;
        const uint32_t t = server.add_combat_npc("Focused", along(-1.0, 6), 0, 0, dummy);
        const auto marked = [&] {
            const net::FieldState field = server.field_state_for(me);
            return std::any_of(field.marks.begin(), field.marks.end(), [&](const net::FieldMark& m) { return m.entity == t; });
        };
        arm(one, {shipped("focused_burst")});
        for (int i = 0; i < 3; ++i) fire_once(-1.0);  // three shots, no burst
        CHECK(near(health(t), 910, 1e-6) && !marked());
        arm(lo, {shipped("focused_burst")});
        fire_once(-1.0);
        CHECK(near(health(t), 820, 1e-6) && marked());
    }
    // Piercing Beam: half as hard past the first body, each time.
    {
        WeaponDef beam = gun;
        beam.pierces = 2;
        beam.pierced_damage = 0.5;
        Loadout lo;
        lo.weapons[primary_slot] = beam;
        arm(lo, {});
        const uint32_t a = server.add_combat_npc("Front", along(1.6, 6), 0, 0, dummy);
        const uint32_t b = server.add_combat_npc("Behind", along(1.6, 8.5), 0, 0, dummy);
        fire_once(1.6);
        CHECK(near(health(a), 970, 1e-6) && near(health(b), 985, 1e-6));
    }
    // Bounty Collected, Refuel: a kill's.
    {
        GameServer::NpcCombatSpec frail = dummy;
        frail.max_health = 1;
        const uint32_t brute = server.add_combat_npc("Brute", along(3.0, 30), 0, 0, dummy);
        Loadout lo = one;
        WeaponDef jet;
        jet.projectile = Projectile::jet;
        jet.jet_hover = true;
        jet.jet_fuel_recharge = 0;
        jet.jet_fuel_min = 0.24;
        lo.weapons[size_t(secondary_slot)] = jet;
        arm(lo, {shipped("bounty_collected"), shipped("refuel")}, {{Stat::shield_capacity, 100, 1}, {Stat::shield_recharge, 50, 1}});
        run(9);  // (it starts empty)
        server.npc_melee(brute, me, 60, DamageType::laser);
        const double before = server.shield_of(me);
        MoveState st = *server.state_of(me);
        st.combat.weapons[size_t(secondary_slot)].heat = 0.9f;
        server.set_state(me, st);
        server.add_combat_npc("Bounty", along(2.2, 6), 0, 0, frail);
        fire_once(2.2);
        std::printf("shield %.1f -> %.1f, tank %.2f\n", before, server.shield_of(me),
                    1 - server.state_of(me)->combat.weapons[size_t(secondary_slot)].heat);
        CHECK(before < 75 && near(server.shield_of(me), before + 25, 1e-6));
        CHECK(near(server.state_of(me)->combat.weapons[size_t(secondary_slot)].heat, 0.65, 0.02));
    }
    // Rallying Shot: a headshot's alone.
    {
        arm(one, {shipped("rallying_shot")}, {{Stat::shield_capacity, 100, 1}});
        GameServer::NpcCombatSpec thug = dummy;
        thug.actor_kind = 3;  // (a person: creatures have no head to hit)
        server.add_combat_npc("Rallied on", along(-1.6, 6), 0, 0, thug);
        fire_once(-1.6, -0.12);
        CHECK(!effect("perk:sig_rallying_shot"));
        fire_once(-1.6, 0.0);
        CHECK(effect("perk:sig_rallying_shot"));
    }
    // The shotguns' bleed and the Bulldog's slow, as shipped but sure to land.
    if (std::filesystem::exists("game/imported_assets/items")) {
        const auto carried = [&](const char* id) { return catalog().resolve_weapon(*catalog().find(id), ItemGrade::standard, 0); };
        for (const char* id : {"wp_bf2_rep_award_shotgun", "wp_bf2_cis_award_shotgun", "wp_bf2_imp_award_shotgun", "wp_bf2_all_award_shotgun"}) {
            const WeaponDef shotgun = carried(id);
            CHECK(shotgun.hit_effect && shotgun.hit_effect->id == "bleeding" && shotgun.hit_effect->chance > 0);
        }
        Loadout held;
        held.weapons[primary_slot] = carried("wp_bf2_imp_award_shotgun");
        if (held.weapons[primary_slot]->hit_effect) held.weapons[primary_slot]->hit_effect->chance = 1;
        arm(held, {});
        GameServer::NpcCombatSpec sturdy = dummy;
        sturdy.max_health = 5000;
        const uint32_t bled = server.add_combat_npc("Bled", along(2.6, 4), 0, 0, sturdy);
        fire_once(2.6);
        const double struck = health(bled);
        run(2);
        std::printf("bleeding: %.0f -> %.0f\n", struck, health(bled));
        CHECK(struck < 5000 && near(struck - health(bled), 12, 3));

        held.weapons[primary_slot] = carried("wp_bf2_cis_bulldog");
        const auto slows = [](const HitEffect& h) {
            return std::any_of(h.modifiers.begin(), h.modifiers.end(),
                               [](const StatModifier& m) { return m.stat == Stat::run_speed && m.multiply < 0.75; });
        };
        std::optional<HitEffect>& slow = held.weapons[primary_slot]->hit_effect;
        CHECK(slow && slow->id == "concussed" && slows(*slow));
        if (slow) {  // (a trickle of damage shows the blast gave it)
            slow->chance = 1;
            slow->damage_per_second = 20;
            slow->duration = 4;
        }
        arm(held, {});
        const uint32_t dazed = server.add_combat_npc("Slowed", along(3.1, 8), 0, 0, sturdy);
        fire_once(3.1);
        const double blasted = health(dazed);
        run(1);
        std::printf("the Bulldog's effect: %.0f -> %.0f\n", blasted, health(dazed));
        CHECK(blasted < 5000 && near(blasted - health(dazed), 20, 3));
    }
    client.disconnect();
    run(0.1);
}

// Bowl Over (Chewbacca's launcher): a direct hit on an enemy's ground vehicle
// slows it for a moment, its driver's the slow; an ally's never.
void test_bowl_over() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    VehicleClass tank;
    tank.name = "test_tank";
    tank.label = "Tank";
    tank.max_health = 100000;
    tank.forward_speed = tank.max_speed = 10;
    tank.acceleration = 40;
    tank.bounds_min = {-2, 0, -3};
    tank.bounds_max = {2, 2.5, 3};
    tank.loadout.weapons = {std::nullopt, std::nullopt, std::nullopt};
    WeaponDef launcher;
    launcher.archetype = "heavy_launcher";
    launcher.damage = 10;
    launcher.shot_delay = 1;
    launcher.yaw_spread = launcher.pitch_spread = launcher.spread_per_shot = 0;
    launcher.bolt_gravity = 0;
    launcher.bolt_speed = 200;
    Loadout armed;
    armed.name = "Launcher";
    armed.weapons = {launcher, std::nullopt, std::nullopt};
    armed.triggered = {shipped("bowl_over")};
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {armed}, "all"};
    field.min_x = field.min_z = -190;
    field.max_x = field.max_z = 190;
    field.posts = {{.name = "Theirs", .position = {0, 0, -30}, .owner = 0},
                   {.name = "Ours", .position = {0, 0, 30}, .owner = 1}};
    field.warmup = 0.1;
    field.vehicles = {tank};
    field.vehicle_spawns = {VehicleSpawn{.name = "tank", .position = {0, 0, -20}, .post = 0, .vehicle = {0, -1}}};
    net::LoopbackHub hub;
    net::LoopbackLink srv{hub, {1, 1}}, link_a{hub, {2, 1}}, link_b{hub, {3, 1}};
    ServerConfig config;
    config.battlefield = field;
    config.specialists = &specialists();
    GameServer server(srv, world, config);
    const auto client_config = [&](const char* name, int team) {
        ClientConfig c{.server = {1, 1}, .name = name};
        c.team = team;
        c.battlefield = field;
        return c;
    };
    GameClient driver(link_a, world, client_config("Driver", 0)), wookiee(link_b, world, client_config("Wookiee", 1));
    double now = 0;
    const auto run = [&](double seconds, auto&& steer) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            steer();
            server.update(now);
            driver.update(now);
            wookiee.update(now);
        }
    };
    const auto idle = [] {};
    run(0.4, idle);
    CHECK(driver.self().team == 0 && wookiee.self().team == 1);
    Loadout plain;
    plain.name = "Driver";
    server.set_player_loadouts(driver.entity_id(), {plain});
    server.set_player_loadouts(wookiee.entity_id(), {armed});
    driver.request_spawn(0, 0);
    wookiee.request_spawn(0, 1);
    run(0.6, idle);
    CHECK(!driver.vehicles().empty());
    if (driver.vehicles().empty()) return;
    const Vec3 at = driver.vehicles()[0].position;
    run(3, [&] {
        const Vec3 d = at - driver.predicted().position;
        driver.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
    });
    run(0.1, [&] { driver.set_input({.use = true}); });
    run(0.3, [&] { driver.set_input({}); });
    CHECK(driver.self().state.vehicle >= 0);
    const auto slowed = [&] {
        const auto& all = driver.specialist().effects;
        return std::any_of(all.begin(), all.end(), [](const net::EffectStatus& e) { return e.id == "perk:sig_bowl_over"; });
    };
    const auto metres = [&](double seconds) {  // driven in that long
        const Vec3 from = driver.vehicles()[0].position;
        run(seconds, [&] { driver.set_input({.forward = 1.0}); });
        return (driver.vehicles()[0].position - from).length();
    };
    metres(1);
    const double usual = metres(1);
    CHECK(!slowed());
    // The Wookiee, at its side, fires into it.
    const Vec3 hull = driver.vehicles()[0].position;
    MoveState st = *server.state_of(wookiee.entity_id());
    st.position = hull + Vec3{12, 0, 0};
    st.velocity = {};
    server.set_state(wookiee.entity_id(), st);
    run(0.3, [&] { driver.set_input({}); });
    const Vec3 d = driver.vehicles()[0].position - server.state_of(wookiee.entity_id())->position;
    const double yaw = std::atan2(-d.x, -d.z);
    run(0.1, [&] { wookiee.set_input({.yaw = yaw, .pitch = -0.03, .fire = true}); });
    run(0.3, [&] { wookiee.set_input({.yaw = yaw}); });
    CHECK(slowed());
    const double hit = metres(1);
    std::printf("bowl over: %.1f m in a second, %.1f slowed\n", usual, hit);
    CHECK(usual > 5 && hit < usual * 0.6);
    run(2, idle);
    CHECK(!slowed());
}

} // namespace

int main() {
    try {
        test_near_standard();
        test_kept_with_perks();
        test_planted();
        test_on_a_server();
        test_bowl_over();
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        return 1;
    }
    return swbfo::test::finish("signature_test");
}
