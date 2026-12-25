#pragma once

// Ships (docs/SHIPS.md): ship loadouts (a faction quartermaster's chassis
// fitted with a Shipwright's parts), what they make of a chassis's
// Battlefront class, and the space hangars' summon pads.

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/conquest.h"
#include "swbfo/core/items.h"
#include "swbfo/core/vec3.h"
#include "swbfo/core/vehicle.h"

namespace swbfo::core {

struct StructureType;

struct Battlefield;
class NavGrid;
class World;

// A part's bonus over stock at a grade: Flawed x0.5, Standard x1, Fine
// x1.25, Exceptional x1.5, Legendary x1.75 (proposal). Only improvements
// scale; a variant's trade-off (a Heavy Cannon's slower fire) stays.
double ship_part_grade_scale(ItemGrade grade);
// A part's modifiers at a Mk (docs/SHIPS.md, Part 2; the Mk ladder of
// docs/DESIGN.md, as for any gear), its slot's own stats only: power times
// mark_scale (a weapon's damage, ordnance's, a turret's, armor's hull, a
// shield's capacity and recharge); handling's gain over stock times
// mark_scale (an engine's speed and turning, a booster's boost and energy);
// sidegrade stats as they are (fire rate, heat, reload, rounds).
ShipMods ship_part_mark_mods(ShipMods mods, std::string_view slot, int mark);
// A part kept from before parts took marks: its tier's id (ship_engine_mk3)
// becomes the part's (ship_engine) at that tier's level's Mk (_mk1 to _mk4,
// made at Shipwright 1, 25, 50 and 75: Mk 0, II, V, VII). True if it moved.
// (The store moves its own tables in SQL; this is for text kept elsewhere.)
bool move_ship_part_tier(ItemInstance& item);
// An owned part's modifiers: its def's at its Mk, then its grade scaling
// what that improves over stock (and an Armor part built with Reinforced
// Hulls: its "hull" json field, more hull).
ShipMods ship_part_mods(const ItemDef& def, const ItemInstance& inst);
// The stock ship: a Battlefront class as it is, guns and ordnance fitted, no
// shield (bots' and the loaners').
ShipMods stock_ship_mods();

// A ship loadout resolved for a battle (the hub's, handed to it): its
// chassis's class, side and role, and its parts' modifiers.
struct ShipSpec {
    int slot = 0;
    std::string name;     // the loadout's
    std::string vehicle;  // the chassis's Battlefront class
    std::string faction;  // the side it flies for (normalize_faction)
    std::string role;     // ship_roles
    ShipMods mods;

