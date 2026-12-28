// Ships (docs/SHIPS.md): parts' modifiers and grades, derived classes, ship
// loadouts kept and sent, the hangars' loaners and pads, and summoning.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <numbers>
#include <set>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

namespace swbfo::core {
namespace {

bool near(double a, double b, double eps = 1e-3) { return std::abs(a - b) <= eps; }

VehicleClass flyer(const std::string& name, double half_width, double half_length, bool seats = false) {
    VehicleClass v;
    v.name = name;
    v.label = name;
    v.kind = VehicleKind::flyer;
    v.max_health = 2000;
    v.min_speed = 30;
    v.max_speed = 90;
    v.boost_speed = 140;
    v.turn_rate = 1.0;
    v.pitch_rate = 1.2;
    v.energy_restore = 8;
    v.landed_height = 0.5;
    v.bounds_min = {-half_width, -1, -half_length};
    v.bounds_max = {half_width, 2, half_length};
    WeaponDef cannon;
    cannon.name = name + "_cannon";
    cannon.projectile = Projectile::bolt;
    cannon.damage = 250;
    cannon.shot_delay = 0.2;
    cannon.heat_per_shot = 0.05;
    cannon.bolt_speed = 800;
    cannon.bolt_life = 1.5;
    WeaponDef torpedo;
    torpedo.name = name + "_torpedo";
    torpedo.projectile = Projectile::missile;
    torpedo.damage = 1600;
    torpedo.rounds_per_clip = 6;
    torpedo.reload_time = 5;
    v.loadout.weapons = {cannon, torpedo, std::nullopt};
    if (seats) {
        VehicleSeat seat;
        seat.name = "gunner";
        seat.loadout.weapons = {cannon, std::nullopt, std::nullopt};
        v.seats.push_back(seat);
    }
    return v;
}

void test_part_mods_and_derived_class() {
    ItemDef engine;
    engine.id = "ship_engine";
    engine.kind = ItemKind::ship_part;
    engine.slot = "engine";
    engine.ship.speed = 1.09;
    engine.ship.turn = 1.12;
    ItemInstance inst;
    inst.def_id = engine.id;

    // Standard: as written; Exceptional: half again the bonus; Flawed: half.
    inst.grade = ItemGrade::standard;
    CHECK(near(ship_part_mods(engine, inst).speed, 1.09));
    inst.grade = ItemGrade::exceptional;
    CHECK(near(ship_part_mods(engine, inst).speed, 1.135));
    inst.grade = ItemGrade::flawed;
    CHECK(near(ship_part_mods(engine, inst).turn, 1.06));

    // A trade-off isn't graded away: a Heavy Cannon's slower fire stays.
    ItemDef heavy;
    heavy.kind = ItemKind::ship_part;
    heavy.slot = "weapon";
    heavy.ship.damage = 1.15;
    heavy.ship.fire_rate = 0.87;
    heavy.ship.cannons = true;
    inst.grade = ItemGrade::exceptional;
    const ShipMods hm = ship_part_mods(heavy, inst);
    CHECK(near(hm.damage, 1.225));
    CHECK(near(hm.fire_rate, 0.87));

    // An Armor part built with Reinforced Hulls gives more hull.
    ItemDef armor;
    armor.kind = ItemKind::ship_part;
    armor.slot = "armor";
    armor.ship.hull = 1.2;
    inst.grade = ItemGrade::standard;
    inst.color_json = R"({"hull":"0.9"})";
    CHECK(near(ship_part_mods(armor, inst).hull, 1.2 / 0.9));
    inst.color_json = "{}";

    // Marks (docs/SHIPS.md, Part 2): power times the mark's scale, a tenth a
    // mark; handling's gain over stock likewise; sidegrades as they are. Then
    // the grade scales what that improves over stock.
    ItemDef cannon;
    cannon.kind = ItemKind::ship_part;
    cannon.slot = "weapon";
    cannon.ship.damage = 1.0;
    cannon.ship.cannons = true;
    ItemInstance marked;
    marked.mark = 7;
    CHECK(near(ship_part_mods(cannon, marked).damage, 1.7));
    marked.grade = ItemGrade::flawed;
    CHECK(near(ship_part_mods(cannon, marked).damage, 1.35));  // half of the 70% over stock
    marked.grade = ItemGrade::standard;
    marked.mark = 0;
    CHECK(near(ship_part_mods(cannon, marked).damage, 1.0));
    marked.mark = 10;
    const ShipMods hx = ship_part_mods(heavy, marked);
    CHECK(near(hx.damage, 2.3) && near(hx.fire_rate, 0.87));
    CHECK(near(ship_part_mods(engine, marked).speed, 1.18) && near(ship_part_mods(engine, marked).turn, 1.24));
    // Only its slot's: a Mk X engine's guns, hull and shield are stock.
    const ShipMods em = ship_part_mods(engine, marked);
    CHECK(near(em.damage, 1.0) && near(em.ordnance_damage, 1.0) && near(em.turret_damage, 1.0) && near(em.hull, 1.0) &&
          near(em.shield_recharge, 1.0) && near(em.shield, 0.0));
    CHECK(near(hx.hull, 1.0) && near(hx.speed, 1.0) && near(hx.ordnance_damage, 1.0));
    ItemDef shield_gen;
    shield_gen.kind = ItemKind::ship_part;
    shield_gen.slot = "shield";
    shield_gen.ship.shield = 0.15;
    marked.mark = 5;
    CHECK(near(ship_part_mods(shield_gen, marked).shield, 0.225) &&
          near(ship_part_mods(shield_gen, marked).shield_recharge, 1.5));
    ItemDef plating = armor;
    plating.ship.hull = 1.05;
    CHECK(near(ship_part_mods(plating, marked).hull, 1.575));

    // Parts kept from before marks: each tier becomes the part at its level's Mk.
    ItemInstance old{.id = 9, .def_id = "ship_engine_mk3", .mark = 0};
    CHECK(move_ship_part_tier(old) && old.def_id == "ship_engine" && old.mark == 5);
    old.def_id = "ship_turret_guns_mk4";
    CHECK(move_ship_part_tier(old) && old.def_id == "ship_turret_guns" && old.mark == 7);
    old.def_id = "ship_weapon_cannon_mk1";
    old.mark = 3;
    CHECK(move_ship_part_tier(old) && old.def_id == "ship_weapon_cannon" && old.mark == 0);
    old.def_id = "ship_weapon_cannon_heavy";
    CHECK(!move_ship_part_tier(old) && old.def_id == "ship_weapon_cannon_heavy");
    old.def_id = "ship_engine_mk5";
    CHECK(!move_ship_part_tier(old));

    // Derived: hull, speeds, turning and shield scale; unfitted guns go.
    const VehicleClass base = flyer("test_fighter", 3, 4);
    ShipMods m;
    m.hull = 1.2;
    m.speed = 1.1;
    m.turn = 1.1;
    m.shield = 0.2;
    m.cannons = true;
    m.damage = 1.15;
    m.fire_rate = 1.15;
    const VehicleClass d = derive_ship_class(base, m);
    CHECK(near(d.max_health, 2400));
    CHECK(near(d.max_speed, 99));
    CHECK(near(d.turn_rate, 1.1));
    CHECK(near(d.max_shield, 480));
    CHECK(d.shield_recharge > 0);
    CHECK(d.loadout.weapons[0].has_value());
    CHECK(near(d.loadout.weapons[0]->damage, 287.5));
    CHECK(near(d.loadout.weapons[0]->shot_delay, 0.2 / 1.15));
    CHECK(!d.loadout.weapons[1].has_value());  // no ordnance part: no torpedoes

    // Stock: the class as it is, guns and all, no shield.
    const VehicleClass s = derive_ship_class(base, stock_ship_mods());
    CHECK(near(s.max_health, base.max_health));
    CHECK(s.max_shield == 0);
    CHECK(s.loadout.weapons[0] && s.loadout.weapons[1]);
    CHECK(near(s.loadout.weapons[1]->damage, 1600));

    // Gunner seats: their guns are the chassis's own without a turret part,
    // a turret part's with one (the pilot's guns stay the Weapon part's).
    const VehicleClass transport = flyer("test_transport", 6, 9, true);
    CHECK(near(derive_ship_class(transport, m).seats[0].loadout.weapons[0]->damage, 250));
    ItemDef turret;
    turret.kind = ItemKind::ship_part;
    turret.slot = "turret";
    turret.ship.turret_damage = 1.2;
    turret.ship.turret_fire_rate = 1.1;
    turret.ship.turret_heat = 0.9;
    inst.grade = ItemGrade::exceptional;
    const ShipMods tm = ship_part_mods(turret, inst);
    CHECK(near(tm.turret_damage, 1.3) && near(tm.turret_fire_rate, 1.15) && near(tm.turret_heat, 0.85));
    CHECK(!tm.cannons && !tm.ordnance);
    ShipMods with = m;
    with.turret_damage = 1.2;
    with.turret_fire_rate = 1.1;
    with.turret_heat = 0.9;
    const VehicleClass dt = derive_ship_class(transport, with);
    CHECK(near(dt.seats[0].loadout.weapons[0]->damage, 300));
    CHECK(near(dt.seats[0].loadout.weapons[0]->shot_delay, 0.2 / 1.1));
    CHECK(near(dt.seats[0].loadout.weapons[0]->heat_per_shot, 0.045));
    CHECK(near(dt.loadout.weapons[0]->damage, 287.5));

    // Sent as uint16s: what both sides derive from is exactly the same.
    const ShipMods q = quantize_ship_mods(m);
    CHECK(quantize_ship_mods(q) == q);
    CHECK(near(q.speed, 1.1, 1.0 / 4096));
    CHECK(q.cannons && !q.ordnance);
    const ShipMods qt = quantize_ship_mods(with);
    CHECK(near(qt.turret_damage, 1.2, 1.0 / 4096) && near(qt.turret_fire_rate, 1.1, 1.0 / 4096) &&
          near(qt.turret_heat, 0.9, 1.0 / 4096));
}

void test_loadouts_kept_and_sent() {
    ShipLoadout a;
    a.slot_index = 0;
    a.name = "Red | Five";  // (its bar can't break the line)
    a.chassis_id = 42;
    a.part_ids = {{"weapon", 7}, {"shield", 9}};
    ShipLoadout b;
    b.slot_index = 3;
    b.name = "Ship 4";  // (the slot's old default: unnamed, admin report 279)
    b.chassis_id = 0;
    const std::vector<ShipLoadout> both{a, b};
    const std::vector<ShipLoadout> back = decode_ship_loadouts(encode_ship_loadouts(both));
    CHECK(back.size() == 2);
    CHECK(back[0].name == "Red  Five");
    CHECK(back[0].chassis_id == 42);
    CHECK(back[0].part_ids == a.part_ids);
    CHECK(back[1].slot_index == 3);
    CHECK(back[1].name.empty());
    CHECK(decode_ship_loadouts("garbage\n9|x|1|\n").empty());
    CHECK(item_in_ship_loadouts(both, 9));
    CHECK(!item_in_ship_loadouts(both, 8));

    // Over the wire: the inventory sync's ship loadouts, a snapshot's classes,
    // a vehicle's shield.
    net::InventorySync sync;
    sync.ship_loadouts = {back[0]};
    const net::Message msg = net::decode(net::encode(sync));
    const auto* got = std::get_if<net::InventorySync>(&msg);
    CHECK(got != nullptr && got->ship_loadouts == sync.ship_loadouts);

    net::Snapshot shot;
    shot.server_tick = 5;
    shot.ship_classes_sent = true;
    shot.ship_classes.push_back({20, 3, pack_ship_mods(stock_ship_mods())});
    net::VehicleState v;
    v.id = 9;
    v.shield = 120;
    v.max_shield = 400;
    shot.vehicles.push_back(v);
    const net::Message smsg = net::decode(net::encode(shot));
    const auto* sgot = std::get_if<net::Snapshot>(&smsg);
    CHECK(sgot != nullptr && sgot->ship_classes_sent && sgot->ship_classes == shot.ship_classes);
    CHECK(sgot != nullptr && sgot->vehicles.size() == 1 && sgot->vehicles[0].shield == 120.0f &&
          sgot->vehicles[0].max_shield == 400.0f);
}

void test_resolve_from_catalog() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ships_test";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_xwing\nName = X-wing Chassis\nKind = ship_chassis\nVehicle = all_fly_xwing_sc\n"
             "Faction = rebellion\nRole = fighter\n\n"
             "[item]\nId = part_cannon\nName = Laser Cannon\nKind = ship_part\nSlot = weapon\nDamage = 1.1\n\n"
             "[item]\nId = part_shield\nName = Shield\nKind = ship_part\nSlot = shield\nShield = 0.15\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    std::vector<ItemInstance> items(3);
    items[0] = {.id = 1, .def_id = "chassis_xwing"};
    items[1] = {.id = 2, .def_id = "part_cannon", .grade = ItemGrade::fine};
    items[2] = {.id = 3, .def_id = "part_shield"};
    ShipLoadout lo;
    lo.slot_index = 1;
    lo.name = "Red Five";
    lo.chassis_id = 1;
    lo.part_ids = {{"weapon", 2}, {"shield", 3}, {"engine", 3}, {"armor", 99}};  // a shield isn't an engine; 99 isn't owned
    const ShipLoadout clean = clean_ship_loadout(lo, items, catalog);
    CHECK(clean.part_ids.size() == 2);
    const auto spec = resolve_ship(lo, items, catalog);
    CHECK(spec.has_value());
    CHECK(spec->vehicle == "all_fly_xwing_sc");
    CHECK(spec->faction == "rebellion");
    CHECK(spec->role == "fighter");
    CHECK(spec->mods.cannons && !spec->mods.ordnance);
    CHECK(near(spec->mods.damage, 1.125, 1.0 / 2048));
    CHECK(near(spec->mods.shield, 0.15, 1.0 / 2048));
    lo.chassis_id = 2;  // a part isn't a chassis
    CHECK(!resolve_ship(lo, items, catalog).has_value());
    std::filesystem::remove_all(dir);
}

// A ship loadout's shown name (admin report 279): the player's, else its
// chassis's without " Chassis", else "Empty Ship"; a second on one chassis
// numbered from 2; the old default "Ship N" unnamed.
void test_loadout_names() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ships_names_test";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_vulture\nName = Vulture Droid Chassis\nKind = ship_chassis\n"
             "Vehicle = cis_fly_droidfighter_sc\nFaction = cis\nRole = fighter\n\n"
             "[item]\nId = chassis_z95\nName = Z-95 Headhunter Chassis\nKind = ship_chassis\n"
             "Vehicle = all_fly_xwing_sc\nFaction = neutral\nRole = fighter\n\n"
             "[item]\nId = part_cannon\nName = Laser Cannon\nKind = ship_part\nSlot = weapon\nDamage = 1.1\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    const std::vector<ItemInstance> items{{.id = 1, .def_id = "chassis_vulture"},
                                          {.id = 2, .def_id = "chassis_vulture"},
                                          {.id = 3, .def_id = "chassis_z95"},
                                          {.id = 4, .def_id = "part_cannon"},
                                          {.id = 5, .def_id = "chassis_vulture"}};
    CHECK(ship_chassis_label("X-wing Chassis") == "X-wing");
    CHECK(ship_chassis_label("Chassis") == "Chassis");
    // Listed out of slot order: numbered by slot all the same.
    std::vector<ShipLoadout> los(7);
    los[0] = {.slot_index = 2, .name = "", .chassis_id = 2};        // the second Vulture: "Vulture Droid 2"
    los[1] = {.slot_index = 0, .name = "Ship 1", .chassis_id = 1};  // the old default: unnamed
    los[2] = {.slot_index = 1, .name = "Red Five", .chassis_id = 3};
    los[3] = {.slot_index = 3, .name = "", .chassis_id = 0};        // no chassis
    los[4] = {.slot_index = 4, .name = "Ship 2", .chassis_id = 4};  // another slot's default is a name; 4's a part
    los[5] = {.slot_index = 4, .name = "", .chassis_id = 3};        // (a duplicate slot: still named)
    los[6] = {.slot_index = 4, .name = "", .chassis_id = 99};       // not owned: empty too, not "Empty Ship 2"
    std::vector<std::string> names = ship_loadout_names(los, items, catalog);
    CHECK(names.size() == 7);
    CHECK(names[6] == "Empty Ship");
    CHECK(names[1] == "Vulture Droid");
    CHECK(names[0] == "Vulture Droid 2");
    CHECK(names[2] == "Red Five");
    CHECK(names[3] == "Empty Ship");
    CHECK(names[4] == "Ship 2");
    CHECK(names[5] == "Z-95 Headhunter");
    // The chassis name follows the chassis while unnamed; a player's name
    // taking a chassis's name numbers the unnamed one.
    los.resize(3);
    los[1].chassis_id = 3;
    los[2].name = "Vulture Droid";
    names = ship_loadout_names(los, items, catalog);
    CHECK(names[1] == "Z-95 Headhunter" && names[0] == "Vulture Droid 2" && names[2] == "Vulture Droid");
    // resolve_ships names its specs the same; a lone resolve_ship keeps the saved name.
    los[0].chassis_id = 5;
    const std::vector<ShipSpec> specs = resolve_ships(los, items, catalog);
    CHECK(specs.size() == 3 && specs[0].name == "Vulture Droid 2" && specs[1].name == "Z-95 Headhunter");
    CHECK(clean_ship_loadout(los[1], items, catalog).name.empty());
    CHECK(clean_ship_loadout({.slot_index = 0, .name = "  Ship 1 "}, items, catalog).name.empty());
    CHECK(clean_ship_loadout({.slot_index = 1, .name = "Ship 1"}, items, catalog).name == "Ship 1");
    std::filesystem::remove_all(dir);
}

