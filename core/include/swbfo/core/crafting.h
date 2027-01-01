#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/resources.h"

namespace swbfo::core {

// Wave 7A gathering & crafting (docs/PROFESSIONS.md):
// Plain-English resource categories & stats, 1-step schematics with optional
// enhancement slots, visible experimentation odds, Recipe Presets, Material
// Vault stacks, Hub Work Orders, and Salvaging.

struct MaterialStack {
    std::string resource_id;
    int64_t amount = 0;

    friend bool operator==(const MaterialStack&, const MaterialStack&) = default;
};

// A recipe slot (docs/MATERIALS.md, Typed recipe slots): `Slot = <type>
// <amount>`, the type a category ("mineral": any of it), a branch of the
// resource tree ("steel", "hide_wooly"), a class ("aluminum_titanium") or a
// component ("metal_fasteners"); what fills it has that type
// (CraftingBook::resource_has_type).
struct SchematicSlot {
    std::string type = "mineral";
    ResourceCategory category = ResourceCategory::mineral;  // what its type is of
    int amount = 0;
};

struct StatWeight {
    ResourceStat stat = ResourceStat::quality;
    double weight = 0.0;
};

struct SchematicDef {
    std::string id;
    std::string name;
    std::string group;  // what the workbench files it under ("Pistols", "Light Armor")
    std::string profession = "weaponsmith";
    int required_level = 1;
    std::string output_item;
    int output_count = 1;
    int64_t base_xp = 480;
    int enhancement_slots = 1;  // 0..2 optional enhancement modules (a droid's: its chassis's bays)
    std::vector<SchematicSlot> slots;
    std::vector<StatWeight> weights;
    bool marks = false;  // its output takes Mk tiers (item_takes_marks)
    // Its output rolls augment sockets (item_takes_sockets, docs/AUGMENTS.md):
    // gear's grade odds (CraftingBook::grade_odds), and no enhancement slots.
    bool sockets = false;
    // Its output is decor with a quality (item_takes_quality): Exceptional is
    // as rare as gear's (grade_odds, gear), with no sockets.
    bool quality = false;
    // `Blueprint = yes`: hidden and unmakeable until its blueprint is learned
    // (an item with `Teaches = <this id>`, used); otherwise everyone knows it.
    bool blueprint = false;
    // `Droid = <chassis>` (docs/CRAFTING.md, Droids): it assembles that droid
    // chassis (specialists.ini), its Output the droid item that carries it;
    // its enhancement slots are the chassis's module bays, and take droid
    // modules (ModuleFor = droid).
    std::string droid;
    // `Component = <id>` (docs/MATERIALS.md, Components): it makes that
    // component, OutputCount of it a craft, into the Material Vault as a
    // batch of its materials' quality (no item, grade, Mk or modules).
    std::string component;
};

// Mk tiers from crafting (docs/CRAFTING.md): a weapon, armor, a Deflector
// Shield or a ship part is made at any mark up to its crafter's level's (Mk I at 10 ... Mk X
// at 100), costing more materials and giving more XP the higher it is.
bool item_takes_marks(const ItemDef& def);
// A Tailor's Lining Specialist: the Armor-Weave Lining from this level (not
// its schematic's), two a craft.
inline constexpr int lining_specialist_level = 25;
inline constexpr std::string_view armor_weave_item = "mod_armor_weave";
// A module's pull on the grade (grade_odds: 0.2 each, two at most). Only what
// has no augment sockets takes modules at the workbench (docs/AUGMENTS.md);
// the Gunsmith's and Armorer's Modules perks (each counted twice) became
// Socket Craft on 2026-12-22.
inline constexpr double module_grade_step = 0.2;
// Gear's grades (docs/AUGMENTS.md): Exceptional is its own roll, (base + step
// x q) x the Masterwork multiplier x sqrt(focus's material multiplier), where
// q = 0.7 x materials + 0.3 x level (0..1) + the perks' and station's grade
// bonus: 0.8% for a new crafter on average materials, 3.5% for a master on the
// best with Masterwork, x3.2 at full focus. Flawed, Standard and Fine share
// the rest on the bell, its center at most gear_center_cap (Fine about 59%).
inline constexpr double gear_exceptional_base = 0.004;
inline constexpr double gear_exceptional_step = 0.012;
inline constexpr double gear_exceptional_most = 0.5;
inline constexpr double gear_center_cap = 1.8;
// (`above`: marks past the level's, a Weaponsmith's Ahead of the Curve.)
int craft_max_mark(int crafter_level, int above = 0);
// amount x (1 + per_mark a mark), rounded up (per_mark: 0.25, less with a
// crafting perk's `mark_cost`).
inline constexpr double mark_material_step = 0.25;
int mark_material_amount(int amount, int mark, double per_mark = mark_material_step);
// Experimentation Focus (docs/CRAFTING.md, Grades): 0..100%, better odds of a
// better grade for more materials, up to 10x at 100% (scale: what's left of
// the extra after a crafting perk's `focus_cost`).
double focus_material_mult(int focus_pct, double scale = 1.0);  // 1 + 9 x focus x scale
// A slot's materials for a craft: its amount, for its mark and focus, rounded up.
int craft_material_amount(int amount, int mark, int focus_pct, double per_mark = mark_material_step,
                          double focus_scale = 1.0);
int64_t mark_craft_xp(int64_t base_xp, int mark);  // x (1 + 0.25 a mark)
// A craft's experience x this: the materials it takes (`used`, all slots,
// after rounding) over what the same craft takes at no focus (`plain`), so
// experience per material is the same at any focus (docs/XP_BALANCE.md,
// Crafting). 1 when nothing extra is spent.
double craft_xp_material_mult(int64_t used, int64_t plain);

// Dyes (docs/CRAFTING.md): an owned piece's colors, its model's customization
// values as a query string, "index_color_1=5&index_color_2=12": at most
// max_dye_values, names of [a-z0-9_/], indices 0..255 ("" is no dye). A dye
// costs dye_cost units of one chemical and earns dye_xp;
// a Master Dyer's costs nothing and earns dye_master_xp, half (docs/XP_BALANCE.md:
// it was twice, 40, and dyeing for nothing over and over was a free loop). Only a
// dye that changes the piece's colors teaches, each piece once per dye_xp_every.
// 40 and 80 until 2026-12-21, halved as crafting's experience was (bug report 190).
inline constexpr size_t max_dye_values = 6;
inline constexpr int64_t dye_cost = 2;
inline constexpr int64_t dye_xp = 160;
inline constexpr int64_t dye_master_xp = 80;
inline constexpr double dye_xp_every = 3600;  // s
// Ground worked by hand tires (docs/XP_BALANCE.md, Surveying: two sites
// 25 m apart could be taken in turns forever). Of a resource category, the
// extractions within extract_site_radius in the last extract_site_window: the
// first extract_site_full yield and teach in full, then a quarter less each,
// to a quarter. Each character's own ground (no one tires it for another).
inline constexpr double extract_site_radius = 25;     // m
inline constexpr double extract_site_window = 3600;   // s
inline constexpr int extract_site_full = 5;
inline constexpr double extract_site_factor(int before) {
    return before < extract_site_full ? 1.0 : std::max(0.25, 1.0 - 0.25 * double(before - extract_site_full + 1));
}
bool dye_values_ok(std::string_view dye);

inline constexpr uint8_t preset_top_mark = 255;
struct RecipePreset {
    std::string name;
    std::string schematic_id;
    std::vector<std::string> resource_ids;
    std::vector<std::string> enhancement_defs;
    uint8_t exp_quality_pct = 0;  // its Experimentation Focus
    // Its Mk (docs/CRAFTING.md, Mk tiers): preset_top_mark for the highest
    // its crafter may make. A factory's run takes it, and its modules.
    uint8_t mark = 255;

