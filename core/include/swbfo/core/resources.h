#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace swbfo::core {

// Resources (docs/CRAFTING.md; docs/HOUSING.md, Part 3: Deep resources;
// docs/MATERIALS.md): plain-English categories and stats; the static ones of
// resources.ini (the old terrain, corpse and wreck ones, kept for stacks
// already in vaults), the spawns: each planet's own, from Galaxies' resource
// classes, each with a life of days and a few rich places on the planet; the
// creatures' (organic classes that never spawn: bodies give them); and
// components, crafted from resources (docs/MATERIALS.md, Components).

// (component was salvage until 2026-12-25: its number is kept, and "salvage"
// still reads as it.)
enum class ResourceCategory : uint8_t { mineral, chemical, gas, flora, water, organic, component, energy };
inline constexpr size_t resource_category_count = 8;

enum class ResourceStat : uint8_t { quality, conductivity, toughness, malleability, purity };
inline constexpr size_t resource_stat_count = 5;

std::optional<ResourceCategory> resource_category_from_name(std::string_view name);
std::string_view resource_category_name(ResourceCategory category);
std::string_view resource_category_label(ResourceCategory category);

std::optional<ResourceStat> resource_stat_from_name(std::string_view name);
std::string_view resource_stat_name(ResourceStat stat);
std::string_view resource_stat_label(ResourceStat stat);

// One of a resource's rich places (game space).
struct ResourcePeak {
    double x = 0.0;
    double z = 0.0;
    double radius = 350.0;

    friend bool operator==(const ResourcePeak&, const ResourcePeak&) = default;
};

struct ResourceDef {
    std::string id;
    std::string name;
    ResourceCategory category = ResourceCategory::mineral;
    std::string profession = "surveying";  // surveying | foraging | salvaging
    std::array<int, resource_stat_count> stats{};  // 0..1000
    uint32_t seed = 1;
    double peak_x = 0.0;  // game space (a static one's one peak)
    double peak_z = 0.0;  // game space
    double radius = 350.0;
    // A static one no longer extracted: its stacks still craft.
    bool legacy = false;
    // A spawn's: its class (resource_classes.ini), planet, life (unix
    // seconds) and rich places (concentration takes the highest).
    std::string class_id;
    std::string class_name;
    std::string planet;
    int64_t starts = 0;
    int64_t ends = 0;  // 0: never ends (a static one)
    std::vector<ResourcePeak> peaks;
    bool generator = false;  // only generators harvest it (wind, solar, geothermal)

    bool spawned() const { return ends != 0; }
    // What it puts in a vault or hopper: a spawn's class (its material, the
    // same stats wherever and whenever it spawns), else itself.
    const std::string& material() const { return class_id.empty() ? id : class_id; }
    friend bool operator==(const ResourceDef&, const ResourceDef&) = default;
};

// Deterministic 0..1 concentration of a resource at (x, z), game space: its
// peaks' (the highest), on a gentle wave everywhere.
double resource_concentration(const ResourceDef& def, double x, double z);
// The richest it gets (at its best peak).
double resource_richest(const ResourceDef& def);

struct ScanResult {
    std::string best_resource_id;
    std::string best_resource_name;
    double concentration = 0.0;
    double peak_x = 0.0;
    double peak_z = 0.0;
    int grid_n = 0;
    double step = 0.0;
    std::vector<float> grid;  // row-major grid_n x grid_n concentration values in 0..1
};

// The richest of `candidates` of `category` at (x, z), and its concentration.
std::pair<const ResourceDef*, double> best_resource_at(std::span<const ResourceDef* const> candidates,
                                                       ResourceCategory category, double x, double z);
// The best there, and a centered grid_n x grid_n patch of radius `radius`
// of its concentration; `peak` is the nearest peak of any of `category`'s.
ScanResult scan_resources(std::span<const ResourceDef* const> candidates, ResourceCategory category, double x,
                          double z, double radius = 60.0, int grid_n = 17);