// A ship loadout saved in a hub keeps its owned chassis and parts; they
// can't be banked while in it, and one destroyed leaves it.
void test_ship_loadout_items() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ships_items_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_xwing\nName = X-wing Chassis\nKind = ship_chassis\nVehicle = all_fly_xwing_sc\n"
             "Faction = rebellion\nRole = fighter\n\n"
             "[item]\nId = part_cannon\nName = Laser Cannon\nKind = ship_part\nSlot = weapon\nDamage = 1.1\n\n"
             "[item]\nId = part_shield\nName = Shield\nKind = ship_part\nSlot = shield\nShield = 0.15\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    ProfessionBook professions;
    const bool have_professions = std::filesystem::exists("game/professions/professions.ini");
    if (have_professions) professions.load("game/professions/professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    uint64_t character = 0;
    {
        SqliteCharacterStore store(dir / "store.sqlite");
        const CharacterRecord pilot = store.create("Pilot", {0, 0, 0}, 0.0f);
        character = pilot.id;
        const ItemInstance chassis = store.grant_item({0, pilot.id, "chassis_xwing"});
        const ItemInstance cannon = store.grant_item({0, pilot.id, "part_cannon"});
        const ItemInstance shield = store.grant_item({0, pilot.id, "part_shield"});
        ItemInstance mk3{0, pilot.id, "part_cannon"};
        mk3.mark = 3;
        const ItemInstance cannon_mk3 = store.grant_item(mk3);

        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        if (have_professions) config.professions = &professions;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_vendors({{"Bank", "bank", {0, 0, 0}, 4, ""}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Pilot"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto held = [&](uint64_t id) {
            return std::any_of(client.items().begin(), client.items().end(), [&](const ItemInstance& i) { return i.id == id; });
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);

        ShipLoadout lo;
        lo.slot_index = 0;
        lo.name = "Red Five";
        lo.chassis_id = chassis.id;
        // A Mk III cannon needs Pilot level 30, as a Mk III rifle needs Rifles 30: refused.
        if (have_professions) {
            lo.part_ids = {{"weapon", cannon_mk3.id}, {"shield", shield.id}};
            client.save_ship_loadout(lo);
            run(0.3);
            CHECK(client.ship_loadouts().empty());
        }
        lo.part_ids = {{"weapon", cannon.id}, {"shield", shield.id}};
        client.save_ship_loadout(lo);
        run(0.3);
        CHECK(client.ship_loadouts().size() == 1);
        if (!client.ship_loadouts().empty()) CHECK(client.ship_loadouts()[0].part_ids.size() == 2);

        // In a ship loadout: not banked.
        client.service(net::ServiceRequest::bank_deposit_item, "", 0, shield.id);
        run(0.3);
        CHECK(held(shield.id) && client.bank_items().empty());

        // Destroyed: out of the ship loadout too, and so kept.
        client.destroy_item(cannon.id);
        run(0.3);
        CHECK(!held(cannon.id));
        CHECK(client.ship_loadouts().size() == 1);
        if (!client.ship_loadouts().empty()) {
            CHECK(client.ship_loadouts()[0].chassis_id == chassis.id);
            CHECK(client.ship_loadouts()[0].part_ids.size() == 1 && client.ship_loadouts()[0].part_ids.count("shield") == 1);
        }
        client.disconnect();
        run(0.2);
    }
    {
        SqliteCharacterStore store(dir / "store.sqlite");
        const auto kept = decode_ship_loadouts(store.get_extra(character, "ship_loadouts"));
        CHECK(kept.size() == 1 && kept[0].name == "Red Five" && kept[0].part_ids.size() == 1);
    }
    std::filesystem::remove_all(dir);
}

// A faction chassis costs Faction Points and Credits together (docs/SHIPS.md
// Part 1, the owner 2026-12-24): its quartermaster takes both or nothing, and
// says which is short; a flight instructor's ship dealer doesn't sell it for
// Credits alone.
void test_faction_chassis_costs_both() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ships_both_costs_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_test_fighter\nName = Test Fighter Chassis\nKind = ship_chassis\n"
             "Vehicle = all_fly_xwing_sc\nFaction = rebellion\nRole = fighter\nRequiredRank = Friendly\n"
             "CostFactionPoints = 3000\nCostCredits = 100000\nSellValue = 0\n\n"
             "[item]\nId = chassis_test_gunship\nName = Test Gunship Chassis\nKind = ship_chassis\n"
             "Vehicle = all_fly_gunship_sc\nFaction = rebellion\nRole = transport\nRequiredRank = Friendly\n"
             "CostFactionPoints = 9000\nCostCredits = 1000\nSellValue = 0\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    const ItemDef* fighter = catalog.find("chassis_test_fighter");
    CHECK(fighter != nullptr && fighter->cost_faction_points == 3000 && fighter->cost_credits == 100000 &&
          fighter->sell_value == 0);
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(dir / "store.sqlite");
        store.create("Pilot", {0, 0, 0}, 0.0f);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_quartermasters({{"Rebel Quartermaster", "rebellion", {0, 0, 0}, 6}});
        server.set_vendors({{"Vargan", "ship_dealer", {0, 0, 0}, 6, ""}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Pilot"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto owned = [&](const std::string& id) {
            return std::count_if(client.items().begin(), client.items().end(),
                                 [&](const ItemInstance& i) { return i.def_id == id; });
        };
        const auto notice_has = [&](std::string_view s) {
            return client.player_status().notice.find(s) != std::string::npos;
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        // Friendly with the Rebellion, and the points for the fighter, but not its credits.
        server.award_battle_rewards("Pilot", "rebellion", {.faction_points = 3000});
        run(0.3);
        const int64_t fp0 = client.player_status().faction_points;
        const int64_t cr0 = client.player_status().credits;
        CHECK(fp0 >= 3000 && fp0 < 9000 && cr0 < 100000);
        client.buy_item("chassis_test_fighter", true);
        run(0.4);
        CHECK(owned("chassis_test_fighter") == 0);
        CHECK(client.player_status().faction_points == fp0 && client.player_status().credits == cr0);
        CHECK(notice_has("Not enough credits") && notice_has("100,000 Cr"));

        // The credits now, and the gunship's credits, but not its points: refused, nothing taken.
        server.award_credits(client.entity_id(), 100000);
        run(0.3);
        const int64_t cr1 = client.player_status().credits;
        CHECK(cr1 == cr0 + 100000);
        client.buy_item("chassis_test_gunship", true);
        run(0.4);
        CHECK(owned("chassis_test_gunship") == 0);
        CHECK(client.player_status().faction_points == fp0 && client.player_status().credits == cr1);
        CHECK(notice_has("Not enough Faction Points") && notice_has("9,000 FP"));

        // Vargan's ship dealer sells only a chassis with a Credits price alone.
        client.buy_item("chassis_test_fighter", false);
        run(0.4);
        CHECK(owned("chassis_test_fighter") == 0 && client.player_status().credits == cr1);

        // Enough of both: bought, both taken.
        client.buy_item("chassis_test_fighter", true);
        run(0.4);
        CHECK(owned("chassis_test_fighter") == 1);
        CHECK(client.player_status().faction_points == fp0 - 3000);
        CHECK(client.player_status().credits == cr1 - 100000);
        CHECK(notice_has("-3,000 FP, -100,000 Cr"));
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove_all(dir);
}

// A starport's pads only where a soldier walks to them from it: the nearest
// open, level spot in a yard walled all round (Theed's spaceport has one,
// Galaxies -4916 4258; two pilots stood at its wall for good) is passed over
// for spots further out.
void test_starport_pads_walked_to() {
    // Level ground, but for posts 5 m apart round the starport (walked
    // between, too close for a pad) from 30 m out to 110, and a yard east
    // of it walled all round.
    const auto in_yard = [](double x, double z) { return x >= 38 && x <= 102 && std::abs(z) <= 38; };
    const Heightfield ground{101, 4.0, -200, -200, std::vector<float>(101 * 101, 0.0f)};
    MapCollision walls;
    const auto box = [&](Vec3 low, Vec3 high) {
        const auto corner = [&](int i) {
            return Vec3{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        };
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
        for (const auto& f : faces) {
            walls.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1])});
            walls.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2])});
        }
    };
    for (double x = -110; x <= 110; x += 5) {
        for (double z = -110; z <= 110; z += 5) {
            const double out = std::hypot(x, z);
            if (out < 30 || out > 110 || in_yard(x, z)) continue;
            box({x - 0.5, -1, z - 0.5}, {x + 0.5, 3, z + 0.5});
        }
    }
    box({40, -1, -36}, {42, 5, 36});
    box({98, -1, -36}, {100, 5, 36});
    box({40, -1, -36}, {100, 5, -34});
    box({40, -1, 34}, {100, 5, 36});
    World world{ground};
    world.add_map_collision(walls);
    const std::vector<VehicleClass> ships = {flyer("all_fly_xwing_sc", 5, 8), flyer("all_fly_gunship_sc", 10, 12, true)};

    // The yard would do for the large pad, but no one walks into it.
    Battlefield around;
    around.min_x = around.min_z = -200;
    around.max_x = around.max_z = 200;
    const NavGrid grid(world, around);
    ShipPad yard;
    starport_pad_size(ships, true, yard.half_width, yard.half_length);
    yard.position = {70, 0, 0};
    yard.yaw = std::atan2(-70.0, 0.0);
    const char yard_fault = pad_ground_fault(world, yard, 1.0, 1.0, 10.0);
    std::printf("  the yard's spot: %s\n", yard_fault == 0 ? "open, level" : std::string(1, yard_fault).c_str());
    CHECK(yard_fault == 0);
    CHECK(!pad_walked_to(grid, {0, 0, 0}, yard));

    const std::vector<ShipPad> pads = plan_starport_pads(world, {0, 0, 0}, ships, 4, 180);
    CHECK(pads.size() == 4);
    for (const ShipPad& p : pads) {
        std::printf("  pad at %.0f %.0f, %.0f m out%s\n", p.position.x, p.position.z, std::hypot(p.position.x, p.position.z),
                    in_yard(p.position.x, p.position.z) ? " (in the yard)" : "");
        CHECK(!in_yard(p.position.x, p.position.z));
        CHECK(std::hypot(p.position.x, p.position.z) > 105);
        CHECK(pad_walked_to(grid, {0, 0, 0}, p));
    }
}

