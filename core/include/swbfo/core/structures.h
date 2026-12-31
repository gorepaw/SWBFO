#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/resources.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

// Player structures (docs/HOUSING.md): houses, harvesters, generators,
// factories and city buildings, placed from deeds onto the planets.

enum class StructureKind : uint8_t { house, guildhall, merchant_tent, harvester, generator, factory, civic };
std::optional<StructureKind> structure_kind_from_name(std::string_view name);
std::string_view structure_kind_name(StructureKind kind);
// Whether it's an installation (harvests, generates or manufactures).
bool is_installation(StructureKind kind);

// A structure type: game/structures/structures.ini's [structure], and what
// swgtool export-structures wrote for it (<id>.structure.ini, <id>.collision).
struct StructureType {
    std::string id;
    std::string name;
    StructureKind kind = StructureKind::house;
    std::string template_name;  // Galaxies' object template
    // A Battlefront II model the client draws instead of a Galaxies export
    // ("com_bldg_controlzone": a player city's command post, docs/CITY_BATTLES.md
    // Part 7). Its ground is its [structure]'s Bounds and Top; it has no
    // export and no collision. With neither a Template nor a Model it's
    // ground alone (a landing pad: its marks the client's, as a starport's).
    std::string model;
    std::string construction;   // its construction site's template ("" if none)
    std::string style;          // generic, tatooine, naboo, corellia, ... (workbench and quartermasters only)
    int lots = 1;
    double maintenance = 0;     // credits an hour at Standard grade
    int decor_limit = 0;
    double build_seconds = 30;
    // Installations.
    std::string category;  // a harvester's or generator's resource category ("energy" for generators)
    double rate = 0;       // units an hour at 100% concentration
    double hopper = 0;     // units
    double power = 0;      // units an hour drawn
    std::string station;   // a factory's crafting station kind
    // A generator's energy: what its spawn's class must be (Takes: "radioactive",
    // "solar", "wind", "geothermal"; empty: any energy spawn).
    std::string takes;
    // Civic.
    int city_rank = 0;
    std::string function;  // city_hall, bank, cloning, ...
    // A shuttleport's: where its shuttle sets travellers down (Arrival, x z
    // in its own space, as its export's Bounds), off its landing pad. Galaxies'
    // pads are walled round, so its middle, where its terminal is, shuts them in.
    std::optional<Vec3> arrival;
    // The Politician level a mayor needs to put it up (PoliticianLevel; 0:
    // its function's, if any: a command post's 40, a landing pad's 60).
    int politician_level = 0;
    // A city ship's (docs/CITY_BATTLES.md Part 8): its lowest point floats
    // this high over the ground at its origin (Hover, m; 0: it stands on the
    // ground). It takes no ground: nothing's flattened under it, and only
    // what reaches up to it keeps it off.
    double hover = 0;
    // ...and the room you're set down in aboard (Board: a [room]'s Name).
    std::string board;

    // From the export (exported false if it hasn't been).
    bool exported = false;
    bool building = false;  // a portal layout: rooms inside
    // The ground it takes, in its own space (game axes, facing +Z): its
    // footprint, its collision's bounds and its terrain layer's flatten
    // areas together. Placement keeps these apart, and the terrain is
    // flattened over it.
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    double top = 0;            // its collision's highest point over its origin
    // ...and its lowest: its collision's, or its [structure]'s Bottom where
    // what's drawn reaches lower than anything solid (the Y-8's mining rig).
    double bottom = 0;
    bool bottom_given = false;
    double clear_radius = 0;   // trees and rocks gone within this of its origin (Galaxies' clearFloraRadius)
    double feather = 4;        // meters the flattened ground blends back over
    int feather_kind = 3;      // TerrainPatch::feather_kind
    MapCollision collision;    // its own space
    // Its doorways from outside (a building's portals out of its outdoor
    // cell, [door] Quad in the export), its own space: shut to whoever it's
    // locked to.
    std::vector<std::vector<Vec3>> doors;
    // Its rooms (a building's cells inside, [room] in the export): where
    // decor may stand, on their floors (its own space).
    struct Room {
        int cell = 0;
        std::string name;
        std::vector<std::array<Vec3, 3>> floor;
    };
    std::vector<Room> rooms;
    // Its lifts between decks (a city ship's: its export's .lifts), its own space.
    std::vector<Lift> lifts;
};

