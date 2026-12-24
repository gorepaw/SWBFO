#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "swbfo/core/city_battle.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/ships.h"

namespace swbfo::core {

class World;

// Capital ships over the big cities (docs/CITY_BATTLES.md, Part 6,
// proposals): a town this big (its radius, m) and more has them; each hull
// keeps this far clear of the battle's area; its keel hangs this high over
// the ground under its hangar, and at least the second over the highest
// ground under it.
inline constexpr double city_ship_town = 400;
inline constexpr double city_ship_clear = 100;
inline constexpr double city_ship_keel = 400;
inline constexpr double city_ship_ground_clear = 150;
// ...and its keel this far over the highest building, prop or tree under
// its hull or within the second of its outline (Tyrena's towers stood
// through a Venator's hull).
inline constexpr double city_ship_structure_clear = 60;
inline constexpr double city_ship_structure_reach = 40;

// The space battlefield a side's ship comes from (its file's name, without
// .ini): the Rebellion's Mon Calamari cruiser and the Empire's Star
// Destroyer from Space Yavin, the Republic's Acclamator and the
// Separatists' Providence from Space Kashyyyk. Empty for no side.
std::string_view city_ship_battlefield(int side);

// A city ship lifted (Orbital Assault's lift_capital_ship), the same on the
// server and every client.
// One of a capital ship's guns (C9, step 2): its spawn's name (what a
// mainframe or a destroy link names), its Battlefront class (one of
// ships.h's world_turret_classes), where it stands in game space and its
// turn. Destroyed, it's down for the rest of the battle (bug report 31).
// Only those within city_turret_on_hull of the ship's collision are its
// (bug report 36: what its box takes in off the hull floated).
inline constexpr double city_turret_on_hull = 10;
struct CityTurret {
    std::string name;
    std::string cls;
    Vec3 position;
    double yaw = 0;
};

struct CityShip {
    int side = -1;
    CityShipPlacement placement;
    // Where it came from and where it hangs (its team: 0, a stand-in's); its
    // `destructibles` map the space map's to the battle's (as `first` has them).
    CapitalShip ship;
    // Its collision in game space, solid while the battle runs: a part's
    // triangles while it stands, its wreck's once it's destroyed (C9; parts
    // numbered as the battle's, `first` on).
    std::vector<MapCollision::Triangle> collision;
    CommandPost hangar;                 // its side's spawn point aboard: position, spawn_points
    std::vector<DeathRegion> landing;   // its hangar's landing regions
    std::vector<ShipPad> pads;          // summon pads in its hangar, `side`'s (team)
    // Its hangar's loaners (bug report 208): the space map's hangar plan's
    // (plan_hangars: its side's first Battlefront spawn of each flyer class,
    // on the deck clear of the pads), moved with it; `hangar` its side, `cls`
    // the space map's class, `respawn` the spawn's SpawnTime. The server
    // stands one at each while the battle's live and the hangar's its side's.
    std::vector<CityVehicleSpawn> loaners;
    // What can be destroyed aboard (C9): its parts, the battle's
    // destructibles `first` to `first + parts.size()` (lift_city_ships
    // numbers them across a battle's ships, one after another); its systems
    // (owner_team: `side`; tickets: CityFleet's), shields and the links
    // between them, by the battle's numbers.
    size_t first = 0;
    std::vector<Destructible> parts;
    std::vector<SpaceSystem> systems;
    std::vector<ShieldLink> shields;
    std::vector<DestroyLink> destroy_links;
    std::vector<TurretMainframe> turret_mainframes, destroy_turrets;
    // Its automated guns (step 2): the space map's turrets aboard it.
    std::vector<CityTurret> turrets;
    // Its health and ammo droids (bug report 87), in game space: the space
    // map's aboard it, resupplying whoever stands by them as in a match.
    std::vector<PowerupStation> powerups;
    // Its doors (bug report 96), in game space: the space map's aboard it,
    // opening for whoever walks up to them as in a match. `ship.doors` maps
    // the space map's to the battle's numbers: lift_city_ships numbers them
    // across a battle's ships, one after another, `first_door` on.
    std::vector<Door> doors;
    size_t first_door = 0;
    // Blown up and gone (bug report 88): its side was knocked out of the
    // battle (city_ship_sunk). Nothing of it is left for the rest of the
    // battle: no collision, guns, systems, hangar or droids.
    bool gone = false;
};

// Whether `side`'s capital ship is gone from a city battle (bug report 88):
// once the side is out of reinforcements (knocked out), its ship explodes
// and goes, the same on the server and every client (which read it off the
// battle's state).
bool city_ship_sunk(const CityBattleState& state, int side);

// Lifts `side`'s ship out of `space` (city_ship_battlefield's, loaded) to
// `at`, its parts numbered from `first`. Its pads are the space map's
// hangar's (plan_hangars there), moved with it. The space map's collision,
// world and hangar plan are read once a process. Throws std::runtime_error
// as lift_capital_ship does.
CityShip lift_city_ship(const Battlefield& space, const CityShipPlacement& at, size_t first = 0);

// The side of its hull `side`'s ship's hangar opens on in `space`
// (city_ship_battlefield's), flat: a unit vector along one of the space
// map's axes, as each ship lies square there (bug report 79). Measured from
// its collision: rays from its hangar's middle out to its box; of the runs
// that meet nothing, the one its pads face (else the widest), turned to the
// box's nearest side. None if the ship won't lift or its hangar has no way
// out level with it.
std::optional<Vec3> city_ship_mouth(const Battlefield& space, int side);

// The way out of a city ship's hangar, flat (bug report 79): the way from
// its hangar to `center` turned to the nearest of its hull's sides (its
// hangar's side faces the town square on, its hangar off its middle).
Vec3 city_hangar_out(const CapitalShip& ship, Vec3 center);

// Where a big town's ships hang (Part 6): a square round the town (bug
// report 79; it was a ring, bug report 33), one ship on each side, its
// hull's middle on the side's middle, turned so its hangar's side of the
// hull (city_ship_mouth) faces the town square on. The square is turned to
// the staging points' bearings (their four-fold mean: the same whichever
// side has which), each ship on the side nearest its own side's staging
// point (no two on one); its sides as near the middle as keeps every hull
// city_ship_clear clear of the area and of the others; one keel for all,
// city_ship_keel over the town's middle, city_ship_ground_clear over the
// highest ground under any and city_ship_structure_clear over the highest
// building, prop or tree under any or within city_ship_structure_reach of
// its outline (World::static_top). `space(side)`: the side's space battlefield, or
// null (no ship). A side whose ship is off the terrain's edge has none.
using CityShipSpace = std::function<const Battlefield*(int side)>;
std::vector<CityShipPlacement> plan_city_ships(const World& world, Vec3 center, double area_radius,
                                               const std::array<Vec3, city_battle_sides>& staging,
                                               const CityShipSpace& space);

// The ships of a battle, lifted (lift_city_ship) with their battlefields
// from `space`, their parts numbered one ship after another; a ship whose
// battlefield isn't there, won't lift, or would take the parts past
// World::max_destructibles, is left out (and `error` says why).
std::vector<CityShip> lift_city_ships(std::span<const CityShipPlacement> ships, const CityShipSpace& space,
                                      std::string* error = nullptr);

// Every ship's collision, for World::set_battle_collision; a ship gone (bug
// report 88) left out.
std::vector<MapCollision::Triangle> city_ships_collision(std::span<const CityShip> ships);

// A battle's ships' doors (bug report 96), as Conquest::move_doors moves a
// match's: each opens while someone's in its trigger (Door::triggered_by:
// `people`, where each stands) and shuts when no one is, taking its
// open_time either way. `open`: one each, by the battle's numbers, 0 (shut)
// .. 1, sized to them. The server moves them for the living fighters there,
// and each client for those it sees, to draw them.
void move_city_doors(std::span<const CityShip> ships, std::vector<float>& open, double dt,
                     std::span<const Vec3> people);
// Where along a..b (0..1) it first meets a door shut more than halfway on a
// ship still there, as Conquest::door_hit: shots and blasts stop on one.
std::optional<double> city_door_hit(std::span<const CityShip> ships, std::span<const float> open, Vec3 a, Vec3 b);

// The ship whose hangar is `side`'s, if any (an index into `ships`).
std::optional<size_t> city_ship_of(std::span<const CityShip> ships, int side);

// A city battle planned (the hub's, on a thread of its own): its posts, and
// a big town's ships placed and lifted.
struct CityBattlePlan {
    CityPostPlan posts;
    std::vector<CityShip> ships;
    std::string ship_error;  // why a ship was left out, if one was
};

// A request_spawn post for a side's hangar (docs/CITY_BATTLES.md, Part 6):
// past every post, short of the staging point's (255).
inline constexpr uint8_t city_hangar_spawn = 254;
// ... and a bot's for where it fell (as with none: the nearest place its side
// may come back at), asked for to carry its loadout (bug report 65).
inline constexpr uint8_t city_fell_spawn = 253;

// Systems and turrets (C9, proposals: Orbital Assault's 30% and 10%; its field
// also carries the ships, their team their side, and their hangars' landing
// regions, for bot boarders): a
// side's ship's scored systems cost it this many reinforcements each (bug
// report 222: 10, where they shared 30% of its reinforcements by Battlefront's
// points, about 6 each of a ship's seven), and losing the ship this share more.
inline constexpr double city_system_tickets = 10;
inline constexpr double city_ship_loss_share = 0.1;

// A battle's ships' parts as it runs (docs/CITY_BATTLES.md, Part 6, C9), the
// same rules as Orbital Assault's (destructibles::): shields take hits
// first, a destroyed system costs its side its tickets, and the last of a
// side's scored systems loses its ship (city_ship_loss_share more of its
// reinforcements, and its hangar: no spawning or summoning there). The
// server runs it; clients set it from the snapshot's (wire, set_wire).
class CityFleet {
public:
    CityFleet() = default;
    // `ships` lifted (lift_city_ships); `tickets`: a side's reinforcements.
    CityFleet(std::span<const CityShip> ships, double tickets);

