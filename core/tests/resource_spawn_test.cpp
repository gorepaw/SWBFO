// Resource spawns (docs/HOUSING.md, Part 3: Deep resources): the classes
// from Galaxies' tree, the spawner (deterministic, its counts, its lives
// staggered, stats inside their class's ranges, a planet's classes only on
// it), names, the registry, the store (memory and SQLite), the wire, and a
// planet through a server: its spawns told to a client, extracted, changed
// by the clock, the old ones still known; old vault stacks still craft.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/resources.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

const std::filesystem::path root = ".";
constexpr int64_t day = 86400;
constexpr int64_t start = 1796169600 + 40 * day;  // (some weeks after the epoch)

bool have_game() { return std::filesystem::exists(root / "game/crafting/resources.ini"); }

CraftingBook load_book() {
    CraftingBook book;
    book.load_resources(root / "game/crafting/resources.ini");
    return book;
}

const ResourceClass* class_of(const CraftingBook& book, const std::string& id) {
    for (const ResourceClass& c : book.resource_classes()) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

void test_classes() {
    if (!have_game()) return;
    const CraftingBook book = load_book();
    CHECK(book.resource_classes().size() > 300);
    std::map<ResourceCategory, int> per;
    for (const ResourceClass& c : book.resource_classes()) {
        ++per[c.category];
        CHECK(!c.name.empty());
        for (const int v : c.stats) CHECK(v >= 1 && v <= 1000);
        // Its material: its name and its one set of stats.
        const ResourceDef* m = book.find_resource(c.id);
        CHECK(m != nullptr && m->name == c.name && m->stats == c.stats && !m->spawned() && m->material() == c.id);
        // Wind, solar and geothermal are generators'; radioactives a Surveyor's.
        if (c.generator) CHECK(c.category == ResourceCategory::energy && !c.planet.empty());
    }
    for (const ResourceCategory c : {ResourceCategory::mineral, ResourceCategory::chemical, ResourceCategory::gas,
                                     ResourceCategory::flora, ResourceCategory::water, ResourceCategory::energy}) {
        CHECK(per[c] > 0);
    }
    // Creatures' are organic classes (docs/MATERIALS.md): each of the ten
    // planets' meats, milks, hides, bones and horns. No class is a component.
    CHECK(per[ResourceCategory::organic] == 200 && per[ResourceCategory::component] == 0);
    const ResourceClass* wooly = class_of(book, "hide_wooly_tatooine");
    CHECK(wooly != nullptr && wooly->category == ResourceCategory::organic && wooly->planet == "Tatooine");
    CHECK(wooly != nullptr && std::find(wooly->types.begin(), wooly->types.end(), "hide_wooly") != wooly->types.end());
    // A class's stats are the same every load (from its Id, not the galaxy's seed).
    const CraftingBook again = load_book();
    CHECK(again.resource_classes().size() == book.resource_classes().size());
    for (size_t i = 0; i < book.resource_classes().size() && i < again.resource_classes().size(); ++i) {
        CHECK(again.resource_classes()[i].stats == book.resource_classes()[i].stats);
    }
    const ResourceClass* water = class_of(book, "water_vapor_tatooine");
    CHECK(water != nullptr && water->planet == "Tatooine" && water->category == ResourceCategory::water);
    const ResourceClass* radioactive = class_of(book, "radioactive_type1");
    CHECK(radioactive != nullptr && radioactive->category == ResourceCategory::energy && !radioactive->generator);
    // Each planet keeps 12 minerals, 6 chemicals, 4 gases, 1 water, 6 flora, 3 energy,
    // so every type a recipe names is there (docs/MATERIALS.md, Spawns).
    const SpawnRules& rules = book.spawn_rules();
    CHECK(rules.counts[size_t(ResourceCategory::mineral)] == 12 && rules.counts[size_t(ResourceCategory::water)] == 1);
    CHECK(rules.ensure.size() == 18 && rules.ensure[0] == "steel");
    CHECK(rules.counts[size_t(ResourceCategory::organic)] == 0);
    CHECK(rules.min_days == 6 && rules.max_days == 14);
    // All 16 old static resources are legacy now: corpses give creature
    // classes and salvage gives component batches (docs/MATERIALS.md).
    int legacy = 0;
    for (const ResourceDef& r : book.resources()) legacy += r.legacy;
    CHECK(legacy == 16);
}

void test_spawner() {
    if (!have_game()) return;
    const CraftingBook book = load_book();
    const auto& classes = book.resource_classes();
    const SpawnRules& rules = book.spawn_rules();
    const ActiveSpawns a = resource_spawns(classes, rules, 1234, "Tatooine", start);
    const ActiveSpawns again = resource_spawns(classes, rules, 1234, "Tatooine", start);
    CHECK(a.spawns.size() == 32);
    CHECK(a.spawns == again.spawns && a.next_change == again.next_change);
    std::set<std::string> ids;
    std::map<ResourceCategory, int> per;
    for (const ResourceDef& s : a.spawns) {
        ids.insert(s.id);
        ++per[s.category];
        CHECK(s.spawned() && s.planet == "Tatooine" && !s.legacy);
        CHECK(s.starts <= start && start < s.ends);
        CHECK(s.ends - s.starts >= 6 * day && s.ends - s.starts <= 14 * day);
        CHECK(a.next_change <= s.ends);
        CHECK(s.peaks.size() >= 3 && s.peaks.size() <= 6);
        for (const ResourcePeak& p : s.peaks) {
            CHECK(std::abs(p.x) <= rules.extent && std::abs(p.z) <= rules.extent);
            CHECK(p.radius >= 150 && p.radius <= 450);
        }
        // Its stats inside its class's ranges; a planet's class on its planet only.
        const ResourceClass* c = class_of(book, s.class_id);
        CHECK(c != nullptr);
        if (c != nullptr) {
            CHECK(c->category == s.category && s.class_name == c->name);
            CHECK(c->planet.empty() || c->planet == "Tatooine");
            CHECK(s.stats == c->stats);  // (its class's, always)
            CHECK(s.material() == c->id);
        }
        // Named for its class.
        CHECK(s.name == s.class_name && !s.name.empty());
        // Rich at its peaks, thin elsewhere.
        CHECK(resource_richest(s) > 0.7);
        CHECK(resource_concentration(s, s.peaks[0].x, s.peaks[0].z) > 0.7);
    }
    CHECK(ids.size() == 32);
    CHECK(per[ResourceCategory::mineral] == 12 && per[ResourceCategory::chemical] == 6 && per[ResourceCategory::gas] == 4 &&
          per[ResourceCategory::water] == 1 && per[ResourceCategory::flora] == 6 && per[ResourceCategory::energy] == 3);
    // Every ensured type is in, on every planet, whatever the seed.
    for (const char* planet : {"Tatooine", "Naboo", "Corellia", "Dathomir", "Endor", "Lok", "Rori", "Talus", "Yavin 4", "Dantooine"}) {
        for (const uint64_t seed : {uint64_t(1), uint64_t(1234), uint64_t(98765)}) {
            const ActiveSpawns p = resource_spawns(classes, rules, seed, planet, start);
            for (const std::string& type : rules.ensure) {
                const bool found = std::any_of(p.spawns.begin(), p.spawns.end(),
                                               [&](const ResourceDef& s) { return book.resource_has_type(s, type); });
                if (!found) std::printf("  %s seed %llu: no %s\n", planet, static_cast<unsigned long long>(seed), type.c_str());
                CHECK(found);
            }
        }
    }
    // Energy: the first a Surveyor's, the others generators'.
    std::vector<const ResourceDef*> energy;
    for (const ResourceDef& s : a.spawns) {
        if (s.category == ResourceCategory::energy) energy.push_back(&s);
    }
    CHECK(energy.size() == 3 && !energy[0]->generator && energy[1]->generator && energy[2]->generator);

    // The scanner's peak is the nearest of any of the kind's, not only the
    // best one's here: A is best at (1000, 0) (a broad peak 2 km off), B's
    // narrow peak is 400 m off and points the way.
    {
        ResourceDef wide, narrow, gas;
        wide.id = "wide";
        wide.seed = 3;
        wide.peaks = {{3000.0, 0.0, 3000.0}};
        narrow.id = "narrow";
        narrow.seed = 5;
        narrow.peaks = {{1400.0, 0.0, 150.0}, {-6000.0, 0.0, 300.0}};
        gas.id = "gas";
        gas.category = ResourceCategory::gas;
        gas.peaks = {{1010.0, 0.0, 300.0}};
        const std::vector<const ResourceDef*> kinds{&wide, &narrow, &gas};
        const ScanResult scan = scan_resources(kinds, ResourceCategory::mineral, 1000.0, 0.0);
        CHECK(scan.best_resource_id == "wide");
        CHECK(scan.peak_x == 1400.0 && scan.peak_z == 0.0);
    }

    // Another planet, another seed: other spawns.
    const ActiveSpawns naboo = resource_spawns(classes, rules, 1234, "Naboo", start);
    const ActiveSpawns other = resource_spawns(classes, rules, 99, "Tatooine", start);
    for (const ResourceDef& s : naboo.spawns) {
        CHECK(!ids.contains(s.id));
        const ResourceClass* c = class_of(book, s.class_id);
        CHECK(c != nullptr && (c->planet.empty() || c->planet == "Naboo"));
    }
    for (const ResourceDef& s : other.spawns) CHECK(!ids.contains(s.id));

    // Staggered: over 60 days, something changes at least every 3 days, and
    // no spawn outlives 14; a spawn keeps its id all its life.
    std::set<std::string> seen = ids;
    int64_t last_change = start;
    int64_t longest_gap = 0;
    std::vector<ResourceDef> previous = a.spawns;
    for (int64_t t = start + 3600; t <= start + 60 * day; t += 3600) {
        const ActiveSpawns now = resource_spawns(classes, rules, 1234, "Tatooine", t);
        CHECK(now.spawns.size() == 32);
        if (now.spawns != previous) {
            longest_gap = std::max(longest_gap, t - last_change);
            last_change = t;
            for (size_t i = 0; i < now.spawns.size() && i < previous.size(); ++i) {
                if (now.spawns[i].id == previous[i].id) CHECK(now.spawns[i] == previous[i]);
            }
            previous = now.spawns;
        }
        for (const ResourceDef& s : now.spawns) seen.insert(s.id);
        // Never two spawns of one class on a planet at once (any planet).
        for (const char* planet : {"Tatooine", "Naboo", "Corellia", "Yavin 4", "Dathomir"}) {
            const ActiveSpawns here = std::string_view(planet) == "Tatooine" ? now : resource_spawns(classes, rules, 1234, planet, t);
            std::set<std::string> kinds;
            for (const ResourceDef& s : here.spawns) kinds.insert(s.class_id);
            CHECK(kinds.size() == here.spawns.size());
        }
    }
    CHECK(longest_gap <= 3 * day);
    CHECK(seen.size() > 32 + 120);  // (32 slots, about 10 days each: ~190 more in 60 days)
}

void test_registry() {
    ResourceRegistry registry;
    ResourceDef a;
    a.id = "res_test_a";
    a.name = "Ostomite";
    a.class_id = "steel_rhodium";
    const auto [kept, added] = registry.add(a);
    CHECK(added && kept != nullptr && kept->name == "Ostomite");
    ResourceDef changed = a;
    changed.name = "Something Else";
    const auto [again, added_again] = registry.add(changed);
    CHECK(!added_again && again == kept && again->name == "Ostomite");  // (kept as first kept)
    CHECK(registry.find("res_test_a") == kept && registry.find("res_none") == nullptr);
    CHECK(registry.size() == 1 && registry.all().size() == 1);
    // A book finds the process's registry's spawns too.
    ResourceDef shared = a;
    shared.id = "res_test_shared_lookup";
    ResourceRegistry::shared().add(shared);
    CraftingBook book;
    CHECK(book.find_resource("res_test_shared_lookup") != nullptr);
}

void check_spawn_store(CharacterStore& store) {
    CHECK(store.list_resource_spawns().empty());
    ResourceDef s;
    s.id = "res_00000000beef";
    s.name = "Kalumide";
    s.category = ResourceCategory::gas;
    s.profession = "surveying";
    s.stats = {812, 430, 655, 511, 702};
    s.seed = 77;
    s.class_id = "gas_reactive_eleton";
    s.class_name = "Eleton Gas";
    s.planet = "Yavin 4";
    s.starts = start;
    s.ends = start + 9 * day;
    s.peaks = {{100.5, -2000.25, 300.0}, {-4000.0, 5000.5, 180.5}};
    s.peak_x = 100.5;
    s.peak_z = -2000.25;
    s.radius = 300.0;
    store.add_resource_spawn(s);
    ResourceDef twice = s;
    twice.name = "Not Kept";
    store.add_resource_spawn(twice);  // (one with its id is kept: nothing changes)
    const std::vector<ResourceDef> back = store.list_resource_spawns();
    CHECK(back.size() == 1 && back[0] == s);
}

void test_store() {
    MemoryCharacterStore memory;
    check_spawn_store(memory);
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_resource_spawn_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_spawn_store(sqlite);
    }
    {
        SqliteCharacterStore again(db);  // (kept across opening)
        CHECK(again.list_resource_spawns().size() == 1);
        // A vault stack kept under the spawn's id, beside one of its class's.
        const std::vector<MaterialStack> kept{{"res_00000000beef", 30}, {"gas_reactive_eleton", 5}, {"min_beskar_trace", 7}};
        again.save_materials(42, kept);
    }
    {
        // Opened again: the spawn's stack is its class's, merged.
        SqliteCharacterStore merged(db);
        const std::vector<MaterialStack> vault = merged.list_materials(42);
        CHECK(vault.size() == 2);
        CHECK(material_amount(vault, "gas_reactive_eleton") == 35 && material_amount(vault, "min_beskar_trace") == 7);
        CHECK(material_amount(vault, "res_00000000beef") == 0);
    }
    std::filesystem::remove(db);
}

