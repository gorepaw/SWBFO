// Installations (docs/HOUSING.md, Part 4): the harvester and generator maths
// (rates by grade, hoppers, a harvester's own power and its owner's grid,
// a shortfall shared out, hoppers filling, spawns ending, maintenance
// running out), their state in the store (memory and SQLite), the wire, and
// a session through two planets' servers: a harvester and a generator put
// up, pointed at spawns, powered, run for hours by the clock, collected by
// them and from another planet at a Harvester Network terminal, a Hopper
// list, redeeding refused with a full hopper, and a pack-up's hopper going
// to its owner's vault.
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/resources.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

constexpr int64_t hour = 3600;
constexpr int64_t t0 = 1'800'000'000;

StructureType harvester_type() {
    StructureType t;
    t.id = "harvester_mineral_personal";
    t.name = "Personal Mineral Mining Installation";
    t.kind = StructureKind::harvester;
    t.template_name = "t.iff";
    t.exported = true;
    t.min_x = -4, t.max_x = 4, t.min_z = -4, t.max_z = 4;
    t.maintenance = 4;
    t.build_seconds = 10;
    t.category = "mineral";
    t.rate = 8;
    t.hopper = 300;
    t.power = 2;
    return t;
}

StructureType generator_type() {
    StructureType t = harvester_type();
    t.id = "generator_solar";
    t.name = "Solar Power Generator";
    t.kind = StructureKind::generator;
    t.maintenance = 6;
    t.category = "energy";
    t.power = 0;
    return t;
}

ResourceDef spawn(const std::string& id, ResourceCategory category, const std::string& class_id, int64_t ends) {
    ResourceDef r;
    r.id = id;
    r.name = id;
    r.category = category;
    r.class_id = class_id;
    r.starts = t0 - 100 * hour;
    r.ends = ends;
    return r;
}

PlacedStructure standing(const std::string& resource, double power = 0) {
    PlacedStructure s;
    s.owner = 1;
    s.owner_name = "Padme";
    s.state = StructureState::standing;
    s.grade = 1;
    s.pool = 1e6;
    s.accrued_at = t0;
    s.ready_at = t0 - hour;
    s.installation.resource = resource;
    s.installation.running = true;
    s.installation.power = power;
    s.installation.harvested_at = t0;
    return s;
}