    // The ships' parts, systems (owner_team: their side), shields and links,
    // as a battlefield's.
    const Battlefield& field() const { return field_; }
    std::span<const float> health() const { return health_; }
    std::span<const double> shields() const { return shields_; }
    bool alive(size_t index) const { return destructibles::alive(health_, index); }
    bool shielded(size_t index) const { return destructibles::shielded(field_, health_, shields_, index); }
    destructibles::ShieldHit hit_shield(size_t index, double amount) {
        return destructibles::hit_shield(field_, health_, shields_, index, amount);
    }
    // Damages part `index`. True on the hit that destroys it.
    bool damage(size_t index, double amount) { return destructibles::damage(field_, health_, shields_, index, amount); }
    void mend(double dt) { destructibles::mend(field_, health_, shields_, dt); }
    bool turret_disabled(std::string_view turret) const { return destructibles::turret_disabled(field_, health_, turret); }
    // The side whose ship part `index` is on, or -1.
    int side_of(size_t index) const { return index < sides_.size() ? sides_[index] : -1; }
    // Part `index` was destroyed: what its systems cost their side, and
    // whether that lost the ship (its last scored system).
    struct Loss {
        int side = -1;
        double tickets = 0;  // its systems' and, with the ship, the loss's
        bool ship = false;
    };
    std::optional<Loss> destroyed(size_t index);
    // Whether `side`'s ship is lost: it had scored systems and none stands.
    bool lost(int side) const;
    // `side`'s ship gone (bug report 88): every part of it destroyed, its
    // shields emptied, at once and costing nothing (its side's out already).
    void sink(int side);

    // For the snapshot: each part's health and each shield's pool, as
    // shares of their full (1..255 standing, 0 destroyed or empty).
    void wire(std::vector<uint8_t>& health, std::vector<uint8_t>& shields) const;
    // A client's: set from the snapshot's. Returns whether anything changed.
    bool set_wire(std::span<const uint8_t> health, std::span<const uint8_t> shields);

private:
    Battlefield field_;
    std::vector<float> health_;
    std::vector<double> shields_;
    std::vector<int8_t> sides_;  // per part
    double ship_loss_tickets_ = 0;
};

// A city battle's capital ship's lost: no spawning or summoning in its
// hangar. The ship of `side` whose hangar is still its side's, if any.
std::optional<size_t> city_hangar_of(std::span<const CityShip> ships, const CityFleet* fleet, int side);

}  // namespace swbfo::core