// Ships in the open world (docs/CITY_BATTLES.md, Part 3): a starport's
// landing pads on its open, level ground, and a player's own X-wing summoned
// on one, put away once left empty on it. Left empty off the pads it waits
// for them (bug report 178: world_ship_parked_expire, long past
// summoned_expire), and they get back in; their mount's Call / Put Away puts
// it away, or puts away a mount out beside it first.
void test_world_ships() {
    // Level ground east of the starport, a 30 degree slope west of it.
    const int size = 201;
    std::vector<float> heights(size_t(size * size));
    for (int r = 0; r < size; ++r) {
        for (int c = 0; c < size; ++c) {
            const double x = -200 + c * 2.0;
            heights[size_t(r * size + c)] = float(x < -30 ? (-30 - x) * 0.58 : 0.0);
        }
    }
    const Heightfield ground{size, 2.0, -200, -200, heights};
    const World world{ground};
    const std::vector<VehicleClass> ships = {flyer("all_fly_xwing_sc", 5, 8), flyer("all_fly_gunship_sc", 10, 12, true)};
    const std::vector<ShipPad> pads = plan_starport_pads(world, {0, 0, 0}, ships, 4, 180);
    CHECK(pads.size() == 4);
    for (size_t i = 0; i < pads.size(); ++i) {
        const ShipPad& p = pads[i];
        CHECK(ship_fits_pad(ships[0], p));
        CHECK(ship_fits_pad(ships[1], p) == (i == 0));  // the first large, the rest for fighters
        const double out = std::hypot(p.position.x, p.position.z);
        CHECK(out >= 39 && out <= 181);
        // Level under all of it.
        const double s = std::sin(p.yaw), c = std::cos(p.yaw);
        for (const double a : {-1.0, 1.0}) {
            for (const double b : {-1.0, 1.0}) {
                const double x = p.position.x + a * p.half_width * c + b * p.half_length * s;
                const double z = p.position.z - a * p.half_width * s + b * p.half_length * c;
                CHECK(std::abs(world.terrain().height_at(x, z) - p.position.y) < 1.0);
            }
        }
        for (size_t j = 0; j < i; ++j) {
            CHECK(std::hypot(p.position.x - pads[j].position.x, p.position.z - pads[j].position.z) >=
                  std::max(p.half_width, p.half_length) + std::max(pads[j].half_width, pads[j].half_length));
        }
    }

    const auto dir = std::filesystem::temp_directory_path() / "swbfo_world_ships_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_xwing\nName = X-wing Chassis\nKind = ship_chassis\nVehicle = all_fly_xwing_sc\n"
             "Faction = rebellion\nRole = fighter\n\n"
             "[item]\nId = part_shield\nName = Shield\nKind = ship_part\nSlot = shield\nShield = 0.15\n\n"
             // (a mount, for the test: any of the world's classes is called alike)
             "[item]\nId = mount_test\nName = Test Mount\nKind = vehicle\nVehicle = all_fly_gunship_sc\nSlot = mount\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    if (pads.size() == 4) {
        SqliteCharacterStore store(dir / "store.sqlite");
        const CharacterRecord pilot = store.create("Pilot", pads[1].position, 0.0f);
        const ItemInstance chassis = store.grant_item({0, pilot.id, "chassis_xwing"});
        const ItemInstance shield = store.grant_item({0, pilot.id, "part_shield"});
        const ItemInstance mount = store.grant_item({0, pilot.id, "mount_test"});
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = pads[1].position;
        config.world_vehicles = ships;
        GameServer server(srv_link, world, config, &store);
        server.set_world_pads(pads);
        ClientConfig cc{.server = server_ep, .name = "Pilot"};
        cc.world_vehicles = ships;
        GameClient client(cli_link, world, cc);
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        // The pads came with the Welcome.
        CHECK(client.hangar_plan() != nullptr && client.hangar_plan()->pads.size() == 4);
        ShipLoadout lo;
        lo.slot_index = 0;
        lo.name = "Red Five";
        lo.chassis_id = chassis.id;
        lo.part_ids = {{"shield", shield.id}};
        client.save_ship_loadout(lo);
        run(0.3);
        CHECK(client.ship_loadouts().size() == 1);
        CHECK(client.hangar_plan() && pad_at(*client.hangar_plan(), client.predicted().position, -1) == std::optional<size_t>(1));

        client.summon_ship(0);
        run(1.0);
        const int cls = client.predicted().vehicle;
        CHECK(cls >= int(ships.size()));  // its own, derived
        const auto classes = client.vehicle_classes();
        CHECK(size_t(cls) < classes.size());
        if (size_t(cls) < classes.size()) {
            CHECK(classes[size_t(cls)].name == "all_fly_xwing_sc");
            CHECK(classes[size_t(cls)].max_shield > 0);
        }
        const uint32_t me = client.self().id;
        const auto mine = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                       [&](const net::VehicleState& v) { return v.driver == me; });
        CHECK(mine != client.vehicles().end() && mine->owner == me);
        CHECK(server.vehicles().size() == 1);

        // Out of it on the pad: put away.
        GameClient::Controls out;
        out.use = true;
        client.set_input(out);
        run(0.15);
        client.set_input(GameClient::Controls{});
        run(1.0);
        CHECK(client.predicted().vehicle < 0);
        CHECK(server.vehicles().empty());

        // Bug report 178: summoned again, flown (moved) clear of every pad
        // and left empty there, it waits for its owner well past
        // summoned_expire, and they get back in where they stand.
        const auto teleport = [&](Vec3 to) {
            if (const MoveState* s = server.state_of(me)) {
                MoveState moved = *s;
                moved.position = {to.x, s->position.y, to.z};
                moved.velocity = {};
                server.set_state(me, moved);
            }
        };
        const auto press_use = [&] {
            GameClient::Controls use;
            use.use = true;
            client.set_input(use);
            run(0.15);
            client.set_input(GameClient::Controls{});
            run(1.0);
        };
        const auto in_vehicle = [&] {
            const MoveState* s = server.state_of(me);
            return s != nullptr && s->vehicle >= 0;
        };
        std::optional<Vec3> park;
        for (double x = 0; x <= 180 && !park; x += 10) {
            for (double z = -180; z <= 180 && !park; z += 10) {
                if (std::all_of(pads.begin(), pads.end(), [&](const ShipPad& p) {
                        return std::hypot(p.position.x - x, p.position.z - z) > 50;
                    })) {
                    park = Vec3{x, 0, z};
                }
            }
        }
        CHECK(park.has_value());
        const auto summon_and_park = [&] {
            teleport(pads[1].position);
            run(0.5);
            client.summon_ship(0);
            run(1.0);
            CHECK(in_vehicle());
            teleport(park.value_or(Vec3{}));
            run(0.5);
            press_use();  // out, beside it
            CHECK(!in_vehicle());
        };
        summon_and_park();
        CHECK(server.vehicles().size() == 1);
        run(summoned_expire + 20);
        CHECK(server.vehicles().size() == 1);  // still there, waiting
        CHECK(!server.vehicles().empty() && server.vehicles()[0].owner == me && server.vehicles()[0].alive);
        press_use();  // back in
        CHECK(in_vehicle());
        press_use();  // and out again
        CHECK(!in_vehicle() && server.vehicles().size() == 1);
        // The mount's Call / Put Away with only the ship out: the ship is put
        // away (the client asks first); again, and the mount's called.
        client.use_item(mount.id);
        run(0.5);
        CHECK(server.vehicles().empty());
        client.use_item(mount.id);
        run(0.5);
        CHECK(server.vehicles().size() == 1 && !server.vehicles().empty() && server.vehicles()[0].vehicle == 1);
        // With the mount out and the ship parked too, the mount goes first.
        summon_and_park();
        CHECK(server.vehicles().size() == 2);
        client.use_item(mount.id);
        run(0.5);
        CHECK(server.vehicles().size() == 1 && !server.vehicles().empty() &&
              size_t(server.vehicles()[0].vehicle) >= ships.size());  // the ship (its derived class) stays
        client.disconnect();
        run(0.2);
        CHECK(server.vehicles().empty());  // its owner gone: so is it
    }
    std::filesystem::remove_all(dir);
}

// A space battlefield of our own: flat floor, one big hangar a side, each
// with three fighters and a transport in a row (two classes).
Battlefield hangar_field() {
    Battlefield field;
    field.name = "Ship Pads";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -1000;
    field.max_x = 1000;
    field.min_z = -1000;
    field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    Loadout marine;
    marine.name = "marine";
    field.teams[0] = {"Rebellion", {marine}};
    field.teams[1] = {"Empire", {marine}};
    field.vehicles = {flyer("all_fly_xwing_sc", 5, 8), flyer("all_fly_gunship_sc", 10, 12, true),
                      flyer("imp_fly_tiefighter_sc", 3.3, 3.5), flyer("imp_fly_trooptrans", 3.3, 7, true)};
    for (const double z : {0.0, -600.0}) {
        DeathRegion hangar;
        hangar.shape = DeathRegion::Shape::box;
        hangar.center = {0, 0, z};
        hangar.size = {150, 30, 60};
        field.landing_regions.push_back(hangar);
    }
    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 20}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{-40, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {0, 0, -580}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, -580}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    const auto spawn = [&](const char* name, Vec3 at, int post, std::array<int, 2> cls) {
        VehicleSpawn s;
        s.name = name;
        s.position = at;
        s.post = post;
        s.vehicle = cls;
        s.respawn_time = 5;
        field.vehicle_spawns.push_back(s);
    };
    spawn("all01", {-40, 0, 0}, 0, {0, -1});
    spawn("all02", {-15, 0, 0}, 0, {0, -1});
    spawn("all03", {10, 0, 0}, 0, {0, -1});
    spawn("all04", {40, 0, 0}, 0, {1, -1});
    spawn("imp01", {-30, 0, -600}, 1, {-1, 2});
    spawn("imp02", {0, 0, -600}, 1, {-1, 3});
    return field;
}

// A side's pads its every ship fits (its transport's included).
int large_pads(const Battlefield& field, const HangarPlan& plan, int team) {
    return int(std::count_if(plan.pads.begin(), plan.pads.end(), [&](const ShipPad& p) {
        if (p.team != team) return false;
        for (const VehicleSpawn& s : field.vehicle_spawns) {
            const int v = s.vehicle[size_t(team)];
            if (v >= 0 && field.vehicles[size_t(v)].kind == VehicleKind::flyer && !ship_fits_pad(field.vehicles[size_t(v)], p)) {
                return false;
            }
        }
        return true;
    }));
}

// A pad's box clear of the loaners' boxes and the other pads' (in its frame:
// the side's ships all face one way), a margin apart.
bool pads_clear(const Battlefield& field, const HangarPlan& plan, const ShipPad& p) {
    const Vec3 fwd{-std::sin(p.yaw), 0, -std::cos(p.yaw)};
    const auto apart = [&](Vec3 at, double hw, double hl) {
        const double dx = at.x - p.position.x, dz = at.z - p.position.z;
        const double along = dx * fwd.x + dz * fwd.z, across = dx * -fwd.z + dz * fwd.x;
        return std::abs(across) >= p.half_width + hw + pad_margin - 1e-6 ||
               std::abs(along) >= p.half_length + hl + pad_margin - 1e-6;
    };
    for (size_t i = 0; i < field.vehicle_spawns.size(); ++i) {
        const VehicleSpawn& s = field.vehicle_spawns[i];
        const int v = s.vehicle[size_t(p.team)];
        if (!plan.keep[i] || v < 0 || field.vehicles[size_t(v)].kind != VehicleKind::flyer) continue;
        if (!apart(plan.position[i], ship_half_width(field.vehicles[size_t(v)]), ship_half_length(field.vehicles[size_t(v)]))) {
            return false;
        }
    }
    for (const ShipPad& q : plan.pads) {
        if (&q != &p && q.team == p.team && !apart(q.position, q.half_width, q.half_length)) return false;
    }
    return true;
}