void test_maths() {
    const StructureType harv = harvester_type(), gen = generator_type();
    CHECK(near(installation_rate(harv, 1), 8, 1e-9) && near(installation_rate(harv, 0), 6.8, 1e-9));
    CHECK(near(hopper_capacity(harv, 2), 345, 1e-9) && near(hopper_capacity(harv, 3), 390, 1e-9));
    InstallationState st;
    hopper_add(st, "a", 3.5);
    hopper_add(st, "b", 2);
    hopper_add(st, "a", 1);
    CHECK(st.hopper.size() == 2 && near(hopper_amount(st, "a"), 4.5, 1e-9) && near(hopper_total(st), 6.5, 1e-9));
    hopper_add(st, "b", -2);
    CHECK(st.hopper.size() == 1 && hopper_amount(st, "b") == 0);

    const ResourceDef ore = spawn("res_ore", ResourceCategory::mineral, "iron_doonium", t0 + 1000 * hour);
    const ResourceDef sun =
        spawn("res_sun", ResourceCategory::energy, "energy_renewable_unlimited_solar_tatooine", t0 + 1000 * hour);
    const ResourceDef wind =
        spawn("res_wind", ResourceCategory::energy, "energy_renewable_unlimited_wind_tatooine", t0 + 1000 * hour);
    CHECK(installation_takes(harv, ore) && !installation_takes(harv, sun));
    CHECK(installation_takes(gen, sun) && installation_takes(gen, wind) && !installation_takes(gen, ore));
    StructureType solar = gen;
    solar.takes = "solar";
    CHECK(installation_takes(solar, sun) && !installation_takes(solar, wind));

    // Its own power: 20 is 10 hours. Half concentration: 4 an hour.
    {
        PlacedStructure h = standing(ore.id, 20);
        std::vector<InstallationRun> runs{{&h, &harv, &ore, 0.5, 4}};
        run_installations(runs, t0 + 5 * hour);
        CHECK(near(hopper_amount(h.installation, ore.material()), 20, 1e-6) && near(h.installation.power, 10, 1e-6));
        CHECK(h.installation.harvested_at == t0 + 5 * hour && near(h.installation.powered, 1, 1e-9));
        run_installations(runs, t0 + 15 * hour);  // its power runs out half way
        CHECK(near(hopper_amount(h.installation, ore.material()), 40, 1e-6) && near(h.installation.power, 0, 1e-9));
        CHECK(h.installation.powered == 0);
        CHECK(installation_status(h, harv, &ore, 4, t0 + 15 * hour) == "No power");
        CHECK(installation_warning(harv, h, &ore, t0 + 15 * hour) == "has stopped: it has no power.");
        // Stopped: nothing more, and its clock still moves on.
        h.installation.running = false;
        h.installation.power = 100;
        run_installations(runs, t0 + 20 * hour);
        CHECK(near(hopper_amount(h.installation, ore.material()), 40, 1e-6) && h.installation.harvested_at == t0 + 20 * hour);
        CHECK(installation_status(h, harv, &ore, 4, t0 + 20 * hour) == "Stopped");
        CHECK(installation_warning(harv, h, &ore, t0 + 20 * hour).empty());  // (stopped by hand)
    }
    // A hopper fills: no power drawn for what can't go in.
    {
        PlacedStructure h = standing(ore.id, 100);
        hopper_add(h.installation, "res_old", 295);
        std::vector<InstallationRun> runs{{&h, &harv, &ore, 1.0, 4}};
        run_installations(runs, t0 + 5 * hour);
        CHECK(near(hopper_total(h.installation), 300, 1e-6) && near(hopper_amount(h.installation, ore.material()), 5, 1e-6));
        CHECK(near(h.installation.power, 100 - 2 * 5.0 / 8.0, 1e-6));
        CHECK(installation_status(h, harv, &ore, 4, t0 + 5 * hour) == "Hopper full");
        CHECK(installation_warning(harv, h, &ore, t0 + 5 * hour) == "has stopped: its hopper is full.");
    }
    // Its spawn ends part way through an hour.
    {
        const ResourceDef brief = spawn("res_brief", ResourceCategory::mineral, "iron", t0 + 2 * hour + hour / 2);
        PlacedStructure h = standing(brief.id, 100);
        std::vector<InstallationRun> runs{{&h, &harv, &brief, 1.0, 4}};
        run_installations(runs, t0 + 6 * hour);
        CHECK(near(hopper_amount(h.installation, brief.material()), 20, 1e-6));
        CHECK(installation_status(h, harv, &brief, 4, t0 + 6 * hour) == "Its spawn has ended");
    }
    // Maintenance for 3 hours (12 credits at 4 an hour).
    {
        PlacedStructure h = standing(ore.id, 100);
        h.pool = 12;
        std::vector<InstallationRun> runs{{&h, &harv, &ore, 1.0, 4}};
        run_installations(runs, t0 + 10 * hour);
        CHECK(near(hopper_amount(h.installation, ore.material()), 24, 1e-6));
        h.pool = 0;
        CHECK(installation_status(h, harv, &ore, 4, t0 + 10 * hour) == "Out of maintenance");
    }
    // A grid: a generator at full (8 an hour) runs two harvesters (4 an
    // hour); the rest fills its hopper.
    {
        PlacedStructure g = standing(sun.id), a = standing(ore.id), b = standing(ore.id);
        std::vector<InstallationRun> runs{{&g, &gen, &sun, 1.0, 6}, {&a, &harv, &ore, 1.0, 4}, {&b, &harv, &ore, 1.0, 4}};
        run_installations(runs, t0 + 10 * hour);
        CHECK(near(hopper_amount(a.installation, ore.material()), 80, 1e-6) && near(hopper_amount(b.installation, ore.material()), 80, 1e-6));
        CHECK(near(hopper_amount(g.installation, sun.material()), 40, 1e-6));
        CHECK(near(a.installation.powered, 1, 1e-9) && installation_status(a, harv, &ore, 4, t0 + 10 * hour).empty());
    }
    // A shortfall, shared evenly: 2 an hour for 4 wanted.
    {
        PlacedStructure g = standing(sun.id), a = standing(ore.id), b = standing(ore.id);
        std::vector<InstallationRun> runs{{&g, &gen, &sun, 0.25, 6}, {&a, &harv, &ore, 1.0, 4}, {&b, &harv, &ore, 1.0, 4}};
        run_installations(runs, t0 + 10 * hour);
        CHECK(near(hopper_amount(a.installation, ore.material()), 40, 1e-6) && near(hopper_amount(b.installation, ore.material()), 40, 1e-6));
        CHECK(hopper_total(g.installation) < 1e-6 && near(a.installation.powered, 0.5, 1e-9));
        CHECK(installation_status(a, harv, &ore, 4, t0 + 10 * hour) == "Low power");
    }
    // One placed later joins from when it was placed; building time doesn't count.
    {
        PlacedStructure a = standing(ore.id, 100), b = standing(ore.id, 100);
        b.installation.harvested_at = t0 + 4 * hour;
        b.ready_at = t0 + 6 * hour;
        std::vector<InstallationRun> runs{{&a, &harv, &ore, 1.0, 4}, {&b, &harv, &ore, 1.0, 4}};
        run_installations(runs, t0 + 10 * hour);
        CHECK(near(hopper_amount(a.installation, ore.material()), 80, 1e-6) && near(hopper_amount(b.installation, ore.material()), 32, 1e-6));
    }
    // Nothing chosen.
    PlacedStructure idle = standing("");
    CHECK(installation_status(idle, harv, nullptr, 4, t0) == "No spawn chosen");
}