class StructureBook {
public:
    // The structures file, and the export directory (game/imported_assets/
    // structures) whose sidecars and collision fill in each type's ground.
    // A type without an export loads with exported false. Throws
    // std::runtime_error on a malformed file.
    void load(const std::filesystem::path& structures_ini, const std::filesystem::path& export_dir = {});
    void parse(const Ini& ini, const std::string& where);
    // Fills in a type's ground from its export (false if there's none).
    bool load_export(StructureType& type, const std::filesystem::path& export_dir) const;
    // One more type (tools and tests). Throws std::runtime_error on an id listed already.
    void add(StructureType type);

    const std::vector<StructureType>& types() const { return types_; }
    const StructureType* find(std::string_view id) const;
    // Its index in types(), or -1.
    int index_of(std::string_view id) const;

private:
    std::vector<StructureType> types_;
};

// The book for a structures file and export directory, loaded once and
// shared by every server (and client) that asks for the same ones while any
// holds it. Throws as StructureBook::load.
std::shared_ptr<const StructureBook> shared_structure_book(const std::filesystem::path& structures_ini,
                                                           const std::filesystem::path& export_dir);

// Where a structure is in its life (docs/HOUSING.md, Part 1).
enum class StructureState : uint8_t {
    building,   // its construction site, until ready_at
    standing,
    condemned,  // its maintenance ran dry and its condition reached 0: locked
};
std::string_view structure_state_name(StructureState state);

// The lots every character has (Galaxies' 10, player_structure.stf): each
// structure takes its type's Lots; civic ones the city's, none of theirs.
inline constexpr int character_lots = 10;

// A resource in an installation's hopper (docs/HOUSING.md, Part 4): whole
// and part units (collected whole).
struct HopperStack {
    std::string resource;  // a ResourceDef id
    double amount = 0;

    friend bool operator==(const HopperStack&, const HopperStack&) = default;
};

// An installation's working state: the spawn it harvests, whether it's
// running, a harvester's power, its hopper, and when it was last worked out.
struct InstallationState {
    std::string resource;       // the spawn it harvests ("": none chosen)
    bool running = false;       // its owner started it (it may still stand idle: see installation_status)
    double power = 0;           // a harvester's deposited power (units: 1 energy unit is 1)
    int64_t harvested_at = 0;   // unix seconds: worked out up to then
    std::vector<HopperStack> hopper;
    // (Not kept.) The share of its power a harvester had in its last hour
    // worked out (1: all of it), for its terminal.
    double powered = 1;

    friend bool operator==(const InstallationState&, const InstallationState&) = default;
};

// What a factory made, waiting in its output hopper to be collected (and
// the module items it holds for its run).
struct FactoryOutput {
    std::string item;  // an ItemDef id
    int grade = 1;     // ItemGrade
    int mark = 0;
    int quantity = 1;  // each one's stack
    std::string json;
    int count = 0;     // how many

    friend bool operator==(const FactoryOutput&, const FactoryOutput&) = default;
};

// A factory's run (docs/HOUSING.md, Part 4, H7): one of its owner's Recipe
// Presets, worked out at loading with their crafting then (level, perks,
// the factory's grade as a station's), made `count` times from what's in
// its input hopper (InstallationState::hopper).
struct FactoryRun {
    std::string preset;     // the preset's name (shown)
    std::string schematic;  // a SchematicDef id ("": nothing loaded)
    std::string item;       // what it makes (an ItemDef id)
    int mark = 0;
    int count = 0;          // crafts asked for
    int made = 0;           // crafts done
    int copies = 1;         // items a craft makes (a Chef's portions, an Ammo Press's grenades)
    int quantity = 1;       // each one's stack (ammunition, kits; 1: a single item)
    bool graded = false;    // rolls a grade (else Standard)
    ExperimentOdds odds;    // its grade odds
    // Its odds of 0..3 augment sockets (docs/AUGMENTS.md), rolled each craft
    // and put in its json ("sockets").
    std::array<double, 4> sockets{1.0, 0.0, 0.0, 0.0};
    double extra = 0;       // a crafting perk's chance a craft makes its copies twice
    std::vector<MaterialStack> materials;  // what a craft takes from its input hopper
    // The modules a craft takes (ItemDef ids, one each; a def twice, two),
    // and the module items it holds for them, from its owner's inventory
    // (FactoryOutput's fields: item, grade, json, count).
    std::vector<std::string> modules;
    std::vector<FactoryOutput> module_stock;
    std::string json;       // its items' json
    std::string json_top;   // an Exceptional one's ("": json)
    // Decor's (item_takes_quality): its materials' score, for each piece's
    // quality, put in its json ("quality"); below 0: it has none.
    double quality = -1;
    double progress = 0;    // the next craft's part done (0..1)