    friend bool operator==(const ShipSpec&, const ShipSpec&) = default;
};
// A loadout's ship, if its chassis is owned and is a chassis; parts not
// owned, not parts or in the wrong slot are left out.
std::optional<ShipSpec> resolve_ship(const ShipLoadout& loadout, std::span<const ItemInstance> items,
                                     const ItemCatalog& catalog);
std::vector<ShipSpec> resolve_ships(std::span<const ShipLoadout> loadouts, std::span<const ItemInstance> items,
                                    const ItemCatalog& catalog);
// A ship loadout's name as shown (admin report 279): the player's, else its
// chassis's without " Chassis" ("Vulture Droid"), following the chassis
// fitted; "Empty Ship" with none (every such one). Two unnamed on one chassis, or one whose
// chassis name a player's name already took: the later slot gets the lowest
// free number from 2 ("Vulture Droid 2"). A saved name still the old default
// "Ship N" (its own slot's) counts as unnamed. Aligned with loadouts.
// (resolve_ships names its specs by it.)
std::vector<std::string> ship_loadout_names(std::span<const ShipLoadout> loadouts, std::span<const ItemInstance> items,
                                            const ItemCatalog& catalog);
// A chassis item's name without its " Chassis" ("X-wing Chassis": "X-wing").
std::string ship_chassis_label(std::string_view chassis_name);
// What a ship loadout keeps of a save: slot 0..4, a name (blank: unnamed),
// the chassis if it's an owned chassis, each part if it's an owned part of
// that slot. Throws nothing: what doesn't fit is left out.
ShipLoadout clean_ship_loadout(const ShipLoadout& loadout, std::span<const ItemInstance> items,
                               const ItemCatalog& catalog);
// Whether an item is in any of the ship loadouts (so it can't be sold or traded).
bool item_in_ship_loadouts(std::span<const ShipLoadout> loadouts, uint64_t item_id);

// Ship loadouts as kept (the character's "ship_loadouts" extra), one a line:
// "<slot>|<name>|<chassis id>|<slot>=<id>,...". Unreadable lines are skipped.
std::string encode_ship_loadouts(std::span<const ShipLoadout> loadouts);
std::vector<ShipLoadout> decode_ship_loadouts(std::string_view text);

// Modifiers as they're sent (each a uint16, 1/4096 steps up to 16). The
// server rounds a ship's to these before deriving its class, so every
// client derives exactly the same.
inline constexpr int ship_mods_packed = 16;
std::array<uint16_t, ship_mods_packed> pack_ship_mods(const ShipMods& mods);
ShipMods unpack_ship_mods(const std::array<uint16_t, ship_mods_packed>& packed);
inline ShipMods quantize_ship_mods(const ShipMods& mods) { return unpack_ship_mods(pack_ship_mods(mods)); }

// A chassis's class with its parts' modifiers (docs/SHIPS.md, Derived
// classes): hull, speeds, turning, boost and energy scaled; its shield set;
// its guns and second weapon kept (scaled) only if fitted. A gun's heat
// change divides its stock shots from cold, whatever its fire rate (as an
// item's HeatMult a converted gun's clip), never past max_heat_shots_gain
// times them.
VehicleClass derive_ship_class(const VehicleClass& base, const ShipMods& mods);

// What a Galaxies ship shows for its parts (docs/SHIPS.md Part 7, Looks),
// read off its modifiers as every client gets them: Galaxies swapped a
// ship's engine, booster and gun pieces by what was fitted. Tiers: 1 the
// first piece (Mk 0 to IV), 2 the second (Mk V and better, or a better
// grade lifting a lower Mk as far). Cannon: 0 none fitted, 1 a Laser
// Cannon, 2 a Heavy Cannon (slower fire), 3 a Rapid Cannon (faster fire).
struct ShipLooks {
    int engine = 1;
    int booster = 1;
    int cannon = 1;
    bool high_cannon = false;  // a cannon at Mk V and better
    bool ordnance = true;

    friend bool operator==(const ShipLooks&, const ShipLooks&) = default;
};
ShipLooks ship_looks(const ShipMods& mods);

// A space hangar's plan (docs/SHIPS.md, Part 4), the same on the server and
// every client: for each side, one loaner of each of its flyer classes (at
// the first of its Battlefront spawns, perhaps drawn closer to the others),
// and summon pads (the other spawns, and more where a ship fits).
struct ShipPad {
    Vec3 position;     // on the floor
    double yaw = 0;    // the way a ship faces on it
    double radius = 0; // m: its box's farthest corner from its middle, flat
    double half_width = 0, half_length = 0;  // m: its box (across, along its yaw)
    int team = -1;
    // A pad on the ground (Orbital Assault): whoever holds this post has it
    // (an index into the battlefield's posts); -1: a hangar's, `team`'s.
    int post = -1;