void test_hangar_plan() {
    const Battlefield field = hangar_field();
    const Heightfield ground(9, 300.0, -1200.0, -1200.0, std::vector<float>(81, 0.0f));
    const World world{ground};
    const HangarPlan plan = plan_hangars(field, world);
    CHECK(plan.keep.size() == field.vehicle_spawns.size());
    // One loaner of each class a side: the Rebels' first X-wing and their
    // gunship; their other X-wings' spots are pads now.
    CHECK(plan.keep[0] && !plan.keep[1] && !plan.keep[2] && plan.keep[3]);
    CHECK(plan.keep[4] && plan.keep[5]);
    std::array<int, 2> pads{};
    for (const ShipPad& p : plan.pads) {
        CHECK(p.team == 0 || p.team == 1);
        ++pads[size_t(p.team)];
        CHECK(field.in_landing_region(p.position + Vec3{0, 1, 0}));
        // Room for the side's fighters, clear of the loaners and the rest.
        CHECK(ship_fits_pad(field.vehicles[p.team == 0 ? 0u : 2u], p));
        CHECK(pads_clear(field, plan, p));
    }
    CHECK(large_pads(field, plan, 0) >= 1 && large_pads(field, plan, 1) >= 1);
    CHECK(pads[0] >= 2);
    CHECK(pads[1] >= 2);
    CHECK(pads[0] <= max_pads_per_side && pads[1] <= max_pads_per_side);
    // Standing on the freed spot is standing on a pad; the other side's isn't.
    CHECK(pad_at(plan, {-15, 0, 0}, 0).has_value());
    CHECK(!pad_at(plan, {-15, 0, 0}, 1).has_value());

    // Roles read off the classes: the seats make a transport.
    CHECK(flyer_role(field, 1) == "transport");
    CHECK(stock_ship_class(field, 0, "transport") == std::optional<int>(1));
    CHECK(stock_ship_class(field, 1, "fighter").has_value());
}

void test_summon() {
    const Battlefield field = hangar_field();
    const Heightfield ground(9, 300.0, -1200.0, -1200.0, std::vector<float>(81, 0.0f));
    const World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    ServerConfig cfg;
    cfg.battlefield = field;
    cfg.respawn_delay = 1;
    GameServer server(server_link, world, cfg);
    CHECK(server.hangar_plan() != nullptr);
    net::LoopbackLink link{hub, {10, 1}};
    ClientConfig cc{.server = {1, 1}, .name = "Wedge"};
    cc.battlefield = server.match()->battlefield();
    GameClient client(link, world, cc);
    double t = 0;
    const auto step = [&](double seconds) {
        for (int i = 0; i < int(std::round(seconds * 60)); ++i, t += 1.0 / 60) {
            server.update(t);
            client.update(t);
        }
    };
    step(0.3);
    client.request_spawn(0, 0);
    step(0.5);
    CHECK(client.spawned());
    const uint32_t me = client.self().id;
    ShipSpec spec;
    spec.slot = 2;
    spec.name = "Red Five";
    spec.vehicle = "all_fly_xwing_sc";
    spec.faction = "rebellion";
    spec.role = "fighter";
    spec.mods.cannons = true;
    spec.mods.hull = 1.2;
    spec.mods.shield = 0.2;
    spec.mods = quantize_ship_mods(spec.mods);
    ShipSpec wrong = spec;
    wrong.slot = 3;
    wrong.vehicle = "imp_fly_tiefighter_sc";
    wrong.faction = "empire";
    server.set_player_ships(me, {spec, wrong});

    // Off a pad: nothing. A stock ship isn't a player's to summon.
    client.summon_ship(2);
    step(0.3);
    CHECK(client.predicted().vehicle < 0);

    // Walk onto the pad at the freed X-wing spot (spawned at x -40).
    const auto walk_to_pad = [&] {
        GameClient::Controls walk;
        walk.yaw = -std::numbers::pi / 2;  // toward +x
        for (int i = 0; i < 600 && std::abs(client.predicted().position.x + 15) > 1.0; ++i) {
            walk.forward = client.predicted().position.x < -15 ? 1 : -1;
            client.set_input(walk);
            step(1.0 / 60);
        }
        client.set_input(GameClient::Controls{});
        step(0.2);
    };
    walk_to_pad();
    CHECK(pad_at(*server.hangar_plan(), client.predicted().position, 0).has_value());
    client.summon_ship(summon_stock_base);  // a player can't
    step(0.3);
    CHECK(client.predicted().vehicle < 0);

    // Their own TIE, an Empire chassis: it flies for the Rebellion, the side
    // they fight on.
    client.summon_ship(3);
    step(1.5);
    const auto tie = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                  [&](const net::VehicleState& v) { return v.driver == me; });
    CHECK(tie != client.vehicles().end());
    if (tie != client.vehicles().end()) {
        CHECK(tie->team == 0 && tie->owner == me);
        const auto derived = std::find_if(client.ship_classes().begin(), client.ship_classes().end(),
                                          [&](const net::Snapshot::ShipClass& c) { return c.index == tie->vehicle; });
        CHECK(derived != client.ship_classes().end() && derived->base == 2);  // imp_fly_tiefighter_sc
    }
    // Out of it; the X-wing in its place sends it away.
    GameClient::Controls out;
    out.use = true;
    client.set_input(out);
    step(0.15);
    client.set_input(GameClient::Controls{});
    step(0.5);
    CHECK(client.predicted().vehicle < 0);
    walk_to_pad();
    CHECK(pad_at(*server.hangar_plan(), client.predicted().position, 0).has_value());

    client.summon_ship(2);
    step(1.5);
    const int cls = client.predicted().vehicle;
    CHECK(cls >= int(field.vehicles.size()));  // a derived class
    const auto classes = client.vehicle_classes();
    CHECK(size_t(cls) < classes.size());
    if (size_t(cls) < classes.size()) {
        CHECK(near(classes[size_t(cls)].max_health, 2400, 1));
        CHECK(near(classes[size_t(cls)].max_shield, 480, 1));
        CHECK(!classes[size_t(cls)].loadout.weapons[1].has_value());
    }
    const auto mine = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                   [&](const net::VehicleState& v) { return v.driver == me; });
    CHECK(mine != client.vehicles().end());
    if (mine != client.vehicles().end()) {
        CHECK(mine->owner == me);
        CHECK(near(mine->max_shield, 480, 1));
        CHECK(near(mine->shield, 480, 1));
    }
    // Watched (docs/SHIPS.md): a fighter summoned, still on its pad.
    const auto watched = server.space_telemetry();
    CHECK(watched[0].summons.size() == 1 && watched[0].summons.count("fighter") == 1 &&
          watched[0].summons.at("fighter") == 2);  // (the TIE, then the X-wing)
    CHECK(watched[0].pad_launches == 0 && watched[0].pads_refused == 0 && watched[1].summons.empty());

    // Flown off it: its time on the pad counted.
    GameClient::Controls fly;
    fly.forward = 1;
    fly.jump = true;
    for (int i = 0; i < 1200 && server.space_telemetry()[0].pad_launches == 0; ++i) {
        client.set_input(fly);
        step(1.0 / 60);
        if (i >= 60) fly.jump = false;  // (held a second: up off the deck)
    }
    CHECK(server.space_telemetry()[0].pad_launches == 1);
    CHECK(server.space_telemetry()[0].pad_seconds > 0);
}

// A ship too big for the pad its pilot stands on (a side's small pads take
// its own fighters) lands on the nearest one in the hangar it fits, the pilot
// put aboard there.
void test_summon_finds_pad() {
    const Battlefield field = hangar_field();
    const Heightfield ground(9, 300.0, -1200.0, -1200.0, std::vector<float>(81, 0.0f));
    const World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    ServerConfig cfg;
    cfg.battlefield = field;
    cfg.respawn_delay = 1;
    GameServer server(server_link, world, cfg);
    net::LoopbackLink link{hub, {10, 1}};
    ClientConfig cc{.server = {1, 1}, .name = "Wedge"};
    cc.battlefield = server.match()->battlefield();
    GameClient client(link, world, cc);
    double t = 0;
    const auto step = [&](double seconds) {
        for (int i = 0; i < int(std::round(seconds * 60)); ++i, t += 1.0 / 60) {
            server.update(t);
            client.update(t);
        }
    };
    step(0.3);
    client.request_spawn(0, 0);
    step(0.5);
    CHECK(client.spawned());
    const uint32_t me = client.self().id;
    ShipSpec spec;
    spec.slot = 4;
    spec.name = "Hauler";
    spec.vehicle = "all_fly_gunship_sc";
    spec.faction = "rebellion";
    spec.role = "transport";
    server.set_player_ships(me, {spec});

    const HangarPlan& plan = *server.hangar_plan();
    const VehicleClass& gunship = field.vehicles[1];
    const auto small = std::find_if(plan.pads.begin(), plan.pads.end(),
                                    [&](const ShipPad& p) { return p.team == 0 && !ship_fits_pad(gunship, p); });
    CHECK(small != plan.pads.end());
    if (small == plan.pads.end()) return;
    // Onto the small pad.
    GameClient::Controls walk;
    for (int i = 0; i < 900; ++i) {
        const Vec3 at = client.predicted().position;
        const double dx = small->position.x - at.x, dz = small->position.z - at.z;
        if (std::hypot(dx, dz) < 0.8) break;
        walk.yaw = float(std::atan2(-dx, -dz));  // a game yaw of 0 faces -z
        walk.forward = 1;
        client.set_input(walk);
        step(1.0 / 60);
    }
    client.set_input(GameClient::Controls{});
    step(0.2);
    const auto stood = pad_at(plan, client.predicted().position, 0);
    CHECK(stood && !ship_fits_pad(gunship, plan.pads[*stood]));

    client.summon_ship(4);
    step(1.5);
    const auto mine = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                   [&](const net::VehicleState& v) { return v.driver == me; });
    CHECK(mine != client.vehicles().end());
    if (mine != client.vehicles().end()) {
        CHECK(mine->owner == me);
        const auto under = std::find_if(plan.pads.begin(), plan.pads.end(), [&](const ShipPad& p) {
            return p.team == 0 && std::hypot(p.position.x - mine->position.x, p.position.z - mine->position.z) < 0.5;
        });
        CHECK(under != plan.pads.end() && ship_fits_pad(gunship, *under));
    }
    CHECK(server.space_telemetry()[0].pads_refused == 0);
}

// Bug report 86: a pilot who boarded the other side's hangar summons their
// own ship on its pads too (there's no side to a hangar's pad); it flies for
// the side they fight on.
void test_summon_enemy_hangar() {
    const Battlefield field = hangar_field();
    const Heightfield ground(9, 300.0, -1200.0, -1200.0, std::vector<float>(81, 0.0f));
    const World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    ServerConfig cfg;
    cfg.battlefield = field;
    cfg.respawn_delay = 1;
    GameServer server(server_link, world, cfg);
    net::LoopbackLink link{hub, {10, 1}};
    ClientConfig cc{.server = {1, 1}, .name = "Wedge"};
    cc.battlefield = server.match()->battlefield();
    GameClient client(link, world, cc);
    double t = 0;
    const auto step = [&](double seconds) {
        for (int i = 0; i < int(std::round(seconds * 60)); ++i, t += 1.0 / 60) {
            server.update(t);
            client.update(t);
        }
    };
    step(0.3);
    client.request_spawn(0, 0);
    step(0.5);
    CHECK(client.spawned() && client.self().team == 0);
    const uint32_t me = client.self().id;
    ShipSpec spec;
    spec.slot = 1;
    spec.name = "Red Five";
    spec.vehicle = "all_fly_xwing_sc";
    spec.faction = "rebellion";
    spec.role = "fighter";
    server.set_player_ships(me, {spec});
    // Onto one of the Empire's pads (aboard by a flight, as far as the hangar knows).
    const HangarPlan& plan = *server.hangar_plan();
    const auto imperial = std::find_if(plan.pads.begin(), plan.pads.end(), [&](const ShipPad& p) { return p.team == 1; });
    CHECK(imperial != plan.pads.end());
    if (imperial == plan.pads.end()) return;
    MoveState s = *server.state_of(me);
    s.position = imperial->position + Vec3{0, 0.1, 0};
    s.velocity = {};
    server.set_state(me, s);
    step(0.5);
    CHECK(!pad_at(plan, client.predicted().position, 0).has_value());  // (not the Rebellion's)
    CHECK(summon_pad_at(plan, client.predicted().position, 0).has_value());
    client.summon_ship(1);
    step(1.5);
    const auto mine = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                   [&](const net::VehicleState& v) { return v.driver == me; });
    CHECK(mine != client.vehicles().end());
    if (mine != client.vehicles().end()) {
        CHECK(mine->owner == me && mine->team == 0);
        const auto under = std::find_if(plan.pads.begin(), plan.pads.end(), [&](const ShipPad& p) {
            return p.team == 1 && std::hypot(p.position.x - mine->position.x, p.position.z - mine->position.z) < 0.5;
        });
        CHECK(under != plan.pads.end());
    }
}