    friend bool operator==(const RecipePreset&, const RecipePreset&) = default;
};

// A craft's odds of each grade (docs/CRAFTING.md, Grades), summing to 1.
struct ExperimentOdds {
    double flawed = 0.25;
    double standard = 0.50;
    double fine = 0.20;
    double exceptional = 0.05;

    friend bool operator==(const ExperimentOdds&, const ExperimentOdds&) = default;
};
// The odds `steps` grades better (an Armorsmith's Shield Specialist: Flawed
// becomes Standard, ..., Fine and Exceptional both Exceptional; a craft never
// makes Legendary). `gear` (docs/AUGMENTS.md): Exceptional only ever from its
// own roll, so Fine stays Fine.
ExperimentOdds raise_grade_odds(ExperimentOdds odds, int steps, bool gear = false);

struct CraftPreview {
    double material_score = 0.5;  // 0..1: its materials' stats, as its schematic weighs them
    double material_mult = 1.0;   // its materials x this, for its focus (focus_material_mult)
    ExperimentOdds odds;
    // Its odds of 0..3 augment sockets (socket_odds; none but 0 where its
    // schematic's output takes none).
    std::array<double, 4> sockets{1.0, 0.0, 0.0, 0.0};
};

enum class AutoFillMode : uint8_t { best_quality, best_stat, cheapest };

// What an item breaks down into when salvaged (docs/PROFESSIONS.md,
// Salvaging; docs/MATERIALS.md, Salvage is component recovery), before the
// salvager's level and perks: the components it's made of, about half what
// crafting it takes. A creature part gives 1 hide, fur, shell, bone or meat
// (that creature resource); food 1-2 meat; a blaster its power handler,
// barrel or stock and fasteners; armor its set's segment, plate or padding
// and fasteners; a shield an Electronics Module; a tactical (grenade, medpack,
// placed item, gadget) fasteners. Empty: nothing in it to
// salvage (paper, drinks, one-use medicine, blueprints, deeds, decor, ammo, Sabacc
// cards, quest items, the rescue beacon).
// (alloy: Metal Fasteners; circuit: an Electronics Module; power_cell: a
// Blaster Power Handler, their names from before components.)
enum class SalvageRole : uint8_t {
    hide, bone, meat, alloy, circuit, power_cell,
    fur, shell, barrel, stock, vibro, plate, composite, bone_segment, shell_segment, padding, cloth
};
// What a role gives: a creature resource's type ("hide_leathery") or a component's id.
std::string_view salvage_role_material(SalvageRole role);
bool salvage_role_organic(SalvageRole role);
// A salvaged component's quality, from its item's grade: Flawed (or junk,
// none) 300, Standard 500, Fine 650, Exceptional 800, Legendary 900.
int salvage_quality(std::optional<ItemGrade> grade);
struct SalvagePart {
    SalvageRole role = SalvageRole::alloy;
    int amount = 1;
};
std::vector<SalvagePart> salvage_parts(const ItemDef& def);
inline bool salvageable(const ItemDef& def) { return !salvage_parts(def).empty(); }
// What the Salvage tab's "Salvage All Junk" takes (admin request 269): junk
// (Kind = junk, a junk dealer's) that's white (no grade, or Flawed: green
// and better ask first, 2026-12-21) with something in it to salvage. Being
// equipped, in a loadout or wanted by a quest is the carrier's to check.
bool salvage_junk(const ItemDef& def, ItemGrade instance_grade);

// A component (docs/MATERIALS.md, Components): a material crafters make from
// resources (resources.ini [component]), kept in the vault in batches of a
// quality, `cmp_<id>_q<NNN>` (NNN 000..1000 in steps of 50), each batch's five
// stats all that number.
struct ComponentDef {
    std::string id;
    std::string name;
};
inline constexpr int component_quality_step = 50;
// A batch's id for `quality` (0..1000), rounded to its step.
std::string component_batch_id(std::string_view component, int quality);
// A batch id's component ("" for anything else) and quality.
std::string_view component_of_batch(std::string_view id);
int component_batch_quality(std::string_view id);
// A component's quality (docs/MATERIALS.md, Components): its materials'
// score x 1000, up to component_skill more by its crafter (70% of it their
// level, 1 to 100; the rest two Experimentation perks' grade bonus), and
// component_luck either way for a 0..1 roll; 0 to 1000.
inline constexpr double component_skill = 100;
inline constexpr double component_luck = 50;
int component_quality(double material_score, int crafter_level, double grade_bonus, double unit_roll);
// How much more a component slot counts than a resource's of the same amount
// in a recipe's materials score.
inline constexpr double component_slot_weight = 2.0;
// Ammunition's rounds a craft: `base` with average materials (0.5), 20%
// fewer with the worst, 20% more with the best.
int ammo_yield(int base, double material_score);

class CraftingBook {
public:
    void load_resources(const std::filesystem::path& path);
    // Its [schematic]s, and its [family]s' (docs/CRAFTING.md,
    // Schematics): one schematic for every catalog item a family matches (by
    // kind, archetype, armor class, slot, id), unless a [schematic] makes it.
    // The catalog is its [catalog] Path, relative to the file.
    void load_schematics(const std::filesystem::path& path);
    // Its [resource]s, and [spawns] (docs/HOUSING.md, Part 3): each
    // category's count on a planet, the spawns' lives, and Classes, the
    // resource classes' file (relative to `dir`).
    void parse_resources(const Ini& ini, const std::string& where, const std::filesystem::path& dir = {});
    void parse_schematics(const Ini& ini, const std::string& where, const ItemCatalog* catalog = nullptr);