void check_store(StructureStore& store) {
    StructureRecord r{"Naboo", "harvester_mineral_personal", standing("res_ore", 12.5)};
    r.placed.placement.position = {1, 2, 3};
    hopper_add(r.placed.installation, "res_ore", 41.25);
    hopper_add(r.placed.installation, "min_iron", 3);
    r.placed.hoppers = {"Bail", "Sabe"};
    const StructureRecord made = store.create_structure(r);
    std::vector<StructureRecord> back = store.list_structures("Naboo");
    CHECK(back.size() == 1);
    if (back.empty()) return;
    InstallationState want = r.placed.installation;
    CHECK(back[0].placed.installation == want && back[0].placed.hoppers == r.placed.hoppers);
    // Saved again: stopped, emptied.
    r.placed.id = made.placed.id;
    r.placed.installation.running = false;
    r.placed.installation.hopper.clear();
    r.placed.hoppers.clear();
    store.save_structure(r);
    back = store.list_structures("Naboo");
    CHECK(back.size() == 1 && !back[0].placed.installation.running && back[0].placed.installation.hopper.empty());
    CHECK(back.size() == 1 && back[0].placed.hoppers.empty() && back[0].placed.installation.resource == "res_ore");
    // A house: no installation state.
    StructureRecord house{"Naboo", "house", PlacedStructure{}};
    const StructureRecord h = store.create_structure(house);
    for (const StructureRecord& s : store.list_structures("Naboo")) {
        if (s.placed.id == h.placed.id) CHECK(s.placed.installation == InstallationState{});
    }
    CHECK(store.remove_structure(made.placed.id) && store.list_structures("Naboo").size() == 1);
}

void test_store() {
    MemoryCharacterStore memory;
    check_store(*memory.structures());
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_installation_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_store(*sqlite.structures());
    }
    std::filesystem::remove(db);
}