// The space section of match telemetry: summed by faction, printed, and
// kept by the SQLite store.
void test_space_telemetry() {
    const auto battle = [](uint16_t peak, double aloft, uint16_t bombers, int first) {
        MatchTelemetry m;
        m.map = "Space Yavin";
        m.mode = "assault";
        m.space = true;
        m.space_monitored = true;
        m.teams = {"Rebellion", "Empire"};
        m.winner = 0;
        m.duration = 600;
        SpaceSideTelemetry& r = m.space_sides[0];
        r.peak_aloft = peak;
        r.average_aloft = aloft;
        r.average_bots_aloft = aloft - 1;
        r.share_aloft = 0.5;
        r.summons = {{"fighter", 4}, {"bomber", bombers}};
        r.loaner_launches = 2;
        r.pads_refused = 1;
        r.pad_launches = 4;
        r.pad_seconds = 8;
        r.systems_from_ships = 3;
        r.systems_on_foot = 1;
        r.first_system = first;
        r.player_deaths_aloft = 2;
        r.player_seconds_aloft = 120;
        return m;
    };
    std::vector<MatchTelemetry> matches{battle(10, 6, 2, 100), battle(14, 8, 6, -1)};
    MatchTelemetry ground;  // not watched: left out
    ground.teams = {"Rebellion", "Empire"};
    matches.push_back(ground);
    const TelemetryReport report = summarize_telemetry(matches);
    const auto rebels = std::find_if(report.space.begin(), report.space.end(),
                                     [](const SpaceFactionStats& f) { return f.faction == "Rebellion"; });
    CHECK(report.space.size() == 2 && rebels != report.space.end());
    if (rebels != report.space.end()) {
        CHECK(rebels->matches == 2);
        CHECK(near(rebels->peak_aloft, 12) && near(rebels->average_aloft, 7) && near(rebels->average_bots_aloft, 6));
        CHECK(rebels->summons.at("fighter") == 8 && rebels->summons.at("bomber") == 8);
        CHECK(near(rebels->loaner_launches, 2) && near(rebels->pads_refused, 1) && near(rebels->pad_wait, 2));
        CHECK(rebels->systems_from_ships == 6 && rebels->systems_on_foot == 2);
        CHECK(near(rebels->first_system, 100));  // (the second battle had none)
        CHECK(near(rebels->player_minutes_aloft, 4) && near(rebels->player_deaths_per_minute_aloft, 1));
    }
    const std::string text = format_telemetry_report(report);
    CHECK(text.find("Space (") != std::string::npos && text.find("bomber 50%") != std::string::npos);
    CHECK(format_space_report(summarize_telemetry(std::span(matches).subspan(2))).empty());

    const auto db = std::filesystem::temp_directory_path() / "swbfo_ships_telemetry_test.sqlite";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore store(db);
        CHECK(store.record_match(matches[0]) > 0);
        CHECK(store.record_match(matches[2]) > 0);
    }
    {
        SqliteCharacterStore store(db);
        const auto back = store.list_matches(5);
        CHECK(back.size() == 2 && !back[0].space_monitored && back[1].space_monitored);
        if (back.size() == 2) CHECK(back[1].space_sides == matches[0].space_sides);
    }
    std::filesystem::remove(db);
}

std::filesystem::path game_dir() {
    for (auto dir = std::filesystem::current_path(); !dir.empty(); dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / "game" / "battlefields")) return dir / "game";
        if (dir == dir.parent_path()) break;
    }
    return {};
}

// The game's own ships: each faction's quartermaster has a chassis of each
// role, and the Shipwright builds every part.
void test_ship_catalog() {
    const std::filesystem::path game = game_dir();
    CHECK(!game.empty());
    if (game.empty()) return;
    ItemCatalog catalog;
    catalog.load(game / "items" / "swg_catalog.ini");
    CraftingBook crafting;
    crafting.load_resources(game / "crafting" / "resources.ini");
    crafting.load_schematics(game / "crafting" / "schematics.ini");
    std::set<std::string> roles;
    int chassis = 0, neutral = 0, parts = 0, extra = 0;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::ship_chassis && def.faction != "neutral") {
            // A faction chassis, the main PvP grind (the owner, 2026-12-24):
            // Friendly at the least, for at least 3,000 FP and 100,000 Cr,
            // Exalted ones for 5,000 FP and millions; never sold back; and its
            // own id (a Clone Wars veteran's once shadowed its line ship's).
            // The credits by standing since 2026-12-28: Friendly 100,000,
            // Honored 200,000, Revered 500,000, Exalted 1.5 to 3.5 million.
            CHECK(def.required_rank >= RepTier::friendly);
            CHECK(def.cost_faction_points >= 3000 && def.cost_credits >= 100000);
            CHECK(def.required_rank < RepTier::exalted ||
                  (def.cost_faction_points >= 5000 && def.cost_credits >= 1500000 && def.cost_credits <= 3500000));
            CHECK(def.required_rank != RepTier::friendly || def.cost_credits == 100000);
            CHECK(def.required_rank != RepTier::honored || def.cost_credits == 200000);
            CHECK(def.required_rank != RepTier::revered || def.cost_credits == 500000);
            CHECK(def.sell_value == 0);
            CHECK(catalog.find(def.id) == &def);
        }
        if (def.kind == ItemKind::ship_chassis && def.faction == "neutral") {
            // Galaxies' own (docs/SHIPS.md Part 7): a Shipwright crafts every
            // one; no quartermaster sells it, and the starters are Vargan's
            // for Credits too.
            ++neutral;
            CHECK(galaxies_ship_class(def.vehicle));
            CHECK(def.cost_faction_points == 0);
            const SchematicDef* sch = crafting.find_schematic("sch_" + def.id);
            CHECK(sch != nullptr && sch->profession == "shipwright" && !sch->marks);
            const bool starter = def.id == "chassis_neutral_z95" || def.id == "chassis_neutral_tie_in";
            CHECK((def.cost_credits > 0) == starter);
            // (The heavies and the freighters only from a dropped blueprint.)
            const bool heavy = def.id.ends_with("_heavy") || def.ship_role == "transport";
            CHECK(sch == nullptr || sch->blueprint == heavy);
            CHECK(!item_takes_grade(def));
        } else if (def.kind == ItemKind::ship_chassis &&
                   (galaxies_ship_class(def.vehicle) || veteran_ship_class(def.vehicle))) {
            // Past the line (docs/SHIPS.md Part 7): Galaxies' Civil War ships
            // and the Clone Wars veterans, from Friendly up, for Faction Points
            // and Credits.
            ++extra;
            CHECK(def.cost_faction_points >= 3000);
            CHECK(def.required_rank >= RepTier::friendly);
            CHECK(galaxies_ship_class(def.vehicle) == (def.faction == "rebellion" || def.faction == "empire"));
            CHECK(!item_takes_grade(def));
        } else if (def.kind == ItemKind::ship_chassis) {
            ++chassis;
            CHECK(roles.insert(def.faction + "/" + def.ship_role).second);
            CHECK(def.cost_faction_points > 0);
            // The line's: fighter Friendly, interceptor and bomber Honored, transport Revered.
            CHECK(def.required_rank == (def.ship_role == "fighter"     ? RepTier::friendly
                                        : def.ship_role == "transport" ? RepTier::revered
                                                                       : RepTier::honored));
        } else if (def.kind == ItemKind::ship_part) {
            ++parts;
            const SchematicDef* sch = crafting.find_schematic("sch_" + def.id);
            CHECK(sch != nullptr && sch->profession == "shipwright");
        }
    }
    CHECK(chassis == 16 && roles.size() == 16);
    CHECK(neutral == 14);
    CHECK(extra == 18);
    // One item a part (each slot's base part, the 4 level-learned weapon/ordnance
    // variants, and the 9 blueprint variants across the remaining five slots).
    CHECK(parts == 20);
    for (const char* id : {"ship_weapon_cannon", "ship_ordnance_launcher", "ship_engine", "ship_booster", "ship_shield",
                           "ship_armor", "ship_turret_guns"}) {
        const ItemDef* part = catalog.find(id);
        CHECK(part != nullptr && item_takes_marks(*part));
        const SchematicDef* sch = crafting.find_schematic(std::string("sch_") + id);
        CHECK(sch != nullptr && sch->marks && sch->required_level == 1);
    }
    const SchematicDef* heavy_sch = crafting.find_schematic("sch_ship_weapon_cannon_heavy");
    CHECK(heavy_sch != nullptr && heavy_sch->required_level == 50);
    // A basic cannon at Mk 0 is stock at any grade (a starter ship shoots as a bot's).
    const ItemDef* cannon = catalog.find("ship_weapon_cannon");
    CHECK(cannon != nullptr);
    if (cannon != nullptr) {
        ItemInstance best{.id = 1, .def_id = cannon->id, .grade = ItemGrade::legendary};
        CHECK(near(ship_part_mods(*cannon, best).damage, 1.0));
    }
}

// A ship gun fired non-stop from cold for a minute: shots before it first
// overheats (0: never), and shots a second over the minute.
struct ShipHeatRun {
    int cold = 0;
    double sustained = 0;
};

ShipHeatRun run_ship_gun(WeaponDef w) {
    w.ammo = 0;
    w.ammo_class = AmmoClass::none;
    w.rounds_per_clip = 0;
    Loadout loadout;
    loadout.weapons = {};
    loadout.weapons[0] = w;
    MoveState state;
    reset_loadout(state, loadout, stats_for(loadout));
    ShipHeatRun run;
    int shots = 0;
    for (uint32_t i = 0; i < 60 * 30; ++i) {
        MoveInput input;
        input.sequence = i + 1;
        input.buttons = MoveInput::fire;
        shots += simulate_weapons(state, input, loadout, 1.0 / 30) ? 1 : 0;
        if (run.cold == 0 && state.combat.weapons[0].overheated) run.cold = shots;
    }
    run.sustained = shots / 60.0;
    return run;
}