    const std::vector<ResourceDef>& resources() const { return resources_; }
    // A static one, a class's material (what its spawns yield), or a spawn
    // the process's registry has (ResourceRegistry::shared).
    const ResourceDef* find_resource(std::string_view id) const;
    const std::vector<ResourceDef>& materials() const { return materials_; }
    // The classes spawns come from, and how; no classes: no spawns (the
    // static ones are a planet's resources, as before them).
    const std::vector<ResourceClass>& resource_classes() const { return classes_; }
    const SpawnRules& spawn_rules() const { return spawn_rules_; }
    // The static ones of the ground (not organic or salvage; legacy ones
    // too): a server without spawns (no planet, no classes) extracts these.
    std::vector<const ResourceDef*> terrain_resources() const;
    const std::vector<SchematicDef>& schematics() const { return schematics_; }
    const SchematicDef* find_schematic(std::string_view id) const;

    // Types (docs/MATERIALS.md): a resource's, what slots it fills: its
    // category's name, its tree branches (a class's Types, a static one's
    // Types and their parents), its own id and class, and a component batch's
    // component. (A branch named as a category, "mineral", is the category: a
    // radioactive is energy, not mineral.)
    std::vector<std::string> resource_types(const ResourceDef& r) const;
    bool resource_has_type(const ResourceDef& r, std::string_view type) const;
    // A type something has: a category, a branch, a class or static
    // resource, a component.
    bool known_type(std::string_view type) const;
    // What a slot shows: "Steel", "Wooly Hide", "Metal Fasteners", "Mineral".
    std::string type_label(std::string_view type) const;
    // The types of a resource's that some recipe slot names, most specific
    // first (a copper class: copper, metal_nonferrous, metal), and as the
    // scanner, vault and picker show them: "Copper / Non-Ferrous Metal /
    // Metal". (None a recipe names: its category's label.)
    std::vector<std::string> recipe_types(const ResourceDef& r) const;
    std::string recipe_type_line(const ResourceDef& r) const;
    std::optional<ResourceCategory> type_category(std::string_view type) const;
    const std::vector<ResourceType>& resource_type_branches() const { return types_; }
    const std::vector<ComponentDef>& components() const { return components_; }
    const ComponentDef* find_component(std::string_view id) const;
    // What a creature's body gives of `type` on `planet` (a galaxy name):
    // that planet's organic class of it ("hide_wooly" on Tatooine:
    // hide_wooly_tatooine), else the first anywhere; null if none.
    const ResourceDef* creature_resource(std::string_view type, std::string_view planet) const;
    // The type an id stands for in a mission: an old static resource's first
    // Types (org_tatooine_hide: hide_leathery), else the id.
    std::string stands_for(std::string_view id) const;