    friend bool operator==(const FactoryRun&, const FactoryRun&) = default;
};


// A structure standing on a planet.
struct PlacedStructure {
    uint64_t id = 0;   // PersistentId
    int type = -1;     // StructureBook index
    Placement placement;
    // Whose it is (H2): a character's id and name; 0 for one an admin put
    // up (nobody's: no lots, no upkeep).
    uint64_t owner = 0;
    std::string owner_name;
    std::string name;        // its sign's; empty: its type's name
    StructureState state = StructureState::standing;
    std::string deed;        // the deed item it went up from (an ItemDef id), given back when it's redeeded
    int grade = 1;           // the deed's (ItemGrade)
    int64_t placed_at = 0;   // unix seconds
    int64_t ready_at = 0;    // unix seconds: building until then
    // Upkeep (docs/HOUSING.md, Maintenance): credits paid in, drawn hourly;
    // condition 1 (whole) to 0 (condemned).
    double pool = 0;
    double condition = 1;
    int64_t accrued_at = 0;    // unix seconds: maintenance drawn up to then
    int64_t condemned_at = 0;  // unix seconds (0: not condemned)
    // A town's own (a hub's shuttleport, GameServer::add_town_structure):
    // never saved, packed up or upkept; put up again at each start.
    bool town = false;
    // Who may come in (Galaxies' lists, player_structure.stf), by name. The
    // owner is always an admin. Public: anyone not banned.
    bool is_public = false;
    std::vector<std::string> admins, entry, bans;
    // An installation's (H5): its working state, and its Hopper list (who
    // besides its owner and admins may collect from it).
    InstallationState installation;
    std::vector<std::string> hoppers;
    // Its Vendor list (H9): who besides its owner and admins may put a vendor in it.
    std::vector<std::string> vendors;
    // A factory's (H7): its run, and its output hopper. (Its input hopper
    // is installation.hopper; installation.running and harvested_at too.)
    FactoryRun factory;
    std::vector<FactoryOutput> output;
    // Its deed's maker's marks (H6, structure_mark): the deed item's json,
    // given back on it when it's redeeded. Empty: a bought or admin's deed.
    std::string marks;
    // docs/HOUSING.md, H11: the villager living in it (a roster bot's name;
    // empty: none). Its owner gave its deed up for them: it isn't redeeded,
    // moved, given away or lived in, and only the Galactic Senate evicts them.
    std::string villager;
};

// An Architect's perks on the deeds they make (docs/HOUSING.md, Part 5),
// carried by the structure (PlacedStructure::marks): "upkeep" (Efficient
// Design: maintenance x0.85), "extraction" (Deep Bore: a harvester's or
// generator's rate x1.15), "decor" (Master Planner: decor limit x1.5).
// A factor, 1 when it hasn't one.
double structure_mark(const PlacedStructure& s, std::string_view key);
inline constexpr double efficient_design_upkeep = 0.85;
inline constexpr double deep_bore_extraction = 1.15;
inline constexpr double master_planner_decor = 1.5;
inline constexpr double master_planner_factory = 1.25;  // "factory": a factory's crafts an hour (H7)

// Structures turn in quarter turns (Galaxies' footprints are grids): yaw for
// a quarter (0..3, about +Y, as Placement's), and the quarter nearest a yaw.
double structure_yaw(int quarter);
int structure_quarter(double yaw);