// Every starship's guns, pilot's and gunners', with every weapon and turret
// part at every grade, and with two parts that cut heat as far as any might
// (half the heat, a slower or faster fire rate, at Legendary): a gun that
// overheats stock still does, after at most max_heat_shots_gain (1.5) times
// its stock shots from cold, and over a minute fires no faster than its
// rate change allows past that (bug report 213, as an item's: combat_test's
// test_heat_progression). A part's heat divides the stock gun's shots from
// cold whatever its fire rate, so the Heavy Laser Cannon (heat 1.15) fires
// 85 to 90% of the stock cannon's shots from cold on every ship, and no more
// shots a second over a minute. (Scaling the net heat, 0d1449d's rule, a
// slower part cooled more between shots and fired more than stock from
// cold; cutting the whole, before that, a fifth off a TIE's cannons left it
// none.)
void test_ship_heat() {
    const std::filesystem::path game = game_dir();
    const std::filesystem::path vehicles = game.empty() ? std::filesystem::path{} : world_ships_dir(game / "vehicles");
    if (game.empty() || !std::filesystem::exists(vehicles / "all_fly_xwing_sc" / "all_fly_xwing_sc.ini")) {
        std::printf("ship heat: no game or exported ships (tools/assets/rebuild_imported_assets.py)\n");
        CHECK(false);
        return;
    }
    ItemCatalog catalog;
    catalog.load(game / "items" / "swg_catalog.ini");
    std::vector<ItemDef> parts;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::ship_part && (def.slot == "weapon" || def.slot == "turret")) parts.push_back(def);
    }
    for (const double rate : {0.7, 1.3}) {  // (no part in the catalog cuts heat yet)
        for (const char* slot : {"weapon", "turret"}) {
            ItemDef cut;
            cut.id = std::format("test_{}_heat_cut_{}", slot, rate);
            cut.kind = ItemKind::ship_part;
            cut.slot = slot;
            (cut.slot == "weapon" ? cut.ship.heat : cut.ship.turret_heat) = 0.5;
            (cut.slot == "weapon" ? cut.ship.fire_rate : cut.ship.turret_fire_rate) = rate;
            parts.push_back(cut);
        }
    }
    const size_t catalog_parts = parts.size();
    CHECK(catalog_parts >= 4);
    int checked = 0, endless = 0, over_cap = 0, too_fast = 0, was_endless = 0, heavies = 0, heavy_off = 0;
    std::printf("ship heat (shots from cold / shots a second over a minute; was: scaling the net heat, 0d1449d):\n");
    for (const VehicleClass& base : load_world_ships(vehicles)) {
        const VehicleClass stock_class = derive_ship_class(base, quantize_ship_mods(stock_ship_mods()));
        // Its guns: the pilot's (seat 0), then each gunner's.
        std::vector<std::pair<int, int>> guns;  // seat, slot
        if (stock_class.loadout.weapons[0]) guns.emplace_back(0, 0);
        for (size_t seat = 0; seat < stock_class.seats.size(); ++seat) {
            for (int slot = 0; slot < weapon_slots; ++slot) {
                if (stock_class.seats[seat].loadout.weapons[size_t(slot)]) guns.emplace_back(int(seat) + 1, slot);
            }
        }
        const auto gun_of = [](const VehicleClass& c, std::pair<int, int> at) -> const WeaponDef& {
            return at.first == 0 ? *c.loadout.weapons[0] : *c.seats[size_t(at.first - 1)].loadout.weapons[size_t(at.second)];
        };
        for (const auto at : guns) {
            const WeaponDef& stock_gun = gun_of(stock_class, at);
            if (stock_gun.heat_per_shot <= 0) continue;
            const ShipHeatRun stock = run_ship_gun(stock_gun);
            if (stock.cold == 0) continue;  // (never overheats firing non-stop, as in Battlefront II)
            ShipHeatRun worst_cold = stock, worst_rate = stock, worst_was = stock;
            double rate_allow = 1;
            std::string standard;  // each catalog part's at Standard
            for (size_t p = 0; p < parts.size(); ++p) {
                const ItemDef& part = parts[p];
                if ((part.slot == "weapon") != (at.first == 0)) continue;  // a pilot's guns take a weapon part, gunners' a turret part
                for (const ItemGrade grade : {ItemGrade::flawed, ItemGrade::standard, ItemGrade::fine, ItemGrade::exceptional,
                                              ItemGrade::legendary}) {
                    const ItemInstance inst{.id = 1, .def_id = part.id, .grade = grade};
                    const ShipMods pm = ship_part_mods(part, inst);
                    ShipMods m = stock_ship_mods();
                    m.fire_rate = pm.fire_rate;
                    m.heat = pm.heat;
                    m.turret_fire_rate = pm.turret_fire_rate;
                    m.turret_heat = pm.turret_heat;
                    m = quantize_ship_mods(m);
                    const WeaponDef w = gun_of(derive_ship_class(base, m), at);
                    const ShipHeatRun r = run_ship_gun(w);
                    ++checked;
                    // Before (0d1449d): the rate changed, then the net heat scaled.
                    WeaponDef was = stock_gun;
                    was.heat_shots_cap = stock.cold * max_heat_shots_gain;
                    was.shot_delay /= std::max(0.1, at.first == 0 ? m.fire_rate : m.turret_fire_rate);
                    enforce_heat_cap(was);
                    was.heat_per_shot = scaled_heat_per_shot(was, at.first == 0 ? m.heat : m.turret_heat, true);
                    const ShipHeatRun before = run_ship_gun(was);
                    // Never overheating but firing no faster than the stock gun
                    // overheating (so slow it cools a whole overheat between
                    // shots: a gunship's ball turret at 0.7x) isn't endless.
                    const bool stops = r.cold > 0 || r.sustained <= stock.sustained + 1e-9;
                    const bool stopped = before.cold > 0 || before.sustained <= stock.sustained + 1e-9;
                    if (!stopped) ++was_endless;
                    if (!stopped || (before.cold > worst_was.cold && worst_was.cold < (1 << 20))) {
                        worst_was = stopped ? before : ShipHeatRun{1 << 20, before.sustained};
                    }
                    if (p < catalog_parts && grade == ItemGrade::standard) {
                        const auto shots = [](const ShipHeatRun& x) { return x.cold == 0 ? std::string("-") : std::to_string(x.cold); };
                        standard += std::format(" | {} {}/{:.2f} (was {}/{:.2f})", part.id, shots(r), r.sustained, shots(before),
                                                before.sustained);
                    }
                    if (part.id == "ship_weapon_cannon_heavy" && grade == ItemGrade::standard) {
                        // Heavier hits, paid for in shots: 85 to 90% of stock's
                        // from cold (a gun that overheats in a shot or two can't
                        // drop one), and no more a second over a minute.
                        const double share = double(r.cold) / stock.cold;
                        const bool off = r.cold == 0 || r.sustained > stock.sustained + 1e-9 ||
                                         (stock.cold >= 5 ? share < 0.85 || share > 0.90 : r.cold > stock.cold);
                        ++heavies;
                        heavy_off += off;
                        if (off) std::printf("  HEAVY OFF: %s %d/%.2f of stock %d/%.2f\n", base.name.c_str(), r.cold, r.sustained,
                                             stock.cold, stock.sustained);
                    }
                    if (!stops) {
                        ++endless;
                        std::printf("  ENDLESS: %s %s %s\n", base.name.c_str(), part.id.c_str(), std::string(item_grade_name(grade)).c_str());
                    }
                    if (!stops || r.cold > worst_cold.cold) worst_cold = stops ? r : ShipHeatRun{1 << 20, r.sustained};
                    const double rate = full_rate_shot_time(stock_gun) / full_rate_shot_time(w);
                    if (r.sustained / std::max(1.0, rate) > worst_rate.sustained / std::max(1.0, rate_allow)) {
                        worst_rate = r;
                        rate_allow = rate;
                    }
                }
            }
            const bool over = worst_cold.cold > std::ceil(stock.cold * max_heat_shots_gain) + 1;
            const bool fast = worst_rate.sustained / stock.sustained / std::max(1.0, rate_allow) > max_heat_shots_gain + 0.02;
            over_cap += over;
            too_fast += fast;
            const std::string was_cold = worst_was.cold >= (1 << 20) ? std::string("never") : std::to_string(worst_was.cold);
            std::printf("  %-28s %-34s stock %d/%.2f%s | most cooled %d/%.2f (was %s)%s\n", base.name.c_str(),
                        stock_gun.name.c_str(), stock.cold, stock.sustained, standard.c_str(), worst_cold.cold,
                        worst_rate.sustained, was_cold.c_str(), over || fast ? "  <-- over" : "");
        }
    }
    std::printf("ship heat: %d builds, %d endless (%d scaling the net heat), %d over the shots cap, %d too fast sustained; "
                "Heavy Laser Cannon on %d guns, %d off 85-90%% of stock's shots from cold\n",
                checked, endless, was_endless, over_cap, too_fast, heavies, heavy_off);
    CHECK(checked > 100 && endless == 0 && over_cap == 0 && too_fast == 0);
    CHECK(heavies >= 8 && heavy_off == 0);
}

// Bug report 46: a starship's least speed is half Battlefront's, at most 15
// m/s, and nothing that improves a ship raises it: an engine part at any Mk
// and grade, every part at its best, a pilot's Hotshot speed, a dearer
// chassis.
void test_min_speed() {
    CHECK(near(starship_min_speed(35), 15) && near(starship_min_speed(20), 10) && near(starship_min_speed(25), 12.5));
    CHECK(starship_class("all_fly_xwing_sc") && starship_class("IMP_FLY_TROOPTRANS") && starship_class("cis_fly_droidgunship"));
    CHECK(!starship_class("all_fly_snowspeeder") && !starship_class("rep_fly_gunship") && !starship_class("all_fly_xwing"));

    // A ship flown throttled back, over flat ground (the open world's way)
    // with its pilot's vehicle speed `scale`: the speed it settles at.
    const Heightfield ground{101, 20.0, -1000, -1000, std::vector<float>(size_t(101 * 101), 0.0f)};
    const World world{ground};
    const auto slowest = [&](const VehicleClass& cls, double scale) {
        MoveState s;
        s.position = {0, 300, 800};
        s.grounded = false;
        s.velocity = {0, 0, -cls.max_speed};
        MoveInput in;
        in.forward = -127;
        for (int i = 0; i < 600; ++i) simulate_vehicle(s, in, world, cls, 1.0 / 60, nullptr, scale);
        return s.velocity.length();
    };

    std::vector<VehicleClass> bases = {flyer("test_fighter", 3, 4)};
    const std::filesystem::path game = game_dir();
    ItemCatalog catalog;
    if (!game.empty()) catalog.load(game / "items" / "swg_catalog.ini");
    if (catalog.find("ship_engine") == nullptr) {
        // (No game here: a chassis and an engine as sold.)
        const auto dir = std::filesystem::temp_directory_path() / "swbfo_ships_min_speed_test";
        std::filesystem::create_directories(dir);
        {
            std::ofstream f(dir / "catalog.ini");
            f << "[item]\nId = chassis_test\nName = Chassis\nKind = ship_chassis\nVehicle = test_fighter\n"
                 "Faction = rebellion\nRole = fighter\n\n"
                 "[item]\nId = ship_engine\nName = Ship Engine\nKind = ship_part\nSlot = engine\nSpeed = 1.045\n"
                 "Turn = 1.06\n";
        }
        catalog = ItemCatalog{};
        catalog.load(dir / "catalog.ini");
        std::filesystem::remove_all(dir);
    }
    const std::filesystem::path vehicles = game.empty() ? std::filesystem::path{} : world_ships_dir(game / "vehicles");
    if (!game.empty() && std::filesystem::exists(vehicles / "all_fly_xwing_sc" / "all_fly_xwing_sc.ini")) {
        // Every chassis's class, as exported: down from Battlefront's MinSpeed.
        bases = load_world_ships(vehicles);
        CHECK(bases.size() == world_ship_classes.size());
        for (const VehicleClass& cls : bases) {
            const Ini ini = Ini::load(vehicles / cls.name / (cls.name + ".ini"));
            const double bf2 = ini.section("vehicle")->number("MinSpeed", 0);
            std::printf("%s: least speed %.1f m/s (Battlefront's %.1f)\n", cls.name.c_str(), cls.min_speed, bf2);
            CHECK(bf2 > 0 && cls.min_speed < bf2);
            CHECK(near(cls.min_speed, starship_min_speed(bf2)) && cls.min_speed <= starship_min_speed_cap);
            CHECK(cls.min_speed > 0 && cls.min_speed < cls.max_speed);
        }
        // A ground map's flyer keeps Battlefront's.
        const std::filesystem::path snow = vehicles / "all_fly_snowspeeder" / "all_fly_snowspeeder.ini";
        if (std::filesystem::exists(snow)) {
            CHECK(near(load_vehicle_class(snow).min_speed, Ini::load(snow).section("vehicle")->number("MinSpeed", 0)));
        }
        // A dearer chassis of a side (the quartermaster's ladder) is no slower at its slowest.
        std::map<std::string, std::vector<const ItemDef*>> by_faction;
        for (const ItemDef& def : catalog.all()) {
            if (def.kind == ItemKind::ship_chassis && def.faction != "neutral" && !galaxies_ship_class(def.vehicle) &&
                !veteran_ship_class(def.vehicle)) {
                by_faction[def.faction].push_back(&def);
            }
        }
        CHECK(by_faction.size() == 4);
        for (auto& [faction, list] : by_faction) {
            std::sort(list.begin(), list.end(),
                      [](const ItemDef* a, const ItemDef* b) { return a->cost_faction_points < b->cost_faction_points; });
            double last = 1e9;
            for (const ItemDef* def : list) {
                const auto cls = std::find_if(bases.begin(), bases.end(),
                                              [&](const VehicleClass& v) { return v.name == def->vehicle; });
                CHECK(cls != bases.end());
                if (cls == bases.end()) continue;
                CHECK(cls->min_speed <= last + 1e-9);
                last = cls->min_speed;
            }
        }
    }

    // The engine as sold, Mk 0 to X and Flawed to Legendary, each better
    // than the last; then every part at its best.
    const ItemDef* sold = catalog.find("ship_engine");
    CHECK(sold != nullptr && sold->ship.speed > 1);
    if (sold == nullptr) return;
    const ItemDef& engine = *sold;
    std::vector<ShipMods> better;  // each improves on the one before
    better.push_back(stock_ship_mods());
    for (int mark = 0; mark <= max_mark; ++mark) {
        for (int g = 0; g < item_grade_count; ++g) {
            const ItemInstance inst{.id = 1, .def_id = engine.id, .grade = ItemGrade(g), .mark = mark};
            ShipMods m = stock_ship_mods();
            m.speed = ship_part_mods(engine, inst).speed;
            m.turn = ship_part_mods(engine, inst).turn;
            if (m.speed >= better.back().speed) better.push_back(quantize_ship_mods(m));
        }
    }
    CHECK(better.size() > 10 && better.back().speed > 1.1);  // Mk X Legendary: +15.75%
    // Every part at Mk X, Legendary, on a loadout.
    std::vector<ItemInstance> items;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::ship_chassis) {
            items.push_back({.id = 1, .def_id = def.id});
            break;
        }
    }
    CHECK(items.size() == 1);
    ShipLoadout lo;
    lo.chassis_id = 1;
    uint64_t next_id = 2;
    for (const std::string_view slot : ship_part_slots) {
        for (const ItemDef& def : catalog.all()) {
            if (def.kind != ItemKind::ship_part || def.slot != slot) continue;
            items.push_back({.id = next_id, .def_id = def.id, .grade = ItemGrade::legendary, .mark = max_mark});
            lo.part_ids[std::string(slot)] = next_id++;
            break;  // its first: the plain part
        }
    }
    const auto best = resolve_ship(lo, items, catalog);
    CHECK(best.has_value() && best->mods.speed >= better.back().speed - 1e-9);
    if (best) better.push_back(best->mods);

    for (const VehicleClass& base : bases) {
        double last = base.min_speed;
        for (const ShipMods& m : better) {
            const VehicleClass d = derive_ship_class(base, m);
            CHECK(d.max_speed >= base.max_speed - 1e-9);  // improved...
            CHECK(d.min_speed <= base.min_speed + 1e-9);  // ...and never slower at its slowest
            CHECK(d.min_speed <= last + 1e-9);
            last = d.min_speed;
        }
        // Flown, throttled back: no faster for a better engine or a Hotshot pilot.
        const double stock = slowest(base, 1.0);
        CHECK(near(stock, base.min_speed, 0.05));
        CHECK(slowest(derive_ship_class(base, better.back()), 1.0) <= stock + 1e-6);
        CHECK(slowest(base, 1.3) <= stock + 1e-6);
        CHECK(slowest(derive_ship_class(base, better.back()), 1.3) <= stock + 1e-6);
    }
}