    // Deterministic 0..1 topographic concentration field for a resource at (x, z) in game space.
    double concentration_at(const ResourceDef& def, double x, double z) const {
        return resource_concentration(def, x, z);
    }
    // Highest-concentration static terrain resource of `category` at (x, z).
    std::pair<const ResourceDef*, double> best_resource_at(ResourceCategory category, double x, double z) const;
    // Samples a centered grid_n x grid_n patch of radius `radius` around (x, z).
    ScanResult scan_terrain(ResourceCategory category, double x, double z, double radius = 60.0, int grid_n = 17) const;

    // Picks resource_ids from `vault` for each slot of `schematic` (empty
    // string if missing), enough for its mark and focus (craft_material_amount).
    std::vector<std::string> auto_fill(const SchematicDef& schematic, std::span<const MaterialStack> vault,
                                       AutoFillMode mode, int mark = 0, int focus_pct = 0) const;

    // The grade odds: its materials' score (0..1), its crafter's level (and
    // Lv 75 Experimentation milestone), its modules (0..2) and its focus all
    // move them toward the better grades.
    // grade_bonus: where the roll centers moves up (a crafting perk's
    // Experimentation: 0.15 each); exceptional_mult: the Exceptional odds
    // times that, the rest scaled to fit (Masterwork: 2).
    // gear: a weapon's, armor's or a Deflector Shield's (SchematicDef::sockets,
    // docs/AUGMENTS.md): Exceptional its own small roll (gear_exceptional_*),
    // which exceptional_mult multiplies, and no modules.
    static ExperimentOdds grade_odds(double material_score, int crafter_level, int enhancement_count, int focus_pct,
                                     double grade_bonus = 0.0, double exceptional_mult = 1.0, bool gear = false);
    // (focus_scale: focus_material_mult's, for material_mult. socket_extra:
    // a Socket Craft perk's, socket_odds'.)
    CraftPreview preview_craft(const SchematicDef& schematic, std::span<const std::string> resource_ids,
                               int enhancement_count, int crafter_level, uint8_t focus_pct,
                               double grade_bonus = 0.0, double exceptional_mult = 1.0,
                               double focus_scale = 1.0, double socket_extra = 0.0) const;
    // A craft's grade for a 0..1 roll (Flawed to Exceptional).
    static ItemGrade roll_craft_grade(const CraftPreview& preview, double unit_roll);