// A city ship's (StructureType::hover): how high its origin floats over the
// ground under it (0 for anything standing on the ground), and a placement
// on the ground lifted to it.
double float_height(const StructureType& type);
Placement floated(const StructureType& type, Placement ground);
// Where you're set down aboard a city ship (its own space): the middle of
// its Board room's largest floor triangle. Nothing if it has none.
std::optional<Vec3> city_ship_board_spot(const StructureType& type);
inline constexpr double city_ship_board_reach = 4.0;  // m from it, aboard, to go back down

// Its ground's box in game space where it's placed (axis-aligned: quarter turns).
// Where a civic building's service point stands (game space), and how far
// it reaches: in a building, the middle of its largest room's floor; else (a
// bank kiosk, a garage, a shuttle pad) the middle of its ground.
struct PlacedStructure;
std::pair<Vec3, double> civic_spot(const StructureType& t, const PlacedStructure& s);

struct StructureBox {
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    bool overlaps(const StructureBox& o, double gap = 0) const {
        return min_x - gap < o.max_x && max_x + gap > o.min_x && min_z - gap < o.max_z && max_z + gap > o.min_z;
    }
};
StructureBox structure_box(const StructureType& type, const Placement& placement);
// Its collision in game space, for World::set_structures.
StructureCollision structure_collision(const StructureType& type, const Placement& placement, uint64_t id);
// Its flattened ground, for Heightfield::set_patches: the box at the
// placement's height.
TerrainPatch structure_patch(const StructureType& type, const Placement& placement);

// Upkeep (docs/HOUSING.md, Maintenance, condition and inactivity; the
// numbers are proposals approved 2026-12-06, to tune with swbfo_balance).
// Credits an hour a structure of a type draws at a grade (ItemGrade):
// Flawed +15%, Standard as listed, Fine -10%, Exceptional (and
// Legendary) -25%.
double structure_maintenance(const StructureType& type, int grade);
// A placed one's: its grade's, and its maker's Efficient Design.
double structure_maintenance(const StructureType& type, const PlacedStructure& s);
inline constexpr double condition_loss_per_day = 0.05;   // with its pool empty
inline constexpr double repair_week_share = 1.0;         // making it whole from 0 costs this many weeks' maintenance
inline constexpr int64_t condemned_pack_up_seconds = 30 * 86400;
inline constexpr int64_t inactive_pack_up_seconds = 90 * 86400;
inline constexpr int64_t residence_cooldown_seconds = 86400;
inline constexpr double max_structure_pool = 10'000'000;
// Draws its maintenance (`rate` credits an hour) from accrued_at to `now`:
// from its pool while that lasts, then its condition falls; at 0 it's
// condemned (condemned_at set). A building site or nobody's structure draws
// nothing. Returns whether anything changed.
bool accrue_upkeep(PlacedStructure& structure, double rate, int64_t now);
// Credits to make it whole again (condition 1).
double repair_cost(double rate, double condition);
// `credits` paid in: repairs first (a condemned one that's made whole
// stands again), the rest into its pool. Returns what went to repairs.
double pay_upkeep(PlacedStructure& structure, double rate, double credits);

// Somewhere a structure may not go near (docs/HOUSING.md, Deeds and
// placement): a town (its radius plus a margin), a lair, a camp, a travel
// point.
struct PlacementKeepout {
    std::string name;  // "Anchorhead": said in the refusal ("Too close to Anchorhead")
    Vec3 center;
    double radius = 0;
};

// Placement's rules (proposals approved 2026-12-06, to tune in play).
struct PlacementRules {
    double gap = 8;          // meters kept between two structures' ground
    double max_rise = 3;     // meters the ground may vary across one (what flattening can take)
    double edge_margin = 50; // meters kept from the planet's edge
    int per_planet = 1000;   // structures a planet holds (net::max_structures_synced: one message carries them all)
    int per_cell = 60;       // structures in one 1 km square
    // A world building anywhere under its ground refuses it; false: only
    // one within 2 m of its middle (what town structures' spots were
    // fitted with, Hub::town_structure_spot, which checks the rest itself).
    bool whole_footprint = true;
};
inline constexpr double town_keepout_margin = 300;  // past a town's radius
inline constexpr double site_keepout = 150;         // round a lair, camp or travel point
// Round a person, terminal, service, workbench or dungeon door out in the
// wilds, and past a quest goal's own radius (docs/HOUSING.md, Placement
// overhaul): nobody's house stands on what a quest or a trade sends players to.
inline constexpr double point_keepout = 30;