// Battlefront II's six space maps, if they're exported here: each side keeps
// one loaner of each of its four classes and gets pads beside them; each
// chassis is its side's ship of its role there, and every chassis can be
// summoned on either side.
void test_exported_hangars() {
    const std::filesystem::path game = game_dir();
    ItemCatalog catalog;
    if (!game.empty()) catalog.load(game / "items" / "swg_catalog.ini");
    if (game.empty() || !std::filesystem::exists(game / "imported_assets" / "maps" / "spa1" / "spa1_assault.ini")) {
        return;  // exported BF2 assets absent on CI/clean tree
    }
    for (const char* name : {"space_yavin.ini", "space_hoth.ini", "space_tatooine.ini", "space_kashyyyk.ini",
                             "space_mygeeto.ini", "space_felucia.ini"}) {
        const Battlefield f = load_battlefield(game / "battlefields" / name);
        const auto world = load_world(f.terrain);
        const HangarPlan plan = plan_hangars(f, *world);
        for (int team = 0; team < 2; ++team) {
            int loaners = 0, moved = 0;
            std::set<int> classes;
            for (size_t i = 0; i < f.vehicle_spawns.size(); ++i) {
                const int v = f.vehicle_spawns[i].vehicle[size_t(team)];
                if (v < 0 || f.vehicles[size_t(v)].kind != VehicleKind::flyer || f.vehicle_spawns[i].turret_team >= 0) continue;
                classes.insert(v);
                if (plan.keep[i]) {
                    ++loaners;
                    if ((plan.position[i] - f.vehicle_spawns[i].position).length() > 0.01) ++moved;
                }
            }
            const int pads = int(std::count_if(plan.pads.begin(), plan.pads.end(),
                                               [&](const ShipPad& p) { return p.team == team; }));
            std::printf("%s %s: %d loaners (%d moved), %d pads\n", name, f.teams[size_t(team)].name.c_str(), loaners,
                        moved, pads);
            CHECK(loaners == int(classes.size()));
            CHECK(classes.size() == 4);
            CHECK(pads >= 2);
            CHECK(large_pads(f, plan, team) >= 1);
            for (const ShipPad& p : plan.pads) {
                if (p.team == team) CHECK(pads_clear(f, plan, p));
            }
            // Each role has a stock ship for the bots.
            for (const std::string_view role : ship_roles) {
                const auto stock = stock_ship_class(f, team, role);
                CHECK(stock.has_value() && flyer_role(f, *stock) == role);
                for (const ItemDef& def : catalog.all()) {
                    if (def.kind == ItemKind::ship_chassis && def.ship_role == role &&
                        def.faction == normalize_faction(f.teams[size_t(team)].name) &&
                        !galaxies_ship_class(def.vehicle) && !veteran_ship_class(def.vehicle)) {
                        CHECK(stock.has_value() && f.vehicles[size_t(*stock)].name == def.vehicle);
                    }
                }
            }
            // Every side's chassis flies here, for either side: the battle
            // knows its class, and one of the side's pads takes it.
            for (const ItemDef& def : catalog.all()) {
                if (def.kind != ItemKind::ship_chassis) continue;
                const auto cls = std::find_if(f.vehicles.begin(), f.vehicles.end(),
                                              [&](const VehicleClass& v) { return v.name == def.vehicle; });
                CHECK(cls != f.vehicles.end());
                if (cls == f.vehicles.end()) continue;
                if (oversized_ship(*cls)) {
                    // Too big for any pad: summoned outside the hangar's mouth,
                    // flying, from one of the side's pads (docs/SHIPS.md Part 7).
                    CHECK(std::any_of(plan.pads.begin(), plan.pads.end(), [&](const ShipPad& p) {
                        return p.team == team && hangar_mouth_spot(*world, p, *cls).has_value();
                    }));
                    continue;
                }
                CHECK(std::any_of(plan.pads.begin(), plan.pads.end(),
                                  [&](const ShipPad& p) { return p.team == team && ship_fits_pad(*cls, p); }));
            }
        }
    }
}

// Bug report 210: a fusion cutter held on a player's own parked Droid
// Starfighter in the open world mended nothing (no one has a side there, and
// it asked for an ally) while its Tactician experience came anyway. Now it
// mends their ship, whole in its chassis's own time though an Armor part
// gives it half again the health, and a speeder of theirs; in a match too.
// Its experience is what it mends: none on a whole ship or on nothing.
std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "professions" / "professions.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

void test_fusion_cutter_mends_ships() {
    VehicleClass fighter = flyer("cis_fly_droidfighter_sc", 4, 4);
    fighter.max_health = 2250;  // (Battlefront II's)
    VehicleClass speeder;
    speeder.name = speeder.label = "speeder_test";
    speeder.kind = VehicleKind::hover;
    speeder.max_health = 1000;
    const std::vector<VehicleClass> classes = {fighter, speeder};
    const auto aim_from = [](Vec3 feet, Vec3 target) {
        const Vec3 d = target - (feet + Vec3{0, eye_height, 0});
        return std::pair{float(std::atan2(-d.x, -d.z)), float(std::atan2(d.y, std::hypot(d.x, d.z)))};
    };

    // The open world: a Tactician's own droid fighter and speeder.
    const Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    const World world{ground};
    const std::vector<ShipPad> pads = plan_starport_pads(world, {0, 0, 0}, std::span<const VehicleClass>(&fighter, 1), 4, 180);
    CHECK(pads.size() >= 2);
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_fusion_cutter_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_droid\nName = Droid Starfighter\nKind = ship_chassis\nVehicle = cis_fly_droidfighter_sc\n"
             "Faction = separatists\nRole = fighter\n\n"
             "[item]\nId = part_armor\nName = Plating\nKind = ship_part\nSlot = armor\nHull = 1.5\n\n"
             "[item]\nId = cutter\nName = Separatist Fusion Cutter\nKind = weapon\nArchetype = gadget\nGadget = repair\n"
             "Slot = secondary\n\n"
             "[item]\nId = speeder_item\nName = Test Speeder\nKind = vehicle\nVehicle = speeder_test\nSlot = mount\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    ProfessionBook book;
    book.load(repo_root() / "game" / "professions" / "professions.ini");
    const WeaponDef cutter_def = catalog.resolve_weapon(*catalog.find("cutter"));
    CHECK(cutter_def.projectile == Projectile::repair && cutter_def.heal > 0);
    const double heal = cutter_def.heal, every = cutter_def.shot_delay;
    if (pads.size() >= 2) {
        SqliteCharacterStore store(dir / "store.sqlite");
        const CharacterRecord pilot = store.create("Pilot", pads[1].position, 0.0f);
        const ItemInstance chassis = store.grant_item({0, pilot.id, "chassis_droid"});
        const ItemInstance armor = store.grant_item({0, pilot.id, "part_armor"});
        const ItemInstance cutter = store.grant_item({0, pilot.id, "cutter"});
        const ItemInstance bike = store.grant_item({0, pilot.id, "speeder_item"});
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = pads[1].position;
        config.world_vehicles = classes;
        GameServer server(srv_link, world, config, &store);
        server.set_world_pads(pads);
        ClientConfig cc{.server = server_ep, .name = "Pilot"};
        cc.world_vehicles = classes;
        GameClient client(cli_link, world, cc);
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const uint32_t me = client.self().id;
        ShipLoadout lo;
        lo.slot_index = 0;
        lo.name = "Vulture";
        lo.chassis_id = chassis.id;
        lo.part_ids = {{"armor", armor.id}};
        client.save_ship_loadout(lo);
        CHECK(!client.char_loadouts().empty());
        if (!client.char_loadouts().empty()) {
            CharacterLoadout kit = client.char_loadouts().front();
            kit.secondary_id = cutter.id;
            client.save_loadout(kit);
        }
        run(0.5);
        const auto press_use = [&] {
            client.set_input({.use = true});
            run(0.15);
            client.set_input({});
            run(1.0);
        };
        const auto teleport = [&](Vec3 to) {
            if (const MoveState* s = server.state_of(me)) {
                MoveState moved = *s;
                moved.position = {to.x, s->position.y, to.z};
                moved.velocity = {};
                server.set_state(me, moved);
            }
        };
        // Summoned, flown clear of the pads and left there.
        client.summon_ship(0);
        run(1.0);
        CHECK(server.state_of(me) && server.state_of(me)->vehicle >= int(classes.size()));
        teleport({120, 0, -150});
        run(0.5);
        press_use();
        CHECK(server.state_of(me) && server.state_of(me)->vehicle < 0);
        const auto owned = [&](bool ship) -> std::optional<net::VehicleState> {
            for (const net::VehicleState& v : server.vehicles()) {
                if (v.owner == me && v.alive && (size_t(v.vehicle) >= classes.size()) == ship) return v;
            }
            return std::nullopt;
        };
        const auto tactician = [&] {
            const auto* p = server.professions_of(me);
            return p ? profession_xp(*p, "tactician") : int64_t(0);
        };
        // Held on the vehicle for `seconds`: when it was whole (-1: never).
        const auto hold_on = [&](const net::VehicleState& v, double seconds) {
            const auto [yaw, pitch] = aim_from(server.state_of(me)->position, v.position + Vec3{0, 0.5, 0});
            const double started = now;
            double whole_at = -1;
            const double end = now + seconds;
            while (now < end) {
                client.set_input({.yaw = yaw, .pitch = pitch, .secondary = true});
                run(1.0 / 60.0);
                if (whole_at < 0) {
                    for (const net::VehicleState& s : server.vehicles()) {
                        if (s.id == v.id && s.health >= s.max_health - 1e-3) whole_at = now - started;
                    }
                }
            }
            client.set_input({});
            run(0.2);
            return whole_at;
        };

        const auto ship = owned(true);
        CHECK(ship.has_value());
        double carried = 0;  // (experience owed short of a whole point carries on)
        const double repair_rate = 0.15 * double(level_unit_xp(1));  // (a 5 s of full mending)
        if (ship) {
            const double top = ship->max_health;
            CHECK(near(top, 2250 * 1.5, 2));  // its Armor part's half again
            // Whole: held on it, and on nothing, no experience.
            const int64_t xp0 = tactician();
            hold_on(*ship, 6.0);
            const auto [away_yaw, away_pitch] = aim_from(server.state_of(me)->position, ship->position);
            client.set_input({.yaw = away_yaw + float(std::numbers::pi), .pitch = 0, .secondary = true});
            run(6.0);
            client.set_input({});
            run(0.2);
            CHECK(tactician() == xp0);

            // A quarter left: whole in its chassis's own time, as a stock
            // droid fighter (2250) at the cutter's rate, its uses a half
            // second apart (it was never, and in a match 1.5 times as long).
            CHECK(server.set_vehicle_health(ship->id, top * 0.25));
            run(0.1);
            const double expect = 0.75 * 2250 / (heal / every);
            const double took = hold_on(*ship, expect + 8.0);  // (and on, its experience paid)
            std::printf("fusion cutter: open-world droid fighter (%.0f health) 25%% to whole in %.2f s (expected %.2f)\n",
                        top, took, expect);
            CHECK(took > 0 && std::abs(took - expect) <= every + 0.1);
            // Its owner's client sees it whole.
            const auto seen = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                           [&](const net::VehicleState& v) { return v.id == ship->id; });
            CHECK(seen != client.vehicles().end() && seen->health >= seen->max_health - 1);
            // Its experience: a use's mending is a tenth of 0.15 u at the
            // Tactician's level (a use every half second, 0.15 u a 5 s;
            // docs/XP_BALANCE.md 4.5), its whole points paid. (Level 1 here.)
            const double owed = 0.75 * 2250 / heal * repair_rate * every / 5.0;
            const double due = std::floor(owed + 1e-9);
            carried = owed - std::floor(owed + 1e-9);
            const int64_t got = tactician() - xp0;
            std::printf("fusion cutter: %lld Tactician experience for it (expected %.0f)\n", (long long)got, due);
            CHECK(got > 0 && std::abs(double(got) - due) <= 4);
        }

        // A speeder of theirs (a ground vehicle): the ship put away first,
        // then the speeder called beside them.
        client.use_item(bike.id);
        run(0.5);
        client.use_item(bike.id);
        run(0.5);
        const auto ride = owned(false);
        CHECK(ride.has_value() && !owned(true).has_value());
        if (ride) {
            CHECK(near(ride->max_health, 1000, 1e-3));
            CHECK(server.set_vehicle_health(ride->id, 250));
            run(0.1);
            const int64_t xp0 = tactician();
            const double expect = 750 / (heal / every);
            const double took = hold_on(*ride, expect + 7.0);
            std::printf("fusion cutter: speeder 25%% to whole in %.2f s (expected %.2f)\n", took, expect);
            CHECK(took > 0 && std::abs(took - expect) <= every + 0.1);
            const double due = std::floor(carried + 750 / heal * repair_rate * every / 5.0 + 1e-9);
            CHECK(std::abs(double(tactician() - xp0) - due) <= 4);
        }
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove_all(dir);

    // A match: a marine's own X-wing (its parts' 1.2 hull, 2400 health) is
    // whole in a stock X-wing's time (2000 at the cutter's rate).
    {
        Battlefield field = hangar_field();
        field.teams[0].loadouts[0].weapons[secondary_slot] = gadget_weapon("repair");
        const Heightfield floor(9, 300.0, -1200.0, -1200.0, std::vector<float>(81, 0.0f));
        const World flat{floor};
        net::LoopbackHub hub;
        net::LoopbackLink server_link{hub, {1, 1}};
        ServerConfig cfg;
        cfg.battlefield = field;
        cfg.respawn_delay = 1;
        GameServer server(server_link, flat, cfg);
        net::LoopbackLink link{hub, {10, 1}};
        ClientConfig cc{.server = {1, 1}, .name = "Wedge"};
        cc.battlefield = server.match()->battlefield();
        GameClient client(link, flat, cc);
        double t = 0;
        const auto step = [&](double seconds) {
            for (int i = 0; i < int(std::round(seconds * 60)); ++i, t += 1.0 / 60) {
                server.update(t);
                client.update(t);
            }
        };
        step(0.3);
        client.request_spawn(0, 0);
        step(0.5);
        CHECK(client.spawned());
        const uint32_t me = client.self().id;
        ShipSpec spec;
        spec.slot = 2;
        spec.name = "Red Five";
        spec.vehicle = "all_fly_xwing_sc";
        spec.faction = "rebellion";
        spec.role = "fighter";
        spec.mods.cannons = true;
        spec.mods.hull = 1.2;
        spec.mods = quantize_ship_mods(spec.mods);
        server.set_player_ships(me, {spec});
        // Onto the pad at the freed X-wing spot (spawned at x -40).
        GameClient::Controls walk;
        walk.yaw = -std::numbers::pi / 2;
        for (int i = 0; i < 600 && std::abs(client.predicted().position.x + 15) > 1.0; ++i) {
            walk.forward = client.predicted().position.x < -15 ? 1 : -1;
            client.set_input(walk);
            step(1.0 / 60);
        }
        client.set_input({});
        step(0.2);
        client.summon_ship(2);
        step(1.5);
        CHECK(server.state_of(me) && server.state_of(me)->vehicle >= int(field.vehicles.size()));
        client.set_input({.use = true});
        step(0.15);
        client.set_input({});
        step(0.8);
        CHECK(server.state_of(me) && server.state_of(me)->vehicle < 0);
        std::optional<net::VehicleState> ship;
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.owner == me && v.alive) ship = v;
        }
        CHECK(ship.has_value());
        if (ship) {
            CHECK(near(ship->max_health, 2400, 1));
            CHECK(server.set_vehicle_health(ship->id, ship->max_health * 0.25));
            step(0.1);
            const WeaponDef cutter = gadget_weapon("repair");
            const double expect = 0.75 * 2000 / (cutter.heal / cutter.shot_delay);
            const Vec3 feet = server.state_of(me)->position;
            const auto [yaw, pitch] = aim_from(feet, ship->position + Vec3{0, 0.5, 0});
            const double started = t;
            double took = -1;
            for (int i = 0; i < int((expect + 4) * 60) && took < 0; ++i) {
                client.set_input({.yaw = yaw, .pitch = pitch, .secondary = true});
                step(1.0 / 60);
                for (const net::VehicleState& s : server.vehicles()) {
                    if (s.id == ship->id && s.health >= s.max_health - 1e-3) took = t - started;
                }
            }
            client.set_input({});
            std::printf("fusion cutter: match X-wing (2400 health) 25%% to whole in %.2f s (expected %.2f)\n", took, expect);
            CHECK(took > 0 && std::abs(took - expect) <= cutter.shot_delay + 0.1);
        }
    }
}