    struct SalvageResult {
        std::vector<MaterialStack> materials;  // empty: nothing in it to salvage
        int64_t xp = 0;
    };
    // salvage_parts' materials, each at least 1, more with the salvager's
    // level (up to x1.75 at 100) and yield_bonus: a Salvaging perk's more from
    // each salvage (0.2: 20%). Components as batches of salvage_quality(grade)
    // (none: junk's, else Standard's), creature parts as `planet`'s class.
    // (A book without components: the old salvage resources, a test's.)
    SalvageResult salvage_yield(const ItemDef& def, int salvaging_level, double yield_bonus = 0.0,
                                std::optional<ItemGrade> grade = std::nullopt, std::string_view planet = {}) const;

private:
    void index_types();

    std::vector<ResourceDef> resources_;
    std::vector<ResourceClass> classes_;
    std::vector<ResourceDef> materials_;  // classes_' (resource_material) and components' batches, by id
    std::vector<ResourceType> types_;
    std::vector<ComponentDef> components_;
    // A material's own named types (a class's Types, a static one's), by its id.
    std::unordered_map<std::string, std::vector<std::string>> material_types_;
    // Every type something has, and the category of the first that has it.
    std::unordered_map<std::string, ResourceCategory> type_categories_;
    SpawnRules spawn_rules_;
    std::vector<SchematicDef> schematics_;
};

// Schematics every crafter knew until 2026-12-21 that went behind a blueprint
// (docs/BLUEPRINT_SOURCES.md: a `Grandfather = yes` [blueprint]'s): those of
// a profession the character has earned experience in, up to its level
// (`level_of`: the character's level in a profession, by id), and not in
// `known` already. A character's first login since gives them these, once.
std::vector<std::string> grandfathered_schematics(const ItemCatalog& catalog, const CraftingBook& book,
                                                  std::span<const std::string> known,
                                                  const std::function<int(std::string_view)>& level_of);
// The character extra that says it's done ("1").
inline constexpr std::string_view grandfather_extra = "blueprints_grandfathered_20261221";

int64_t material_amount(std::span<const MaterialStack> vault, std::string_view resource_id);
void add_material(std::vector<MaterialStack>& vault, std::string_view resource_id, int64_t delta);

// Crafting stations (a hub's [workbench] Type, net::Workbench::kind) make
// their professions' schematics only, as Galaxies' did: "weapon" (Weapon &
// Droid) a weaponsmith's and droid engineer's, "clothing" (Armor & Clothing)
// an armorsmith's and tailor's, "food" (Food & Chemical) a chef's, doctor's
// and bio-engineer's, "structure" (Structure & Machinery) an architect's
// and shipwright's; "general" everything.
std::string_view station_for(std::string_view profession);  // its kind ("general" for one none names)
bool station_makes(std::string_view station_kind, std::string_view profession);
std::string_view station_name(std::string_view station_kind);  // "Weapon & Droid Crafting Station"

} // namespace swbfo::core