void test_wire() {
    net::ResourceRequest request{7, {"res_00000000beef", "min_beskar_trace"}};
    const net::Message back = net::decode(net::encode(request));
    CHECK(std::get_if<net::ResourceRequest>(&back) != nullptr && *std::get_if<net::ResourceRequest>(&back) == request);
    net::ResourceReply reply;
    reply.active_rev = 3;
    reply.has_active = true;
    ResourceDef s;
    s.id = "res_00000000beef";
    s.name = "Kalumide";
    s.category = ResourceCategory::energy;
    s.stats = {812, 430, 655, 511, 702};
    s.seed = 77;
    s.class_id = "energy_renewable_unlimited_wind_tatooine";
    s.class_name = "Tatooinian Wind Renewable Energy";
    s.planet = "Tatooine";
    s.starts = start;
    s.ends = start + 9 * day;
    s.generator = true;
    s.peaks = {{100.5, -2000.25, 300.0}};
    s.peak_x = 100.5;
    s.peak_z = -2000.25;
    s.radius = 300.0;
    reply.active = {s};
    ResourceDef old;
    old.id = "min_beskar_trace";
    old.name = "High-Grade Iron Vein";
    old.legacy = true;
    old.peak_x = -3640;
    old.peak_z = -4920;
    old.radius = 280;
    reply.infos = {old};
    const net::Message reply_back = net::decode(net::encode(reply));
    CHECK(std::get_if<net::ResourceReply>(&reply_back) != nullptr && *std::get_if<net::ResourceReply>(&reply_back) == reply);
}