// A Game Master's (an admin's) placement rules (docs/HOUSING.md, Placement
// overhaul): no keepouts or zoning (the caller passes none), a metre between
// structures, and ground that varies up to 12 m flattened. The edge, water,
// cut ground, the caps and the world's buildings still hold.
inline constexpr PlacementRules builder_rules{.gap = 1.0, .max_rise = 12.0};
inline constexpr double building_margin = 1.0;  // meters kept between a structure's ground and a world building

// Why a structure can't stand at a placement, and where (for the ghost to
// mark): what's in the way's middle and how far round it the rule keeps
// (0: a spot, nothing to ring). An empty `why` means it can stand.
struct PlacementProblem {
    std::string why;
    std::optional<Vec3> at;
    double radius = 0;
    explicit operator bool() const { return !why.empty(); }
};

// Why a structure can't stand at a placement: the planet's edge, water,
// cut ground, steep ground (by how much), a keepout, another structure, a
// world building anywhere under its ground, or a planet or cell full.
// `ignore`: a placed structure's id left out (one being moved). Pure: the
// server's last word (and the reason a placement ghost shows red).
PlacementProblem placement_problem(const StructureBook& book, const StructureType& type, const Placement& placement,
                                   const World& world, const std::vector<PlacedStructure>& placed,
                                   const std::vector<PlacementKeepout>& keepouts, const PlacementRules& rules = {},
                                   uint64_t ignore = 0);
// Its `why` alone ("" if it can stand).
std::string check_placement(const StructureBook& book, const StructureType& type, const Placement& placement,
                            const World& world, const std::vector<PlacedStructure>& placed,
                            const std::vector<PlacementKeepout>& keepouts, const PlacementRules& rules = {});

// The lots a character's structures take (of character_lots), from a list
// of structures (one planet's or every planet's).
int lots_used(const StructureBook& book, const std::vector<PlacedStructure>& structures, uint64_t owner);

// A point in a structure's own space, from game space (place_point's inverse).
Vec3 structure_local(const Placement& placement, Vec3 world_point);

// Decor (docs/HOUSING.md, Part 2): furniture placed in a structure's rooms.
// A type takes DecorLimit pieces at Standard grade: Fine +10%, Exceptional
// (and Legendary) +25%, Flawed -10%.
int decor_limit(const StructureType& type, int grade);
// A placed one's: its grade's, and its maker's Master Planner.
int decor_limit(const StructureType& type, const PlacedStructure& s);
// A storage container's capacity (its item's Container) at its grade, the same way.
int container_capacity(int container, int grade);
// Vendors (docs/HOUSING.md, Part 7, H9; proposals to tune with
// swbfo_balance). A vendor holds vendor_stock items at Standard grade (by
// grade as a container); its maintenance, vendor_upkeep credits an hour, is
// drawn from its own pool, and a vendor whose pool is empty doesn't sell
// (its stock waits). Anyone may have vendor_count vendors out: one, and one
// more at Merchant levels 25, 50, 75 and 100.
inline constexpr int vendor_stock = 25;
inline constexpr double vendor_upkeep = 4;
inline constexpr double max_vendor_pool = 100'000;
int vendor_count(int merchant_level);
int vendor_capacity(int grade);
// A private crafting station's grade (H6): what crafting at it adds to the
// crafter's grade odds (as a perk's `grade`): Flawed -0.05, Standard 0,
// Fine +0.05, Exceptional (and Legendary) +0.1. A town's stations are Standard.
double station_grade_bonus(int grade);
// The room a piece of decor at `local` (its own space) stands in: the cell
// of a floor under it (from just above its feet down to decor_floor_reach
// below), or -1 if there's none (outside, or in the air).
inline constexpr double decor_floor_reach = 4.0;
int decor_cell(const StructureType& type, Vec3 local);
// The floor's height under `local` in a room (its highest at or below
// local.y + 0.25), or nothing.
std::optional<double> decor_floor(const StructureType& type, Vec3 local);