void test_wire() {
    const net::StructureRequest collect{9, net::StructureRequest::collect, "res_ore", 25};
    CHECK(std::get<net::StructureRequest>(net::decode(net::encode(collect))) == collect);
    net::StructureReply answer;
    answer.serial = 3, answer.ok = true, answer.at_network = true;
    net::StructureDetail d;
    d.id = 9, d.type = "harvester_mineral_personal", d.planet = "Naboo", d.can_manage = true, d.can_collect = true;
    d.resource = "res_ore", d.status = "Low power", d.running = true, d.concentration = 0.75f, d.rate = 6;
    d.power = 12.5f, d.power_draw = 2, d.powered = 0.5f, d.hopper_capacity = 300, d.spawn_ends_in = 86400;
    d.hopper = {{"res_ore", 41.25f}, {"min_iron", 3}};
    d.hoppers = {"Bail"};
    d.grid_supply = 2, d.grid_demand = 4;
    d.choices = {"res_ore", "res_other"};
    d.choice_concentration = {0.75f, 0.25f};
    net::StructureDetail plain;
    plain.can_collect = false;
    answer.structures = {d, plain};
    ResourceDef ore = spawn("res_ore", ResourceCategory::mineral, "iron_doonium", t0);
    ore.peaks = {{1, 2, 300}};
    answer.resources = {ore};
    CHECK(std::get<net::StructureReply>(net::decode(net::encode(answer))) == answer);
}