void test_planet() {
    if (!have_game()) return;
    ItemCatalog catalog;
    catalog.load(root / "game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game/professions/professions.ini");
    CraftingBook crafting = load_book();
    crafting.load_schematics(root / "game/crafting/schematics.ini");
    const Heightfield server_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const Heightfield client_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const World server_world(server_ground), client_world(client_ground);
    MemoryCharacterStore store;
    store.set_extra(0, "resource_seed", "4242");
    // A Surveyor (her licence learned).
    const CharacterRecord rec = store.create("Prospector", {-128, 5, 100}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"surveying", 0, 0}});
    store.set_extra(rec.id, "perks:surveying", "survey_prospectors_scanner");
    int64_t clock = start;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink client_link(hub, {2, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.crafting = &crafting;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    GameServer server(server_link, server_world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_crafting(&crafting, {});
    GameClient client(client_link, client_world, ClientConfig{.server = {1, 1}, .name = "Prospector"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            client.update(now);
            server.update(now);
        }
    };
    run(2.0);
    CHECK(client.status() == GameClient::Status::connected);
    // The planet's spawns: the seed's, kept in the store, told to the client.
    CHECK(server.resource_seed() == 4242);
    const std::vector<const ResourceDef*> first = server.planet_resources();
    CHECK(first.size() == 32);
    const ActiveSpawns expected = resource_spawns(crafting.resource_classes(), crafting.spawn_rules(), 4242, "Tatooine", start);
    CHECK(first.size() == expected.spawns.size() && !first.empty() && first[0]->id == expected.spawns[0].id);
    CHECK(store.list_resource_spawns().size() == 32);
    CHECK(client.planet_resources().size() == 32);
    CHECK(client.resources_version() > 0);
    // Not the old ground resources.
    for (const ResourceDef& r : client.planet_resources()) CHECK(r.spawned() && !r.legacy);

    // Extracting: whatever's best of a kind where she stands, from the spawns.
    GameClient& prospector = client;
    const auto run2 = run;
    prospector.gather_extract(ResourceCategory::mineral);
    run2(config.extract_time + 1.5);
    std::string mined;
    for (const MaterialStack& m : prospector.crafting().materials) {
        for (const ResourceDef* r : first) {
            if (r->material() == m.resource_id && r->category == ResourceCategory::mineral) mined = r->material();
        }
    }
    CHECK(!mined.empty());
    if (!mined.empty()) CHECK(prospector.resource(mined) != nullptr);
    // Energy by hand: only the planet's radioactive one (30 m on: fresh ground).
    MoveState moved = *server.state_of(prospector.entity_id());
    moved.position.x -= 30;
    server.set_state(prospector.entity_id(), moved);
    run2(0.5);
    prospector.gather_extract(ResourceCategory::energy);
    run2(config.extract_time + 1.5);
    bool radioactive = false;
    for (const MaterialStack& m : prospector.crafting().materials) {
        for (const ResourceDef* r : first) {
            if (r->material() == m.resource_id && r->category == ResourceCategory::energy) {
                CHECK(!r->generator);
                radioactive = true;
            }
        }
    }
    CHECK(radioactive);

    // Pinned on the scanner: that resource, not the best here; a generator's
    // pinned (to find its spot) or a spawn that's gone is refused.
    const auto amount = [&](const std::string& material) {
        int64_t n = 0;
        for (const MaterialStack& m : prospector.crafting().materials) {
            if (m.resource_id == material) n += m.amount;
        }
        return n;
    };
    const auto step_on = [&] {
        MoveState s = *server.state_of(prospector.entity_id());
        s.position.x -= 30;
        server.set_state(prospector.entity_id(), s);
        run2(0.5);
    };
    const ResourceDef* other_mineral = nullptr;
    const ResourceDef* generator = nullptr;
    for (const ResourceDef* r : first) {
        if (r->category == ResourceCategory::mineral && r->material() != mined && other_mineral == nullptr) other_mineral = r;
        if (r->generator && generator == nullptr) generator = r;
    }
    CHECK(other_mineral != nullptr && generator != nullptr);
    if (other_mineral != nullptr && generator != nullptr) {
        step_on();
        const int64_t before = amount(other_mineral->material());
        prospector.gather_extract(ResourceCategory::mineral, other_mineral->id);
        run2(config.extract_time + 1.5);
        CHECK(amount(other_mineral->material()) > before);

        step_on();
        const int64_t gen_before = amount(generator->material());
        const size_t stacks = prospector.crafting().materials.size();
        prospector.gather_extract(ResourceCategory::energy, generator->id);
        run2(config.extract_time + 1.5);
        CHECK(amount(generator->material()) == gen_before);
        CHECK(prospector.crafting().materials.size() == stacks);

        int64_t total = 0;
        for (const MaterialStack& m : prospector.crafting().materials) total += m.amount;
        prospector.gather_extract(ResourceCategory::mineral, "res_gone");
        run2(config.extract_time + 1.5);
        int64_t after = 0;
        for (const MaterialStack& m : prospector.crafting().materials) after += m.amount;
        CHECK(after == total);
    }

    // Weeks later: new spawns; what was mined is still known (its class's material), by the server and the client.
    clock += 30 * day;
    run2(12.0);
    const std::vector<const ResourceDef*> later = server.planet_resources();
    CHECK(later.size() == 32);
    if (!mined.empty()) {
        CHECK(crafting.find_resource(mined) != nullptr);
        CHECK(prospector.resource(mined) != nullptr);
    }
    CHECK(prospector.planet_resources().size() == 32 && prospector.planet_resources()[0].id == later[0]->id);
    CHECK(store.list_resource_spawns().size() > 32);

    // Old vault stacks still craft: the legacy ore and the mined material fill a pistol's slots.
    const SchematicDef* pistol = crafting.find_schematic("sch_wp_pistol_d18");
    CHECK(pistol != nullptr);
    if (pistol != nullptr && !mined.empty()) {
        std::vector<MaterialStack> vault;
        add_material(vault, "min_beskar_trace", 100);
        add_material(vault, mined, 100);
        add_material(vault, component_batch_id("blaster_barrel", 500), 100);
        for (const ResourceDef& r : crafting.resources()) {
            if (r.legacy) add_material(vault, r.id, 100);
        }
        const auto fill = crafting.auto_fill(*pistol, vault, AutoFillMode::best_quality);
        CHECK(fill.size() == pistol->slots.size());
        CHECK(std::all_of(fill.begin(), fill.end(), [](const std::string& id) { return !id.empty(); }));
        const CraftPreview preview = crafting.preview_craft(*pistol, fill, 0, 10, 0);
        CHECK(preview.material_score > 0.0 && preview.material_score <= 1.0);
    }
}

} // namespace

// The types recipes name that spawn (not a creature's, not a component): on
// every planet, for any seed and at any time, a spawn whose material fills
// the slot by the workbench's own test (CraftingBook::resource_has_type, as
// auto-fill and the server's craft check use). Admin report 298: "all this
// different minerals on tattoine and still no copper or alluminum?"
std::vector<std::string> spawned_slot_types(const CraftingBook& book) {
    std::set<std::string> types;
    for (const SchematicDef& s : book.schematics()) {
        for (const SchematicSlot& sl : s.slots) {
            const auto cat = book.type_category(sl.type);
            if (cat && *cat != ResourceCategory::organic && *cat != ResourceCategory::component) types.insert(sl.type);
        }
    }
    return {types.begin(), types.end()};
}

bool fills(const CraftingBook& book, std::span<const ResourceDef* const> spawns, const std::string& type) {
    return std::any_of(spawns.begin(), spawns.end(), [&](const ResourceDef* s) {
        const ResourceDef* material = book.find_resource(s->material());
        return material != nullptr && !s->generator && book.resource_has_type(*material, type);
    });
}

void test_recipe_types() {
    if (!have_game()) return;
    CraftingBook book = load_book();
    book.load_schematics(root / "game/crafting/schematics.ini");
    const std::vector<std::string> types = spawned_slot_types(book);
    for (const char* t : {"copper", "aluminum", "metal_nonferrous", "steel", "iron", "metal", "ore", "petrochem_inert", "fiberplast",
                          "gas_reactive", "gas_inert", "water", "wood"}) {
        CHECK(std::find(types.begin(), types.end(), t) != types.end());
    }
    int missing = 0;
    for (const char* planet : {"Tatooine", "Naboo", "Corellia", "Dathomir", "Endor", "Lok", "Rori", "Talus", "Yavin 4", "Dantooine"}) {
        for (const uint64_t seed : {uint64_t(1), uint64_t(1234), uint64_t(98765), uint64_t(14546240745115003038ull)}) {
            for (const int64_t at : {start, start + 5 * day + 3600, start + 23 * day, start + 61 * day + 7 * 3600, start + 200 * day}) {
                const ActiveSpawns p = resource_spawns(book.resource_classes(), book.spawn_rules(), seed, planet, at);
                std::vector<const ResourceDef*> spawns;
                for (const ResourceDef& s : p.spawns) spawns.push_back(&s);
                for (const std::string& type : types) {
                    if (fills(book, spawns, type)) continue;
                    if (++missing <= 10) std::printf("  %s seed %llu at %lld: nothing fills %s\n", planet,
                                                     static_cast<unsigned long long>(seed), static_cast<long long>(at), type.c_str());
                }
            }
        }
    }
    CHECK(missing == 0);
}

// The rules changed under spawns already kept (the owner's galaxy at
// 2026-12-25's deploy: 4 minerals with no Ensure, then 12 with it). A slot's
// id doesn't name its class, so the kept spawn of the old rules' class held
// the slot until its life ran out, and 7 of 10 planets had no copper. The
// server gives such a slot an id of its own: what the rules say now, at the
// first update; the kept one stays known; the ids hold over a restart.
void test_rules_changed() {
    if (!have_game()) return;
    ItemCatalog catalog;
    catalog.load(root / "game/items/swg_catalog.ini");
    CraftingBook crafting = load_book();
    crafting.load_schematics(root / "game/crafting/schematics.ini");
    const Heightfield ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const World world(ground);
    const int64_t clock = start + 17 * day + 1234;
    constexpr uint64_t seed = 14546240745115003038ull;  // (the live galaxy's)
    SpawnRules old_rules = crafting.spawn_rules();
    old_rules.ensure.clear();
    old_rules.counts = {};
    old_rules.counts[size_t(ResourceCategory::mineral)] = 4;
    old_rules.counts[size_t(ResourceCategory::chemical)] = 3;
    old_rules.counts[size_t(ResourceCategory::gas)] = 3;
    old_rules.counts[size_t(ResourceCategory::flora)] = 3;
    old_rules.counts[size_t(ResourceCategory::water)] = 1;
    old_rules.counts[size_t(ResourceCategory::energy)] = 3;
    const ActiveSpawns before = resource_spawns(crafting.resource_classes(), old_rules, seed, "Tatooine", clock);
    const ActiveSpawns now = resource_spawns(crafting.resource_classes(), crafting.spawn_rules(), seed, "Tatooine", clock);
    MemoryCharacterStore store;
    store.set_extra(0, "resource_seed", std::to_string(seed));
    for (const ResourceDef& d : before.spawns) store.add_resource_spawn(d);
    // Some slots kept under the old rules are another class now (else this tests nothing).
    std::map<std::string, std::string> stale;  // id -> the old class
    for (const ResourceDef& d : now.spawns) {
        for (const ResourceDef& b : before.spawns) {
            if (b.id == d.id && b.class_id != d.class_id) stale[b.id] = b.class_id;
        }
    }
    CHECK(stale.size() >= 5);

    ServerConfig config;
    config.catalog = &catalog;
    config.crafting = &crafting;
    config.planet = "Tatooine";
    std::vector<std::string> ids;
    for (int run = 0; run < 2; ++run) {  // (a restart on the same store)
        net::LoopbackHub hub;
        net::LoopbackLink link(hub, {1, 1});
        GameServer server(link, world, config, &store);
        server.set_unix_clock([&] { return clock; });
        server.set_crafting(&crafting, {});
        server.refresh_resource_spawns();
        const std::vector<const ResourceDef*> served = server.planet_resources();
        CHECK(served.size() == now.spawns.size());
        std::set<std::string> unique;
        for (size_t i = 0; i < served.size() && i < now.spawns.size(); ++i) {
            unique.insert(served[i]->id);
            CHECK(served[i]->class_id == now.spawns[i].class_id);
            CHECK(served[i]->starts == now.spawns[i].starts && served[i]->ends == now.spawns[i].ends);
            CHECK(!stale.contains(served[i]->id));
        }
        CHECK(unique.size() == served.size());
        // What every recipe names that spawns, copper and aluminum among it.
        for (const std::string& type : spawned_slot_types(crafting)) {
            const bool ok = fills(crafting, served, type);
            if (!ok) std::printf("  after the rules changed: nothing fills %s\n", type.c_str());
            CHECK(ok);
        }
        // The old ones still known, as they were (a harvester on one runs on).
        for (const auto& [id, cls] : stale) {
            const ResourceDef* kept = ResourceRegistry::shared().find(id);
            CHECK(kept != nullptr && kept->class_id == cls);
        }
        std::vector<std::string> these;
        for (const ResourceDef* r : served) these.push_back(r->id);
        if (run == 0) ids = these;
        else CHECK(these == ids);  // (the same ids after a restart)
    }
    // The new ones kept too, beside the old.
    const std::vector<ResourceDef> rows = store.list_resource_spawns();
    for (const std::string& id : ids) {
        CHECK(std::any_of(rows.begin(), rows.end(), [&](const ResourceDef& r) { return r.id == id; }));
    }
    for (const auto& [id, cls] : stale) {
        CHECK(std::any_of(rows.begin(), rows.end(), [&](const ResourceDef& r) { return r.id == id && r.class_id == cls; }));
    }
}

int main() {
    test_classes();
    test_spawner();
    test_registry();
    test_store();
    test_wire();
    test_planet();
    test_recipe_types();
    test_rules_changed();
    return swbfo::test::finish("resource_spawn_test");
}