// A house's Quality Score (docs/HOUSING.md, Quality): the quality of every
// piece of decor placed in it, together and on average. Containers, stations
// and terminals have none, and what's kept in storage doesn't count.
struct QualityScore {
    int64_t total = 0;
    int pieces = 0;

    void add(int quality) {
        if (quality <= 0) return;
        total += quality;
        ++pieces;
    }
    // In tenths: 612 is 61.2.
    int average_tenths() const { return pieces > 0 ? int((total * 10 + pieces / 2) / pieces) : 0; }

    friend bool operator==(const QualityScore&, const QualityScore&) = default;
};
// The fewest pieces a house needs to be ranked by its average.
inline constexpr int quality_average_pieces = 25;

// A piece of decor in a structure, or an item kept in one of its storage
// containers (docs/HOUSING.md, Part 2).
struct StructureItem {
    uint64_t id = 0;          // PersistentId: the store's (never reused)
    uint64_t structure = 0;   // PlacedStructure::id
    uint64_t container = 0;   // 0: placed in a room; else the placed container (or vendor) piece it's kept in
    ItemInstance item;        // what it is (its id and owner_id unused)
    int cell = 0;             // its room's cell (placed)
    Vec3 position;            // the structure's own space (placed)
    double yaw = 0, pitch = 0, roll = 0;  // radians (placed)
    // A vendor's (H9, Part 7): whose it is (a character; 0 the structure
    // owner's, as all other decor), on the vendor and its stock both; a
    // stocked item's price (credits); the vendor's maintenance pool.
    uint64_t owner = 0;
    int64_t price = 0;
    double pool = 0;
    // H12, a city quartermaster's (a vendor its city's mayor owns, standing
    // in the city): the standing with the city a stocked item asks of its
    // buyer (a RepTier; 0 none). Kept if its owner stops being mayor, asked
    // only while they are.
    uint8_t tier = 0;

    friend bool operator==(const StructureItem&, const StructureItem&) = default;
};

// Installations (docs/HOUSING.md, Part 4; the numbers are proposals
// approved 2026-12-06, to tune with swbfo_balance). A harvester makes Rate
// units an hour at 100% concentration, a generator Rate power; both fill a
// hopper of Hopper units. By grade (ItemGrade), on rate and hopper both:
// Flawed x0.85, Standard x1, Fine x1.15, Exceptional (and Legendary) x1.3.
double installation_grade_factor(int grade);
double installation_rate(const StructureType& type, int grade);
// A placed one's: its grade's, and its maker's Deep Bore.
double installation_rate(const StructureType& type, const PlacedStructure& s);
double hopper_capacity(const StructureType& type, int grade);
double hopper_total(const InstallationState& state);
double hopper_amount(const InstallationState& state, std::string_view resource);
// Adds to (or, negative, takes from) a resource's stack; a stack that's
// empty is dropped.
void hopper_add(InstallationState& state, std::string_view resource, double amount);
inline constexpr double max_installation_power = 100'000;  // a harvester's deposited power, at most
inline constexpr int64_t installation_step = 3600;         // installations are worked out an hour at a time

// Whether a spawn suits an installation: its category, and for a generator
// its Takes (any energy spawn without).
bool installation_takes(const StructureType& type, const ResourceDef& spawn);