// Galaxies' own starships (docs/SHIPS.md Part 7): a class built on a
// Battlefront II class (Base) at a tier (TierFactor), too big for a pad or
// not, and the pieces its parts show.
void test_galaxies_ships() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_galaxies_ships_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "test_base_fighter.ini")
        << "[vehicle]\nName = test_base_fighter\nKind = flyer\nModel = base.gltf\nMaxHealth = 1000\nMaxSpeed = 80\n"
           "MinSpeed = 20\nBoostSpeed = 120\nBounds = -4 -1 -5 4 1 5\nThrust = a\nThrust = b\n\n"
           "[weapon]\nName = base_gun\nProjectile = bolt\nShotDelay = 0.2\nMaxDamage = 100\nVelocity = 600\n"
           "Gravity = 0\nLifeSpan = 2\n\n[chunk]\nModel = base_chunk.gltf\n";
    std::ofstream(dir / "swg_ship_test.ini")
        << "[vehicle]\nName = swg_ship_test\nBase = test_base_fighter\nTierFactor = 0.75\nModel = own.gltf\n"
           "Bounds = -12 -1 -6 12 1 6\nThrust = c\nDrop = chunk\n";
    const VehicleClass base = load_vehicle_class(dir / "test_base_fighter.ini");
    const VehicleClass ship = load_vehicle_class(dir / "swg_ship_test.ini");
    CHECK(ship.name == "swg_ship_test" && ship.kind == VehicleKind::flyer);
    CHECK(ship.model.filename() == "own.gltf");
    CHECK(near(ship.max_health, base.max_health * 0.75) && near(ship.max_speed, base.max_speed * 0.75));
    CHECK(near(ship.boost_speed, base.boost_speed * 0.75));
    CHECK(ship.min_speed <= base.min_speed + 1e-9);  // its least speed stays (no faster than its top)
    CHECK(ship.loadout.weapons[0] && base.loadout.weapons[0]);
    if (ship.loadout.weapons[0] && base.loadout.weapons[0]) {
        CHECK(near(ship.loadout.weapons[0]->damage, base.loadout.weapons[0]->damage * 0.75));
    }
    CHECK(near(ship.bounds_max.x, 12));  // its own size, not its base's
    CHECK(near(ship.turn_rate, base.turn_rate));
    // A Galaxies class by its name, a starship; too wide for the large pad.
    CHECK(galaxies_ship_class("swg_ship_test") && !galaxies_ship_class("all_fly_xwing_sc"));
    CHECK(starship_class("swg_ship_test"));
    CHECK(oversized_ship(ship) && !oversized_ship(base));
    VehicleClass bf2_big = ship;
    bf2_big.name = "rep_fly_gunship_sc";
    CHECK(!oversized_ship(bf2_big));  // Battlefront's own size the pads
    // Its wings shut landed (the B-wing's hangs 12 m down open): it sits on
    // its lowest point shut, LandedBottom, not its open box's.
    std::ofstream(dir / "swg_ship_hanging.ini")
        << "[vehicle]\nName = swg_ship_hanging\nBase = test_base_fighter\nModel = own.gltf\n"
           "Bounds = -1 -12 -2 1 1 3\nLandedBottom = -0.9\n";
    const double hanging = load_vehicle_class(dir / "swg_ship_hanging.ini").landed_height;
    CHECK(hanging >= 0.9 - 1e-9 && hanging < 2);
    // A Clone Wars veteran: its base's model and wreck, at x1.1, a starship.
    // Its base exported (imported_assets/vehicles/<base>/), read from a
    // relative path too: the base's file names stay found.
    const auto exported = dir / "imported_assets" / "vehicles" / "test_base_fighter";
    std::filesystem::create_directories(exported);
    std::filesystem::create_directories(dir / "vehicles");
    std::filesystem::copy_file(dir / "test_base_fighter.ini", exported / "test_base_fighter.ini");
    std::ofstream(dir / "vehicles" / "veteran_test.ini")
        << "[vehicle]\nName = veteran_test\nBase = test_base_fighter\nLabel = Veteran Test\nTierFactor = 1.1\n";
    CHECK(veteran_ship_class("veteran_test") && !veteran_ship_class("swg_ship_test") && starship_class("veteran_test"));
    std::vector<std::filesystem::path> vet_paths{dir / "vehicles" / "veteran_test.ini"};
    if (const auto rel = std::filesystem::relative(vet_paths[0]); !rel.empty() && rel.is_relative()) vet_paths.push_back(rel);
    for (const auto& vp : vet_paths) {
        const VehicleClass vet = load_vehicle_class(vp);
        CHECK(vet.name == "veteran_test" && vet.label == "Veteran Test");
        CHECK(std::filesystem::weakly_canonical(vet.model) == std::filesystem::weakly_canonical(exported / "base.gltf"));
        CHECK(!vet.chunks.empty() && std::filesystem::weakly_canonical(vet.chunks[0].model) ==
                                         std::filesystem::weakly_canonical(exported / "base_chunk.gltf"));
        CHECK(near(vet.max_health, base.max_health * 1.1) && near(vet.max_speed, base.max_speed * 1.1));
    }
    // A freighter's gunners at its own turrets: its turret seats turn full
    // circle, and its belly turret fires from under it, as written.
    std::ofstream(dir / "swg_ship_freighter.ini")
        << "[vehicle]\nName = swg_ship_freighter\nBase = test_base_fighter\nModel = own.gltf\n\n"
           "[seat]\nName = TURRET1\nEyePointOffset = 0 3.5 0\nYawLimits = -180 180\nPitchLimits = -10 80\n"
           "TurretNode = piece_weapon_0_turret\nPitchNode = part_weapon_0_turret_body\n\n"
           "[seat]\nName = TURRET2\nEyePointOffset = 0 -3.0 0\nYawLimits = -180 180\nPitchLimits = -80 10\n"
           "TurretNode = piece_weapon_1_turret\n";
    const VehicleClass freighter = load_vehicle_class(dir / "swg_ship_freighter.ini");
    CHECK(freighter.seats.size() == 2);
    if (freighter.seats.size() == 2) {
        CHECK(freighter.seats[0].turret_node == "piece_weapon_0_turret" &&
              freighter.seats[0].pitch_node == "part_weapon_0_turret_body");
        CHECK(near(freighter.seats[0].yaw_max - freighter.seats[0].yaw_min, 2 * std::numbers::pi));
        CHECK(near(freighter.seats[1].eye.y, -3.0));  // (a Battlefront seat's under the floor is unset: the pilot's)
        CHECK(!freighter.loadout.weapons.empty() && freighter.loadout.weapons[0]);  // the base's guns kept
    }
    const std::vector<VehicleClass> added = load_galaxies_ships(dir / "vehicles");
    CHECK(added.size() == 1 && added[0].name == "veteran_test");
    std::filesystem::remove_all(dir);

    // The pieces a part shows: stock, then Mk V's engine and a heavy cannon.
    CHECK(ship_looks(stock_ship_mods()).cannon == (stock_ship_mods().cannons ? 1 : 0));
    ShipMods m = stock_ship_mods();
    m.cannons = true;
    m.ordnance = false;
    const ShipLooks plain{.engine = 1, .booster = 1, .cannon = 1, .high_cannon = false, .ordnance = false};
    CHECK(ship_looks(m) == plain);
    m.speed = 1 + 0.045 * 1.5;
    m.fire_rate = 0.8;
    m.damage = 1.15 * 1.5;
    const ShipLooks l = ship_looks(m);
    CHECK(l.engine == 2 && l.booster == 1 && l.cannon == 2 && l.high_cannon);
    m.fire_rate = 1.3;
    m.damage = 0.85;
    CHECK(ship_looks(m).cannon == 3 && !ship_looks(m).high_cannon);
    m.cannons = false;
    CHECK(ship_looks(m).cannon == 0);
}

} // namespace
} // namespace swbfo::core

int main() {
    swbfo::core::test_part_mods_and_derived_class();
    swbfo::core::test_loadouts_kept_and_sent();
    swbfo::core::test_loadout_names();
    swbfo::core::test_resolve_from_catalog();
    swbfo::core::test_ship_loadout_items();
    swbfo::core::test_faction_chassis_costs_both();
    swbfo::core::test_ship_catalog();
    swbfo::core::test_galaxies_ships();
    swbfo::core::test_min_speed();
    swbfo::core::test_ship_heat();
    swbfo::core::test_hangar_plan();
    swbfo::core::test_summon();
    swbfo::core::test_summon_finds_pad();
    swbfo::core::test_summon_enemy_hangar();
    swbfo::core::test_space_telemetry();
    swbfo::core::test_exported_hangars();
    swbfo::core::test_world_ships();
    swbfo::core::test_starport_pads_walked_to();
    swbfo::core::test_fusion_cutter_mends_ships();
    return swbfo::test::finish("ships_test");
}