// A Galaxies resource class (game/crafting/resource_classes.ini,
// tools/assets/make_resource_classes.py): one that spawns, or a creature's
// (organic: never spawns, bodies give it).
struct ResourceClass {
    std::string id;
    std::string name;
    std::string kind;    // its branch of the tree ("Inorganic / Mineral / Metal")
    std::string planet;  // the one planet it spawns on (a creature's: lives on); empty: any
    ResourceCategory category = ResourceCategory::mineral;
    bool generator = false;
    // Its branches of the tree (`Types`: "inorganic mineral metal
    // metal_ferrous steel"), what recipe slots name (docs/MATERIALS.md).
    std::vector<std::string> types;
    // Its stats, always the same: rolled once from its Id within the file's
    // min and max (1..1000).
    std::array<int, resource_stat_count> stats{};
};

// A class's material: what every spawn of it yields (its id the class's).
ResourceDef resource_material(const ResourceClass& k);

// What a creature's body gives (docs/MATERIALS.md, Creature resources): a
// type of the tree ("meat_herbivore", "hide_wooly", "bone_mammal") and how
// much of it, Galaxies' number (a weight among its others).
struct BodyResource {
    std::string type;
    int amount = 0;

    friend bool operator==(const BodyResource&, const BodyResource&) = default;
};

// One harvest of a body split between what it gives, by their weights (a
// weight below 1 counts as 1): the largest remainders take what rounding
// leaves, so the shares add up to total exactly; while total is at least
// how many there are, each gets one at least (from the biggest share).
// (admin report 367: a Tempest Rill's 5 as 3 meat, 1 hide, 1 bone.)
std::vector<int64_t> split_harvest(int64_t total, const std::vector<int>& weights);

// A branch of the tree a recipe slot can name (resource_classes.ini [type]):
// "steel", "Steel", under "metal_ferrous".
struct ResourceType {
    std::string id;
    std::string name;
    std::string parent;  // empty: a top branch
};

class Ini;
// resource_classes.ini's [class]es (its [type]s are parse_resource_types').
std::vector<ResourceClass> parse_resource_classes(const Ini& ini, const std::string& where);
std::vector<ResourceType> parse_resource_types(const Ini& ini, const std::string& where);

// How many spawns each planet keeps of each category, and how long each lives
// (resources.ini [spawns]).
struct SpawnRules {
    std::array<int, resource_category_count> counts{};  // per category (organic, component: 0)
    double min_days = 6.0;
    double max_days = 14.0;
    int min_peaks = 3;
    int max_peaks = 6;
    double min_radius = 150.0;  // a peak's (300-900 m across)
    double max_radius = 450.0;
    double extent = 7500.0;  // peaks within +-extent of the planet's middle
    int64_t epoch = 1796169600;  // 2026-12-02 00:00 UTC: the first spawns' lives begin around here
    // Types every planet always has a spawn of (docs/MATERIALS.md: what the
    // basic recipes name, "steel", "petrochem_inert"): in each category, its
    // first slots, one a type, each drawing from that type's classes there.
    std::vector<std::string> ensure;
};

struct ActiveSpawns {
    std::vector<ResourceDef> spawns;  // by category, then slot
    int64_t next_change = 0;          // the soonest one ends (unix seconds)
};

// The spawns on `planet` at `now` (unix seconds): each category's slots run
// one spawn after another, 6-14 days each, staggered so something changes on
// every planet every day or two. Deterministic from `seed`, the planet and the
// time; a class with a Planet spawns only there. Energy's first slot is one a
// Surveyor extracts by hand (radioactive), its others generators'.
ActiveSpawns resource_spawns(std::span<const ResourceClass> classes, const SpawnRules& rules, uint64_t seed,
                             std::string_view planet, int64_t now);

// A spawn's id when its slot's (resource_spawns') was kept for another class:
// the rules changed since (GameServer::update_resource_spawns). From the id
// and the class, so it's the same in every process and after every restart.
std::string resource_spawn_rekeyed(std::string_view id, std::string_view class_id);

// Every spawn there's been, by id: a vault stack's stats outlive its spawn.
// One for the process (every planet's server, and the client's from what the
// server sends), safe from any thread; what it hands out is never moved or
// changed.
class ResourceRegistry {
public:
    static ResourceRegistry& shared();

    const ResourceDef* find(std::string_view id) const;
    // Keeps it unless one with its id is there: the kept one, and whether it's new.
    std::pair<const ResourceDef*, bool> add(ResourceDef def);
    size_t size() const;
    std::vector<const ResourceDef*> all() const;

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::unique_ptr<ResourceDef>> by_id_;
};

} // namespace swbfo::core