    friend bool operator==(const ShipPad&, const ShipPad&) = default;
};
struct HangarPlan {
    std::vector<ShipPad> pads;
    // Per vehicle spawn: whether it's a loaner (kept), and where it stands
    // (its own position, or drawn in). A flyer spawn that's neither a loaner
    // nor anything else became a pad and spawns nothing.
    std::vector<bool> keep;
    std::vector<Vec3> position;
};
inline constexpr int max_pads_per_side = 8;     // proposal
inline constexpr int min_pads_per_side = 4;     // fewer, and the loaners are drawn together to make room
inline constexpr double pad_margin = 2.0;       // m between ships' boxes on neighbouring pads
// A ship's footprint radius: its box's farthest corner from its middle, flat.
double ship_footprint(const VehicleClass& cls);
// A ship's box's half sizes (across, along), and whether it fits a pad.
double ship_half_width(const VehicleClass& cls);
double ship_half_length(const VehicleClass& cls);
bool ship_fits_pad(const VehicleClass& cls, const ShipPad& pad);
HangarPlan plan_hangars(const Battlefield& field, const World& world);
// The pad `team`'s soldier at `feet` stands on (inside its box, a few m up
// or down), if any: an index into plan.pads. A side gets one large pad (its
// every ship fits) and small ones (all but its transport). A ground pad is
// its post's holder's, by `posts` (the match's; none: no one's).
std::optional<size_t> pad_at(const HangarPlan& plan, Vec3 feet, int team, std::span<const PostState> posts = {});
// The pad a player of `team` at `feet` may summon their own ship on (bug
// report 86): any capital ship's hangar pad, whichever side's hangar it is
// (an enemy's boarded too), any starport's, or a ground pad (Orbital
// Assault's) their side holds. Bots keep to their side's (pad_at).
std::optional<size_t> summon_pad_at(const HangarPlan& plan, Vec3 feet, int team, std::span<const PostState> posts = {});
// Whether a ship is too big for every pad its side's hangar can have: a
// Galaxies ship longer or wider than Battlefront's largest (docs/SHIPS.md
// Part 7). Pads are sized for Battlefront's ships alone, so hangars keep
// their plans; these ships are put outside instead (hangar_mouth_spot).
bool oversized_ship(const VehicleClass& cls);
// Where a hangar ship too big for its pads is summoned (Part 7): from `pad`
// (the one stood on, a hangar's), along the way it faces (out of the
// hangar), to the first spot where the ship's box clears the hangar's walls
// with no floor under it, then its own length and a margin on. Facing out,
// at the pad's height plus its landed height, to fly off from there. None
// if no spot within summon_mouth_reach m (a pad on the ground, or no way out).
inline constexpr double summon_mouth_reach = 240.0;
std::optional<Vec3> hangar_mouth_spot(const World& world, const ShipPad& pad, const VehicleClass& ship);
// Whether a ship standing at `position` blocks a pad: its middle on the pad,
// or near enough that half of it is over the pad.
bool pad_blocked(const ShipPad& pad, const VehicleClass& ship, Vec3 position);
// Whether a ship at `position` stands landed on a pad: its middle over the
// pad's box, no further up than it stands landed and a few m more.
bool ship_on_pad(const ShipPad& pad, const VehicleClass& ship, Vec3 position);

// Bots' flat ships (docs/SHIPS.md, Part 4): a role by weight, from a roll
// in [0, 1): fighter 40%, interceptor 25%, bomber 25%, transport 10%.
std::string_view bot_ship_role(double roll);
// A side's stock class of a role on this battlefield: the class its
// Battlefront hangar had of that role, if it had one (an index into
// field.vehicles). The role is read off the class: a transport has gunner
// seats or 'transport'/'gunship'/'trooptrans' in its name; a bomber
// carries bombs (a grenade-type second weapon); an interceptor is the
// fastest of the rest; a fighter what's left.
std::optional<int> stock_ship_class(const Battlefield& field, int team, std::string_view role);
std::string_view flyer_role(const Battlefield& field, int vehicle_index);
// A city battle's side's (docs/CITY_BATTLES.md, Part 5: 0 the Rebellion,
// 1 the Empire, 2 the Republic, 3 the Separatists) stock ship of a role
// among the world's classes: one of world_ship_classes of its side (all_,
// imp_, rep_, cis_), its role read off it as stock_ship_class's; none of
// that role, any of the side's. An index into `classes`.
std::optional<int> world_stock_ship_class(std::span<const VehicleClass> classes, int side, std::string_view role);

// Summoning (proposals): after a summoned ship is destroyed, the wait
// before its owner's next; how long one may stand empty away from the pads
// in a battle (and, in the open world, a city battle bot's, or a player's
// left half over a starport's pad, keeping others off it).
inline constexpr double summon_cooldown = 10.0;
inline constexpr double summoned_expire = 40.0;
// A player's own ship in the open world, left empty away from the pads:
// how long it waits there for them (bug report 178: summoning needs a
// landing pad, so losing it after summoned_expire meant walking back to
// one). It still goes sooner when its owner logs out or leaves the planet,
// summons another, or puts it away (the Mount key, asked first).
inline constexpr double world_ship_parked_expire = 30 * 60.0;
// ServiceRequest::summon_ship's `amount` for a bot's flat ship of a role:
// this plus the role's index in ship_roles.
inline constexpr int64_t summon_stock_base = 100;

// Ships on the ground (docs/CITY_BATTLES.md, Part 3): every chassis's
// Battlefront class, flown in the open world. They follow a planet's own
// vehicles in its classes (ServerConfig::world_vehicles), in this order, on
// the server and every client alike.
inline constexpr std::array<std::string_view, 16> world_ship_classes{
    "all_fly_xwing_sc",        "all_fly_awing",           "all_fly_ywing_sc",
    "all_fly_gunship_sc",      "imp_fly_tiefighter_sc",   "imp_fly_tieinterceptor",
    "imp_fly_tiebomber_sc",    "imp_fly_trooptrans",      "rep_fly_arc170fighter_sc",
    "rep_fly_anakinstarfighter_sc", "rep_fly_vwing",      "rep_fly_gunship_sc",
    "cis_fly_droidfighter_sc", "cis_fly_tridroidfighter", "cis_fly_greviousfighter",
    "cis_fly_droidgunship"};
// Those classes, from the exported vehicles (`dir`/<class>/<class>.ini);
// one not exported is left out (and so is every one after it: the order
// must be the same everywhere, and a gap would shift the rest). (Galaxies'
// starships are game/vehicles' own classes, loaded with the rest of them.)
std::vector<VehicleClass> load_world_ships(const std::filesystem::path& dir);
// Galaxies' starships (docs/SHIPS.md Part 7): the class files
// game/vehicles/swg_ship_*.ini, each built on a Battlefront class (Base) with
// its own model and tier. In file-name order, the same everywhere. In the
// open world they're among game/vehicles' own classes (load_vehicle_classes);
// in a space battle they follow its chassis classes. Bots never fly them.
inline constexpr std::string_view galaxies_ship_prefix = "swg_ship_";
bool galaxies_ship_class(std::string_view name);
// The Clone Wars veterans (docs/SHIPS.md Part 7): game/vehicles/veteran_*.ini,
// a Clone Wars chassis's class (Base), its own model, at x1.1 (TierFactor).
// Loaded where Galaxies' are, after them.
inline constexpr std::string_view veteran_ship_prefix = "veteran_";
bool veteran_ship_class(std::string_view name);
// Those classes and the veterans, from `game_vehicles_dir` (game/vehicles).
// Throws if one can't be read.
std::vector<VehicleClass> load_galaxies_ships(const std::filesystem::path& game_vehicles_dir);
// game/vehicles, from the exported vehicles' folder (game/imported_assets/vehicles).
std::filesystem::path galaxies_ships_dir(const std::filesystem::path& exported_vehicles_dir);
// Whether a class is a starship: one of world_ship_classes (every chassis's,
// and every flyer of Battlefront II's space maps) or a Galaxies starship. Its ground maps' own
// flyers (the snowspeeder, the LAAT) aren't.
bool starship_class(std::string_view name);
// A starship's least speed (bug report 46): half its Battlefront class's
// MinSpeed, at most starship_min_speed_cap m/s, Battlefront II's slowest
// flyer's own (the snowspeeder's): its fighters, interceptors and bombers
// come down from 35 to 15 m/s, its transports from 20 to 10.
// load_vehicle_class sets it, in space, Orbital Assault and the open world
// alike; nothing that improves a ship raises it (derive_ship_class).
inline constexpr double starship_min_speed_cap = 15.0;
double starship_min_speed(double battlefront_min_speed);
// The ground vehicles a city battle's posts give (docs/CITY_BATTLES.md,
// Part 4: Battlefront II's light and medium ones), after the ships in the
// world's classes, in this order everywhere.
inline constexpr std::array<std::string_view, 10> world_ground_classes{
    "imp_hover_speederbike", "all_hover_combatspeeder", "imp_walk_atst",  "imp_hover_fightertank",
    "rep_hover_barcspeeder", "rep_walk_oneman_atst",    "rep_hover_fightertank", "cis_hover_stap",
    "cis_hover_aat",         "cis_tread_hailfire"};
// Those classes, as load_world_ships loads the ships.
std::vector<VehicleClass> load_world_ground_vehicles(const std::filesystem::path& dir);
// The guns aboard a big town's capital ships (docs/CITY_BATTLES.md, Part 6,
// C9 step 2): every turret class the four ships carry, after the ground
// vehicles in the world's classes, in this order everywhere.
inline constexpr std::array<std::string_view, 17> world_turret_classes{
    "tur_bldg_chaingun_roof",      "all_bldg_moncal_roundturret", "spa1_prop_all_shipturret",
    "tur_bldg_spa_all_beam",       "tur_bldg_spa_all_recoilless", "imp_bldg_boxturret",
    "imp_bldg_frigateturret",      "spa1_prop_imp_shipturret",    "tur_bldg_spa_imp_chaingun",
    "tur_bldg_spa_imp_recoilless", "rep_bldg_moncal_roundturret", "tur_bldg_spa_rep_beam",
    "tur_bldg_spa_rep_chaingun",   "cis_bldg_boxturret",          "cis_prop_shipturret",
    "tur_bldg_spa_cis_chaingun",   "tur_bldg_spa_cis_recoilless"};
// Those classes, as load_world_ships loads the ships.
std::vector<VehicleClass> load_world_turrets(const std::filesystem::path& dir);
// Where they are, beside the world's own vehicles' folder (game/vehicles):
// game/imported_assets/vehicles.
std::filesystem::path world_ships_dir(const std::filesystem::path& world_vehicles_dir);
// Whether a class carries troops (a transport's pad is the large one).
bool transport_class(const VehicleClass& cls);
// A starport's landing pads (docs/CITY_BATTLES.md, Part 3): `count` of them
// on flat, open ground within `reach` m of `starport` (its terminals'
// middle), the first large enough for every one of `ships`, the rest for
// all but the transports; each faces away from the starport. Fewer if the
// ground has no room. Team -1: anyone's. Only where a soldier walks to
// from the starport (pad_walked_to): a spot in a yard walled all round
// (Theed's, by its spaceport) is passed over for the next.
std::vector<ShipPad> plan_starport_pads(const World& world, Vec3 starport, std::span<const VehicleClass> ships,
                                        int count = 4, double reach = 260);
// Whether a soldier with feet at `from` walks onto `pad` (its height its
// floor's) over `grid`: its middle walkable, and walked to
// (NavGrid::walks_to, each search in at most `most` surfaces). A pilot
// summons a ship there.
bool pad_walked_to(const NavGrid& grid, Vec3 from, const ShipPad& pad, size_t most = 0);
// A starport pad's half sizes: a large one's fits every one of `ships` (but
// Galaxies' ships: oversized_ship), a
// small one's all but the transports (pad_margin round them).
void starport_pad_size(std::span<const VehicleClass> ships, bool large, double& half_width, double& half_length);
// A player city's landing pad (docs/CITY_BATTLES.md Part 7): a structure
// type whose Function is landing_pad is a summon pad once it stands, as a
// starport's (anyone's, team -1), its box its ground (Bounds), facing as
// it was put up (a ship's nose to its -Z).
bool is_landing_pad(const StructureType& type);
ShipPad structure_pad(const StructureType& type, Vec3 position, double yaw);
// What keeps a pad off the ground where it stands (its box and `margin` m
// round it; its height ignored), plan_starport_pads' test: 0, nothing (and
// `height`, if given, is its middle's ground); '~' water; 'f' a building's
// floor; '^' not within `level` m everywhere, or its middle steeper than
// `slope` degrees; 'r' under a roof; 'w' walls; 's' a structure near.
// With `floors`, a building's floor will do (a town's plaza, up to
// pad_floor_rise over the terrain), as a hand-placed pad may stand on one.
inline constexpr double pad_floor_rise = 12.0;
// Hand-placed pads, suggested (swbfo_hub_audit --pads): as
// plan_starport_pads, but on a town's floors too (its plazas: no more than
// pad_plaza_rise over the terrain, so no rooftop), packed by their boxes,
// and from 30 m out, 3 m apart. For a hub file's LandingPad lines, looked
// at first.
inline constexpr double pad_plaza_rise = 3.0;
std::vector<ShipPad> suggest_starport_pads(const World& world, Vec3 starport, std::span<const VehicleClass> ships,
                                           int count = 4, double reach = 260);
char pad_ground_fault(const World& world, const ShipPad& pad, double margin, double level, double slope,
                      double* height = nullptr, bool floors = false);

} // namespace swbfo::core