void test_session() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/crafting/resources.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    CraftingBook crafting;
    crafting.load_resources("game/crafting/resources.ini");
    auto book = std::make_shared<StructureBook>();
    book->add(harvester_type());
    book->add(generator_type());
    const Heightfield t_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const Heightfield n_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const Heightfield c_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const World t_world(t_ground), n_world(n_ground), c_world(c_ground);
    MemoryCharacterStore store;
    store.set_extra(0, "resource_seed", "777");
    CharacterRecord padme = store.create("Padme", {-128, 5, 100}, 0);
    padme.credits = 200'000;
    store.save(std::vector<CharacterRecord>{padme});
    store.create("Bail", {0, 0, 0}, 0);
    int64_t clock = 1796169600 + 30 * 86400;
    // A legacy ore for her harvester on Naboo, saved before Naboo's server starts.
    std::string legacy;
    for (const ResourceDef* r : crafting.terrain_resources()) {
        if (legacy.empty() && r->category == ResourceCategory::mineral) legacy = r->id;
    }
    CHECK(!legacy.empty());
    {
        PlacedStructure far = standing(legacy);
        far.owner = padme.id;
        far.installation.running = false;
        far.installation.harvested_at = clock;
        far.accrued_at = clock;
        far.placement.position = {-60, 5, 60};
        hopper_add(far.installation, legacy, 50.5);
        store.structures()->create_structure({"Naboo", "harvester_mineral_personal", far});
    }
    net::LoopbackHub hub;
    net::LoopbackLink t_link(hub, {1, 1}), n_link(hub, {4, 1}), c_link(hub, {2, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.crafting = &crafting;
    config.spawn = {-128, 5, 100};
    config.planet = "Tatooine";
    GameServer tatooine(t_link, t_world, config, &store);
    config.planet = "Naboo";
    GameServer naboo(n_link, n_world, config, &store);
    for (GameServer* s : {&tatooine, &naboo}) {
        s->set_unix_clock([&] { return clock; });
        s->set_crafting(&crafting, {});
        s->set_structure_book(book);
        s->galaxy_servers = [&] { return std::vector<GameServer*>{&tatooine, &naboo}; };
    }
    CHECK(naboo.structures().size() == 1);
    GameClient client(c_link, c_world, ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            client.update(now);
            tatooine.update(now);
            naboo.update(now);
        }
    };
    using A = net::StructureRequest;
    const auto ask = [&](uint64_t id, uint8_t action, const std::string& text = {}, int64_t amount = 0) {
        (void)client.take_structure_reply();
        CHECK(client.structure_request(id, action, text, amount));
        std::optional<net::StructureReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = client.take_structure_reply();
        }
        CHECK(reply.has_value());
        return reply.value_or(net::StructureReply{});
    };
    const auto one = [](const net::StructureReply& r) {
        return r.structures.size() == 1 ? r.structures[0] : net::StructureDetail{};
    };
    const auto put_up = [&](const std::string& type, Vec3 where) -> uint64_t {
        client.send_chat("/deed " + type);
        run(1.0);
        uint64_t deed = 0;
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == "deed_" + type) deed = i.id;
        }
        client.place_structure(deed, where, 0, false);
        run(1.0);
        if (const auto why = client.take_place_reply(); why && !why->ok) {
            std::printf("placing %s: %s\n", type.c_str(), why->reason.c_str());
        }
        for (const PlacedStructure& s : tatooine.structures()) {
            if (near(s.placement.position.x, where.x, 1e-3) && near(s.placement.position.z, where.z, 1e-3)) return s.id;
        }
        return 0;
    };
    run(2.0);
    CHECK(client.status() == GameClient::Status::connected);
    const uint64_t harvester = put_up("harvester_mineral_personal", {-128, 0, 130});
    const uint64_t generator = put_up("generator_solar", {-150, 0, 150});
    CHECK(harvester != 0 && generator != 0);
    if (harvester == 0 || generator == 0) return;
    clock += 11;
    run(1.5);
    // Nothing chosen: the spawns it could take here, best first, named in the reply.
    net::StructureReply r = ask(harvester, A::info);
    net::StructureDetail d = one(r);
    CHECK(d.status == "No spawn chosen" && d.can_manage && d.can_collect && !r.at_network);
    CHECK(d.choices.size() == 12 && d.choice_concentration.size() == 12);  // (a planet's 12 minerals, docs/MATERIALS.md)
    if (d.choices.empty()) return;
    CHECK(std::is_sorted(d.choice_concentration.rbegin(), d.choice_concentration.rend()));
    CHECK(r.resources.size() >= d.choices.size());
    for (const std::string& c : d.choices) {
        CHECK(client.resource(c) != nullptr && client.resource(c)->category == ResourceCategory::mineral);
    }
    const std::string ore = d.choices[0];
    // (What it yields: the spawn's class, its material.)
    const std::string ore_material = client.resource(ore) ? client.resource(ore)->material() : ore;
    CHECK(!ask(harvester, A::start).ok);  // (nothing to harvest)
    CHECK(!ask(harvester, A::retarget, "res_nonsense").ok);
    CHECK(ask(harvester, A::retarget, ore).ok);
    CHECK(ask(harvester, A::start).ok);
    // The generator: an energy spawn.
    d = one(ask(generator, A::info));
    CHECK(!d.choices.empty());
    if (d.choices.empty()) return;
    for (const std::string& c : d.choices) CHECK(client.resource(c) && client.resource(c)->category == ResourceCategory::energy);
    CHECK(ask(generator, A::retarget, d.choices[0]).ok && ask(generator, A::start).ok);
    // Maintenance paid, and power deposited from her vault's energy.
    CHECK(ask(harvester, A::pay, {}, 1000).ok && ask(generator, A::pay, {}, 1000).ok);
    const std::string energy = client.resource(d.choices[0]) ? client.resource(d.choices[0])->material() : d.choices[0];
    CHECK(tatooine.give_materials_here(padme.id, {{energy, 150}}));
    run(0.5);
    r = ask(harvester, A::deposit_power, energy, 100);
    CHECK(r.ok && near(one(r).power, 100, 1e-3));
    CHECK(material_amount(client.crafting().materials, energy) == 50);
    CHECK(!ask(generator, A::deposit_power, energy, 10).ok);  // (generators make it)
    // Ten hours on: its own power first, at its concentration.
    clock += 10 * hour;
    d = one(ask(harvester, A::info));
    const double ch = d.concentration;
    CHECK(d.status.empty() && d.running && near(d.power, 80, 0.01) && d.hopper.size() == 1);
    if (d.hopper.size() == 1) CHECK(d.hopper[0].resource == ore_material && near(d.hopper[0].amount, 80 * ch, 0.01));
    CHECK(near(d.rate, 8 * ch, 1e-3) && d.spawn_ends_in > 0);
    net::StructureDetail g = one(ask(generator, A::info));
    CHECK(g.hopper.size() == 1);
    if (g.hopper.size() == 1) CHECK(near(g.hopper[0].amount, 80 * g.concentration, 0.01));
    CHECK(near(d.grid_supply, 8 * g.concentration, 1e-3) && near(d.grid_demand, 2, 1e-3));
    // Collected: not from here (26 m off), then by it.
    r = ask(harvester, A::collect);
    CHECK(!r.ok && r.message.find("Harvester Network") != std::string::npos);
    MoveState moved = *tatooine.state_of(client.entity_id());
    moved.position = {-128, 5, 122};
    tatooine.set_state(client.entity_id(), moved);
    run(0.5);
    const int64_t whole = int64_t(std::floor(80 * ch + 1e-6));
    r = ask(harvester, A::collect);
    CHECK(r.ok == (whole > 0));
    run(0.5);
    CHECK(material_amount(client.crafting().materials, ore_material) == whole);
    d = one(r);
    CHECK(d.hopper.empty() || d.hopper[0].amount < 1);
    // Another planet's: listed with hers, collected only at a network terminal.
    r = ask(0, A::mine);
    CHECK(r.structures.size() == 3);
    uint64_t far_id = 0;
    for (const net::StructureDetail& s : r.structures) {
        if (s.planet != "Naboo") continue;
        far_id = s.id;
        CHECK(s.hopper.size() == 1 && near(s.hopper[0].amount, 50.5, 1e-3));
    }
    CHECK(far_id != 0);
    r = ask(far_id, A::collect);
    CHECK(!r.ok && !r.at_network);
    CHECK(!ask(far_id, A::redeed).ok);  // (at its terminal, on Naboo)
    QuestBook quests;
    net::MissionTerminal terminal;
    terminal.name = "Artisan Mission Terminal";
    terminal.kind = "artisan";
    terminal.position = moved.position;
    tatooine.set_quests(&quests, {}, {terminal});
    r = ask(far_id, A::collect, legacy, 0);
    CHECK(r.ok && r.at_network);
    run(0.5);
    CHECK(material_amount(client.crafting().materials, legacy) == 50);
    CHECK(naboo.structures().size() == 1 && near(hopper_total(naboo.structures()[0].installation), 0.5, 1e-6));
    // Its Hopper list: a real character.
    CHECK(!ask(harvester, A::hopper_add, "Nobody").ok);
    r = ask(harvester, A::hopper_add, "Bail");
    CHECK(r.ok && one(r).hoppers == std::vector<std::string>{"Bail"});
    // Redeeding waits for an empty hopper.
    r = ask(generator, A::redeed);
    CHECK(!r.ok && r.message.find("hopper") != std::string::npos);
    // The hourly sweep keeps them.
    clock += hour;
    run(1.5);
    bool kept = false;
    for (const StructureRecord& s : store.structures()->list_structures("Tatooine")) {
        if (s.placed.id == harvester) {
            kept = s.placed.installation.resource == ore && s.placed.installation.running &&
                   s.placed.installation.harvested_at == clock && s.placed.hoppers.size() == 1;
        }
    }
    CHECK(kept);
    // Packed up: the generator's hopper into her vault.
    double in_generator = 0;
    for (const PlacedStructure& s : tatooine.structures()) {
        if (s.id == generator) in_generator = hopper_amount(s.installation, energy);
    }
    CHECK(in_generator > 1);
    const int64_t before = material_amount(client.crafting().materials, energy);
    CHECK(tatooine.remove_structure(generator));
    run(0.5);
    CHECK(material_amount(client.crafting().materials, energy) == before + int64_t(std::floor(in_generator + 1e-6)));
    // Stopped by hand.
    CHECK(ask(harvester, A::stop).ok && one(ask(harvester, A::info)).status == "Stopped");
}

} // namespace

int main() {
    test_maths();
    test_store();
    test_wire();
    test_session();
    return swbfo::test::finish("installation_test");
}
