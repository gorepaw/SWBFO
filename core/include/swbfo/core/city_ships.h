#pragma once

#include <array>
#include <functional>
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

// The space battlefield a side's ship comes from (its file's name, without
// .ini): the Rebellion's Mon Calamari cruiser and the Empire's Star
// Destroyer from Space Yavin, the Republic's Acclamator and the
// Separatists' Providence from Space Kashyyyk. Empty for no side.
std::string_view city_ship_battlefield(int side);

// A city ship lifted (Orbital Assault's lift_capital_ship), the same on the
// server and every client.
struct CityShip {
    int side = -1;
    CityShipPlacement placement;
    CapitalShip ship;  // where it came from and where it hangs (its team: 0, a stand-in's)
    // Its collision in game space, solid while the battle runs (its wrecks'
    // left out: nothing aboard is destroyed in C8).
    std::vector<MapCollision::Triangle> collision;
    CommandPost hangar;                 // its side's spawn point aboard: position, spawn_points
    std::vector<DeathRegion> landing;   // its hangar's landing regions
    std::vector<ShipPad> pads;          // summon pads in its hangar, `side`'s (team)
};

// Lifts `side`'s ship out of `space` (city_ship_battlefield's, loaded) to
// `at`. Its pads are the space map's hangar's (plan_hangars there), moved
// with it. The space map's collision, world and hangar plan are read once a
// process. Throws std::runtime_error as lift_capital_ship does.
CityShip lift_city_ship(const Battlefield& space, const CityShipPlacement& at);

// Where a big town's ships hang (Part 6): each over its side's staging
// direction from the middle, its hangar facing the town (the hull's middle
// beyond the hangar, seen from the town), its hull city_ship_clear clear of
// the area, of the others' and of the terrain's edge; its keel
// city_ship_keel over the ground under its hangar (city_ship_ground_clear
// over the highest under it). `space(side)`: the side's space battlefield,
// or null (no ship). A side whose ship finds no room has none.
using CityShipSpace = std::function<const Battlefield*(int side)>;
std::vector<CityShipPlacement> plan_city_ships(const World& world, Vec3 center, double area_radius,
                                               const std::array<Vec3, city_battle_sides>& staging,
                                               const CityShipSpace& space);

// The ships of a battle, lifted (lift_city_ship) with their battlefields
// from `space`; a ship whose battlefield isn't there, or won't lift, is
// left out (and `error` says why).
std::vector<CityShip> lift_city_ships(std::span<const CityShipPlacement> ships, const CityShipSpace& space,
                                      std::string* error = nullptr);

// Every ship's collision, for World::set_battle_collision.
std::vector<MapCollision::Triangle> city_ships_collision(std::span<const CityShip> ships);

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

}  // namespace swbfo::core