// One installation as run_installations works it out.
struct InstallationRun {
    PlacedStructure* structure = nullptr;
    const StructureType* type = nullptr;
    const ResourceDef* spawn = nullptr;  // its resource ("": none; null: not known)
    double concentration = 0;            // its spawn's at its spot (0..1)
    double maintenance = 0;              // credits an hour (structure_maintenance)
    double rate_mult = 1;                // its rate's (none now: Farming Community gave way to Stronghold)
};
// Works one owner's installations on one planet (their grid) out to `now`,
// lazily: an hour at a time from each one's harvested_at, split where a
// spawn ends. In each step, a standing, running installation with a spawn
// that hasn't ended and maintenance paid for (its pool from accrued_at, at
// its rate; call this before accrue_upkeep) works: a generator puts Rate x
// concentration power into its hopper (as its spawn's units); a harvester
// draws its type's Power an hour, from its own deposited power first, then
// from the grid (every generator's hopper of energy, shared out evenly when
// it falls short), and makes Rate x concentration x its powered share into
// its hopper. Nothing goes past a hopper's capacity (power isn't drawn for
// what can't go in). Every installation's harvested_at becomes `now`.
void run_installations(std::vector<InstallationRun>& runs, int64_t now);

// Why an installation isn't working right now, or "" if it is: "Building",
// "Condemned", "Stopped", "No spawn chosen", "Its spawn has ended", "Hopper
// full", "Out of maintenance", "No power" (a harvester with no power of its
// own or from its grid's last hour) or "Low power" (part).
std::string installation_status(const PlacedStructure& structure, const StructureType& type,
                                const ResourceDef* spawn, double maintenance, int64_t now);

// Factories (docs/HOUSING.md, Part 4, H7; proposals approved 2026-12-06,
// to tune with swbfo_balance): a craft every 10 minutes at Standard grade,
// faster by grade as a harvester's rate (installation_grade_factor) and its
// maker's Master Planner ("factory"). Its output hopper holds its type's
// Hopper items (each stack one), by grade the same way. No power; no
// experience.
inline constexpr double factory_crafts_per_hour = 6;
inline constexpr int max_factory_count = 1000;  // crafts one run asks for, at most
double factory_rate(const StructureType& type, const PlacedStructure& s);  // crafts an hour
int factory_capacity(const StructureType& type, int grade);
int factory_output_count(const PlacedStructure& s);
// Whether its input hopper holds one craft's materials (and modules).
bool factory_supplied(const PlacedStructure& s);
// Crafts its input hopper holds the materials and modules for.
int factory_supplied_crafts(const PlacedStructure& s);
// The module items of a def it holds.
int factory_module_count(const FactoryRun& run, std::string_view item);
// A 0..1 roll for its `made`th craft (`salt`: which roll), the same every
// time it's worked out.
double factory_roll(uint64_t structure, int made, int salt);
// Works a factory out to `now`, lazily, as run_installations does: an hour
// at a time from installation.harvested_at, while it stands, runs and its
// maintenance (`maintenance` credits an hour, from its pool at accrued_at;
// call this before accrue_upkeep) pays. Each craft takes its materials
// from the input hopper and puts its items, of a rolled grade, in its
// output hopper. It stops when its run is done (running false), and waits
// while its materials are short or its output hopper is full.
void run_factory(PlacedStructure& s, const StructureType& type, double maintenance, int64_t now);
// Why a factory isn't working, or "": "Building", "Condemned", "Nothing
// loaded", "Run done", "Stopped", "Output hopper full", "Out of modules",
// "Out of materials", "Out of maintenance".
std::string factory_status(const PlacedStructure& s, const StructureType& type, double maintenance);
// What an installation or factory its owner left running has come to, for
// the warnings at login (no mail): a harvester or generator stopped short
// (its hopper full, its spawn ended, no power), a factory's run done with
// its goods waiting, or held up. "" when it's working, or was stopped by
// hand. (Out of maintenance has the decay warning.)
std::string installation_warning(const StructureType& type, const PlacedStructure& s, const ResourceDef* spawn,
                                 int64_t now);
// A run and an output hopper as text, for a store (and back; malformed
// lines are skipped).
std::string factory_run_text(const FactoryRun& run);
FactoryRun parse_factory_run(std::string_view text);
std::string factory_output_text(const std::vector<FactoryOutput>& output);
std::vector<FactoryOutput> parse_factory_output(std::string_view text);

// Every standing structure's collision and patches, into a world and its
// terrain (both const, set alike on the server and its clients). Returns
// the terrain's changed area (Heightfield::set_patches).
Heightfield::Area apply_structures(const World& world, const StructureBook& book,
                                   const std::vector<PlacedStructure>& placed);

} // namespace swbfo::core
