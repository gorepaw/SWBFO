#include "swbfo/core/bot.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <format>
#include <limits>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <thread>
#include <utility>

#include "swbfo/core/body.h"
#include "swbfo/core/bot_seat.h"
#include "swbfo/core/melee_combo.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

// Whether a vehicle's second weapon (slot 1: torpedoes, missiles) is there
// with a shot to fire: rounds in its clip, or none kept (heat).
bool second_loaded(const MoveState& me, const Loadout& loadout) {
    const WeaponDef* second = weapon_in_slot(loadout, 1);
    return second != nullptr && (second->rounds_per_clip <= 0 || me.combat.weapons[1].rounds > 0);
}

// Whether the gun in `slot` fires tighter stood still (a signature's).
bool steadier_planted(const Loadout& loadout, int slot) {
    return std::any_of(loadout.triggered.begin(), loadout.triggered.end(), [&](const TriggeredPerk& p) {
        return p.trigger == PerkTrigger::planted && (p.slots & (1u << slot)) != 0;
    });
}

// A foe's melee combo: its weapon look's, else its team loadout's weapon's.
std::string_view foe_combo(const GameClient& client, const GameClient::Remote& foe) {
    if (!foe.combo.empty() || !foe.anim_set.empty()) {
        return foe.combo;
    }
    const auto& field = client.config().battlefield;
    if (field && (foe.team == 0 || foe.team == 1)) {
        const auto& loadouts = field->team(foe.team).loadouts;
        if (!loadouts.empty()) {
            const Loadout& lo = loadouts[std::min<size_t>(foe.loadout, loadouts.size() - 1)];
            if (const WeaponDef* w = weapon_in_slot(lo, foe.state.combat.weapon)) {
                return w->combo;
            }
        }
    }
    return {};
}

// m within which a bot with a blade leaves its way to charge someone.
constexpr double melee_charge_range = 25.0;
// A melee kit's bot (blade_main) rushes anyone on foot it sees within this,
// pistol out, to bring its blade to them: holding off with the pistol, it
// fought as a rifleman would, and never got near enough to swing.
constexpr double blade_rush_range = 45.0;

double random_unit(uint64_t& rng) {
    uint64_t z = (rng += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) / double(1ull << 53);
}

// Whether it's blinded (a flashbang's, an NPC's Blind: bug report 260): an
// effect of its own, as the server sends them (SpecialistSync), with
// effect_flag::blinded. A player sees white; a bot can't see to shoot.
bool blinded(const GameClient& client) {
    const auto& effects = client.specialist().effects;
    return std::any_of(effects.begin(), effects.end(), [](const net::EffectStatus& e) {
        return (e.flags & effect_flag::blinded) != 0 && e.remaining > 0;
    });
}

double horizontal_distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// The yaw that faces along a direction (see aim_direction).
double yaw_toward(Vec3 d) {
    return std::atan2(-d.x, -d.z);
}

// An angle in -pi..pi.
double wrap_angle(double a) {
    a = std::fmod(a + std::numbers::pi, 2 * std::numbers::pi);
    if (a < 0) a += 2 * std::numbers::pi;
    return a - std::numbers::pi;
}

// Orbital Assault (docs/ORBITAL_ASSAULT.md): the share of a side's bots that
// fly (proposal), and what a pilot flies for, each life: boarding the enemy's
// capital ship (its shield generator and consoles are inside), its systems
// from outside once its shields are down, or the battle below.
constexpr double orbital_air_share = 0.25;
constexpr double orbital_boarders = 0.4, orbital_strikers = 0.3;  // of pilots; the rest fight below
// Space Assault: how near its own capital ship's hangar a ship is sheltered
// (a dogfighter goes for others first, a boarder holds its fire), m.
constexpr double space_hangar_shelter = 500;
// Space Assault: how near its own ship a pilot guards it, and an enemy flyer
// counts as at its door (m; ASSUMPTION).
constexpr double space_home_guard = 1000;
// ... boarding only while fewer than this share of its side are on foot aboard
// the enemy's ship (proposal). Boarders lived long there and none came back, so
// a side drained into the enemy's ship: in O5's second campaign the losing side
// had 6 to 11 of 32 aboard it and 15 or 16 left for the posts.
constexpr double orbital_boarders_aboard = 0.125;
// Seconds a boarder stays aboard the enemy's ship before it goes back to spawn
// on the ground (at a ticket's cost, as a death), and with nothing left there to
// fire on (proposal).
constexpr double boarder_patience = 120, boarder_idle_patience = 10;
// A city battle's bot pilot (C9, step 3): a capital ship's system is its mark
// with no one within this (m, as its prey's score), and it pulls up this far
// short of it (its hull round it).
constexpr double city_mark_reach = 600, city_mark_pull_up = 80;
// Surfaces a city battle bot's route search looks at, at most: its grid
// reaches out over the capital ships, kilometres across, and a boarder's
// search for a way the grid had none to looked at all 300,000, holding every
// bot up for up to 8 s.
constexpr size_t city_route_budget = 20000;

// Whether a shot from `eye` at `at` meets part `part` first, or nothing, or
// whatever's at it (in its bounds, a little round: a system's middle is often
// in the hull, its bounds round what shows).
bool clear_to_part(const World& world, Vec3 eye, Vec3 at, const Destructible& d, int part) {
    const auto hit = world.raycast_hit(eye, at);
    if (!hit || hit->destructible == part) return true;
    const Vec3 p = eye + (at - eye) * hit->t;
    const Vec3 off = p - d.center;
    constexpr double slack = 3;
    return std::abs(off.x) <= d.half_size.x + slack && std::abs(off.y) <= d.half_size.y + slack &&
           std::abs(off.z) <= d.half_size.z + slack;
}

// Orbital Assault: whether the battlefield has capital ships over the ground.
bool orbital(const Battlefield& field) {
    return field.has_fleet() && !field.is_space() && !field.capital_ships.empty();
}

// Orbital Assault's capital ships, else a space battlefield's own (Space
// Assault's boarders).
const std::vector<CapitalShip>& fleet_ships(const Battlefield& field) {
    return field.capital_ships.empty() ? field.space_ships : field.capital_ships;
}

// Orbital Assault: team `team`'s capital ship, or none. (Space Assault's too.)
const CapitalShip* capital_ship(const Battlefield& field, int team) {
    for (const CapitalShip& ship : fleet_ships(field)) {
        if (ship.team == team) return &ship;
    }
    return nullptr;
}

// A flyer still under its own capital ship: within space_hangar_shelter of
// it (just launched, or home).
bool sheltered(const Battlefield& field, const GameClient::Remote& other) {
    const CapitalShip* home = capital_ship(field, other.team);
    return home != nullptr && (other.state.position - home->at).length() < space_hangar_shelter;
}

// Orbital Assault: whose capital ship `point` is aboard (its box), or -1.
int ship_at(const Battlefield& field, Vec3 point) {
    for (const CapitalShip& ship : fleet_ships(field)) {
        if (ship.contains(point)) return ship.team;
    }
    return -1;
}

// Orbital Assault: whether `team` has as many on foot aboard the enemy's
// capital ship as may board (orbital_boarders_aboard of its side; the asking
// bot counted in its side, not aboard).
bool boarders_full(const GameClient& client, const Battlefield& field, int team) {
    int side = 1, aboard = 0;
    for (const GameClient::Remote& other : client.remotes()) {
        if (other.team != team || other.actor_kind != 0) continue;
        ++side;
        aboard += other.alive() && other.state.vehicle < 0 && ship_at(field, other.state.position) == 1 - team;
    }
    return aboard >= orbital_boarders_aboard * side;
}

// Orbital Assault: the battle's middle, the ground posts' (the hangars aren't).
Vec3 battle_middle(const Battlefield& field) {
    Vec3 sum;
    int n = 0;
    for (const CommandPost& post : field.posts) {
        if (post.aboard) continue;
        sum = sum + post.position;
        ++n;
    }
    return n > 0 ? sum * (1.0 / n) : field.center();
}

// Orbital Assault: seconds a pilot waits in its own hangar for a ship before it
// goes back to spawn on the ground (proposal; a walk to a pad takes 10-20 s).
constexpr double hangar_patience = 45;

// A flyer up in a capital ship that's got no further than this from where it
// was for this long is hung there (bug reports 219 and 264: under a hangar's
// roof, against its walls): it comes down to the deck, lands and gets out.
// A flyer never hangs still in one on purpose.
constexpr double ship_hang_reach = 8;      // m
constexpr double ship_hang_patience = 10;  // s

// A city battle's (docs/CITY_BATTLES.md, Part 5): how near a free vehicle of
// its side a bot in a fight goes for it, m (ASSUMPTION).
constexpr double city_vehicle_reach_fighting = 15;
// A driver that climbed out at a post to take it on foot (a vehicle's riders
// capture and contest nothing, bug report 195) looks for no vehicle for this
// long (s): the capture takes 10 s a soldier, a neutralize 12.
constexpr double post_dismount_wait = 30;

// Orbital Assault: a post on the ground `team` holds and may spawn at, the
// one nearest a post it doesn't hold (choose_spawn's), or -1.
int ground_post(const Battlefield& field, const MatchState& match, int team) {
    int best = -1;
    double best_distance = std::numeric_limits<double>::max();
    for (size_t i = 0; i < match.posts.size() && i < field.posts.size(); ++i) {
        if (match.posts[i].owner != team || field.posts[i].aboard) continue;
        double distance = std::numeric_limits<double>::max() / 2;
        for (size_t j = 0; j < match.posts.size() && j < field.posts.size(); ++j) {
            if (match.posts[j].owner != team && !field.posts[j].aboard) {
                distance = std::min(distance, horizontal_distance(field.posts[i].position, field.posts[j].position));
            }
        }
        if (distance < best_distance) {
            best_distance = distance;
            best = int(i);
        }
    }
    return best;
}

// Orbital Assault: the way out of a capital ship's hangar, flat: toward the
// battle (each ship is turned so its hangar opens that way; modes_test flies
// that way out of each).
Vec3 hangar_out(const CapitalShip& ship, Vec3 middle) {
    Vec3 out = middle - ship.at;
    out.y = 0;
    const double length = std::hypot(out.x, out.z);
    return length > 1e-6 ? out * (1.0 / length) : Vec3{0, 0, 1};
}

// Where a flyer may go: in the pilots' bounds, and 20 m and more inside the
// terrain's edge (at the edge World::clamp stops it dead, and the stop hurts;
// Yavin 4's soldiers' boundary runs past it).
bool flyable(const Battlefield& field, const World& world, Vec3 p) {
    const Vec3 in = world.clamp(p + Vec3{20, 0, 20}), in2 = world.clamp(p - Vec3{20, 0, 20});
    return field.contains_flying(p) && std::abs(in.x - p.x - 20) < 1e-6 && std::abs(in.z - p.z - 20) < 1e-6 &&
           std::abs(in2.x - p.x + 20) < 1e-6 && std::abs(in2.z - p.z + 20) < 1e-6;
}

// A flyer's throttle held back (forward: -1 slowing, 0 holding its speed, 1
// back up to it): a starship flies no slower than about Battlefront's own
// least speed (35 of 95 m/s), as before players' floor came down (bug
// report 46, starship_min_speed): the bots' dives and runs in were tuned at
// that pace.
double throttle_back(const MoveState& me, const VehicleClass& cls) {
    if (!starship_class(cls.name)) return -1.0;  // (a ground map's flyer: down to its own)
    const double floor = std::max(cls.min_speed, 0.37 * cls.max_speed);
    const double speed = me.velocity.length();
    return speed > floor + 0.5 ? -1.0 : speed < floor - 0.5 ? 1.0 : 0.0;
}

// A flyer's hull ahead, near enough to turn from (`close`, of the way
// looked: the hit's t): looked 85 m on, and farther at speed, the turn
// started in time for it (at 85 m and 64 m only, fighters at 80 to 100 m/s
// flew into the Star Destroyer's nose on Space Hoth head on, scores a
// battle).
std::optional<World::RayHit> hull_ahead(const World& world, Vec3 eye, Vec3 fwd, double speed, double close = 0.75) {
    const double reach = std::max(85.0, speed * 2.2);
    const auto hit = world.raycast_hit(eye, eye + fwd * reach, blocks_vehicles);
    if (hit && hit->t * reach < std::max(85.0 * close, speed * 2.2 * close)) return hit;
    return std::nullopt;
}

} // namespace

// Out of a capital ship's hangar (bot.h).
Vec3 hangar_launch(const World& world, const CapitalShip& ship, Vec3 from, Vec3 out, const VehicleClass& cls) {
    const double height = std::max(1.0, cls.height());
    const Vec3 middle = from + Vec3{0, height * 0.5 + 0.5, 0};
    // With twice its width to spare each side if there's such a way (bug
    // reports 100 and 111: with a metre, Mygeeto's fighters scraped the
    // hangar's sides going out), else a metre.
    for (const double spare : {cls.radius() + 2.0, 1.0}) {
    const double radius = cls.radius() + spare;
    Vec3 best = out;
    double best_score = -1e9;
    for (const double pitch : {0.0, 0.12, -0.12, 0.25, -0.25}) {
        for (int k = 0; k < 32; ++k) {
            const double yaw = k * 2 * std::numbers::pi / 32;
            const Vec3 d{-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
            // To the ship's box' edge, and 20 m on: all the way out (looked
            // only 600 m along, Space Hoth's Star Destroyer, hollow and some
            // 2000 m long, had a clear way down its inside to its nose, and
            // its fighters launched into it and its boarders' run in ended
            // there: scores of deaths a battle on its nose).
            double reach = 0;
            while (reach < 5000 && ship.contains(middle + d * reach)) reach += 10;
            reach += 20;
            const Vec3 side{-d.z, 0, d.x};
            const double side_length = std::hypot(side.x, side.z);
            const Vec3 across = side_length > 1e-6 ? side * (radius / side_length) : Vec3{radius, 0, 0};
            bool clear = true;
            for (const Vec3 offset : {Vec3{}, across, across * -1.0, Vec3{0, height * 0.5 + 0.5, 0},
                                      Vec3{0, -height * 0.5, 0}}) {
                const Vec3 a = middle + offset;
                if (world.raycast_hit(a, a + d * reach, blocks_vehicles)) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;
            const double score = d.x * out.x + d.z * out.z - std::abs(pitch) * 0.5;
            if (score > best_score) {
                best_score = score;
                best = d;
            }
        }
    }
    if (best_score > -1e9) return best;
    }
    return out;
}

namespace {

// Whether a destructible is behind a standing shield (its controller alive
// and the pool up: a capital ship's 200000 or more don't come down to fire).
bool behind_shield(const Battlefield& field, const MatchState& match, int destructible) {
    for (size_t i = 0; i < field.shield_links.size(); ++i) {
        const ShieldLink& s = field.shield_links[i];
        if (s.controller >= 0 && size_t(s.controller) < match.destructibles.size() &&
            match.destructibles[size_t(s.controller)] > 0 && (i >= match.shields.size() || match.shields[i] > 0) &&
            std::find(s.targets.begin(), s.targets.end(), destructible) != s.targets.end()) {
            return true;
        }
    }
    return false;
}

// Whether a capital ship's system is inside it (no shield covers it: its
// shield generator, consoles and turret mainframe), reached only by boarding.
bool inside_system(const Battlefield& field, const SpaceSystem& sys) {
    // (A frigate is no shield's, and hangs out in the open.)
    return sys.kind != "frigates" && std::none_of(field.shield_links.begin(), field.shield_links.end(), [&](const ShieldLink& s) {
        return std::find(s.targets.begin(), s.targets.end(), sys.destructible) != s.targets.end();
    });
}

// Whether a system is a shield's controller (its generator).
bool shield_controller(const Battlefield& field, int destructible) {
    return std::any_of(field.shield_links.begin(), field.shield_links.end(),
                       [&](const ShieldLink& s) { return s.controller == destructible; });
}

// A city battle's (C9, boarders): `side`'s ship's systems inside it, standing,
// worth boarding for (its shield generator, or one that costs its side); the
// one a boarder at `at` goes for: its shield generator first, the turret
// mainframe last (it costs nothing), as Orbital Assault's; -1 none.
int city_boarding_target(const CityFleet& fleet, int side, Vec3 at) {
    const Battlefield& field = fleet.field();
    int best = -1;
    double best_score = 1e30;
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team != side || sys.destructible < 0 || !fleet.alive(size_t(sys.destructible)) ||
            !inside_system(field, sys)) {
            continue;
        }
        const Vec3 c = field.destructibles[size_t(sys.destructible)].center;
        if (ship_at(field, c) != side) continue;
        const bool controller = shield_controller(field, sys.destructible);
        const double score = (c - at).length() * (controller ? 0.25 : sys.tickets > 0 ? 1.0 : 3.0);
        if (score < best_score) {
            best_score = score;
            best = sys.destructible;
        }
    }
    return best;
}

bool city_inside_left(const CityFleet& fleet, int side) {
    const Battlefield& field = fleet.field();
    return std::any_of(field.space_systems.begin(), field.space_systems.end(), [&](const SpaceSystem& sys) {
        return sys.owner_team == side && sys.destructible >= 0 && fleet.alive(size_t(sys.destructible)) &&
               inside_system(field, sys) && (sys.tickets > 0 || shield_controller(field, sys.destructible));
    });
}

// ... whether `side` has as many on foot aboard `ship_side`'s ship as may
// board (Orbital Assault's share of its side; the asking bot counted in its
// side, not aboard).
bool city_boarders_full(const GameClient& client, const Battlefield& field, int side, int ship_side) {
    int count = 1, aboard = 0;
    for (const GameClient::Remote& other : client.remotes()) {
        if (other.pvp_side != side || other.actor_kind != 0) continue;
        ++count;
        aboard += other.alive() && other.state.vehicle < 0 && ship_at(field, other.state.position) == ship_side;
    }
    return aboard >= orbital_boarders_aboard * count;
}

// ... the ship a boarder goes for: the nearest of the other sides' (not lost)
// with something inside left and room aboard.
const CapitalShip* city_board_ship(const GameClient& client, Vec3 from) {
    const CityFleet* fleet = client.city_fleet();
    if (fleet == nullptr) return nullptr;
    const int side = client.self().pvp_side;
    const CapitalShip* best = nullptr;
    double best_d = 1e30;
    for (const CapitalShip& ship : fleet->field().capital_ships) {
        if (ship.team == side || fleet->lost(ship.team) || !city_inside_left(*fleet, ship.team) ||
            city_boarders_full(client, fleet->field(), side, ship.team)) {
            continue;
        }
        const double d = (ship.at - from).length();
        if (d < best_d) {
            best_d = d;
            best = &ship;
        }
    }
    return best;
}

} // namespace

std::optional<std::pair<int, Vec3>> city_ship_mark(const GameClient& client, Vec3 from, double range) {
    const CityFleet* fleet = client.city_fleet();
    if (fleet == nullptr) return std::nullopt;
    const int side = client.self().pvp_side;
    const Battlefield& field = fleet->field();
    std::optional<std::pair<int, Vec3>> best;
    double best_d = range;
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team == side || sys.destructible < 0 || size_t(sys.destructible) >= field.destructibles.size()) continue;
        const size_t part = size_t(sys.destructible);
        if (fleet->lost(sys.owner_team) || !fleet->alive(part) || fleet->shielded(part) || inside_system(field, sys)) continue;
        const Vec3 at = field.destructibles[part].nearest(from);
        const double d = (at - from).length();
        if (d < best_d) {
            best_d = d;
            best = std::pair{sys.destructible, at};
        }
    }
    return best;
}

// Boarding: where to fire on a destructible inside a capital ship from (bot.h).
std::optional<Vec3> firing_spot(const World& world, const NavGrid* nav, const Battlefield& field, int destructible,
                                Vec3 from, double eye) {
    const Vec3 c = field.destructibles[size_t(destructible)].center;
    const int ship = ship_at(field, c);
    std::vector<std::pair<double, Vec3>> seen;  // (how far from `from`, the feet)
    for (double r = 2; r <= 16; r += 1.5) {
        for (int k = 0; k < 16; ++k) {
            const double angle = k * std::numbers::pi / 8;
            const double x = c.x + r * std::cos(angle), z = c.z + r * std::sin(angle);
            for (const double up : {-6.0, -3.0, 0.0, 3.0, 6.0}) {
                const double floor = world.support_at(x, z, c.y + up, 0.5).height;
                if (floor < c.y + up - 3.5) continue;
                const Vec3 feet{x, floor, z};
                if (ship_at(field, feet) != ship || field.deadly(feet)) continue;
                const auto hit = world.raycast_hit(feet + Vec3{0, eye, 0}, c);
                if (!hit || hit->destructible != destructible) continue;
                seen.emplace_back((feet - from).length(), feet);
            }
        }
    }
    std::sort(seen.begin(), seen.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (!nav) return seen.empty() ? std::nullopt : std::optional<Vec3>(seen.front().second);
    // The nearest a walk from `from` gets to (a shield generator's nearest
    // can be down in its pit, under the walkway round it, with no way down).
    int tries = 0;
    for (const auto& [distance, feet] : seen) {
        if (!nav->walkable(feet)) continue;
        if (++tries > 64) break;
        const std::vector<Vec3> path = nav->find_path(from, feet);
        if (!path.empty() && (path.back() - feet).length() < 1.5) return feet;
    }
    return std::nullopt;
}

std::vector<std::optional<Vec3>> boarding_spots(const World& world, const NavGrid& nav, const Battlefield& field) {
    std::vector<std::optional<Vec3>> spots(field.destructibles.size());
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.destructible < 0 || size_t(sys.destructible) >= spots.size() || !inside_system(field, sys)) continue;
        const CapitalShip* ship = capital_ship(field, sys.owner_team);
        if (ship == nullptr) continue;
        const Vec3 deck{ship->at.x, world.support_at(ship->at.x, ship->at.z, ship->at.y, 0.5).height, ship->at.z};
        spots[size_t(sys.destructible)] = firing_spot(world, &nav, field, sys.destructible, deck);
    }
    return spots;
}

namespace {

// Whether a system stands (and is one of the battlefield's).
bool system_standing(const Battlefield& field, const MatchState& match, const SpaceSystem& sys) {
    return sys.destructible >= 0 && size_t(sys.destructible) < field.destructibles.size() &&
           size_t(sys.destructible) < match.destructibles.size() && match.destructibles[size_t(sys.destructible)] > 0;
}

// Whether going along `move` from `feet` takes it over a deadly edge, up to
// `reach` on (what a soldier slides on stopping, a meter and a half and more
// at a run; less where its route turns, at a catwalk's corner; more for a
// jump):
// no ground below, or a fall onto or through a death region (a catwalk's
// edge over the Death Star's reactor pit, its hub's bridge without rails,
// the thin one over a lower floor by CP5) or a damage region (into
// Mustafar's lava). A fall onto safe ground is no
// edge: soldiers come to no harm (off a Kashyyyk platform, into a dip on
// Endor's forest floor); unless there's no way back from it (off a Kamino
// walkway onto the pod roofs under it, which lead nowhere).
bool over_edge(const World& world, const Battlefield* field, const NavGrid* nav, RoutePlanner* planner, Vec3 feet,
               Vec3 move, double step_up, double reach = 1.5) {
    const double length = std::hypot(move.x, move.z);
    if (length < 1e-6) {
        return false;
    }
    constexpr double climb = 1.5;  // m up per m on: a ramp as steep as soldiers walk up (55 degrees)
    // m: a gap soldiers walk over (between the Death Star's hub's disc and
    // bridge); a wider one, a hole (a door's slot in Tantive IV's doorways)
    constexpr double crack = 0.4;
    const auto hole = [&](double along) {
        const Vec3 p = feet + Vec3{move.x, 0, move.z} * (along / length);
        const double ground = world.ground_at(p.x, p.z, feet.y + climb * along, step_up).height;
        if (ground < -1e8) {
            return true;
        }
        // Lower than a slope down goes: a drop.
        // (With a planner: looked into apart, the grid working nothing out
        // as a bot thinks.)
        if (nav != nullptr && ground < feet.y - step_up - climb * along &&
            !(planner != nullptr ? planner->leads_back(feet, {p.x, ground, p.z})
                                 : nav->leads_back(feet, {p.x, ground, p.z}))) {
            return true;
        }
        // From the ground up (a pit's floor deadly at once), under a body's
        // middle apart (Battlefield::deadly looks there too); the ground on
        // the level too (into Tantive IV's turbine).
        for (double y = ground; field != nullptr; y += 0.9) {
            if (field->harmful({p.x, y, p.z})) {
                return true;
            }
            if (y + 0.9 >= feet.y) {
                break;
            }
        }
        return false;
    };
    for (double on = 0.5; on < reach + 0.5; on += 0.5) {
        const double along = std::min(on, reach);
        if (hole(along) && hole(along + crack)) {
            return true;
        }
    }
    return false;
}

} // namespace

Vec3 make_room(uint32_t self, Vec3 feet, std::span<const GameClient::Remote> others) {
    Vec3 push;
    for (const GameClient::Remote& other : others) {
        // Soldiers on foot (a match's, a city battle's, players): not the
        // hub's people or creatures, nor anyone riding.
        if (other.id == self || other.actor_kind != 0 || !other.alive() || other.state.vehicle >= 0) continue;
        const Vec3 at = other.state.position;
        if (std::abs(at.y - feet.y) > 1.5) continue;  // (a floor over or under it)
        const Vec3 d{feet.x - at.x, 0, feet.z - at.z};
        const double flat = d.length();
        if (flat >= bot_personal_space) continue;
        Vec3 away;
        if (flat > 0.05) {
            away = d * (1.0 / flat);
        } else {
            // On the very spot: a way of the pair's own, each one its end of it.
            const uint32_t low = std::min(self, other.id), high = std::max(self, other.id);
            const double angle = double((low * 2654435761u) ^ (high * 40503u)) / 4294967296.0 * 2 * std::numbers::pi;
            away = Vec3{std::cos(angle), 0, std::sin(angle)} * (self == low ? 1.0 : -1.0);
        }
        push = push + away * (1 - flat / bot_personal_space);
    }
    return push;
}

bool anti_vehicle_loadout(const Loadout& loadout) {
    const WeaponDef* primary = weapon_in_slot(loadout, 0);
    if (primary != nullptr && primary->projectile == Projectile::missile &&
        (primary->lock_on_range > 0 || !primary->ai_people)) {
        return true;
    }
    const WeaponDef* tactical = weapon_in_slot(loadout, secondary_slot);
    return tactical != nullptr && tactical->projectile == Projectile::missile && tactical->lock_on_range > 0;
}

std::vector<double> spawn_loadout_weights(std::span<const Loadout> loadouts, BotDeath last,
                                          std::span<const double> base) {
    std::vector<double> weights(loadouts.size(), 1.0);
    if (weights.empty()) return weights;
    if (base.size() == loadouts.size()) {
        for (size_t i = 0; i < weights.size(); ++i) weights[i] = std::max(0.0, base[i]);
    } else {
        weights[0] = double(loadouts.size() + 1);
    }
    // Never a blank one (fists, nothing worn: a character's unused slots)
    // while it has one with a weapon.
    const auto armed = [](const Loadout& lo) {
        for (int s = 0; s < weapon_slots; ++s) {
            const WeaponDef* w = weapon_in_slot(lo, s);
            if (w != nullptr && !is_unarmed(*w)) return true;
        }
        return false;
    };
    if (std::any_of(loadouts.begin(), loadouts.end(), armed)) {
        for (size_t i = 0; i < loadouts.size(); ++i) {
            if (!armed(loadouts[i])) weights[i] = 0;
        }
    }
    const double rockets = last == BotDeath::by_vehicle ? rocket_weight_after_vehicle_death
                           : last == BotDeath::killed   ? rocket_weight_after_death
                                                        : 1.0;
    for (size_t i = 0; i < loadouts.size(); ++i) {
        if (anti_vehicle_loadout(loadouts[i])) weights[i] *= rockets;
    }
    return weights;
}

size_t pick_weighted(std::span<const double> weights, double roll) {
    double total = 0;
    for (const double w : weights) total += std::max(0.0, w);
    if (weights.empty() || total <= 0) return 0;
    roll *= total;
    for (size_t i = 0; i < weights.size(); ++i) {
        roll -= std::max(0.0, weights[i]);
        if (roll < 0) return i;
    }
    return weights.size() - 1;
}

Bot::Bot(uint64_t seed, BotSkill skill) : rng_(seed * 0x9E3779B97F4A7C15ull + 1), skill_(skill) {
    aim_phase_ = random() * 100;
    queue_team_ = random() < 0.5 ? 0 : 1;
    flag_role_ = random();
}

// Walks to the nearest war terminal and queues there.
void Bot::go_to_recruiter(GameClient& client, double now) {
    GameClient::Controls controls;
    const MoveState& me = client.predicted();
    controls.yaw = me.yaw;
    // The nearest War Terminal (a test hub's space-only ones last).
    const net::Recruiter* nearest = nullptr;
    for (const bool ground_only : {true, false}) {
        for (const net::Recruiter& r : client.recruiters()) {
            if (ground_only && r.kind == net::Recruiter::space) {
                continue;
            }
            if (nearest == nullptr ||
                horizontal_distance(me.position, r.position) < horizontal_distance(me.position, nearest->position)) {
                nearest = &r;
            }
        }
        if (nearest != nullptr) {
            break;
        }
    }
    const double distance = horizontal_distance(me.position, nearest->position);
    if (client.player_status().queue == net::PlayerStatus::none) {
        if (distance > std::max(0.5, nearest->radius - 1)) {
            const Vec3 d{nearest->position.x - me.position.x, 0, nearest->position.z - me.position.z};
            controls.yaw = yaw_toward(d);
            controls.forward = 1;
            controls.sprint = distance > 20;
        } else if (now >= next_objective_) {
            // Stage 11: a side of either era the hub offers (its seed's, unless
            // set), and any of Battlefront's ground modes (a test hub's
            // space-only terminal's are space battles whatever it asks).
            int team = queue_team_;
            if (!queue_team_set_ && client.factions().size() >= 4) {
                team = int(random() * 4) % 4;
                queue_team_ = team;
                queue_team_set_ = true;
            }
            client.queue(team, net::QueueRequest::any_mode);
            next_objective_ = now + 2;
        }
    }
    client.set_input(controls);
}

void Bot::choose_city_pilot(GameClient& client, bool dead) {
    city_pilot_chosen_ = true;
    pilot_ = false;
    mission_ = 0;
    pad_ = -1;
    ship_role_ = -1;  // (a role rolled again for its ship)
    const auto& city = client.city_battle();
    const int side = client.self().pvp_side;
    const HangarPlan* plan = client.hangar_plan();
    if (!city || plan == nullptr || side < 0 || side >= city_battle_sides) return;
    // The air share: fewer than it of its side up (a pilot who lives keeps
    // flying, and a side drained into the air: Orbital Assault's O5 campaign).
    const auto classes = client.vehicle_classes();
    int fighters = 1, flying = 0;  // (itself, on foot)
    for (const GameClient::Remote& other : client.remotes()) {
        if (other.pvp_side != side || other.actor_kind != 0) continue;
        ++fighters;
        flying += other.alive() && other.state.vehicle >= 0 && size_t(other.state.vehicle) < classes.size() &&
                  classes[size_t(other.state.vehicle)].kind == VehicleKind::flyer;
    }
    if (!(random() < city_air_share && flying < city_air_share * fighters)) return;
    // Over a big town (C9): some of them boarders, into another side's
    // capital ship for its shield generator, and some strikers, at its
    // systems outside once its shield's down, whoever's about (Orbital
    // Assault's shares); the rest fight the battle below.
    if (!client.city_ships().empty()) {
        const double pick = random();
        mission_ = pick < orbital_boarders ? 1 : pick < orbital_boarders + orbital_strikers ? 2 : 0;
    }
    // Its side's capital ship's hangar (Part 6): a pilot who died comes back
    // in it, and summons on its pads; one alive walks to a starport's.
    if (dead && city_ship_of(client.city_ships(), side)) {
        pilot_ = true;
        client.request_spawn(choose_loadout(client), city_hangar_spawn);
        return;
    }
    // A pad near the battle (the one nearest it); none, it fights on foot.
    const ShipPad* pad = nullptr;
    double nearest = std::numeric_limits<double>::max();
    for (const ShipPad& p : plan->pads) {
        if (p.team >= 0 || !city_pad_in_reach(*city, p.position)) continue;  // (a hangar's: not walked to)
        const double d = horizontal_distance(p.position, city->center);
        if (d < nearest) {
            nearest = d;
            pad = &p;
        }
    }
    if (pad == nullptr) return;
    pilot_ = true;
    if (!dead) return;
    // Back at the post its side holds nearest that pad, or its staging point
    // (a post past the posts) if that's nearer.
    int post = 255;
    double best = horizontal_distance(city->staging[size_t(side)], pad->position);
    for (size_t i = 0; i < city->posts.size() && i < 255; ++i) {
        if (city->posts[i].owner != side) continue;
        const double d = horizontal_distance(city->posts[i].position, pad->position);
        if (d < best) {
            best = d;
            post = int(i);
        }
    }
    client.request_spawn(choose_loadout(client), post);
}

Vec3 Bot::city_objective(const GameClient& client, double now) {
    const CityBattleState& city = *client.city_battle();
    const int side = client.self().pvp_side;
    const Vec3 me = client.predicted().position;
    if (city.posts.empty()) return city.center;
    // Stood where its walk to the post ends, short of its ring (its middle
    // too, follow's: behind a wall, up where no way goes): another for a
    // while, not standing there for good.
    if (city_post_ >= 0 && size_t(city_post_) < city.posts.size()) {
        const CityPostState& post = city.posts[size_t(city_post_)];
        if (const auto end = stood_short(me, post.position + city_offset_);
            end && horizontal_distance(*end, post.position) > post.radius) {
            city_post_out_ = city_post_;
            city_post_out_until_ = now + 60;
            next_city_post_ = now;
        }
    }
    if (city_post_ < 0 || size_t(city_post_) >= city.posts.size() || now >= next_city_post_) {
        // The nearest post its side doesn't hold for sure, or is losing (now
        // and then a farther one, so a side spreads out); else guard one.
        int best = -1;
        double best_distance = std::numeric_limits<double>::max();
        for (size_t i = 0; i < city.posts.size(); ++i) {
            const CityPostState& post = city.posts[i];
            if (post.owner == side && post.charge >= 1 && !post.contested) continue;
            if (int(i) == city_post_out_ && now < city_post_out_until_) continue;
            const double distance = horizontal_distance(me, post.position) * (random() < 0.3 ? 0.3 : 1.0);
            if (distance < best_distance) {
                best_distance = distance;
                best = int(i);
            }
        }
        if (best < 0) best = int(random() * double(city.posts.size())) % int(city.posts.size());
        if (best != city_post_) {
            city_post_ = best;
            city_offset_ = {};
            const CityPostState& post = city.posts[size_t(best)];
            for (int attempt = 0; attempt < 6; ++attempt) {
                const double angle = random() * 2 * std::numbers::pi;
                const Vec3 offset = Vec3{std::cos(angle), 0, std::sin(angle)} * (random() * post.radius * 0.6);
                const Vec3 spot = post.position + offset;
                // (On dry ground: not in a channel beside the post.)
                if (!navigation_ ||
                    (navigation_->walkable_between(spot.x, spot.z, post.position.y - 3, post.position.y + 3) &&
                     !navigation_->water({spot.x, post.position.y + 3, spot.z}))) {
                    city_offset_ = offset;
                    break;
                }
            }
        }
        next_city_post_ = now + 4 + random() * 4;
    }
    return city.posts[size_t(city_post_)].position + city_offset_;
}

double Bot::random() {
    // splitmix64
    uint64_t z = (rng_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) / double(1ull << 53);
}

void Bot::note_death(const GameClient& client) {
    const GameClient::LastDeath& death = client.last_death();
    if (death.count == deaths_noted_) return;
    deaths_noted_ = death.count;
    last_death_ = death.by_vehicle ? BotDeath::by_vehicle : BotDeath::killed;
}

int Bot::choose_loadout(const GameClient& client) {
    // Its own (a stock bot's five), else its team's Battlefront II classes.
    std::span<const Loadout> loadouts = client.custom_loadouts();
    if (loadouts.empty() && client.config().battlefield) {
        loadouts = client.config().battlefield->team(client.self().team).loadouts;
    }
    const std::vector<double> weights = spawn_loadout_weights(loadouts, last_death_, client.config().loadout_weights);
    return int(pick_weighted(weights, random()));
}

void Bot::choose_spawn(GameClient& client) {
    const Battlefield& field = *client.config().battlefield;
    const MatchState& match = *client.match();
    const int team = client.self().team;
    guard_post_ = -1;  // (rolled again below, on the ground)
    // By its loadouts' weights (a roster bot's own; else mostly the first, the
    // rest evenly); killed, its rocket launcher
    // more often (bug report 65: spawn_loadout_weights).
    const size_t loadout = size_t(choose_loadout(client));
    if (team == natives_team) {
        // A native: any post it may spawn at (Conquest::can_spawn's rule),
        // at random.
        const bool any_ally_points = std::any_of(field.posts.begin(), field.posts.end(),
                                                 [](const CommandPost& p) { return !p.ally_spawn_points.empty(); });
        std::vector<int> posts;
        for (size_t i = 0; i < match.posts.size() && i < field.posts.size(); ++i) {
            const int owner = match.posts[i].owner;
            if (any_ally_points ? !field.posts[i].ally_spawn_points.empty() && owner >= 0 && field.allied(team, owner)
                                : owner < 0) {
                posts.push_back(int(i));
            }
        }
        if (!posts.empty()) {
            const int post = posts[size_t(random() * double(posts.size())) % posts.size()];
            client.request_spawn(int(loadout), post);
            requested_ = true;
            spawn_post_ = post;
        }
        return;
    }
    // Orbital Assault (docs/ORBITAL_ASSAULT.md, Part 6): about a quarter of
    // a side's bots fly, from its capital ship's hangar while it has one, else
    // from a post beside a landing pad it holds (none: on foot). The rest
    // fight on the ground, never from a hangar (a soldier there walked off
    // its edge for the posts below).
    const bool in_orbit = orbital(field);
    pilot_ = false;
    // Space Assault: as Orbital Assault's pilots, some board the enemy's
    // capital ship for its shield generator and some strike its systems
    // outside (space_mission_flight); the rest dogfight.
    if (field.is_space()) {
        const double pick = random();
        mission_ = pick < orbital_boarders ? 1 : pick < orbital_boarders + orbital_strikers ? 2 : 0;
        bay_mouth_ = {};
    }
    if (in_orbit) {
        // ... and only while fewer than that share of its side fly: a pilot
        // who lives keeps flying, so a side whose pilots won the dogfights
        // drained into the air (the O5 campaign: 13 to 20 of 32 flying, 9 or
        // 10 left for the posts, and it lost every battle).
        const auto classes = client.vehicle_classes();
        int side = 1, flying = 0;  // (itself: on foot, waiting)
        for (const GameClient::Remote& other : client.remotes()) {
            if (other.team != team || other.actor_kind != 0) continue;
            ++side;
            flying += other.alive() && other.state.vehicle >= 0 && size_t(other.state.vehicle) < classes.size() &&
                      classes[size_t(other.state.vehicle)].kind == VehicleKind::flyer;
        }
        pilot_ = random() < orbital_air_share && flying < orbital_air_share * side;
        const double pick = random();
        mission_ = pick < orbital_boarders ? 1 : pick < orbital_boarders + orbital_strikers ? 2 : 0;
        if (mission_ == 1 && boarders_full(client, field, team)) {
            // (Enough aboard: at its systems from outside, or the battle below,
            // as the rest of the pilots split.)
            mission_ = random() < orbital_strikers / (1 - orbital_boarders) ? 2 : 0;
        }
        if (pilot_) {
            std::vector<int> posts;
            for (size_t i = 0; i < match.posts.size() && i < field.posts.size(); ++i) {
                if (field.posts[i].aboard && match.posts[i].owner == team) posts.push_back(int(i));
            }
            if (posts.empty()) {
                for (const GroundPad& pad : field.ground_pads) {
                    if (pad.post >= 0 && size_t(pad.post) < match.posts.size() &&
                        match.posts[size_t(pad.post)].owner == team) {
                        posts.push_back(pad.post);
                    }
                }
            }
            if (!posts.empty()) {
                const int post = posts[size_t(random() * double(posts.size())) % posts.size()];
                client.request_spawn(int(loadout), post);
                requested_ = true;
                spawn_post_ = post;
                return;
            }
            pilot_ = false;
        }
    }
    // A post its side guards (Battlefield::defend): this life, that share of
    // its bots are its guards, and spawn at the owned post nearest it (it,
    // while it's held).
    for (const Battlefield::DefendGoal& goal : field.defend) {
        if (goal.team == team && size_t(goal.post) < match.posts.size() && random() < goal.share) {
            guard_post_ = goal.post;
            break;
        }
    }
    // The owned post closest to one we don't hold; now and then any owned post.
    int best = -1;
    double best_distance = std::numeric_limits<double>::max();
    for (size_t i = 0; i < match.posts.size(); ++i) {
        if (match.posts[i].owner != team || (in_orbit && field.posts[i].aboard)) {
            continue;
        }
        double distance = random() < 0.25 ? 0 : std::numeric_limits<double>::max() / 2;
        if (guard_post_ >= 0) {
            distance = horizontal_distance(field.posts[i].position, field.posts[size_t(guard_post_)].position);
        }
        for (size_t j = 0; j < match.posts.size() && guard_post_ < 0; ++j) {
            if (match.posts[j].owner != team) {
                distance = std::min(distance,
                                    horizontal_distance(field.posts[i].position, field.posts[j].position));
            }
        }
        if (distance < best_distance) {
            best_distance = distance;
            best = int(i);
        }
    }
    if (best >= 0) {
        client.request_spawn(int(loadout), best);
        requested_ = true;
        spawn_post_ = best;
    }
}

void Bot::choose_objective(const GameClient& client, double now) {
    const Battlefield& field = *client.config().battlefield;
    const MatchState& match = *client.match();
    const int team = client.self().team;
    const Vec3 me = client.predicted().position;
    // The nearest post we don't hold, or are losing (now and then another
    // one, so a team spreads out); else guard one.
    int best = -1;
    double best_distance = std::numeric_limits<double>::max();
    for (size_t i = 0; i < match.posts.size(); ++i) {
        const PostState& post = match.posts[i];
        // (A native's: a friend's.)
        const bool ours = post.owner >= 0 && field.allied(team, post.owner) && post.charge >= 1 && !post.contested;
        if (ours || !field.posts[i].capturable) {
            continue;
        }
        const double distance = horizontal_distance(me, field.posts[i].position) * (random() < 0.3 ? 0.3 : 1.0);
        if (distance < best_distance) {
            best_distance = distance;
            best = int(i);
        }
    }
    // A guard keeps to its post, held or not (lost: it's the post to retake).
    if (guard_post_ >= 0 && size_t(guard_post_) < match.posts.size()) {
        best = guard_post_;
    }
    if (best < 0) {
        best = int(random() * double(match.posts.size())) % int(match.posts.size());
        // (Orbital Assault: a post on the ground, not up in a hangar.)
        for (size_t tries = 0; tries < match.posts.size() && field.posts[size_t(best)].aboard; ++tries) {
            best = (best + 1) % int(match.posts.size());
        }
    }
    // In the post it's after already, now and then somewhere else in it: one
    // spot held for good, a post's defenders and attackers can stand either
    // side of a pillar and never meet (Tantive IV's CP4).
    const bool inside = best == objective_ &&
                        horizontal_distance(me, field.posts[size_t(best)].position) < field.posts[size_t(best)].radius;
    if (best != objective_ || (inside && random() < 0.5)) {
        objective_ = best;
        // Somewhere in the post, on ground within its reach in height: not
        // in the rock beside a post in a cave (Polis Massa's CP3), where the
        // ground nearest is the hillside over it.
        const CommandPost& post = field.posts[size_t(best)];
        // Its console, where the map gives it (its middle can be nowhere to
        // stand: Mustafar's CP5, out over the lava past a wall).
        home_ = post.console ? Vec3{post.console->x - post.position.x, 0, post.console->z - post.position.z} : Vec3{};
        offset_ = home_;
        for (int attempt = 0; attempt < 6; ++attempt) {
            const double angle = random() * 2 * std::numbers::pi;
            const Vec3 offset = Vec3{std::cos(angle), 0, std::sin(angle)} * (random() * post.radius * 0.6);
            const Vec3 spot = post.position + offset;
            if (!navigation_ || post.high > 1e8 ||
                navigation_->walkable_between(spot.x, spot.z, post.low - 0.5, post.high)) {
                offset_ = offset;
                break;
            }
        }
    }
    next_objective_ = now + 4 + random() * 4;
}

std::optional<Vec3> Bot::flag_objective(const GameClient& client, bool* escort_out) const {
    if (escort_out != nullptr) *escort_out = false;
    const Battlefield* field = client.config().battlefield ? &*client.config().battlefield : nullptr;
    const MatchState* match = client.match() ? &*client.match() : nullptr;
    if (field == nullptr || match == nullptr || field->flags.empty() || match->flags.size() != field->flags.size()) {
        return std::nullopt;
    }
    const int team = client.self().team;
    const uint32_t me = client.entity_id();
    const Vec3 at = client.predicted().position;
    // Carrying one: home to the nearest capture region where we score.
    for (const FlagState& flag : match->flags) {
        if (flag.carrier == me) {
            std::optional<Vec3> best;
            for (const FlagCapture& capture : field->flag_captures) {
                if (capture.team == team &&
                    (!best || horizontal_distance(at, capture.where.center) < horizontal_distance(at, *best))) {
                    best = capture.where.center;
                }
            }
            return best;
        }
    }
    // Whose side a carrier is on (-1: no one carries it, or not one we see).
    const auto carrier_team = [&](uint32_t carrier) {
        if (carrier == 0) return -1;
        for (const GameClient::Remote& other : client.remotes()) {
            if (other.id == carrier) return field->allied(team, other.team) ? team : other.team;
        }
        return -1;
    };
    std::optional<Vec3> best;
    double best_distance = std::numeric_limits<double>::max();
    std::optional<Vec3> escort;  // a teammate's carry, to run beside
    for (size_t i = 0; i < match->flags.size(); ++i) {
        const FlagState& flag = match->flags[i];
        const int owner = field->flags[i].owner;
        const double distance = horizontal_distance(at, flag.position);
        const int carried_by = carrier_team(flag.carrier);
        // Our own flag lying dropped: anyone near goes to send it home.
        if (owner == team && !flag.home && flag.carrier == 0 && (distance < 60 || flag_role_ >= 0.7)) {
            if (distance < best_distance) {
                best_distance = distance;
                best = flag.position;
            }
            continue;
        }
        // Ours (or the neutral one) in an enemy's hands: the defenders, and
        // anyone near, run the carrier down (the shooting does the rest).
        if ((owner == team || owner < 0) && carried_by >= 0 && carried_by != team &&
            (distance < 80 || flag_role_ >= 0.7)) {
            if (distance < best_distance) {
                best_distance = distance;
                best = flag.position;
            }
            continue;
        }
        // A teammate carrying one: the attackers go with it, between it and
        // the nearest enemy near it (who shoots the nearest he sees: them
        // first), else ahead of it on its way home, so it runs inside its
        // side rather than alone into the other's. Each at its own spot
        // across that way, 5 m out.
        if (carried_by == team && flag_role_ < 0.7) {
            std::optional<Vec3> toward;
            double nearest = 40;
            for (const GameClient::Remote& other : client.remotes()) {
                if (!other.alive() || field->allied(team, other.team)) continue;
                const double d = horizontal_distance(other.state.position, flag.position);
                if (d < nearest) {
                    nearest = d;
                    toward = other.state.position;
                }
            }
            if (!toward) {
                for (const FlagCapture& capture : field->flag_captures) {
                    if (capture.team == team && (!toward || horizontal_distance(flag.position, capture.where.center) <
                                                                horizontal_distance(flag.position, *toward))) {
                        toward = capture.where.center;
                    }
                }
            }
            Vec3 way{std::cos(flag_role_ * 20 * std::numbers::pi), 0, std::sin(flag_role_ * 20 * std::numbers::pi)};
            if (toward) {
                const Vec3 d{toward->x - flag.position.x, 0, toward->z - flag.position.z};
                if (d.length() > 0.5) way = d * (1 / d.length());
            }
            const Vec3 across{-way.z, 0, way.x};
            escort = flag.position + way * 5.0 + across * ((flag_role_ / 0.7 * 2 - 1) * 4);
            continue;
        }
        // Theirs (or the neutral one): the attackers go for it, unless a
        // teammate has it already.
        if (owner != team && flag_role_ < 0.7 && flag.carrier == 0 && distance < best_distance) {
            best_distance = distance;
            best = flag.position;
        }
    }
    if (!best && escort && escort_out != nullptr) *escort_out = true;
    return best ? best : escort;
}

double drop_pace(Vec3 position, const std::vector<Vec3>& path, size_t corner) {
    constexpr double ahead = 2;  // m along the route
    double along = 0;
    Vec3 last = position;
    for (size_t k = corner; k < path.size() && along <= ahead; ++k) {
        along += horizontal_distance(last, path[k]);
        if (last.y - path[k].y >= 1.5) {
            return std::clamp(along / ahead, 0.3, 1.0);
        }
        last = path[k];
    }
    return 1;
}

Vec3 Bot::steer(Vec3 position, Vec3 destination, double now) {
    if (!navigation_) {
        return destination;
    }
    const bool moved = path_.empty() || horizontal_distance(destination, path_goal_) > 2;
    if ((moved || now >= replan_at_) && now >= earliest_plan_ && route_asked_ == 0) {
        if (planner_) {
            // Worked out apart: asked for from here, and on as it was going
            // until the answer comes (a long search held every bot of the
            // battle up, all of them running on blind).
            route_asked_ = planner_->ask(position, destination);
            route_from_ = position;
            route_goal_ = destination;
        } else {
            follow(navigation_->find_path(position, destination, route_budget_), position, destination, now);
        }
    }
    if (route_asked_ != 0) {
        if (auto path = planner_->take(route_asked_)) {
            route_asked_ = 0;
            follow(std::move(*path), route_from_, route_goal_, now);
            next_look_ = now;  // it has walked on since: past the first corner, perhaps
        } else if (path_.empty()) {
            pace_ = 1;
            return position;  // no route yet (its first): here until it has one
        }
    }
    // On past corners it has reached (at their height: a corner at the foot
    // of a drop isn't reached from the top), or can cut to the one after.
    // Near one, on only once the way to the next is clear from where it
    // stands, or it's right there: beside a ramp's foot, it isn't on it.
    while (corner_ + 1 < path_.size() && horizontal_distance(position, path_[corner_]) < 0.6 &&
           std::abs(position.y - path_[corner_].y) < 1.5 &&
           (horizontal_distance(position, path_[corner_]) < 0.2 ||
            navigation_->clear_line(position, path_[corner_ + 1]))) {
        ++corner_;
    }
    // The nearest place on its leg of the route (from the corner before to
    // the one it's after).
    const auto on_leg = [&]() {
        const Vec3 from = corner_ > 0 ? path_[corner_ - 1] : path_from_;
        const Vec3 to = path_[corner_];
        const Vec3 leg{to.x - from.x, 0, to.z - from.z};
        const double length2 = leg.x * leg.x + leg.z * leg.z;
        const double t =
            length2 < 1e-9 ? 1 : std::clamp(((position.x - from.x) * leg.x + (position.z - from.z) * leg.z) / length2,
                                            0.0, 1.0);
        return Vec3{from.x + leg.x * t, from.y + (to.y - from.y) * t, from.z + leg.z * t};
    };
    if (now >= next_look_) {
        next_look_ = now + 0.25;
        if (corner_ + 1 < path_.size() && navigation_->clear_line(position, path_[corner_ + 1])) {
            ++corner_;
        }
        // Off its leg (pushed aside in a fight), its own line to the corner
        // not clear: back onto the leg first, not straight across (beside
        // Kamino's tube bridges, down a pod's roof into the sea).
        rejoin_ = corner_ < path_.size() && horizontal_distance(position, on_leg()) > 1 &&
                  !navigation_->clear_line(position, path_[corner_]);
    }
    pace_ = 1;
    if (corner_ >= path_.size()) {
        return destination;  // no route: straight at it
    }
    // Coming to a drop (within a couple of meters along the route), slowly:
    // off the edge at a run, a soldier lands meters past its foot (off a
    // narrow ledge, Yavin's temple roof's).
    pace_ = drop_pace(position, path_, corner_);
    const Vec3 corner = path_[corner_];
    if (rejoin_) {
        // Onto the leg, a meter on toward the corner.
        const Vec3 on = on_leg();
        Vec3 ahead{corner.x - on.x, 0, corner.z - on.z};
        const double left = ahead.length();
        return left > 1 ? on + ahead * (1 / left) : corner;
    }
    // Over a corner at the foot of a drop, still up top: on the way it was
    // going, over the edge.
    if (horizontal_distance(position, corner) < 0.6 && position.y - corner.y >= 1.5) {
        const Vec3 before = corner_ > 0 ? path_[corner_ - 1] : position;
        Vec3 along{corner.x - before.x, 0, corner.z - before.z};
        if (along.length() < 0.1 && corner_ + 1 < path_.size()) {
            along = {path_[corner_ + 1].x - corner.x, 0, path_[corner_ + 1].z - corner.z};
        }
        if (along.length() > 1e-6) {
            return corner + along * (1.0 / along.length());
        }
    }
    // The last corner is the reachable spot nearest the destination: there,
    // short of it (by the reactor's pit, CP3 out on a pillar in it), it
    // stays, not to and fro over it at a run.
    if (corner_ + 1 == path_.size() && horizontal_distance(path_.back(), destination) >= 0.5 &&
        horizontal_distance(position, path_.back()) < 0.4) {
        return position;
    }
    return corner_ + 1 == path_.size() && horizontal_distance(path_.back(), destination) < 0.5 ? destination
                                                                                                 : path_[corner_];
}

void Bot::follow(std::vector<Vec3> path, Vec3 from, Vec3 destination, double now) {
    path_ = std::move(path);
    // Its spot in the post out of reach (on a ledge, behind a wall): the
    // post's console (or middle) next time, not standing at the nearest
    // place for good.
    // (A city battle's spot likewise: its post's middle.)
    if (path_.empty() || horizontal_distance(path_.back(), destination) > 3) {
        offset_ = home_;
        city_offset_ = {};
    }
    corner_ = 0;
    path_goal_ = destination;
    path_from_ = from;
    replan_at_ = now + 4 + random() * 2;
    earliest_plan_ = now + 0.5;
}

std::optional<Vec3> Bot::stood_short(Vec3 position, Vec3 goal) const {
    // (Within a couple of meters of its end: a route that only ran out of
    // ground to look at on a long way is walked on, and planned again.)
    constexpr double at_end = 2;
    if (route_asked_ != 0 || path_.empty() || horizontal_distance(path_goal_, goal) > 0.5 ||
        horizontal_distance(position, path_.back()) > at_end || horizontal_distance(path_.back(), goal) < 0.5) {
        return std::nullopt;
    }
    return path_.back();
}

void Bot::own_city_grid(const GameClient& client, const World& world) {
    const CityBattleState& city = *client.city_battle();
    // (Again for another battle, or once its capital ships are over it.)
    if (!own_grid_ || own_world_ != &world || horizontal_distance(own_center_, city.center) > 1 ||
        own_ships_ != client.city_ships().size()) {
        const Battlefield ground = city_battle_ground(city.center, city.area_radius, client.city_ships());
        own_grid_ = std::make_shared<NavGrid>(world, ground, MoveParams{}, city_navigation_settings());
        own_world_ = &world;
        own_center_ = city.center;
        own_ships_ = client.city_ships().size();
        drop_route();
    }
    navigation_ = own_grid_;
}

void Bot::drop_route() {
    path_.clear();
    if (route_asked_ != 0 && planner_) {
        planner_->cancel(route_asked_);
    }
    route_asked_ = 0;
}

void Bot::set_route_planner(std::shared_ptr<RoutePlanner> planner) {
    if (route_asked_ != 0 && planner_) {
        planner_->cancel(route_asked_);
    }
    route_asked_ = 0;
    planner_ = std::move(planner);
}

// Hurt below this (of full health), a bot looks for a health droid or pickup;
// it stays at a droid until this much.
constexpr double needs_health = 0.5, patched_up = 0.95;
// Its primary's ammo (clip and spare) below this (of full), for an ammo droid
// or pickup.
constexpr double needs_ammo = 0.3;
constexpr double powerup_reach = 45;     // m: a droid further than this isn't worth the walk
constexpr double dropped_reach = 25;     // m: a dropped pickup further than this isn't worth detours
constexpr double nearby_pickup = 10;     // m: grab a close dropped pack even when only lightly hurt/spent
constexpr double powerup_patience = 25;  // s: gives up on one after this

BotSkill BotSkill::preset(std::string_view /*difficulty*/) {
    return {.aim_error = 1.2, .reaction = 0.25, .fire_range = 80, .cover = 1.0, .dodge = 0.35};
}

std::optional<Vec3> find_cover_spot(const World& world, const NavGrid* nav, const Battlefield* field,
                                    Vec3 position, Vec3 enemy_eye, double step_up, uint64_t& rng,
                                    bool& out_crouch, const BodySize& own) {
    std::optional<Vec3> best;
    double best_score = std::numeric_limits<double>::max();
    const double start = random_unit(rng) * 2 * std::numbers::pi;
    for (const double reach : {2.5, 5.0, 8.0, 11.0}) {
        for (int i = 0; i < 12; ++i) {
            const double angle = start + i * std::numbers::pi / 6;
            Vec3 spot{position.x + std::cos(angle) * reach, 0, position.z + std::sin(angle) * reach};
            spot.y = world.support_at(spot.x, spot.z, position.y + step_up, step_up).height;
            if (std::abs(spot.y - position.y) > 2.5 || (field && field->harmful(spot)) ||
                (nav && !nav->walkable(spot))) {
                continue;
            }
            // (Its own body's eyes and middle standing; crouched, a human's
            // 0.9 m and 0.4 m on it.)
            const bool high = world.raycast(enemy_eye, spot + Vec3{0, own.eye, 0}) &&
                              world.raycast(enemy_eye, spot + Vec3{0, own.at(1.0), 0});
            const bool low = world.raycast(enemy_eye, spot + Vec3{0, own.at(0.9), 0}) &&
                             world.raycast(enemy_eye, spot + Vec3{0, own.at(0.4), 0});
            if (!high && !low) {
                continue;
            }
            const double toward = horizontal_distance(spot, enemy_eye) < horizontal_distance(position, enemy_eye) ? 2 : 0;
            const double score = reach + toward + (high ? 0 : 1);
            if (score < best_score) {
                best_score = score;
                best = spot;
                out_crouch = !high;
            }
        }
        if (best) {
            break;
        }
    }
    return best;
}

double bot_aim_height(const net::EntityState& target) {
    if (target.actor_kind == 2 || target.actor_kind == 5) return 0.25;
    // A player's or a bot's chest by its body (a Yoda's 0.5 m up, a
    // Wookiee's 1.4); a hub's people a human's.
    // (A droideka rolling, its ball's.)
    return target.actor_kind == 0 && target.look == 0 ? body_size(target).posed(target.state).at(1.2) : 1.2;
}

bool aim_at_target(Vec3 eye, Vec3 target_pos, Vec3 target_vel, const WeaponDef& weapon, double gravity,
                   double aim_error_deg, double now, double aim_phase, float& out_yaw, float& out_pitch,
                   double aim_height) {
    const bool lobbed = weapon.projectile == Projectile::grenade;
    const Vec3 point = target_pos + Vec3{0, lobbed ? std::min(0.2, aim_height) : aim_height, 0};
    const double distance = (target_pos - eye).length();
    const double flight = distance / std::max(1.0, weapon.bolt_speed);
    const Vec3 d = point + target_vel * flight - eye;
    const double wobble = aim_error_deg * std::numbers::pi / 180;
    const auto arc = ballistic_pitch(weapon.bolt_speed, weapon.bolt_gravity * gravity, std::hypot(d.x, d.z), d.y);
    out_yaw = float(yaw_toward(d) + wobble * std::sin(now * 2.3 + aim_phase));
    out_pitch = float(arc.value_or(0) - weapon.shot_elevate + wobble * std::sin(now * 3.1 + aim_phase * 2));
    return arc.has_value();
}

double melee_stop_distance(const WeaponDef& weapon) {
    return std::max(0.8, weapon.melee_range * 0.7);
}

double melee_strike_distance(const WeaponDef& weapon) {
    return weapon.melee_range + (weapon.melee_lunge > 0 ? 0.8 : 0.3);  // a lunge carries it the last bit
}

bool combo_attacking(const MoveState& fighter, std::string_view combo) {
    const ComboDef* def = combo.empty() ? nullptr : find_melee_combo(combo);
    const int state = fighter.combat.combo;
    return def != nullptr && state >= 0 && size_t(state) < def->states.size() &&
           !def->states[size_t(state)].attacks.empty();
}

MeleeTactics::Act MeleeTactics::step(const MoveState& me, const WeaponDef& weapon, double distance,
                                     std::optional<bool> foe_swinging, const BotSkill& skill, double now,
                                     double roll_a, double roll_b) {
    Act act;
    const ComboDef* combo = find_melee_combo(weapon.combo);
    const int state = me.combat.combo;
    const bool idle = combo == nullptr || state < 0 || size_t(state) >= combo->states.size() || state == combo->idle;
    if (now < guard_until) {
        act.block = true;
        return act;
    }
    // A swing it sees begin (or, not knowing, a guess now and then), from
    // its own stance (not mid-swing), near enough to land.
    bool threat = false;
    if (foe_swinging) {
        threat = *foe_swinging && !foe_was_swinging;
        foe_was_swinging = *foe_swinging;
    } else if (now >= next_guess) {
        next_guess = now + 1.5;
        threat = true;
    }
    const double reach = melee_strike_distance(weapon);
    if (threat && idle && distance < reach + 1.5 && now >= next_guard &&
        roll_a < skill.guard * (foe_swinging ? 1.0 : 0.4)) {
        next_guard = now + 1.0;
        guard_until = now + 0.3 + roll_b * 0.4;
        act.block = true;
        return act;
    }
    if (state != last_state) {
        last_state = state;
        if (idle) {
            chaining = true;
        } else if (!combo->states[size_t(state)].attacks.empty()) {
            chaining = roll_b < skill.chain;  // this hit goes on into the next, or ends the swing
        }
    }
    if (distance > reach) {
        return act;
    }
    if (combo == nullptr) {
        act.fire = true;  // the old swing: held, one each shot_delay
        return act;
    }
    const bool held = (me.combat.combo_held & combo_bit(ComboButton::fire)) != 0;
    act.fire = (idle || chaining) && !held;
    return act;
}

void CombatBrain::reset() {
    cover.reset();
    slow_since = -1;
    unstick_until = 0;
    target_id = 0;
    path.clear();
    corner = 0;
}

MoveInput CombatBrain::step_combat(const MoveState& me, double health_frac, const Loadout& loadout,
                                   const CharacterStats& stats, uint32_t target_id_in, Vec3 target_pos,
                                   Vec3 target_vel, const World& world, const NavGrid* nav,
                                   const BotSkill& skill, double now, uint64_t& rng, const BodySize& target_body) {
    MoveInput input;
    input.weapon = uint8_t(preferred_hand_slot(loadout));  // a real weapon over fists
    if (target_id_in != target_id) {
        target_id = target_id_in;
        target_since = now;
    }
    const Vec3 eye = me.position + Vec3{0, eye_height_of(me), 0};
    static const WeaponDef unarmed;
    const WeaponDef* held = weapon_in_slot(loadout, me.combat.weapon);
    const WeaponDef& weapon = held != nullptr ? *held : unarmed;
    const WeaponState& clip = me.combat.weapons[me.combat.weapon];
    const bool reloading = me.combat.reload > 0 || clip.overheated ||
                           (weapon.rounds_per_clip > 0 && clip.rounds == 0);

    bool want_crouch = false;
    bool roll = false;
    if (cover && !cover_reached && horizontal_distance(*cover, me.position) < 0.6) {
        cover_reached = true;
        cover_until = now + cover_hold;
    }
    if (cover && now >= cover_until) {
        cover.reset();
        next_cover = now + 4 + random_unit(rng) * 4;
    }
    if (!cover && now >= next_cover && (reloading || health_frac < 0.5)) {
        next_cover = now + 2;
        if (random_unit(rng) < skill.cover) {
            const Vec3 enemy_eye = target_pos + Vec3{0, target_body.eye, 0};
            if (auto spot = find_cover_spot(world, nav, nullptr, me.position, enemy_eye, stats.move.step_up, rng,
                                            cover_crouch)) {
                cover = spot;
                cover_reached = false;
                cover_until = now + 6;
                cover_hold = std::max(2.0, me.combat.reload) + 1.0 + random_unit(rng) * 2;
            }
        }
    }

    // (Its chest: a human's 1.2 m, a Yoda's 0.5: over its head the shots go wide.)
    const double chest = target_body.at(1.2);
    const Vec3 enemy_chest = target_pos + Vec3{0, chest, 0};
    const double dist = (target_pos - me.position).length();
    const bool sight = (dist <= skill.fire_range || skill.hold_needs_sight) && !world.raycast(eye, enemy_chest);

    Vec3 destination = target_pos;
    const bool blade = weapon.projectile == Projectile::melee;
    const double target_flat = horizontal_distance(target_pos, me.position);
    // A gun holds at its part's range (admin report 380), or nearer while
    // it can't see them (one that holds only seeing them).
    double stop_dist = blade ? melee_stop_distance(weapon)
                       : skill.hold_needs_sight && !sight ? std::min(3.0, skill.hold_range)
                                                          : skill.hold_range;
    if (cover) {
        destination = *cover;
        stop_dist = 0.4;
        want_crouch = cover_crouch && horizontal_distance(*cover, me.position) < 1.0;
    }
    if (now >= next_roll && !cover) {
        next_roll = now + 2.5 + random_unit(rng) * 3;
        roll = random_unit(rng) < skill.dodge && me.energy > 50 && me.grounded;
    }
    if (now >= next_strafe) {
        strafe = random_unit(rng) < 0.5 ? -1 : 1;
        next_strafe = now + 0.8 + random_unit(rng) * 1.5;
    }

    Vec3 move;
    const double to_go = horizontal_distance(destination, me.position);
    if (to_go > stop_dist) {
        Vec3 toward = destination;
        if (nav) {
            const bool moved = path.empty() || horizontal_distance(destination, path_goal) > 2.0;
            if ((moved || now >= replan_at) && now >= earliest_plan) {
                path = nav->find_path(me.position, destination, route_budget);
                corner = 0;
                path_goal = destination;
                replan_at = now + 3.0;
                earliest_plan = now + 0.5;
            }
            while (corner + 1 < path.size() && horizontal_distance(me.position, path[corner]) < 0.6) {
                ++corner;
            }
            if (corner < path.size()) {
                toward = path[corner];
            }
        }
        const Vec3 d{toward.x - me.position.x, 0, toward.z - me.position.z};
        if (d.length() > 1e-3) {
            move = d * (1.0 / d.length());
        }
    }

    const bool has_los = dist <= skill.fire_range && sight;
    float aim_yaw = me.yaw;
    float aim_pitch = 0.0f;
    const bool has_arc = aim_at_target(eye, target_pos, target_vel, weapon, stats.move.gravity,
                                       skill.aim_error, now, aim_phase, aim_yaw, aim_pitch, chest);
    input.yaw = aim_yaw;
    input.pitch = aim_pitch;
    if (blade) {
        // Its blade: at them, and swinging as its combo wants once close
        // (its foe's swings unknown here: it guards on a guess).
        input.yaw = float(yaw_toward(target_pos - me.position));
        const MeleeTactics::Act act = melee.step(me, weapon, target_flat, std::nullopt, skill, now,
                                                 random_unit(rng), random_unit(rng));
        if (act.fire && now - target_since >= skill.reaction) input.buttons |= MoveInput::fire;
        if (act.block) input.buttons |= MoveInput::block;
        if (!act.block && target_flat > 6 && me.energy > 20 && !cover) input.buttons |= MoveInput::sprint;
    } else if (has_los && has_arc && now - target_since >= skill.reaction) {
        input.buttons |= MoveInput::fire;
    }

    const double s = std::sin(input.yaw), c = std::cos(input.yaw);
    // (A blade closes straight in, circling only once there.)
    // (A gun as much as its part strafes: admin report 380.)
    const double sidestep = cover ? 0.7 : !blade ? skill.sidestep : target_flat < stop_dist + 0.5 ? 0.3 : 0.0;
    move = move * (blade && !cover ? 1.0 : 0.6 * skill.pace) + Vec3{c, 0, -s} * (strafe * sidestep);

    const double speed = std::hypot(me.velocity.x, me.velocity.z);
    if (move.length() > 0.1 && speed < 1.0 && me.grounded) {
        if (slow_since < 0) {
            slow_since = now;
        } else if (now - slow_since > 1.0) {
            unstick_until = now + 0.8;
            slow_since = -1;
            replan_at = now;
        }
    } else {
        slow_since = -1;
    }
    if (now < unstick_until) {
        input.buttons |= MoveInput::jump;
    }

    const Vec3 forward_v{-s, 0, -c};
    const Vec3 right_v{c, 0, -s};
    input.forward = int8_t(std::lround(std::clamp(move.dot(forward_v), -1.0, 1.0) * 127.0));
    input.right = int8_t(std::lround(std::clamp(move.dot(right_v), -1.0, 1.0) * 127.0));
    if (!me.crouch_held && !me.rolling()) {
        if (roll && std::abs(input.right) > 40) {
            input.buttons |= MoveInput::crouch;
        } else if (want_crouch != me.crouched && std::abs(input.forward) < 15 && std::abs(input.right) < 15) {
            input.buttons |= MoveInput::crouch;
        }
    }
    // (Firing, it empties its clip: the reload comes by itself. Backup power's
    // rounds are under 0.)
    if (weapon.rounds_per_clip > 0 && (input.buttons & MoveInput::fire) == 0 &&
        std::abs(clip.rounds) < weapon.rounds_per_clip / 3) {
        input.buttons |= MoveInput::reload;
    }
    return input;
}

std::optional<Vec3> Bot::find_cover(const GameClient& client, const World& world, Vec3 enemy, bool& crouch) {
    const MoveState& me = client.predicted();
    const double step_up = client.character_stats().move.step_up;
    const Battlefield* field = client.config().battlefield ? &*client.config().battlefield : nullptr;
    return find_cover_spot(world, navigation_.get(), field, me.position, enemy, step_up, rng_, crouch,
                           body_size(client.self()));
}

void Bot::choose_powerup(const GameClient& client, double now) {
    const Battlefield& field = *client.config().battlefield;
    const MoveState& me = client.predicted();
    const double max_health = std::max(1.0, client.character_stats().max_health);
    const double health = double(client.self().health) / max_health;
    double ammo = 1;
    if (const WeaponDef* primary = weapon_in_slot(client.loadout(), primary_slot);
        primary != nullptr && primary->ammo > 0 && me.combat.weapons[primary_slot].reserve >= 0) {
        const WeaponState& w = me.combat.weapons[primary_slot];
        ammo = double(w.rounds + w.reserve) / double(primary->ammo * primary->rounds_per_clip);
    }
    const auto pickup_helps = [&](PickupKind kind, bool urgent) {
        const PickupDef& def = pickup_def(kind);
        const double h_need = urgent ? needs_health : 0.8;
        const double a_need = urgent ? needs_ammo : 0.7;
        return (def.health > 0 && health < h_need) || (def.ammo_clips > 0 && ammo < a_need);
    };
    if (pickup_ != 0) {
        const auto& pickups = client.pickups();
        const auto it = std::find_if(pickups.begin(), pickups.end(),
                                     [&](const net::PickupState& p) { return p.id == pickup_; });
        const bool still_useful =
            it != pickups.end() &&
            ((pickup_def(it->kind).health > 0 && health < 0.99) || (pickup_def(it->kind).ammo_clips > 0 && ammo < 0.99));
        if (!still_useful || now >= powerup_until_) {
            pickup_ = 0;
            next_powerup_ = now + 2;
        } else {
            powerup_spot_ = it->position;
        }
        return;
    }
    const auto& match = client.match();
    const auto station_alive = [&](size_t i) {
        return !match || i >= match->powerup_health.size() || match->powerup_health[i] > 0.0f;
    };
    if (powerup_ >= 0) {
        const PowerupStation& station = field.powerups[size_t(powerup_)];
        const bool broken = !station_alive(size_t(powerup_));
        const bool done = broken || ((station.health <= 0 || health >= patched_up) && (station.ammo <= 0 || ammo >= 0.99));
        if (done || now >= powerup_until_) {
            powerup_ = -1;
            next_powerup_ = now + (broken ? 0.5 : 10.0);
        }
        return;
    }
    if (now < next_powerup_) {
        return;
    }
    const bool urgent = health < needs_health || ammo < needs_ammo;
    // Check dropped pickups first (within dropped_reach if urgent, or nearby_pickup opportunistically).
    double best_distance = urgent ? powerup_reach : nearby_pickup;
    uint32_t best_pickup = 0;
    Vec3 best_pickup_pos;
    for (const net::PickupState& p : client.pickups()) {
        const double distance = horizontal_distance(p.position, me.position);
        const double max_range = pickup_helps(p.kind, true) ? dropped_reach
                                 : pickup_helps(p.kind, false) ? nearby_pickup
                                                               : 0.0;
        if (max_range > 0 && distance < std::min(best_distance, max_range) &&
            std::abs(p.position.y - me.position.y) < 10) {
            best_distance = distance;
            best_pickup = p.id;
            best_pickup_pos = p.position;
        }
    }
    // Check health and ammo droids when urgent; whichever is nearer wins.
    int best_station = -1;
    if (urgent) {
        for (size_t i = 0; i < field.powerups.size(); ++i) {
            if (!station_alive(i)) {
                continue;
            }
            const PowerupStation& station = field.powerups[i];
            const bool helps = (health < needs_health && station.health > 0) || (ammo < needs_ammo && station.ammo > 0);
            const double distance = horizontal_distance(station.position, me.position);
            if (helps && distance < best_distance && std::abs(station.position.y - me.position.y) < 15) {
                best_distance = distance;
                best_station = int(i);
                best_pickup = 0;
            }
        }
    }
    next_powerup_ = now + 0.5;
    if (best_pickup != 0) {
        pickup_ = best_pickup;
        powerup_spot_ = best_pickup_pos;
        powerup_until_ = now + 12;
    } else if (best_station >= 0) {
        powerup_ = best_station;
        // Beside it, on the side it comes from: the droid itself is solid.
        const PowerupStation& station = field.powerups[size_t(powerup_)];
        Vec3 away{me.position.x - station.position.x, 0, me.position.z - station.position.z};
        away = away.length() > 1e-3 ? away * (1 / away.length()) : Vec3{1, 0, 0};
        powerup_spot_ = station.position + away * std::min(1.2, station.radius * 0.5);
        powerup_until_ = now + powerup_patience;
    }
}

void Bot::update(GameClient& client, const World& world, double now) {
    GameClient::Controls controls;
    controls.yaw = client.predicted().yaw;
    if (!client.spawned()) {
        client.set_input(controls);
        return;
    }
    const auto& match = client.match();
    const bool in_match = match.has_value() && client.config().battlefield.has_value();
    const net::EntityState& self = client.self();
    if (self.life != Life::alive) {
        note_death(client);  // (its next loadout goes by it)
        // The post it asked for lost while it waited: another. (The server
        // holds a request until its post can be spawned at; one of Mos
        // Eisley's Imperials waited four and a half minutes for CP2.)
        if (requested_ && in_match && spawn_post_ >= 0 && size_t(spawn_post_) < match->posts.size() &&
            self.team != natives_team && match->posts[size_t(spawn_post_)].owner != self.team) {
            requested_ = false;
        }
        if (in_match && self.life == Life::waiting && !requested_ && match->phase != Phase::ended) {
            choose_spawn(client);
        }
        // A city battle's: its next life's part picked now (a pilot asks to
        // come back by its pad: docs/CITY_BATTLES.md, Part 5).
        if (!in_match && !requested_) {
            city_pilot_chosen_ = false;
            pilot_ = false;
            if (const auto& city = client.city_battle(); city && city->phase == CityPhase::live && self.pvp_side >= 0) {
                choose_city_pilot(client, true);
                // On foot: where it fell, with the loadout picked for it
                // (bug report 65: before, always its first).
                if (!pilot_) client.request_spawn(choose_loadout(client), city_fell_spawn);
                requested_ = true;
            }
        }
        objective_ = -1;
        powerup_ = -1;
        board_system_ = -1;
        leap_off_ = false;
        launch_dir_ = {};
        launch_done_ = false;
        hung_ = false;
        cover_.reset();
        retreat_until_ = 0;
        pickup_ = 0;
        slow_since_ = -1;  // a new life isn't stuck
        unstick_until_ = 0;
        target_ = 0;
        drop_route();
        vehicle_ = 0;
        stuck_since_ = undriven_since_ = hangar_since_ = boarded_since_ = board_idle_since_ = hover_since_ = -1;
        client.set_input(controls);
        return;
    }
    requested_ = false;
    last_death_ = BotDeath::none;  // (sent back to spawn alive, it wasn't killed)
    // In a city battle (docs/CITY_BATTLES.md, C4): flagged for a side with
    // one on, it fights for its side while that side fights; until then, or
    // with its side out, it stands.
    const auto& city = client.city_battle();
    const int city_side = in_match || !city ? -1 : self.pvp_side;
    const bool in_city = city_side >= 0 && city_side < city_battle_sides && city->phase == CityPhase::live &&
                         city->tickets[size_t(city_side)] > 0;
    route_budget_ = city ? city_route_budget : 0;
    if (city_side >= 0 && !in_city) {
        client.set_input(controls);
        return;
    }
    if (!in_match && !in_city && !client.recruiters().empty()) {
        go_to_recruiter(client, now);
        return;
    }

    // No grid given it (a player's client's bot, the site's captures): one of
    // its own. Without, it ran straight at its post, and stood against
    // Theed's walls jumping.
    if (in_city && !planner_ && (!navigation_ || navigation_ == own_grid_)) own_city_grid(client, world);
    if (in_city && !city_pilot_chosen_) choose_city_pilot(client, false);  // (its first life)
    if (client.predicted().vehicle < 0) hung_ = false;  // (on foot: its next flight a new one)
    if ((in_match || in_city) && client.predicted().vehicle >= 0) {
        ride(client, world, now);  // (a city battle's vehicles too: docs/CITY_BATTLES.md, Part 4)
        return;
    }
    const MoveState& me = client.predicted();
    // (Its shots leave from its own body's eyes: the server's, body_size.)
    const BodySize own_body = body_size(client.self());
    const Vec3 eye = me.position + Vec3{0, eye_height_of(me, own_body), 0};
    const Loadout& loadout = client.loadout();
    const double gravity = client.character_stats().move.gravity;
    static const WeaponDef unarmed;
    const WeaponDef* held = weapon_in_slot(loadout, me.combat.weapon);
    const WeaponDef& weapon = held != nullptr ? *held : unarmed;

    // Where to go.
    std::optional<Vec3> destination;
    int aboard_ship = -1;  // Orbital Assault: whose capital ship it's aboard on foot, or -1
    if (in_match) {
        if (objective_ < 0 || now >= next_objective_) {
            choose_objective(client, now);
        }
        // At the height of the post's console where the map gives it: the
        // floor the post is fought over, not a roof nearer its middle height.
        const CommandPost& post = client.config().battlefield->posts[size_t(objective_)];
        destination = post.position + offset_;
        if (post.console) {
            destination->y = post.console->y;
        }
        // Stage 11: in a flag mode the flags come first.
        chasing_flag_ = carrying_flag_ = escorting_ = false;
        if (const auto flag = flag_objective(client, &escorting_)) {
            destination = *flag;
            chasing_flag_ = true;
            if (const auto& m = client.match()) {
                carrying_flag_ = std::any_of(m->flags.begin(), m->flags.end(),
                                             [&](const FlagState& f) { return f.carrier == client.entity_id(); });
            }
        }
        if (carrying_flag_ || escorting_) {
            // Carrying a flag it runs for home: no detour for a power-up, a
            // vehicle (getting in drops the flag), cover or a fallback post.
            // Its escort keeps with it the same way.
            powerup_ = -1;
            pickup_ = 0;
            vehicle_ = 0;
            cover_.reset();
            retreat_until_ = 0;
        } else {
            choose_powerup(client, now);
        }
        if (powerup_ >= 0 || pickup_ != 0) {
            destination = powerup_spot_;
        }
        // Orbital Assault: on foot aboard a capital ship. The enemy's,
        // boarded from its hangar: to the systems inside, its shield generator
        // first (once in sight it's fired on as anything its side wants
        // destroyed: breach_). Its own: a pilot waiting in its hangar for a
        // ship (seek_pad, below), never off its edge for a post.
        // (Space Assault's boarders too; aboard its own ship there a bot
        // goes for its pads as ever.)
        if (const Battlefield& f = *client.config().battlefield; orbital(f) || f.is_space()) {
            aboard_ship = ship_at(f, me.position);
            if (f.is_space() && aboard_ship == int(self.team)) aboard_ship = -1;
            if (aboard_ship >= 0 && aboard_ship != self.team) {
                powerup_ = -1;
                pickup_ = 0;
                const int sys = boarding_target(client);
                if (sys != board_system_) {
                    board_system_ = sys;
                    // (Worked out for the battle, else the nearest it's in sight from.)
                    std::optional<Vec3> spot;
                    if (sys >= 0 && boarding_spots_ && size_t(sys) < boarding_spots_->size()) {
                        spot = (*boarding_spots_)[size_t(sys)];
                    }
                    if (sys >= 0 && !spot) spot = firing_spot(world, nullptr, f, sys, me.position, own_body.eye);
                    board_spot_ = sys >= 0 ? spot.value_or(f.destructibles[size_t(sys)].center)
                                           : capital_ship(f, aboard_ship)->at;
                }
                destination = board_spot_;
                // Done there (nothing left to fire on), or there long enough:
                // back to spawn, at a post on the ground, as a death (its
                // ticket spent; GameClient::redeploy). Boarders that stayed
                // drained their side into the enemy's ship (O5's second campaign).
                if (boarded_since_ < 0) boarded_since_ = now;
                if (sys >= 0) {
                    board_idle_since_ = -1;
                } else if (board_idle_since_ < 0) {
                    board_idle_since_ = now;
                }
                if (now - boarded_since_ > boarder_patience ||
                    (board_idle_since_ >= 0 && now - board_idle_since_ > boarder_idle_patience)) {
                    boarded_since_ = board_idle_since_ = now;  // (none held on the ground: a while longer)
                    if (const int ground = ground_post(f, *match, self.team); ground >= 0) {
                        client.redeploy(self.loadout, ground);
                        pilot_ = false;
                        mission_ = 0;
                        objective_ = -1;
                        vehicle_ = 0;
                        board_system_ = -1;
                        drop_route();
                    }
                }
            } else if (aboard_ship == self.team) {
                powerup_ = -1;
                pickup_ = 0;
                pilot_ = true;
                destination = capital_ship(f, self.team)->at;
                // No ship by now (every pad taken, or none its ship fits):
                // back to spawn, at a post on the ground (GameClient::redeploy).
                // Waiting there for good it never died, so never spawned
                // again, and its side drained into its hangar (the O5
                // campaign, its hangars misplaced by a simulator bug; every
                // pad taken would do the same).
                if (hangar_since_ < 0) hangar_since_ = now;
                if (now - hangar_since_ > hangar_patience) {
                    hangar_since_ = now;  // (none held on the ground: a while longer)
                    if (const int ground = ground_post(f, *match, self.team); ground >= 0) {
                        client.redeploy(self.loadout, ground);
                        pilot_ = false;
                        pad_ = -1;
                        objective_ = -1;
                        vehicle_ = 0;
                        drop_route();
                    }
                }
            }
            if (aboard_ship != self.team) hangar_since_ = -1;
            if (aboard_ship < 0 || aboard_ship == self.team) boarded_since_ = board_idle_since_ = -1;
        }
    }

    if (in_city) {
        destination = city_objective(client, now);
        // Boarded another side's capital ship (C9): to its systems inside.
        if (const auto spot = city_boarding(client, world, now)) destination = *spot;
    }

    // Whom to shoot: the nearest enemy in range and in sight (in a city
    // battle: anyone flagged for another side).
    // A gun Battlefront's bots fire at no one on foot (its rocket launchers,
    // AITargetPerson 0) goes on vehicles in range first; for people it takes
    // out its sidearm. (Ours fired rockets at whoever was nearest. 20 battles
    // each on Polis Massa, Utapau and Felucia: no change in who wins, and
    // rocket kills on people fall from about 22 a battle to 2-5.)
    const WeaponDef* primary = weapon_in_slot(loadout, primary_slot);
    const WeaponDef* sidearm = weapon_in_slot(loadout, sidearm_slot);
    const bool armor_gun = primary != nullptr && !primary->ai_people && sidearm != nullptr && !is_unarmed(*sidearm);
    // A tactical rocket that homes on vehicles (a super battle droid's wrist
    // rocket, bug report 105), one left and ready: vehicles in range first
    // too, for it (below, the tactical shot).
    const WeaponDef* tactical = weapon_in_slot(loadout, secondary_slot);
    const bool armor_tactical = tactical != nullptr && tactical->projectile == Projectile::missile &&
                                tactical->lock_on_range > 0 && me.combat.weapons[secondary_slot].rounds > 0 &&
                                now >= next_grenade_;
    // Blinded (a flashbang's, bug report 260): it sees no one to shoot and
    // nothing to mend or break through, and stumbles where it stands (at
    // the end). Before, a flashbang only whited out a screen it never reads.
    const bool blind = blinded(client);
    const GameClient::Remote* armor = nullptr;
    double armor_distance = skill_.fire_range;
    const GameClient::Remote* target = nullptr;
    double target_distance = skill_.fire_range;
    double nearest_any = std::numeric_limits<double>::max();
    const auto remotes = client.remotes();
    for (const GameClient::Remote& other : remotes) {
        const bool enemy = in_match  ? !client.config().battlefield->allied(self.team, other.team)
                           : in_city ? other.pvp_side >= 0 && other.pvp_side != city_side
                                     : other.actor_kind != 4;  // (out in the world, not a companion: its own walks beside it)
        if (!enemy || !other.alive() || blind) {
            continue;
        }
        const double distance = (other.state.position - me.position).length();
        if (!in_match && !in_city && distance < nearest_any) {
            nearest_any = distance;
            destination = other.state.position;
        }
        const Vec3 chest = other.state.position + Vec3{0, bot_aim_height(other), 0};
        if ((armor_gun || armor_tactical) && other.state.vehicle >= 0 && distance < armor_distance &&
            !world.raycast(eye, chest)) {
            armor_distance = distance;
            armor = &other;
        }
        if (distance < target_distance && !world.raycast(eye, chest)) {
            target_distance = distance;
            target = &other;
        }
    }
    if (armor != nullptr) {
        target = armor;
        target_distance = armor_distance;
    }
    // The gun for it (the launcher with no one in sight, ready for armor).
    const int gun = armor_gun && target != nullptr && target->state.vehicle < 0 ? sidearm_slot : primary_slot;
    // A blade first (a melee kit's, docs/JEDI.md: melee bots): its sidearm
    // for anyone further off than it charges (or none in sight), the blade
    // once someone on foot is near; a band between the two, so it doesn't
    // swap back and forth at its edge.
    const bool blade_main = primary != nullptr && primary->projectile == Projectile::melee && sidearm != nullptr &&
                            !is_unarmed(*sidearm) && sidearm->projectile != Projectile::melee;
    int hand = preferred_hand_slot(loadout);
    if (blade_main) {
        const double reach = melee_charge_range + (me.combat.weapon == primary_slot ? 3.0 : -5.0);
        hand = target != nullptr && target->state.vehicle < 0 && target_distance < reach ? primary_slot : sidearm_slot;
    }
    if (target == nullptr) {
        target_ = 0;
    } else if (target->id != target_) {
        target_ = target->id;
        target_since_ = now;
    }
    // Its way blocked by something that can be destroyed: with no one to
    // shoot, it shoots that.
    if (!in_match || target != nullptr || !destination || blind) {
        breach_ = -1;
    } else if (now >= next_breach_) {
        next_breach_ = now + 1;
        breach_ = find_breach(client, world, *destination, eye);
        if (breach_ < 0) {
            // Something its team wants destroyed, in sight and range.
            const auto& objects = client.config().battlefield->destructibles;
            double nearest = skill_.fire_range;
            for (size_t i = 0; i < objects.size() && i < match->destructibles.size(); ++i) {
                const auto& wanted = objects[i].attackers;
                if (match->destructibles[i] <= 0 ||
                    std::find(wanted.begin(), wanted.end(), self.team) == wanted.end()) {
                    continue;
                }
                const double distance = (objects[i].center - eye).length();
                const auto hit = world.raycast_hit(eye, objects[i].center);
                if (distance < nearest && (!hit || hit->destructible == int(i))) {
                    nearest = distance;
                    breach_ = int(i);
                }
            }
        }
    }
    if (in_match && breach_ >= 0 &&
        (size_t(breach_) >= match->destructibles.size() || match->destructibles[size_t(breach_)] <= 0)) {
        breach_ = -1;
    }
    // A city battle's boarder (C9): with no one to shoot, the system it's
    // after once in sight and range.
    if (in_city && target == nullptr && !blind && board_system_ >= 0 && client.city_fleet() != nullptr &&
        client.city_fleet()->alive(size_t(board_system_))) {
        const Destructible& d = client.city_fleet()->field().destructibles[size_t(board_system_)];
        if ((d.center - eye).length() < skill_.fire_range && clear_to_part(world, eye, d.center, d, board_system_)) {
            breach_ = board_system_;
        }
    }
    // A fusion cutter (Gadget = repair), as Battlefront II's engineers: with
    // no one to shoot and nothing it must do first (a flag, a droid, cover,
    // falling back, a ship), to something of its side's near by that's
    // damaged or destroyed, and once in reach it holds the cutter on it.
    std::optional<MendAim> mend;
    const bool mender = in_match && tactical != nullptr && tactical->projectile == Projectile::repair &&
                        target == nullptr && !blind && !chasing_flag_ && aboard_ship < 0 && !pilot_ && powerup_ < 0 &&
                        pickup_ == 0 && !cover_ && now >= retreat_until_ &&
                        !client.config().battlefield->is_space();
    const double mend_reach_now = tactical != nullptr ? std::max(1.0, tactical->cone_length) - 0.5 : 0;
    if (mender) {
        mend = choose_mend(client, eye, mend_reach_now, now);
    } else {
        mend_kind_ = MendKind::none;
    }
    const bool mend_in_reach = mend && mend->distance < mend_reach_now;
    if (mend) {
        breach_ = -1;
        destination = mend->stand;
    }
    bool use = false;
    // (Not after a flag: a soldier in a vehicle can't take one or carry it.)
    // In space, a ship before a fight: from its hangar a soldier sees enemy
    // fighters going by and stood shooting at them with its rifle (Felucia:
    // 18 of 32 stood in the hangar by empty fighters).
    // (Orbital Assault: so in its own capital ship's hangar. A pilot on the
    // ground goes for a landing pad its side holds, not a vehicle; none, it
    // fights on foot. Boarding the enemy's, it's after its systems.)
    const bool space = in_match && ((client.config().battlefield->is_space() && aboard_ship < 0) ||
                                    aboard_ship == int(self.team));
    const bool pad_pilot = in_match && pilot_ && aboard_ship < 0 && orbital(*client.config().battlefield);
    const bool city_pilot = in_city && pilot_;  // docs/CITY_BATTLES.md, Part 5: to its pad
    if ((in_match && aboard_ship >= 0 && !space) || mend) {
        vehicle_ = 0;
    } else if (((in_match && (target == nullptr || space || pad_pilot) && !chasing_flag_) ||
                in_city) &&
               powerup_ < 0 && pickup_ == 0) {
        // (A city battle's: one close by even in a fight, its towns being
        // full of enemies; out of one, any within a match's reach.)
        if (city_pilot) {
            vehicle_ = 0;  // (a ship, not a post's vehicle)
        } else if (in_city) {
            choose_city_vehicle(client, now, target != nullptr ? city_vehicle_reach_fighting : 40);
        } else if (!pad_pilot) {
            choose_vehicle(client, now);
        }
        if ((space || pad_pilot || city_pilot) && vehicle_ == 0) {
            if (const auto pad = seek_pad(client, now)) {
                destination = *pad;
            } else if (pad_pilot || city_pilot) {
                pilot_ = false;
            }
        }
        for (const net::VehicleState& v : client.vehicles()) {
            if (v.id != vehicle_) continue;
            destination = v.position;
            const auto classes = client.vehicle_classes();
            // (A landed ship's reach from its box as it stands, as the
            // server's use_vehicle measures it.)
            const bool landed = v.vehicle < classes.size() && classes[v.vehicle].kind == VehicleKind::flyer &&
                                (v.flags & net::VehicleState::flag_grounded) != 0;
            if (v.vehicle < classes.size() &&
                distance_to_vehicle(me.position + Vec3{0, 1.0, 0}, v.position, v.yaw, classes[v.vehicle], 0, 0,
                                    landed) < 2.0 &&
                now >= next_use_) {
                use_until_ = now + 0.1;  // a press: held a moment, then let go
                next_use_ = now + 0.5;
            }
        }
    } else {
        vehicle_ = 0;
    }

    // In a fight: cover to reload or when hurt; falling back badly hurt (no
    // droid to go to); now and then a roll aside.
    bool want_crouch = false;
    bool roll = false;
    if (in_match) {
        const double max_health = std::max(1.0, client.character_stats().max_health);
        const double health = double(self.health) / max_health;
        const WeaponState& clip = me.combat.weapons[me.combat.weapon];
        const bool reloading = me.combat.reload > 0 || clip.overheated ||
                               (weapon.rounds_per_clip > 0 && clip.rounds == 0);
        // There, it stays a while (from arriving); on the way, it gives up
        // after a few seconds.
        if (cover_ && !cover_reached_ && horizontal_distance(*cover_, me.position) < 0.6) {
            cover_reached_ = true;
            cover_until_ = now + cover_hold_;
        }
        if (cover_ && now >= cover_until_) {
            cover_.reset();
            next_cover_ = now + 4 + random() * 4;
        }
        if (!cover_ && !carrying_flag_ && !escorting_ && target != nullptr && now >= next_cover_ && powerup_ < 0 &&
            (reloading || health < 0.5)) {
            next_cover_ = now + 2;
            if (random() < skill_.cover) {
                const Vec3 enemy = target->state.position + Vec3{0, body_size(*target).eye, 0};
                if (auto spot = find_cover(client, world, enemy, cover_crouch_)) {
                    cover_ = spot;
                    cover_reached_ = false;
                    cover_until_ = now + 6;  // to get there
                    cover_hold_ = std::max(2.0, me.combat.reload) + 1.0 + random() * 2;
                }
            }
        }
        if (cover_) {
            destination = *cover_;
            want_crouch = cover_crouch_ && horizontal_distance(*cover_, me.position) < 1.0;
        } else if (!carrying_flag_ && !escorting_ && powerup_ < 0 && health < 0.3 && target != nullptr &&
                   retreat_until_ <= now) {
            retreat_until_ = now + 5 + random() * 3;
        }
        if (!cover_ && powerup_ < 0 && now < retreat_until_ && aboard_ship < 0) {
            // The nearest post its team holds that's further from the enemy.
            const Vec3 threat = target != nullptr ? target->state.position : me.position;
            const auto& posts = client.config().battlefield->posts;
            double best = std::numeric_limits<double>::max();
            for (size_t i = 0; i < posts.size() && i < match->posts.size(); ++i) {
                if (match->posts[i].owner == self.team &&
                    horizontal_distance(posts[i].position, threat) > horizontal_distance(me.position, threat) &&
                    horizontal_distance(posts[i].position, me.position) < best) {
                    best = horizontal_distance(posts[i].position, me.position);
                    destination = posts[i].position;
                }
            }
        }
        if (target != nullptr && !cover_ && now >= next_roll_) {
            next_roll_ = now + 2.5 + random() * 3;
            roll = random() < skill_.dodge && me.energy > 50 && me.grounded;
        }
    }

    // Movement in the world, then in the frame of where it faces.
    Vec3 move;
    double to_go = 0;
    double route_reach = 0;  // to where it's headed on its route
    if (destination) {
        // Over or under a post (on the hillside over Polis Massa's CP3, in
        // its cave) isn't there yet.
        double off_height = 0;
        if (in_match && powerup_ < 0 && pickup_ == 0 && !cover_ && !chasing_flag_ && aboard_ship < 0 && !pad_pilot &&
            !mend) {
            const CommandPost& post = client.config().battlefield->posts[size_t(objective_)];
            off_height = std::max({0.0, post.low - 0.5 - me.position.y, me.position.y - post.high});
        }
        to_go = horizontal_distance(*destination, me.position) + off_height;
        // Right onto a pickup or a flag, right behind cover; a flag carried,
        // into the middle of where it scores (some are slabs 0.2 m thin).
        const double stop = carrying_flag_ ? 0.1 : pickup_ != 0 || cover_ || chasing_flag_ ? 0.4 : 1.5;
        if (to_go > stop) {
            Vec3 toward = steer(me.position, *destination, now);
            // A city battle's boarder done aboard (city_boarding): its route
            // ends at the deck's edge in its hangar's mouth, short of the
            // spot out past it; on, off the edge.
            if (leap_off_ && stood_short(me.position, *destination)) toward = *destination;
            const Vec3 d{toward.x - me.position.x, 0, toward.z - me.position.z};
            route_reach = d.length();
            if (d.length() > 1e-3) {
                move = d * (pace_ / d.length());
            }
        }
    }
    const Vec3 route_move = move;
    if (now >= next_strafe_) {
        strafe_ = random() < 0.5 ? -1 : 1;
        next_strafe_ = now + 0.8 + random() * 1.5;
    }

    if (target != nullptr) {
        float aim_yaw = float(controls.yaw);
        float aim_pitch = float(controls.pitch);
        const bool has_arc = aim_at_target(eye, target->state.position, target->state.velocity, weapon, gravity,
                                           skill_.aim_error, now, aim_phase_, aim_yaw, aim_pitch,
                                           bot_aim_height(*target));
        controls.yaw = aim_yaw;
        controls.pitch = aim_pitch;
        controls.fire = has_arc && now - target_since_ >= skill_.reaction && (!armor_gun || me.combat.weapon == gun);
        // Now and then its tactical item: a grenade at someone close; a mine
        // or trap down in front of it, in the way of someone coming (not at
        // them: it would fall short anyway); a tactical shot (a tangle, a
        // flare) straight at them.
        const WeaponDef* thrown = weapon_in_slot(loadout, secondary_slot);
        // Held long enough to outlast the held gun's cooldown (a rifle's 0.166 s
        // between shots), once: the throw's own cooldown is longer.
        constexpr double throw_window = 0.35;
        // (Not mid-roll, staggered or blocking: it couldn't throw then.)
        const bool can_throw = !me.rolling() && me.stagger <= 0 && !me.blocking;
        if (thrown != nullptr && me.combat.weapons[secondary_slot].rounds > 0 && now >= next_grenade_ &&
            now - target_since_ >= skill_.reaction && can_throw) {
            if (thrown->trigger_radius > 0) {
                if (target_distance > 10 && target_distance < 30) {
                    throw_until_ = now + throw_window;
                    next_grenade_ = now + 10 + random() * 10;
                    grenade_pitch_ = -1.0 - thrown->shot_elevate;
                }
            } else if (thrown->projectile == Projectile::grenade) {
                const Vec3 feet = target->state.position - eye;
                if (target_distance > 8 && target_distance < 25) {
                    if (const auto lob = ballistic_pitch(thrown->bolt_speed, thrown->bolt_gravity * gravity,
                                                         std::hypot(feet.x, feet.z), feet.y)) {
                        throw_until_ = now + throw_window;
                        next_grenade_ = now + 6 + random() * 8;
                        grenade_pitch_ = *lob - thrown->shot_elevate;
                    }
                }
            } else if (target_distance > 5 && target_distance < thrown->bolt_speed * thrown->bolt_life * 0.8) {
                const Vec3 chest = target->state.position + Vec3{0, bot_aim_height(*target), 0} - eye;
                if (const auto arc = ballistic_pitch(thrown->bolt_speed, thrown->bolt_gravity * gravity,
                                                     std::hypot(chest.x, chest.z), chest.y)) {
                    throw_until_ = now + throw_window;
                    next_grenade_ = now + 6 + random() * 8;
                    grenade_pitch_ = *arc - thrown->shot_elevate;
                }
            }
        }
        if (now < throw_until_) {
            controls.secondary = true;
            controls.fire = false;
            controls.pitch = grenade_pitch_;
        }
        // (So a city battle's pilot for its pad: docs/CITY_BATTLES.md, Part 5.)
        if ((carrying_flag_ || ((escorting_ || city_pilot) && to_go > 6)) && move.length() > 0) {
            // A flag carrier runs for home: full pace, no sidestep. Someone
            // ahead (within 60 degrees of its way) it shoots on the run;
            // anyone else it turns its back on and sprints (sprinting is
            // forward only, and a shot ends it). An escort fallen behind its
            // spot catches up the same way; there, it fights.
            const double run_yaw = yaw_toward(move);
            const double off = std::remainder(double(controls.yaw) - run_yaw, 2 * std::numbers::pi);
            if (std::abs(off) > std::numbers::pi / 3) {
                controls.yaw = float(run_yaw);
                controls.pitch = 0;
                controls.fire = false;
                controls.secondary = false;
                throw_until_ = 0;
                controls.sprint = to_go > 5 && me.energy > 20;
            }
        } else {
            // Keep moving toward the objective while sidestepping. A gun
            // steadier planted (a droideka's), it stands to fire instead,
            // moving on between bouts.
            constexpr double bout = 5, between = 2;  // s
            if (has_arc && steadier_planted(loadout, me.combat.weapon) &&
                std::fmod(now - target_since_, bout + between) < bout) {
                move = {};
            } else {
                const double s = std::sin(controls.yaw), c = std::cos(controls.yaw);
                move = move * 0.6 + Vec3{c, 0, -s} * (strafe_ * 0.7);
            }
        }
        // A melee kit's bot closes on someone on foot (blade_rush_range), its
        // pistol out: sprinting while it has the stamina (no shots then: a
        // shot ends a sprint), else walking in shooting. Near, it draws the
        // blade (hand, above) and charges (below).
        if (blade_main && weapon.projectile != Projectile::melee && !carrying_flag_ && !escorting_ && !city_pilot &&
            target->state.vehicle < 0 && target_distance < blade_rush_range) {
            const Vec3 d{target->state.position.x - me.position.x, 0, target->state.position.z - me.position.z};
            const double flat = d.length();
            if (flat > 0.1) {
                const double s = std::sin(controls.yaw), c = std::cos(controls.yaw);
                move = d * (1.0 / flat) + Vec3{c, 0, -s} * (strafe_ * 0.25);
                if (me.energy > 20 && flat > 12) {
                    controls.yaw = float(yaw_toward(d));
                    controls.pitch = 0;
                    controls.sprint = true;
                    controls.fire = false;
                    controls.secondary = false;
                    throw_until_ = 0;
                    move = d * (1.0 / flat);
                }
            }
        }
        // A blade (docs/JEDI.md, J2): at someone near, it charges them and
        // fights by its combo, guarding when it sees their swing begin;
        // further off it goes its way.
        if (weapon.projectile == Projectile::melee && !carrying_flag_ && target_distance < melee_charge_range &&
            target->state.vehicle < 0) {
            const Vec3 d{target->state.position.x - me.position.x, 0, target->state.position.z - me.position.z};
            const double flat = d.length();
            const double stop = melee_stop_distance(weapon);
            controls.yaw = float(yaw_toward(d));
            controls.pitch = 0;
            const double s = std::sin(controls.yaw), c = std::cos(controls.yaw);
            move = flat > stop ? d * (1.0 / flat) : Vec3{};
            if (flat < stop + 0.5) {
                move = move + Vec3{c, 0, -s} * (strafe_ * 0.3);  // circling once there
            }
            const double roll_a = random(), roll_b = random();
            const MeleeTactics::Act act =
                melee_.step(me, weapon, flat, combo_attacking(target->state, foe_combo(client, *target)), skill_, now,
                            roll_a, roll_b);
            controls.fire = act.fire && now - target_since_ >= skill_.reaction;
            controls.block = act.block;
            controls.sprint = !act.block && flat > 6 && me.energy > 20;
            controls.secondary = false;
            throw_until_ = 0;
        }
    } else if (mend_in_reach) {
        // There: stood still, the cutter held on it (it mends every half
        // second it's held, on heat it never runs out of).
        const Vec3 d = mend->at - eye;
        controls.yaw = float(yaw_toward(d));
        controls.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)) - tactical->shot_elevate);
        controls.secondary = true;
        controls.fire = false;
        move = {};
    } else if (breach_ >= 0) {
        // At its middle, on the projectile's arc (a city battle's ship's, C9).
        const Battlefield& objects = in_city ? client.city_fleet()->field() : *client.config().battlefield;
        const Vec3 d = objects.destructibles[size_t(breach_)].center - eye;
        const auto arc = ballistic_pitch(weapon.bolt_speed, weapon.bolt_gravity * gravity, std::hypot(d.x, d.z), d.y);
        controls.yaw = yaw_toward(d);
        controls.pitch = arc.value_or(0) - weapon.shot_elevate;
        controls.fire = arc.has_value();
    } else {
        if (move.length() > 0) {
            controls.yaw = yaw_toward(move);
        }
        controls.sprint = to_go > (carrying_flag_ ? 5 : escorting_ ? 4 : 25) && pace_ >= 1;
        const WeaponState& clip = me.combat.weapons[me.combat.weapon];
        controls.reload = weapon.rounds_per_clip > 0 && std::abs(clip.rounds) < weapon.rounds_per_clip / 2;
    }

    // Not over a deadly edge: not with a sidestep in a fight (off the Death
    // Star's catwalks and bridges). Along its route alone, then, the other
    // way next sidestep. Its route cutting over one too (pushed off it, from
    // beside a ramp down, the straight way to its foot cuts over the
    // reactor's pit): standing, and a new route from there.
    // Looking further on at speed: sprinting, it slides on meters stopping
    // (down a ramp into the Death Star's thin death region by CP5).
    const double step_up = client.character_stats().move.step_up;
    const Battlefield* field = in_match ? &*client.config().battlefield : nullptr;
    const double speed = std::hypot(me.velocity.x, me.velocity.z);
    const double stopping = 1.5 + 0.2 * speed;
    const NavGrid* nav = in_match ? navigation_.get() : nullptr;
    RoutePlanner* const planner = planner_.get();
    if (over_edge(world, field, nav, planner, me.position, move, step_up, stopping)) {
        strafe_ = -strafe_;
        move = over_edge(world, field, nav, planner, me.position, route_move, step_up,
                         std::min(stopping, route_reach + 0.3))
                   ? Vec3{}
                   : route_move;
        if (move.length() == 0) {
            replan_at_ = now;
        }
    }

    // A jetpack (Projectile::jet, step_jetpack), as Battlefront II's jet
    // troopers and dark troopers. A hover pack: now and then in a fight up
    // and held there a moment, shooting down; up to where it's going when
    // that's well over it and near (a ledge, a roof). A jump pack: a leap at
    // someone 15 to 40 m off, or on along its way when that's long; never
    // where the leap would carry it over a deadly edge. Stuck, either (below).
    const WeaponDef* jetpack = tactical != nullptr && tactical->projectile == Projectile::jet ? tactical : nullptr;
    const double jet_fuel = 1.0 - double(me.combat.weapons[secondary_slot].heat);
    const bool jet_free = jetpack != nullptr && now >= next_jet_ && now >= jet_until_ && !carrying_flag_ &&
                          !mend_in_reach && now >= throw_until_ && me.vehicle < 0;
    if (jet_free && jetpack->jet_hover && jet_fuel > 0.7) {
        const double above = destination ? destination->y - me.position.y : 0.0;
        if (target != nullptr && now - target_since_ >= skill_.reaction && random() < 0.4) {
            jet_until_ = now + 1.0 + random() * 1.5;
            next_jet_ = now + 8 + random() * 8;
        } else if (target == nullptr && above > 2.5 && to_go < 15) {
            jet_until_ = now + std::min(2.5, 0.6 + above * 0.25);
            next_jet_ = now + 4;
        } else {
            next_jet_ = now + 1;
        }
    } else if (jet_free && !jetpack->jet_hover && jet_fuel >= jetpack->jet_fuel_min && me.grounded) {
        const double leap_reach = jetpack->jet_jump * 1.3;  // m (21: about 27)
        const bool at_foe = target != nullptr && target_distance > 15 && target_distance < 40 &&
                            target->state.vehicle < 0 && now - target_since_ >= skill_.reaction;
        const bool on_way = target == nullptr && to_go > 35 && move.length() > 0.5;
        Vec3 way = move;
        if (at_foe) way = Vec3{target->state.position.x - me.position.x, 0, target->state.position.z - me.position.z};
        if ((at_foe || on_way) && way.length() > 0.1 &&
            !over_edge(world, field, nav, planner, me.position, way, step_up, leap_reach)) {
            move = way * (1.0 / way.length());
            jet_until_ = now + 0.1;
            next_jet_ = now + 4 + random() * 6;
        } else {
            next_jet_ = now + 1;
        }
    }

    // Stuck against something: jump and sidestep for a moment; not over a
    // deadly edge, nor up beside one (straight on, then, if that's clear).
    const bool wants_to_move = move.length() > 0.1;
    if (wants_to_move && speed < 1.0 && me.grounded) {
        if (slow_since_ < 0) {
            slow_since_ = now;
        } else if (now - slow_since_ > 1.0) {
            unstick_until_ = now + 0.8;
            slow_since_ = -1;
            replan_at_ = now;  // the route may be wrong
        }
    } else {
        slow_since_ = -1;
    }
    if (now < unstick_until_) {
        const double s = std::sin(controls.yaw), c = std::cos(controls.yaw);
        const Vec3 aside = move + Vec3{c, 0, -s} * strafe_;
        constexpr double leap = 3;  // m a jump carries it
        if (!over_edge(world, field, nav, planner, me.position, move, step_up, leap)) {
            controls.jump = true;
            // (Over it on a jetpack: a hover pack's lift held a moment.)
            if (jetpack != nullptr && jetpack->jet_hover && jet_fuel > 0.4 && now >= jet_until_ && now >= throw_until_) {
                jet_until_ = now + 0.9;
            }
            if (!over_edge(world, field, nav, planner, me.position, aside, step_up, leap)) {
                move = aside;
            }
        }
    }
    // Out of anyone standing in it (make_room): stopped at one spot, two
    // stood drawn through each other. Not over a deadly edge for it, and
    // apart from the stuck check (a push into a wall isn't stuck).
    if (me.grounded && !me.rolling()) {
        const Vec3 room = make_room(client.entity_id(), me.position, remotes);
        if (room.length() > 1e-3 && !over_edge(world, field, nav, planner, me.position, room, step_up, 1.0)) {
            move = move + room * 1.5;
            if (move.length() > 1) move = move * (1 / move.length());
        }
    }

    const double s = std::sin(controls.yaw), c = std::cos(controls.yaw);
    const Vec3 forward{-s, 0, -c};
    const Vec3 right{c, 0, -s};
    controls.forward = std::clamp(move.dot(forward), -1.0, 1.0);
    controls.right = std::clamp(move.dot(right), -1.0, 1.0);
    if (jetpack != nullptr && now < jet_until_) {
        controls.secondary = true;
    }
    // A press crouches or stands still, rolls on the move: a roll aside in
    // a fight (strafing), else crouching behind low cover once there, and
    // standing up out of it.
    if (!me.crouch_held && !me.rolling()) {
        // A roll carries it on whatever it steers: at a run about 5 m (on at
        // RollSpeedFactor, slowing to a third), not the meter or two a
        // sidestep looks ahead. Not over a deadly edge, then: rolling aside
        // off Mustafar's walkway into the lava. 20 battles each on Mustafar,
        // Utapau and Polis Massa: falls (both sides, warmup aside) 10.8 ->
        // 8.3, 5.2 -> 4.3 and 4.0 -> 3.5 a battle; no change in who wins.
        const MoveParams& moving = client.character_stats().move;
        const double roll_reach = moving.run_speed * moving.roll_speed_factor * moving.roll_time * 2 / 3 + 0.5;
        if (roll && std::abs(controls.right) > 0.3 &&
            !over_edge(world, field, nav, planner, me.position, move, step_up, roll_reach)) {
            controls.crouch = true;
        } else if (want_crouch != me.crouched && std::hypot(controls.forward, controls.right) < 0.1) {
            controls.crouch = true;
        } else if (me.crouched && !want_crouch && !cover_) {
            controls.crouch = !(std::hypot(controls.forward, controls.right) > 0.1);  // stand before moving off
            if (controls.crouch) {
                controls.forward = controls.right = 0;
            }
        }
    }
    if (blind) {
        // Blinded: no shots, throws or hover-pack lift, no sprint; a stumble
        // where it's headed, at a third of its pace, till it sees again.
        controls.fire = controls.secondary = controls.sprint = false;
        controls.forward *= 0.3;
        controls.right *= 0.3;
    }
    controls.weapon = uint8_t(armor_gun ? gun : hand);  // a real weapon over fists
    controls.use = use || now < use_until_;
    client.set_input(controls);
}

void Bot::choose_vehicle(const GameClient& client, double now) {
    const auto classes = client.vehicle_classes();
    if (!client.config().battlefield) {
        choose_city_vehicle(client, now);
        return;
    }
    const auto& field = *client.config().battlefield;
    // m: a vehicle further off isn't worth the walk (ASSUMPTION); in space
    // every pilot walks to its hangar, from wherever on its ship it spawned
    // (Felucia's Separatists spawn decks away from theirs: 13 of 32 wandered
    // the corridors while fighters stood empty), up or down a deck or two.
    // (Aboard a capital ship in Orbital Assault, as in space.)
    const bool on_ship = field.aboard(client.predicted().position);
    const double look_reach = on_ship ? 250 : 40;
    const double look_rise = on_ship ? 40 : 12;
    const int team = client.self().team;
    if (team == natives_team) {
        return;  // Ewoks don't ride speeder bikes
    }
    // Still there, and still free for it.
    const auto free_seat = [&](const net::VehicleState& v) {
        if (!v.alive || v.vehicle >= classes.size()) return false;
        // Nothing to fight with (a turret whose guns aren't read yet): no use.
        const VehicleClass& cls = classes[v.vehicle];
        const bool armed = weapon_in_slot(cls.loadout, 0) != nullptr ||
                           std::any_of(cls.seats.begin(), cls.seats.end(), [](const VehicleSeat& s) {
                               return weapon_in_slot(s.loadout, 0) != nullptr;
                           });
        if (cls.kind == VehicleKind::turret && (!armed || field.aboard(v.position))) return false;
        const bool aboard = v.driver != 0 || std::any_of(v.gunners.begin(), v.gunners.end(),
                                                         [](uint32_t g) { return g != 0; });
        if (aboard && !field.allied(v.team, team)) return false;
        // In space a bot summons its own (seek_pad): the hangars' loaners are
        // the players' (docs/SHIPS.md), and a summoned ship is its owner's
        // to fly; an ally's transport's gunner seats are free to take.
        // (So aboard a capital ship in Orbital Assault, and any summoned
        // ship: one on a ground pad is its owner's too.)
        if (cls.kind == VehicleKind::flyer && (field.aboard(v.position) || v.owner != 0)) {
            if (v.owner == 0 || !field.allied(v.team, team)) return false;
            return std::find(v.gunners.begin(), v.gunners.end(), 0u) != v.gunners.end();
        }
        return v.driver == 0 || std::find(v.gunners.begin(), v.gunners.end(), 0u) != v.gunners.end();
    };
    if (vehicle_ != 0) {
        const auto it = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                     [&](const net::VehicleState& v) { return v.id == vehicle_; });
        if (it == client.vehicles().end() || !free_seat(*it) || now >= vehicle_until_) {
            vehicle_ = 0;
            next_vehicle_ = now + 5 + random() * 5;
        }
        return;
    }
    if (now < next_vehicle_) {
        return;
    }
    next_vehicle_ = now + 2 + random() * 2;
    // Players first (playnotes: a bot flew off with the ship you were going
    // for): the free vehicle nearest each player of its side on foot, and
    // any a player stands right by, aren't a bot's to take. (A player, not a
    // bot: the server marks its bots. They have appearances too now, and
    // every bot standing in a hangar held a fighter for the others: in
    // space, 3 of 32 a side flew while the rest stood by empty fighters.)
    std::vector<uint32_t> reserved;
    for (const GameClient::Remote& other : client.remotes()) {
        if (other.bot || other.actor_kind != 0 || !other.alive() || other.state.vehicle >= 0 ||
            !field.allied(team, other.team)) {
            continue;
        }
        uint32_t nearest = 0;
        double nearest_d = 45;  // m: further than that, they aren't going for it
        for (const net::VehicleState& v : client.vehicles()) {
            if (!free_seat(v) || std::abs(v.position.y - other.state.position.y) > 12.0) continue;
            const double d = horizontal_distance(v.position, other.state.position);
            if (d < 10) reserved.push_back(v.id);
            if (d < nearest_d) {
                nearest_d = d;
                nearest = v.id;
            }
        }
        if (nearest != 0) reserved.push_back(nearest);
    }
    // (A flyer on a ground battle's pad is worth a longer walk: Geonosis'
    // vultures stand 40 to 55 m from their posts' spawns, and none flew.)
    double best = 1e9;
    for (const net::VehicleState& v : client.vehicles()) {
        if (std::abs(v.position.y - client.predicted().position.y) > look_rise) continue;
        if (std::find(reserved.begin(), reserved.end(), v.id) != reserved.end()) continue;
        const double d = horizontal_distance(v.position, client.predicted().position);
        const bool pad_flyer = !field.aboard(v.position) && v.vehicle < classes.size() &&
                               classes[v.vehicle].kind == VehicleKind::flyer;
        if (free_seat(v) && d < best && d < (pad_flyer ? 75.0 : look_reach)) {
            best = d;
            vehicle_ = v.id;
        }
    }
    if (vehicle_ != 0) {
        vehicle_until_ = now + 4 + best / 3;  // walking there, and a little more
    }
}

// A city battle's (docs/CITY_BATTLES.md, Part 4): a free vehicle of its
// side within 40 m, now and then, the one nearest a player of its side left
// to them, as in a match.
void Bot::choose_city_vehicle(const GameClient& client, double now, double reach) {
    const auto classes = client.vehicle_classes();
    const int side = client.self().pvp_side;
    // (A capital ship's hangar's loaners, bug report 208, are left to
    // players, as a space battle's are: its pilots summon their stock.)
    const auto free_seat = [&](const net::VehicleState& v) {
        if (!v.alive || v.vehicle >= classes.size() || v.owner != 0 || v.team != side) return false;
        if (classes[v.vehicle].kind == VehicleKind::flyer) return false;
        return v.driver == 0 || std::find(v.gunners.begin(), v.gunners.end(), 0u) != v.gunners.end();
    };
    if (vehicle_ != 0) {
        const auto it = std::find_if(client.vehicles().begin(), client.vehicles().end(),
                                     [&](const net::VehicleState& v) { return v.id == vehicle_; });
        if (it == client.vehicles().end() || !free_seat(*it) || now >= vehicle_until_) {
            vehicle_ = 0;
            next_vehicle_ = now + 5 + random() * 5;
        }
        return;
    }
    if (now < next_vehicle_ || side < 0) return;
    next_vehicle_ = now + 2 + random() * 2;
    std::vector<uint32_t> reserved;
    for (const GameClient::Remote& other : client.remotes()) {
        if (other.bot || other.actor_kind != 0 || !other.alive() || other.state.vehicle >= 0 || other.pvp_side != side) {
            continue;
        }
        for (const net::VehicleState& v : client.vehicles()) {
            if (free_seat(v) && horizontal_distance(v.position, other.state.position) < 45) reserved.push_back(v.id);
        }
    }
    double best = reach;  // m (ASSUMPTION, 40: a match's)
    for (const net::VehicleState& v : client.vehicles()) {
        if (!free_seat(v) || std::abs(v.position.y - client.predicted().position.y) > 12) continue;
        if (std::find(reserved.begin(), reserved.end(), v.id) != reserved.end()) continue;
        const double d = horizontal_distance(v.position, client.predicted().position);
        if (d < best) {
            best = d;
            vehicle_ = v.id;
        }
    }
    if (vehicle_ != 0) vehicle_until_ = now + 4 + best / 3;
}

std::optional<Vec3> Bot::seek_pad(GameClient& client, double now) {
    const HangarPlan* plan = client.hangar_plan();
    // (A city battle's: its PvP side's, from the world's pads near it.)
    const bool city = !client.config().battlefield && client.city_battle().has_value();
    const int team = city ? client.self().pvp_side : client.self().team;
    if (plan == nullptr || team < 0 || team > (city ? city_battle_sides - 1 : 1)) return std::nullopt;
    if (ship_role_ < 0) ship_role_ = int(std::find(ship_roles.begin(), ship_roles.end(), bot_ship_role(random())) -
                                         ship_roles.begin());
    const MoveState& me = client.predicted();
    const auto classes = client.vehicle_classes();
    // Its role's ship must fit (a transport needs the side's large pad).
    const auto stock = city ? world_stock_ship_class(classes, team, ship_roles[size_t(ship_role_)])
                            : stock_ship_class(*client.config().battlefield, team, ship_roles[size_t(ship_role_)]);
    if (!stock) return std::nullopt;
    const VehicleClass& mine = classes[size_t(*stock)];
    // Aboard its side's capital ship over a city (Part 6): its hangar's pads;
    // on the ground, a starport's.
    const bool aboard = city && std::any_of(client.city_ships().begin(), client.city_ships().end(),
                                            [&](const CityShip& s) { return s.ship.contains(me.position); });
    // A city battle's pad out of reach (its route ends where it can't
    // summon, and it stands there), or not got to in time: another, that
    // one left alone a good while (it was picked again, the nearest, and
    // two pilots stood in a corner of the wall round the yard of Theed's
    // that's in for the rest of the battle).
    constexpr double pad_shunned = 300;  // s
    if (city) {
        std::erase_if(pads_out_of_reach_, [&](const auto& out) { return now >= out.second; });
        if (pad_ >= 0 && size_t(pad_) < plan->pads.size()) {
            const ShipPad& pad = plan->pads[size_t(pad_)];
            const auto end = stood_short(me.position, pad.position);
            if (now >= pad_until_ ||
                (end && horizontal_distance(*end, pad.position) >= 0.5 * std::min(pad.half_width, pad.half_length))) {
                pads_out_of_reach_.push_back({pad.position, now + pad_shunned});
                pad_ = -1;
            }
        }
    }
    const auto taken = [&](const ShipPad& pad) {
        if (city && (pad.team >= 0) != aboard) return true;
        if (city && pad.team < 0 && !city_pad_in_reach(*client.city_battle(), pad.position)) return true;
        if (city && std::any_of(pads_out_of_reach_.begin(), pads_out_of_reach_.end(), [&](const auto& out) {
                return horizontal_distance(out.first, pad.position) < 1 && std::abs(out.first.y - pad.position.y) < 2;
            })) {
            return true;
        }
        // Another side's (a ground pad, Orbital Assault's: its post's holder's; a city ship's hangar's, its side's).
        const int owner = city ? (pad.team >= 0 ? pad.team : team)
                          : pad.post < 0 ? pad.team
                          : client.match() && size_t(pad.post) < client.match()->posts.size()
                              ? int(client.match()->posts[size_t(pad.post)].owner)
                              : -1;
        if (owner != team || !ship_fits_pad(mine, pad)) return true;
        return std::any_of(client.vehicles().begin(), client.vehicles().end(), [&](const net::VehicleState& v) {
            return v.alive && v.vehicle < classes.size() && pad_blocked(pad, classes[v.vehicle], v.position);
        });
    };
    if (pad_ >= 0 && (size_t(pad_) >= plan->pads.size() || taken(plan->pads[size_t(pad_)]) || now >= pad_until_)) {
        pad_ = -1;
    }
    if (pad_ < 0) {
        // The nearest free one on its deck (pilots spawn decks away on some
        // ships: within reach of the walk to the hangar, as choose_vehicle's).
        // (A city battle's: any near the battle, on the planet's ground.)
        double best = city ? std::numeric_limits<double>::max() : 250;
        for (size_t i = 0; i < plan->pads.size(); ++i) {
            const ShipPad& pad = plan->pads[i];
            if (((!city || aboard) && std::abs(pad.position.y - me.position.y) > 40) || taken(pad)) continue;
            const double d = horizontal_distance(pad.position, me.position);
            if (d < best) {
                best = d;
                pad_ = int(i);
            }
        }
        if (pad_ < 0) {
            // None its role's ship fits free (a transport's large pads are
            // few, and one stood waiting forever): another role next time.
            // (ship_roles' last is the transport.)
            ship_role_ = int(random() * double(ship_roles.size() - 1)) % int(ship_roles.size() - 1);
            return std::nullopt;
        }
        pad_until_ = now + 8 + best / 3;  // walking there, and a little more
    }
    const ShipPad& pad = plan->pads[size_t(pad_)];
    if (horizontal_distance(pad.position, me.position) < 0.5 * std::min(pad.half_width, pad.half_length) &&
        now >= next_summon_) {
        client.summon_ship(summon_stock_base + ship_role_);
        next_summon_ = now + 2;
    }
    return pad.position;
}

void Bot::ride(GameClient& client, const World& world, double now) {
    GameClient::Controls controls;
    const MoveState& me = client.predicted();
    controls.yaw = me.yaw;
    vehicle_ = 0;  // in
    const auto classes = client.vehicle_classes();
    // In a match its battlefield's; in a city battle (docs/CITY_BATTLES.md,
    // Part 4) there's none: its enemies are those flagged for another side,
    // its objective a post city_objective picks, and it keeps to the area.
    static const Battlefield no_field;
    static const MatchState no_match;
    const bool in_city = !client.config().battlefield && client.city_battle().has_value();
    const auto& field = client.config().battlefield ? *client.config().battlefield : no_field;
    const auto& match = client.match() ? *client.match() : no_match;
    const net::EntityState& self = client.self();
    const auto hostile = [&](const GameClient::Remote& other) {
        return in_city ? other.pvp_side >= 0 && other.pvp_side != self.pvp_side : !field.allied(self.team, other.team);
    };
    const auto battle_center = [&] { return in_city ? client.city_battle()->center : field.center(); };
    const auto objective_at = [&]() -> Vec3 {
        if (in_city) return city_objective(client, now);
        if (objective_ < 0 || now >= next_objective_) choose_objective(client, now);
        return objective_ >= 0 ? field.posts[size_t(objective_)].position + offset_ : field.center();
    };
    // Where a flyer may go: a match's flyable; a city battle's area and
    // city_flight_margin round it.
    const auto may_fly = [&](Vec3 p) {
        if (!in_city) return flyable(field, world, p);
        const CityBattleState& city = *client.city_battle();
        return std::hypot(p.x - city.center.x, p.z - city.center.z) <= city.area_radius + city_flight_margin;
    };
    // A city battle's capital ships (their team their side) and its side's own.
    const CityFleet* city_fleet = in_city ? client.city_fleet() : nullptr;
    const CapitalShip* city_home = city_fleet != nullptr ? capital_ship(city_fleet->field(), self.pvp_side) : nullptr;
    // The ships a flyer may be inside: a city battle's, Orbital Assault's.
    const Battlefield& ships_field = city_fleet != nullptr ? city_fleet->field() : field;
    if (me.grounded) hover_since_ = -1;  // (sat down: not hanging anywhere)
    const VehicleClass& cls = classes[size_t(me.vehicle)];
    const VehicleSeat* seat = vehicle_seat(cls, me.seat);
    const net::VehicleState* riding = nullptr;
    for (const net::VehicleState& v : client.vehicles()) {
        if (v.driver == self.id || std::find(v.gunners.begin(), v.gunners.end(), self.id) != v.gunners.end()) {
            riding = &v;
        }
    }
    const Vec3 at = riding != nullptr && seat != nullptr ? riding->position : me.position;
    const double heading = riding != nullptr && seat != nullptr ? riding->yaw : me.yaw;
    MoveState frame = me;
    frame.position = at;
    frame.yaw = float(heading);
    const Vec3 eye = seat != nullptr ? seat_muzzle(frame, *seat) : vehicle_muzzle(frame, cls);
    const Loadout& loadout = seat != nullptr ? seat->loadout : cls.loadout;
    static const WeaponDef unarmed;
    const WeaponDef* held = weapon_in_slot(loadout, me.combat.weapon);
    const WeaponDef& weapon = held != nullptr ? *held : unarmed;
    const double gravity = client.character_stats().move.gravity;
    bool leave = false;
    bool at_post = false;  // a ground driver at the post it's after: out, to capture it on foot

    // Whom to shoot: the nearest enemy in range and in sight (drivers too:
    // their vehicles take the hits). `target` points into `remotes`, which
    // is a copy: it must outlive the loop (it was a temporary, gone when the
    // loop ended, and its target read freed memory: swbfo_balance crashed).
    const GameClient::Remote* target = nullptr;
    double target_distance = std::max(skill_.fire_range, weapon.ai_range > 0 ? weapon.ai_range : weapon.bolt_speed * weapon.bolt_life);
    const std::vector<GameClient::Remote> remotes = client.remotes();
    // A flyer only within 250 m (Battlefront's MaxRange for the ground
    // vehicles' cannons) from a ground vehicle (turrets and flyers are made
    // for it): their bolts reach 600 m, and on Endor bots on speeder bikes
    // shot A-wings out of the sky half a kilometer up.
    constexpr double ground_to_air_range = 250;
    const auto flying = [&](const GameClient::Remote& other) {
        return other.state.vehicle >= 0 && size_t(other.state.vehicle) < classes.size() &&
               classes[size_t(other.state.vehicle)].kind == VehicleKind::flyer;
    };
    const bool blind = blinded(client);  // (a flashbang's: bug report 260)
    for (const GameClient::Remote& other : remotes) {
        if (!hostile(other) || !other.alive() || blind) continue;
        const double distance = (other.state.position - at).length();
        if (cls.kind != VehicleKind::flyer && cls.kind != VehicleKind::turret && distance > ground_to_air_range &&
            flying(other)) {
            continue;
        }
        if (distance < target_distance && !world.raycast(eye, other.state.position + Vec3{0, bot_aim_height(other), 0})) {
            target_distance = distance;
            target = &other;
        }
    }
    if (target == nullptr) {
        target_ = 0;
    } else if (target->id != target_) {
        target_ = target->id;
        target_since_ = now;
    }
    float aim_yaw = float(heading), aim_pitch = 0;
    bool in_arc = false;
    if (target != nullptr) {
        in_arc = aim_at_target(eye, target->state.position, target->state.velocity, weapon, gravity,
                               skill_.aim_error, now, aim_phase_, aim_yaw, aim_pitch, bot_aim_height(*target));
    }

    if (seat != nullptr) {
        // A gunner: its look is the guns'; it fires once they bear.
        controls.yaw = target != nullptr ? aim_yaw : float(heading);
        controls.pitch = aim_pitch;
        if (target != nullptr) {
            const double off = wrap_angle(double(aim_yaw) - heading);
            controls.fire = in_arc && now - target_since_ >= skill_.reaction && off >= seat->yaw_min &&
                            off <= seat->yaw_max;
        }
        // No one driving for a while: out, to find something better.
        const bool driven = riding != nullptr && riding->driver != 0;
        undriven_since_ = driven ? -1 : (undriven_since_ < 0 ? now : undriven_since_);
        leave = undriven_since_ >= 0 && now - undriven_since_ > 8;
    } else if (cls.kind == VehicleKind::turret) {
        // Manning a turret: it turns on the nearest enemy and fires once its
        // guns bear; nothing to shoot for a while, it goes back to the fight.
        controls.yaw = target != nullptr ? aim_yaw : me.yaw;
        controls.pitch = aim_pitch;
        if (target != nullptr) {
            const double off = wrap_angle(double(aim_yaw) - double(me.yaw));
            controls.fire = in_arc && now - target_since_ >= skill_.reaction && off >= cls.yaw_min - 0.05 &&
                            off <= cls.yaw_max + 0.05;
        }
        undriven_since_ = target != nullptr ? -1 : (undriven_since_ < 0 ? now : undriven_since_);
        leave = undriven_since_ >= 0 && now - undriven_since_ > 20;
    } else if (cls.kind == VehicleKind::flyer && !in_city && orbital(field) && orbital_flight(client, world, now)) {
        return;  // (Orbital Assault: out of its hangar, boarding, or at the enemy's systems; controls set)
    } else if (cls.kind == VehicleKind::flyer && in_city && city_fleet != nullptr && city_home != nullptr && !hung_ &&
               leave_hangar(client, world, city_fleet->field(), *city_home,
                            city_hangar_out(*city_home, client.city_battle()->center), now)) {
        // (A city battle's: out of its own capital ship's hangar first, as
        // Space and Orbital Assault's pilots. Bug report 219: taken off as
        // over the town, it climbed for the ground's clearance, read off the
        // ship's top deck over the hangar, into the hangar's ceiling, and
        // hung there under it for good. Controls set.)
        return;
    } else if (cls.kind == VehicleKind::flyer && in_city && mission_ == 1 && city_board_flight(client, world, now)) {
        return;  // (a city battle's boarder, C9: into another side's capital ship's hangar; controls set)
    } else if (cls.kind == VehicleKind::flyer && !field.is_space()) {
        // Over a ground battle (Geonosis' gunships and starfighters): up off
        // its pad, then well above the ground to the fight, diving on an
        // enemy in strafing runs (another flyer first, then a vehicle, then
        // anyone), pulling up before the ground and breaking away once past,
        // and turning back before the battlefield's edge. With no one about,
        // it circles its objective. (ASSUMPTION: the heights and distances.)
        // (The ground itself can't be flown into: a flyer skims over it,
        // simulate_flyer. What's on it can: buildings, rocks, walkers.)
        constexpr double cruise = 40;      // m over the ground, getting about
        constexpr double clearance = 5;    // m it keeps over the ground ahead, diving or not
        constexpr double pull_up = 40;     // m from what it dives on: up and away
        constexpr double dive_from = 250;  // m (flat) out from it: down on it
        // The ground: from well over it (a mesa's top counts), but inside a
        // capital ship from where it is, its deck (from over it, the ship's
        // own top deck over a hangar passed for the ground, and it climbed
        // for its clearance into the hangar's ceiling: bug report 219).
        const bool in_ship = ship_at(ships_field, me.position) >= 0;
        const double look_from = in_ship ? 1.0 : 150.0;
        const auto ground = [&](double x, double z) { return world.ground_at(x, z, me.position.y + look_from, 0).height; };
        const Vec3 flat_fwd{-std::sin(double(me.yaw)), 0, -std::cos(double(me.yaw))};
        const Vec3 flat_right{-flat_fwd.z, 0, flat_fwd.x};
        const double span = cls.radius();  // half its width: a gunship's wings caught what its middle missed
        // Up in a capital ship and getting nowhere there (against its walls
        // or ceiling) for a while: hung, out, on foot, for another ship or
        // the fight aboard (bug report 219: TIEs hung under a hangar's
        // ceiling for minutes).
        if (!in_ship || me.grounded) {
            hover_since_ = -1;
        } else if (hover_since_ < 0 || (me.position - hover_from_).length() > ship_hang_reach) {
            hover_since_ = now;
            hover_from_ = me.position;
        }
        if (hover_since_ >= 0 && now - hover_since_ > ship_hang_patience) hung_ = true;
        if (!in_ship && !me.grounded) hung_ = false;  // (out of the ship after all: flying on)
        if (me.grounded) {
            if (grounded_since_ < 0) grounded_since_ = now;
            break_off_until_ = 0;
            if (hung_) {
                leave = true;  // (down from where it hung: out, on foot)
            } else {
                controls.jump = true;  // taking off: it lifts straight up, then away
                controls.forward = 1;
                leave = now - grounded_since_ > 8;  // it won't lift: out, to fight on foot
            }
        } else if (hung_) {
            // Down to the deck first, then out (bug report 264): a pilot gets
            // out landed or just off the floor, never up in the air (the
            // server's "Land to get out"), so the use button alone, up under
            // a hangar's roof, did nothing, and Republic, Imperial and
            // Separatist pilots hung under theirs over Mos Espa for up to 12
            // minutes, their gunners with them. Throttled back and nose down,
            // headed for the hangar's middle (open deck) until near it, then
            // landing (as the crouch button: down, slowing, near enough over
            // the floor, simulate_flyer); out once low enough to be let out.
            const CapitalShip* ship = capital_ship(ships_field, ship_at(ships_field, me.position));
            const double floor = world.ground_at(me.position.x, me.position.z, me.position.y + 0.5, 1.5).height;
            const double up = me.position.y - floor;
            Vec3 to = ship != nullptr ? ship->at - me.position : Vec3{};
            to.y = 0;
            controls.yaw = to.length() > 15 ? float(yaw_toward(to)) : me.yaw;
            controls.forward = -1;
            controls.crouch = up <= cls.takeoff_height + 12.0;
            controls.pitch = controls.crouch ? 0.0 : -0.9;
            leave = up <= cls.takeoff_height + 2.0;
        } else {
            grounded_since_ = -1;
            const GameClient::Remote* prey = nullptr;
            double prey_score = 1200;  // m: further than that, it patrols
            for (const GameClient::Remote& other : remotes) {
                if (!hostile(other) || !other.alive()) continue;
                double weight = 1.0;
                if (other.state.vehicle >= 0 && size_t(other.state.vehicle) < classes.size()) {
                    weight = classes[size_t(other.state.vehicle)].kind == VehicleKind::flyer ? 0.5 : 0.67;
                }
                const double score = (other.state.position - me.position).length() * weight;
                if (score < prey_score) {
                    prey_score = score;
                    prey = &other;
                }
            }
            // A city battle's (C9, step 3): a striker's (or a boarder's with no
            // ship to board, as Orbital Assault's), or with no one near any
            // pilot's, another side's capital ship's system its shield no
            // longer covers, gone for as if it were a flyer hanging still (the
            // nearest of its part's bounds).
            GameClient::Remote mark;
            int mark_part = -1;
            if (in_city && (mission_ != 0 || prey == nullptr || prey_score > city_mark_reach)) {
                if (const auto m = city_ship_mark(client, me.position)) {
                    mark_part = m->first;
                    mark.state.position = m->second - Vec3{0, 1.2, 0};
                    prey = &mark;
                }
            }
            const bool marking = mark_part >= 0;
            if (marking) {
                // (Still: no reaction to it, and target_ left as what it sees.)
            } else if (prey == nullptr) {
                target_ = 0;
            } else if (prey->id != target_) {
                target_ = prey->id;
                target_since_ = now;
            }
            Vec3 goal;
            bool diving = false;
            double prey_distance = 1e9;
            if (prey != nullptr && now >= break_off_until_) {
                const Vec3 point = prey->state.position + Vec3{0, bot_aim_height(*prey), 0};
                prey_distance = (point - eye).length();
                goal = point + prey->state.velocity * (prey_distance / std::max(1.0, weapon.bolt_speed));
                // Another flyer, up: chased straight in, as in space (no
                // runs: breaking off and turning in, two fighters flew
                // side by side breaking off forever).
                const bool airborne = marking || (prey->state.vehicle >= 0 && size_t(prey->state.vehicle) < classes.size() &&
                                                  classes[size_t(prey->state.vehicle)].kind == VehicleKind::flyer &&
                                                  prey->state.position.y - ground(prey->state.position.x, prey->state.position.z) > 8);
                const Vec3 to = point - eye;
                const Vec3 flat_to{to.x, 0, to.z};
                const double facing = flat_to.length() > 1e-6 ? (flat_fwd.x * to.x + flat_fwd.z * to.z) / flat_to.length() : 1;
                // Down on it only headed its way: otherwise round onto it,
                // high; behind it and too near to come round onto (inside
                // half again its turn's radius: a vulture's is 95 m), out
                // for room first, long enough to come round.
                const double turn_radius = std::max(me.velocity.length(), cls.min_speed) / std::max(0.2, cls.turn_rate);
                if (airborne) {
                    diving = true;
                } else if (horizontal_distance(goal, me.position) > dive_from || facing < 0.8) {
                    goal.y = std::max(goal.y, ground(goal.x, goal.z) + cruise);
                    if (facing < 0 && prey_distance < 1.5 * turn_radius) {
                        break_off_until_ = now + 2.0 / std::max(0.2, cls.turn_rate) + random();
                    }
                } else {
                    diving = true;
                }
                // About to fly into it: up and away, round for another.
                // (A ship's system: well short of its hull.)
                if (diving && prey_distance < (marking ? city_mark_pull_up : airborne ? 25.0 : pull_up)) {
                    break_off_until_ = now + 2.5 + random();
                    diving = false;
                }
            }
            if (!diving) {
                if (now < break_off_until_) {
                    goal = me.position + flat_fwd * 250.0;  // straight on, climbing
                    // (By a ship's system, up there: on up, not down to cruise.)
                    goal.y = marking ? me.position.y + 30 : ground(goal.x, goal.z) + cruise + 15;
                } else if (prey == nullptr) {
                    // Round its objective, a lap of 120 m out.
                    const Vec3 post = objective_at();
                    const double round = std::atan2(me.position.x - post.x, me.position.z - post.z) + 0.6;
                    goal = post + Vec3{std::sin(round), 0, std::cos(round)} * 120.0;
                    goal.y = ground(goal.x, goal.z) + cruise;
                }
            }
            // The battlefield's edge ahead: back toward its middle.
            const double speed = std::max(me.velocity.length(), cls.min_speed);
            // (Orbital Assault's flyers have the sky round the battlefield too, inside the terrain: flyable.)
            // (Not on its way to a ship's system: the ships hang beyond the area.)
            if (!marking && (!may_fly(me.position + flat_fwd * std::max(150.0, speed * 4)) || !may_fly(me.position))) {
                goal = battle_center();
                goal.y = ground(goal.x, goal.z) + cruise;
                diving = false;
            }
            const Vec3 d = goal - eye;
            controls.yaw = float(std::atan2(-d.x, -d.z));
            double pitch = std::atan2(d.y, std::max(1.0, std::hypot(d.x, d.z)));
            float aim_yaw_at = float(controls.yaw), aim_pitch_at = float(pitch);  // where its guns should point
            if (diving && aim_at_target(eye, prey->state.position, prey->state.velocity, weapon, gravity,
                                        skill_.aim_error, now, aim_phase_, aim_yaw_at, aim_pitch_at,
                                        bot_aim_height(*prey))) {
                controls.yaw = aim_yaw_at;
                pitch = aim_pitch_at;
            }
            // Never lower than its clearance over the ground of the next
            // three seconds of its way (diving no steeper than leaves it
            // that over the ground a moment on), and up over whatever's in it.
            // Diving, only the ground short of what it dives on: a rise
            // beyond (Geonosis' mesas) kept its nose up all the way in, and
            // it pulls up before it gets there.
            const double reach = diving ? std::max(0.0, horizontal_distance(goal, me.position) - pull_up) : 1e9;
            // (Under its wingtips too, and the wider it is the higher: its
            // middle skims the ground, but its wings meet a slope.)
            double need = -1e9;
            for (const double t : {0.0, 0.5, 1.0, 2.0, 3.0}) {
                const Vec3 p = me.position + flat_fwd * std::min(speed * t, reach);
                for (const double side : {-span, 0.0, span}) {
                    const Vec3 q = p + flat_right * side;
                    need = std::max(need, ground(q.x, q.z) + clearance + 0.5 * span);
                }
            }
            // What it would fly into on its way to a heading: its path
            // there flown ahead a few seconds (turning and pitching at its
            // rates: on a straight line to where it was turning, a gunship
            // swung its side into a spire on the way), swept by its middle,
            // wingtips and nose (its hull reaches its radius out round its
            // middle: a climb that cleared a mesa's edge by its middle caught
            // it by its nose), further ahead the slower its nose comes up (a
            // gunship's 0.8 a second flew it into the rocks by its pad). Not
            // the ground (a flyer skims over it) nor anything gentle enough
            // to skim (a mesa's top, from above), but a wall, a rock's face,
            // a spire. (Not ground_at's height for the ground: it counts a
            // mesa's top, and its cliff, under that, passed for ground.)
            const Heightfield& terrain = world.terrain();
            const double look = std::min(250.0, speed * (1.5 + 1.0 / std::max(0.3, cls.pitch_rate))) + span;
            // (From its hull's middle, not its guns, and along its belly
            // too: a gunship's hangs 2.7 m under it, and caught a wall's
            // top by Geonosis' cp3 pad that its middle cleared.)
            const Vec3 middle = me.position + Vec3{0, 0.5 * (cls.bounds_min.y + cls.bounds_max.y), 0};
            const double belly = std::max(0.5, 0.5 * (cls.bounds_max.y - cls.bounds_min.y));
            const double wide = span + std::max(3.0, 0.5 * span);  // and a margin: its way's only foreseen
            const auto blocked = [&](double to_yaw, double to_up) -> std::optional<World::RayHit> {
                constexpr double step = 0.25;  // s
                double yaw = double(me.yaw), up = double(me.pitch);
                Vec3 at = middle;
                for (double flown = 0; flown < look;) {
                    yaw += std::clamp(wrap_angle(to_yaw - yaw), -cls.turn_rate * step, cls.turn_rate * step);
                    up += std::clamp(to_up - up, -cls.pitch_rate * step, cls.pitch_rate * step);
                    const Vec3 dir = aim_direction(float(yaw), float(up));
                    const double leg = std::min(speed * step, look - flown);
                    const Vec3 next = at + dir * leg;
                    flown += leg;
                    const Vec3 side{std::cos(yaw), 0, -std::sin(yaw)}, front{-std::sin(yaw), 0, -std::cos(yaw)};
                    const Vec3 down{0, belly, 0};
                    // Out from its middle to each edge, then on along its way
                    // (an edge's ray starts a radius and more out: by a
                    // wall, behind its face, and saw nothing).
                    const auto wall = [&](Vec3 a, Vec3 b) -> std::optional<World::RayHit> {
                        const auto hit = world.raycast_hit(a, b, blocks_vehicles);
                        if (!hit) return std::nullopt;
                        const Vec3 at_hit = a + (b - a) * hit->t;
                        if (hit->normal.y > 0.57 || at_hit.y <= terrain.height_at(at_hit.x, at_hit.z) + 1.5) return std::nullopt;
                        return hit;
                    };
                    for (const Vec3 off : {Vec3{}, side * wide, side * -wide, front * wide - down, Vec3{} - down}) {
                        if (off.length() > 0) {
                            if (const auto hit = wall(at, at + off)) return hit;
                        }
                        if (const auto hit = wall(at + off, next + off + dir * (flown >= look ? wide : 0.0))) return hit;
                    }
                    at = next;
                }
                return std::nullopt;
            };
            // In its way: round it on the nearest clear heading to the way
            // it wants, climbing, and kept to that a moment (turning off a
            // rock its ray slid off it, turned back and flew into it),
            // throttled back to turn tighter. With none clear, up and away
            // from it, its face's way.
            const double wanted_yaw = double(controls.yaw);
            std::optional<World::RayHit> ahead;
            if (now < avoid_until_ && blocked(avoid_yaw_, avoid_pitch_)) avoid_until_ = 0;
            if (now >= avoid_until_ && (ahead = blocked(wanted_yaw, std::clamp(pitch, -0.9, 0.9)))) {
                bool found = false;
                for (const double turn : {0.0, 0.4, -0.4, 0.8, -0.8, 1.2, -1.2, 1.8, -1.8, 2.5, -2.5}) {
                    for (const double up : {std::max(pitch, 0.5), 0.9}) {
                        if (!found && !blocked(wanted_yaw + turn, up)) {
                            avoid_yaw_ = float(wrap_angle(wanted_yaw + turn));
                            avoid_pitch_ = float(up);
                            found = true;
                        }
                    }
                }
                if (!found) {
                    const Vec3 away = ahead->normal + Vec3{0, 0.7, 0};
                    avoid_yaw_ = float(std::atan2(-away.x, -away.z));
                    avoid_pitch_ = 0.9f;
                }
                avoid_until_ = now + 1.2;
            }
            const bool avoiding = now < avoid_until_;
            if (avoiding) {
                controls.yaw = avoid_yaw_;
                pitch = std::max(pitch, double(avoid_pitch_));
            } else if (!diving && me.position.y - ground(me.position.x, me.position.z) < 15) {
                pitch = std::max(pitch, 0.6);  // climbing out, off its pad or out of a run
            } else if (me.position.y < need) {
                pitch = std::max(pitch, 0.5);
            } else {
                pitch = std::max(pitch, -std::asin(std::clamp((me.position.y - need) / (speed * 0.6), 0.0, 1.0)));
            }
            controls.pitch = float(std::clamp(pitch, -0.9, 0.9));
            // Firing once its nose (its guns are fixed to it, VehicleClass
            // yaw_min..max and pitch_min..max round it) is on the aim, near enough to hit: a
            // vehicle's size, or a soldier's width (and no further than
            // 120 m off for one: its aim's wobble misses past that).
            bool bears = false;
            if (diving && !avoiding) {
                const bool vehicle = marking || prey->state.vehicle >= 0;
                const double nose_pitch = std::clamp(double(aim_pitch_at), double(me.pitch) + cls.pitch_min,
                                                     double(me.pitch) + cls.pitch_max);
                const double turn = wrap_angle(double(aim_yaw_at) - double(me.yaw));
                const double off = std::hypot((turn - std::clamp(turn, cls.yaw_min, cls.yaw_max)) * std::cos(double(me.pitch)),
                                              double(aim_pitch_at) - nose_pitch);
                bears = off * prey_distance < (vehicle ? 4.0 : 1.5) &&
                        prey_distance < std::min(weapon.ai_range > 0 ? weapon.ai_range : weapon.bolt_speed * weapon.bolt_life, vehicle ? 1e9 : 120.0) &&
                        (marking || now - target_since_ >= skill_.reaction) &&
                        (marking ? clear_to_part(world, eye, prey->state.position + Vec3{0, bot_aim_height(*prey), 0},
                                                 client.city_fleet()->field().destructibles[size_t(mark_part)], mark_part)
                                 : !world.raycast(eye, prey->state.position + Vec3{0, bot_aim_height(*prey), 0}));
            }
            // Diving, throttled back for longer on it (not down low: slow
            // and level there, it would land).
            // (On a ship's system, only once near: it's kilometres off.)
            const bool slowing = avoiding || (diving && (!marking || prey_distance < 400));
            controls.forward = slowing && me.position.y - ground(me.position.x, me.position.z) > 10 ? throttle_back(me, cls) : 1;
            controls.fire = bears;
            // Missiles (the secondary button) once they've locked on.
            if (second_loaded(me, loadout)) {
                const net::PlayerStatus& status = client.player_status();
                controls.secondary = status.missile_target != 0 && status.missile_lock >= 1.0f;
            }
            controls.sprint = !slowing && (!diving || marking) && now >= break_off_until_ && prey_distance > 500 && me.energy > 40.0;
            client.set_input(controls);
            return;
        }
    } else if (cls.kind == VehicleKind::flyer) {
        // Space flyer AI: fly straight out the hangar bay, then dogfight enemy
        // flyers or strafe unshielded enemy critical ship systems & frigates.
        // (A boarder's or striker's run first.)
        // Out of its own hangar by a way its hull clears, toward the enemy's
        // ship (as Orbital Assault's pilots): straight ahead off some pads it
        // flew into the mouth's lip and was stopped dead, the stop's damage
        // its death, the Rebel cruisers' on Hoth and Tatooine some 30 a
        // battle (Hoth's over 200); and on along it until clear of the
        // ship, not turned at once for the enemy along its own hull (Hoth's
        // Rebels left the cruiser's mouth and flew into its side turning,
        // some 80 a battle, the Imperials into their mouth's walls).
        if (const CapitalShip* own = capital_ship(field, self.team)) {
            const CapitalShip* other = capital_ship(field, 1 - self.team);
            if (leave_hangar(client, world, field, *own,
                             hangar_out(*own, other != nullptr ? other->at : field.center()), now)) {
                return;
            }
        }
        if (space_mission_flight(client, world, now)) return;
        if (me.grounded || field.in_landing_region(me.position)) {
            // Off another's pads (a boarder's, in the enemy's hangar):
            // straight ahead.
            controls.forward = 1;
            controls.jump = me.grounded;  // take off
            controls.yaw = me.yaw;
            controls.pitch = me.grounded ? 0.12f : 0.05f;
            controls.sprint = !me.grounded && me.energy > 50.0;
            client.set_input(controls);
            return;
        }
        launch_dir_ = {};
        std::optional<Vec3> goal;
        bool want_torpedo = false;
        double best_score = 1e30;
        for (const auto& other : client.remotes()) {
            if (!other.alive() || field.allied(self.team, other.team) ||
                other.state.vehicle < 0 || size_t(other.state.vehicle) >= classes.size() ||
                classes[size_t(other.state.vehicle)].kind != VehicleKind::flyer) {
                continue;
            }
            // One still under its own capital ship (just launched, its guns
            // about it) is left be unless it's close: bots hanging off a
            // hangar's mouth shot each ship as it came out, its life 8 s
            // from its spawn, and the side that got there first won every
            // battle (the 2026-12-18 screen: Tatooine, Yavin, Kashyyyk and
            // Mygeeto, some two in three of the loser's deaths within 800 m
            // of its hangar; counted three times as far, they still camped).
            double d = (other.state.position - me.position).length();
            if (sheltered(field, other) && d > 200) continue;
            // One at its own ship's door first (see space_mission_flight).
            if (const CapitalShip* own = capital_ship(field, self.team);
                own != nullptr && (other.state.position - own->at).length() < space_home_guard) {
                d *= 0.5;
            }
            if (d < best_score) {
                best_score = d;
                goal = other.state.position;
                want_torpedo = false;
            }
        }
        if (!goal) {
            const auto is_shielded = [&](int idx) {
                for (const ShieldLink& s : field.shield_links) {
                    if (s.controller >= 0 && size_t(s.controller) < match.destructibles.size() &&
                        match.destructibles[size_t(s.controller)] > 0 &&
                        std::find(s.targets.begin(), s.targets.end(), idx) != s.targets.end()) {
                        return true;
                    }
                }
                return false;
            };
            double sys_best = 1e30;
            for (const SpaceSystem& sys : field.space_systems) {
                if (sys.owner_team == self.team || sys.destructible < 0 ||
                    size_t(sys.destructible) >= field.destructibles.size() ||
                    size_t(sys.destructible) >= match.destructibles.size() ||
                    match.destructibles[size_t(sys.destructible)] <= 0 || is_shielded(sys.destructible)) {
                    continue;
                }
                const Vec3 sys_at = field.destructibles[size_t(sys.destructible)].center;
                if (field.in_landing_region(sys_at)) continue;
                const double d = (sys_at - me.position).length();
                if (d < sys_best) {
                    sys_best = d;
                    goal = sys_at;
                    want_torpedo = true;
                }
            }
        }
        if (!goal) {
            goal = field.center() + Vec3{0, 120, 0};
        }
        Vec3 aim_target = *goal;
        const Vec3 fwd = aim_direction(me.yaw, me.pitch);
        const auto ahead = hull_ahead(world, eye, fwd, me.velocity.length());  // what its hull meets
        if (ahead) {
            aim_target = me.position + (ahead->normal + Vec3{0, 0.5, 0}) * 150.0;
        }
        const Vec3 d = aim_target - eye;
        const double horiz = std::hypot(d.x, d.z);
        controls.forward = 1;
        controls.yaw = float(std::atan2(-d.x, -d.z));
        controls.pitch = float(std::clamp(std::atan2(d.y, std::max(1.0, horiz)), -1.1, 1.1));
        const double dist = d.length();
        const double dot = dist > 1e-6 ? (fwd.x * d.x + fwd.y * d.y + fwd.z * d.z) / dist : 0;
        controls.fire = dist < 550.0 && dot > 0.94 && !ahead;
        // Its torpedoes or missiles (the secondary button, as a player's):
        // at a capital ship's system, flown straight in while it has any
        // loaded; at a fighter only once they've locked on it (held in their
        // cone for LockTime: server_targeting.cpp), as they home only then.
        if (second_loaded(me, loadout)) {
            const net::PlayerStatus& status = client.player_status();
            if (want_torpedo && controls.fire) {
                controls.secondary = true;
            } else if (!want_torpedo && status.missile_target != 0 && status.missile_lock >= 1.0f) {
                controls.secondary = true;
            }
        }
        controls.sprint = dist > 400.0 && me.energy > 40.0;
        client.set_input(controls);
        return;
    } else {
        // Driving: toward its objective along its route; turned on an enemy
        // in range (its guns turn only so far from its heading), firing once
        // they bear.
        const Vec3 destination = objective_at();
        const double to_go = horizontal_distance(destination, me.position);
        Vec3 move;
        if (to_go > 4) {
            const Vec3 toward = steer(me.position, destination, now);
            const Vec3 d{toward.x - me.position.x, 0, toward.z - me.position.z};
            if (d.length() > 1e-3) move = d * (1 / d.length());
        }
        controls.yaw = move.length() > 0 ? yaw_toward(move) : me.yaw;
        // Easing off nearing it (a speeder bike can't stop short at full tilt):
        // there, it holds.
        controls.forward = move.length() > 0 ? std::clamp((to_go - 4) / 20, 0.25, 1.0) : 0.0;
        if (std::hypot(me.velocity.x, me.velocity.z) > 2 * to_go) {
            controls.forward = 0;  // coasting the rest
        }
        if (target != nullptr) {
            controls.yaw = aim_yaw;
            controls.pitch = aim_pitch;
            const double off = wrap_angle(double(aim_yaw) - double(me.yaw));
            const bool bears = off >= cls.yaw_min - 0.05 && off <= cls.yaw_max + 0.05;
            controls.fire = in_arc && bears && now - target_since_ >= skill_.reaction;
            // Closing on a far one; holding off a near one.
            controls.forward = target_distance > skill_.fire_range * 0.6 ? 0.6 : 0.0;
            // Its second gun (a tank's missiles: the secondary button, as a
            // player's) at whatever's in a vehicle, while it has any loaded;
            // they lock on it (missile_lock).
            if (controls.fire && target->state.vehicle >= 0 && second_loaded(me, loadout)) {
                controls.secondary = true;
            }
        }
        controls.sprint = target == nullptr && to_go > 40 && me.energy > 30;
        // Getting nowhere: back off, turned aside; again and again, out.
        const double speed = std::hypot(me.velocity.x, me.velocity.z);
        if (controls.forward > 0.5 && speed < 1.0 && now >= reverse_until_) {
            if (stuck_since_ < 0) {
                stuck_since_ = now;
            } else if (now - stuck_since_ > 1.5) {
                reverse_until_ = now + 1.2;
                stuck_since_ = -1;
                replan_at_ = now;
                ++stuck_count_;
            }
        } else if (speed > 3) {
            stuck_since_ = -1;
            stuck_count_ = 0;
        }
        if (now < reverse_until_) {
            controls.forward = -1;
            controls.yaw = float(me.yaw + (strafe_ > 0 ? 0.8 : -0.8));
            controls.fire = false;
        }
        leave = stuck_count_ >= 4;
        if (riding != nullptr && riding->max_health > 0 && riding->health < 0.12 * riding->max_health) {
            leave = true;  // bailing out before it goes up
        }
        // A vehicle's riders neither take a post nor hold it nor contest it
        // (Conquest::capture, CityBattle::capture; bug report 195), so a
        // driver that's reached the post it's after, one its side doesn't
        // hold (or is losing), gets out to take it on foot, and stays on foot
        // a while (post_dismount_wait). One it holds, charged and not
        // contested, it guards from its seat as before.
        if (in_city) {
            const CityBattleState& city = *client.city_battle();
            if (city_post_ >= 0 && size_t(city_post_) < city.posts.size()) {
                const CityPostState& post = city.posts[size_t(city_post_)];
                const bool settled = post.owner == self.pvp_side && post.charge >= 1 && !post.contested;
                at_post = !settled && horizontal_distance(me.position, post.position) <= 0.8 * post.radius;
            }
        } else if (objective_ >= 0 && size_t(objective_) < field.posts.size() && size_t(objective_) < match.posts.size()) {
            const CommandPost& post = field.posts[size_t(objective_)];
            const PostState& state = match.posts[size_t(objective_)];
            const bool settled = state.owner >= 0 && field.allied(self.team, state.owner) && state.charge >= 1 &&
                                 !state.contested;
            at_post = post.capturable && !settled && post.contains(me.position);
        }
        leave = leave || at_post;
    }
    if (leave) {
        controls.forward = 0;
        controls.fire = false;
        stuck_count_ = 0;
        next_vehicle_ = now + (at_post ? post_dismount_wait : 10);
    }
    if (leave && now >= next_use_) {
        use_until_ = now + 0.1;
        next_use_ = now + 0.5;
    }
    controls.use = now < use_until_;
    client.set_input(controls);
}

bool Bot::leave_hangar(GameClient& client, const World& world, const Battlefield& field, const CapitalShip& own,
                       Vec3 out, double now) {
    const MoveState& me = client.predicted();
    const auto classes = client.vehicle_classes();
    if (me.vehicle < 0 || size_t(me.vehicle) >= classes.size()) return false;
    const VehicleClass& cls = classes[size_t(me.vehicle)];
    if (me.grounded) launch_done_ = false;  // (on a pad: a new way out)
    // A city battle's, back in its hangar, airborne under its roof (its
    // line's 30 s up short of the mouth, or flown back in after someone):
    // out again, by a way from where it is (bug report 264). Flown as over
    // the town in there, it climbed for its clearance into the roof and
    // hung there.
    const bool city = !client.config().battlefield && client.city_battle().has_value();
    if (city && launch_done_ && !me.grounded && own.contains(me.position) && field.in_landing_region(me.position) &&
        world.raycast_hit(me.position, me.position + Vec3{0, 60, 0}, blocks_vehicles)) {
        launch_done_ = false;
        launch_dir_ = {};
    }
    if (launch_done_) return false;
    const bool lifting = !me.grounded && me.velocity.y > 0 && std::hypot(me.velocity.x, me.velocity.z) < 0.01;
    if (me.grounded && launch_dir_.length() > 0.5 && (me.position - launch_from_).length() > 30) {
        launch_dir_ = {};  // (a pad elsewhere since)
    }
    if (launch_dir_.length() < 0.5) {
        if (!own.contains(me.position) ||
            !(me.grounded || lifting || field.in_landing_region(me.position))) {
            return false;
        }
        // The line out starts where it lifts to: off the pad, that's its
        // take-off height up.
        launch_from_ = me.position;
        if (me.grounded) launch_from_.y += std::max(0.0, cls.takeoff_height - cls.landed_height);
        launch_dir_ = hangar_launch(world, own, launch_from_, out, cls);
        double reach = 0;
        while (reach < 5000 && own.contains(launch_from_ + launch_dir_ * reach)) reach += 10;
        launch_end_ = reach + 40;
        launch_since_ = now;
    }
    GameClient::Controls controls;
    controls.yaw = float(yaw_toward(launch_dir_));
    controls.pitch = 0;
    if (me.grounded || lifting) {
        // Turned to the way out on the pad (it turns there; taking off at
        // once, it came off the lift still turning and its arc ran it into
        // the hangar's side), then up.
        const double off = std::abs(wrap_angle(yaw_toward(launch_dir_) - double(me.yaw)));
        controls.jump = me.grounded && (off < 0.06 || now - launch_since_ > 6);
        hover_since_ = -1;  // (on the pad and lifting: not hanging)
        client.set_input(controls);
        return true;
    }
    const double along = (me.position - launch_from_).dot(launch_dir_);
    if (along > launch_end_ || now - launch_since_ > 30) {
        launch_done_ = true;
        return false;
    }
    // A city battle's, getting nowhere along it (into the roof, a wall, a
    // ship parked in the way): hung, brought down and out by ride (bug
    // report 264).
    if (city) {
        if (hover_since_ < 0 || (me.position - hover_from_).length() > ship_hang_reach) {
            hover_since_ = now;
            hover_from_ = me.position;
        } else if (now - hover_since_ > ship_hang_patience) {
            hung_ = true;
            return false;
        }
    }
    // Held to the line: toward a point on it ahead, not speeding up until
    // its nose is on that. (Not throttled back: low, slow and throttled back
    // a flyer settles and lands, and it sat down again on the hangar floor.)
    const double speed = me.velocity.length();
    Vec3 to = launch_from_ + launch_dir_ * (std::max(along, 0.0) + std::max(25.0, speed)) - me.position;
    const double to_length = to.length();
    to = to_length > 1e-6 ? to * (1.0 / to_length) : launch_dir_;
    controls.yaw = float(yaw_toward(to));
    controls.pitch = float(std::clamp(std::asin(std::clamp(to.y, -1.0, 1.0)), -0.5, 0.5));
    const double cp = std::cos(double(me.pitch));
    const Vec3 nose{-std::sin(double(me.yaw)) * cp, std::sin(double(me.pitch)), -std::cos(double(me.yaw)) * cp};
    const double off = std::acos(std::clamp(nose.dot(to), -1.0, 1.0));
    controls.forward = off < 0.2 ? 1 : 0;
    controls.sprint = off < 0.1 && !own.contains(me.position) && me.energy > 50.0;
    client.set_input(controls);
    return true;
}

bool Bot::orbital_flight(GameClient& client, const World& world, double now) {
    const Battlefield& field = *client.config().battlefield;
    const MatchState& match = *client.match();
    const MoveState& me = client.predicted();
    const auto classes = client.vehicle_classes();
    const int team = client.self().team;
    if (me.vehicle < 0 || size_t(me.vehicle) >= classes.size() || team < 0 || team > 1) return false;
    const VehicleClass& cls = classes[size_t(me.vehicle)];
    const Vec3 middle = battle_middle(field);
    const CapitalShip* own = capital_ship(field, team);
    const CapitalShip* enemy = capital_ship(field, 1 - team);
    GameClient::Controls controls;
    controls.yaw = me.yaw;

    // Out of its own hangar (leave_hangar). (Not simply toward the battle:
    // a Mon Calamari cruiser's mouth is narrower than its bay, and fighters
    // from its side pads flew into its lip.)
    if (own != nullptr && leave_hangar(client, world, field, *own, hangar_out(*own, middle), now)) return true;
    launch_dir_ = {};
    if (enemy == nullptr) return false;

    // What's left of the enemy's ship: inside it, worth boarding for (its
    // shield generator, its consoles), and outside, the nearest its shields
    // no longer cover.
    bool inside_left = false;
    const SpaceSystem* outside = nullptr;
    double outside_distance = 1e30;
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team != 1 - team || !system_standing(field, match, sys)) continue;
        if (inside_system(field, sys)) {
            const bool controller = std::any_of(field.shield_links.begin(), field.shield_links.end(),
                                                [&](const ShieldLink& s) { return s.controller == sys.destructible; });
            inside_left = inside_left || controller || sys.tickets > 0;
            continue;
        }
        if (behind_shield(field, match, sys.destructible)) continue;
        const double d = (field.destructibles[size_t(sys.destructible)].center - me.position).length();
        if (d < outside_distance) {
            outside_distance = d;
            outside = &sys;
        }
    }
    // (Enough of its side aboard by the time it's there: at the systems outside.)
    const bool boarding = mission_ == 1 && inside_left && !boarders_full(client, field, team);
    const bool striking = !boarding && mission_ != 0 && outside != nullptr;
    if (!boarding && !striking) return false;

    // An enemy flyer near: fired on as it comes before its nose.
    const std::vector<GameClient::Remote> remotes = client.remotes();
    const GameClient::Remote* foe = nullptr;
    double foe_distance = 300;  // m (ASSUMPTION)
    for (const GameClient::Remote& other : remotes) {
        if (field.allied(team, other.team) || !other.alive() || other.state.vehicle < 0 ||
            size_t(other.state.vehicle) >= classes.size() ||
            classes[size_t(other.state.vehicle)].kind != VehicleKind::flyer) {
            continue;
        }
        const double d = (other.state.position - me.position).length();
        if (d < foe_distance) {
            foe_distance = d;
            foe = &other;
        }
    }
    const Vec3 eye = me.position;
    // Aimed from where its guns fire (vehicle_muzzle: EyePointOffset over its
    // middle, a TIE's 6 m up), as the dogfight in ride() is: aimed from its
    // middle, each bolt flew past that much over a fighter only 3 to 5 m
    // tall, and TIEs hit next to nothing (the 2026-12-20 swap trial: the
    // Empire won Space Tatooine flying the Rebels' ships, lost it in its own).
    const Vec3 muzzle = vehicle_muzzle(me, cls);
    const Vec3 fwd = aim_direction(me.yaw, me.pitch);
    const auto facing = [&](Vec3 point) {
        const Vec3 d = point - muzzle;
        const double length = d.length();
        return length > 1e-6 ? (fwd.x * d.x + fwd.y * d.y + fwd.z * d.z) / length : 0.0;
    };
    // At `goal`: round what its hull would meet ahead (as in space), and up
    // over the ground of its next three seconds (it rises from the battle).
    const double speed = std::max(me.velocity.length(), cls.min_speed);
    const auto fly_at = [&](Vec3 goal) {
        Vec3 aim = goal;
        const Vec3 flat{-std::sin(double(me.yaw)), 0, -std::cos(double(me.yaw))};
        // The pilots' edge ahead (past a ship's stern on a run at its
        // engines): back toward the battle, at its height. (At the terrain's
        // edge a flyer is stopped dead, and the stop hurts.)
        if (!flyable(field, world, me.position + flat * std::max(150.0, speed * 4)) ||
            !flyable(field, world, me.position)) {
            aim = {middle.x, me.position.y, middle.z};
        }
        const auto ahead = world.raycast_hit(eye, eye + fwd * 85.0, blocks_vehicles);
        if (ahead && ahead->t < 0.75) aim = me.position + (ahead->normal + Vec3{0, 0.5, 0}) * 150.0;
        double need = -1e9;
        for (const double t : {0.0, 1.0, 2.0, 3.0}) {
            const Vec3 p = me.position + flat * (speed * t);
            need = std::max(need, world.ground_at(p.x, p.z, me.position.y + 150, 0).height + 15);
        }
        const Vec3 d = aim - muzzle;
        controls.yaw = float(yaw_toward(d));
        double pitch = std::atan2(d.y, std::max(1.0, std::hypot(d.x, d.z)));
        if (me.position.y < need) pitch = std::max(pitch, 0.5);
        controls.pitch = float(std::clamp(pitch, -0.9, 0.9));
        controls.forward = 1;
        return ahead && ahead->t < 0.75;
    };

    bool dodging = false;
    if (boarding) {
        // Boarding: to a point well out in front of its hangar's mouth, then
        // straight in, throttled back; in, down onto its deck and out (the
        // use button, as a player: aboard a capital ship only in a hangar,
        // GameServer::use_vehicle).
        // (Over its deck: its landing region reaches out past the hangar's
        // mouth and under it, and out over the hull there boarders landed
        // on the outside of the ship, with no way in.)
        const double deck = world.support_at(enemy->at.x, enemy->at.z, enemy->at.y, 0.5).height;
        const double below = world.ground_at(me.position.x, me.position.z, me.position.y, 0.5).height;
        // (And well inside: a shelf at the deck's height out at the
        // Mon Calamari cruiser's mouth, 46 m from its middle, leads nowhere.)
        if (enemy->contains(me.position) && field.in_landing_region(me.position) && std::abs(below - deck) < 2.0 &&
            horizontal_distance(me.position, enemy->at) < 25.0) {
            controls.forward = -1;
            controls.pitch = -0.3f;
            controls.yaw = float(yaw_toward(enemy->at - me.position));
            if (now >= next_use_) {
                use_until_ = now + 0.1;
                next_use_ = now + 0.5;
            }
            controls.use = now < use_until_;
            client.set_input(controls);
            return true;
        }
        const Vec3 out = hangar_out(*enemy, middle);
        const Vec3 rel = me.position - enemy->at;
        const double along = rel.x * out.x + rel.z * out.z;
        const double across = std::hypot(rel.x - out.x * along, rel.z - out.z * along);
        const bool lined_up = along > 20 && across < 0.2 * along + 6 && std::abs(rel.y) < 0.2 * along + 6;
        if (lined_up) {
            const Vec3 d = enemy->at - eye;
            controls.yaw = float(yaw_toward(d));
            controls.pitch = float(std::clamp(std::atan2(d.y, std::max(1.0, std::hypot(d.x, d.z))), -0.9, 0.9));
            controls.forward = along < 250 ? throttle_back(me, cls) : 1;
        } else {
            dodging = fly_at(enemy->at + out * 350.0);
            controls.sprint = along > 600 && me.energy > 40.0;
        }
        controls.fire = foe != nullptr && facing(foe->state.position) > 0.97 && !dodging;
    } else {
        // At its systems, as in space: an enemy flyer near first, else the
        // nearest system, fired on once its nose is on it; torpedoes at it.
        const Vec3 at = field.destructibles[size_t(outside->destructible)].center;
        const Vec3 goal = foe != nullptr ? foe->state.position : at;
        dodging = fly_at(goal);
        const double distance = (goal - eye).length();
        controls.fire = !dodging && distance < 550 && facing(goal) > 0.94;
        controls.sprint = distance > 400 && me.energy > 40.0;
        if (second_loaded(me, cls.loadout)) {
            const net::PlayerStatus& status = client.player_status();
            controls.secondary = foe == nullptr ? controls.fire
                                                : status.missile_target != 0 && status.missile_lock >= 1.0f;
        }
    }
    client.set_input(controls);
    return true;
}

bool Bot::space_mission_flight(GameClient& client, const World& world, double now) {
    const Battlefield& field = *client.config().battlefield;
    if (!field.is_space() || !client.match()) return false;
    const MatchState& match = *client.match();
    const MoveState& me = client.predicted();
    const auto classes = client.vehicle_classes();
    const int team = client.self().team;
    if (me.grounded || me.vehicle < 0 || size_t(me.vehicle) >= classes.size() || team < 0 || team > 1) return false;
    const VehicleClass& cls = classes[size_t(me.vehicle)];
    if (cls.kind != VehicleKind::flyer || me.seat != 0) return false;
    const CapitalShip* enemy = capital_ship(field, 1 - team);
    if (enemy == nullptr) return false;
    // (Out of its own hangar first, as any pilot.)
    if (field.in_landing_region(me.position) && ship_at(field, me.position) == team) return false;

    // What's left of the enemy's ship (as orbital_flight): inside it, worth
    // boarding for, and outside, the nearest its shields no longer cover.
    bool inside_left = false;
    const SpaceSystem* outside = nullptr;
    double outside_distance = 1e30;
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team != 1 - team || !system_standing(field, match, sys)) continue;
        if (inside_system(field, sys)) {
            inside_left = inside_left || shield_controller(field, sys.destructible) || sys.points > 0;
            continue;
        }
        if (behind_shield(field, match, sys.destructible)) continue;
        const double d = (field.destructibles[size_t(sys.destructible)].center - me.position).length();
        if (d < outside_distance) {
            outside_distance = d;
            outside = &sys;
        }
    }
    // A bomber strikes, whatever its life's mission (its bombs are for that).
    const WeaponDef* second = weapon_in_slot(cls.loadout, 1);
    const bool bomber = second != nullptr && second->projectile == Projectile::grenade;
    const bool boarding = mission_ == 1 && inside_left && !boarders_full(client, field, team);
    const bool striking = !boarding && (mission_ != 0 || bomber) && outside != nullptr;
    if (!boarding && !striking) return false;

    GameClient::Controls controls;
    controls.yaw = me.yaw;
    // An enemy flyer near: fired on as it comes before its nose (a striker
    // turns on one closer still; ASSUMPTION: the distances).
    const GameClient::Remote* foe = nullptr;
    double foe_distance = boarding ? 300 : 150;  // (a striker: none under its own ship)
    for (const GameClient::Remote& other : client.remotes()) {
        if (field.allied(team, other.team) || !other.alive() || other.state.vehicle < 0 ||
            size_t(other.state.vehicle) >= classes.size() ||
            classes[size_t(other.state.vehicle)].kind != VehicleKind::flyer) {
            continue;
        }
        const double d = (other.state.position - me.position).length();
        if (d < foe_distance && (boarding || !sheltered(field, other))) {
            foe_distance = d;
            foe = &other;
        }
    }
    const Vec3 eye = me.position;
    const Vec3 muzzle = vehicle_muzzle(me, cls);  // aimed from its guns (as orbital_flight)
    const Vec3 fwd = aim_direction(me.yaw, me.pitch);
    const auto facing = [&](Vec3 point) {
        const Vec3 d = point - muzzle;
        const double length = d.length();
        return length > 1e-6 ? (fwd.x * d.x + fwd.y * d.y + fwd.z * d.z) / length : 0.0;
    };
    const auto steer = [&](Vec3 aim) {
        const Vec3 d = aim - muzzle;
        controls.yaw = float(yaw_toward(d));
        controls.pitch = float(std::clamp(std::atan2(d.y, std::max(1.0, std::hypot(d.x, d.z))), -1.1, 1.1));
    };
    // At `goal`, round what its hull would meet ahead (as in the dogfight);
    // `mark` (a destructible) isn't dodged till it's close. True: dodging.
    const auto fly_at = [&](Vec3 goal, int mark) {
        const auto ahead = hull_ahead(world, eye, fwd, me.velocity.length(), 1.0);
        const bool dodge = ahead && ahead->t < (ahead->destructible >= 0 && ahead->destructible == mark ? 0.35 : 0.75);
        steer(dodge ? me.position + (ahead->normal + Vec3{0, 0.5, 0}) * 150.0 : goal);
        controls.forward = 1;
        return dodge;
    };

    // Its own ship's doorstep first: near home, an enemy flyer hanging about
    // it (within 600 m of this one) is fought before any run. (Off on their
    // runs past them, each ship launched was picked off by the enemy waiting
    // there, the side that got there first winning every battle; the 2026-12-18
    // screen.)
    if (const CapitalShip* own = capital_ship(field, team);
        own != nullptr && (me.position - own->at).length() < space_home_guard) {
        const GameClient::Remote* intruder = nullptr;
        double intruder_distance = 600;
        for (const GameClient::Remote& other : client.remotes()) {
            if (field.allied(team, other.team) || !other.alive() || other.state.vehicle < 0 ||
                size_t(other.state.vehicle) >= classes.size() ||
                classes[size_t(other.state.vehicle)].kind != VehicleKind::flyer ||
                (other.state.position - own->at).length() > space_home_guard) {
                continue;
            }
            const double d = (other.state.position - me.position).length();
            if (d < intruder_distance) {
                intruder_distance = d;
                intruder = &other;
            }
        }
        if (intruder != nullptr) {
            const bool dodging = fly_at(intruder->state.position, -1);
            controls.fire = !dodging && intruder_distance < 550 && facing(intruder->state.position) > 0.94;
            if (second_loaded(me, cls.loadout)) {
                const net::PlayerStatus& status = client.player_status();
                controls.secondary = status.missile_target != 0 && status.missile_lock >= 1.0f;
            }
            client.set_input(controls);
            return true;
        }
    }

    if (boarding) {
        // The way out of the enemy's hangar (a way clear of its hull from its
        // bay's middle, toward the battle), worked out once a life.
        if (bay_mouth_.length() < 0.5) {
            const CapitalShip* own = capital_ship(field, team);
            Vec3 toward = own != nullptr ? own->at - enemy->at : field.center() - enemy->at;
            toward.y = 0;
            toward = toward.length() > 1e-6 ? toward * (1 / toward.length()) : Vec3{0, 0, 1};
            const Vec3 feet = enemy->at - Vec3{0, std::max(1.0, cls.height()) * 0.5 + 0.5, 0};
            bay_mouth_ = hangar_launch(world, *enemy, feet, toward, cls);
        }
        const Vec3 out = bay_mouth_;
        // In its bay: slowed, down onto its deck and out (the use button, as
        // a player: GameServer::use_vehicle lands it there).
        if (field.in_landing_region(me.position) && ship_at(field, me.position) == 1 - team) {
            const double floor = world.ground_at(me.position.x, me.position.z, me.position.y + 2.0, 1.5).height;
            steer(enemy->at + Vec3{0, -8, 0});
            controls.forward = throttle_back(me, cls);
            if (me.position.y - floor < cls.takeoff_height + 12.0 && now >= next_use_) {
                use_until_ = now + 0.1;
                next_use_ = now + 0.5;
            }
            controls.use = now < use_until_;
            client.set_input(controls);
            return true;
        }
        // Lined up on its mouth: straight in, throttled back; else to a
        // point well out in front of it.
        const Vec3 rel = me.position - enemy->at;
        const double along = rel.dot(out);
        const double across = (rel - out * along).length();
        bool dodging = false;
        if (along > 15 && across < 0.2 * along + 8) {
            steer(enemy->at);
            controls.forward = along < 120 ? throttle_back(me, cls) : 1;
        } else {
            dodging = fly_at(enemy->at + out * 350.0, -1);
            controls.sprint = (me.position - enemy->at).length() > 600 && me.energy > 40.0;
        }
        // (Only on the way: lined up on the mouth it held its fire on what
        // came out of it, or it camped there.)
        controls.fire = foe != nullptr && facing(foe->state.position) > 0.97 && !dodging &&
                        (me.position - enemy->at).length() > space_hangar_shelter;
        client.set_input(controls);
        return true;
    }

    // Striking: an enemy flyer close first, else the system, fired on once
    // its nose is on it, its torpedoes or bombs too; round it once close.
    const int mark = foe != nullptr ? -1 : outside->destructible;
    const Vec3 goal = foe != nullptr ? foe->state.position : field.destructibles[size_t(outside->destructible)].center;
    const bool dodging = fly_at(goal, mark);
    const double distance = (goal - eye).length();
    controls.fire = !dodging && distance < 550 && facing(goal) > 0.94;
    controls.sprint = distance > 400 && me.energy > 40.0;
    if (second_loaded(me, cls.loadout)) {
        const net::PlayerStatus& status = client.player_status();
        controls.secondary = foe == nullptr ? controls.fire && distance < 300
                                            : status.missile_target != 0 && status.missile_lock >= 1.0f;
    }
    client.set_input(controls);
    return true;
}

bool Bot::city_board_flight(GameClient& client, const World& world, double now) {
    const CityFleet* fleet = client.city_fleet();
    const auto& city = client.city_battle();
    const MoveState& me = client.predicted();
    const auto classes = client.vehicle_classes();
    const int side = client.self().pvp_side;
    if (fleet == nullptr || !city || me.grounded || me.vehicle < 0 || size_t(me.vehicle) >= classes.size()) return false;
    const Battlefield& field = fleet->field();
    if (ship_at(field, me.position) == side) return false;  // (out of its own hangar as any pilot)
    const CapitalShip* enemy = city_board_ship(client, me.position);
    if (enemy == nullptr) return false;
    const VehicleClass& cls = classes[size_t(me.vehicle)];
    GameClient::Controls controls;
    controls.yaw = me.yaw;
    const Vec3 eye = me.position;
    const Vec3 fwd = aim_direction(me.yaw, me.pitch);
    const double speed = std::max(me.velocity.length(), cls.min_speed);
    // At `goal`: round what its hull would meet ahead, and up over the ground
    // of its next three seconds (as Orbital Assault's boarders; the ships hang
    // past the battle's area, so no edge here).
    const auto fly_at = [&](Vec3 goal) {
        Vec3 aim = goal;
        const Vec3 flat{-std::sin(double(me.yaw)), 0, -std::cos(double(me.yaw))};
        const auto ahead = world.raycast_hit(eye, eye + fwd * 85.0, blocks_vehicles);
        if (ahead && ahead->t < 0.75) aim = me.position + (ahead->normal + Vec3{0, 0.5, 0}) * 150.0;
        double need = -1e9;
        for (const double t : {0.0, 1.0, 2.0, 3.0}) {
            const Vec3 p = me.position + flat * (speed * t);
            need = std::max(need, world.ground_at(p.x, p.z, me.position.y + 150, 0).height + 15);
        }
        const Vec3 d = aim - eye;
        controls.yaw = float(yaw_toward(d));
        double pitch = std::atan2(d.y, std::max(1.0, std::hypot(d.x, d.z)));
        if (me.position.y < need) pitch = std::max(pitch, 0.5);
        controls.pitch = float(std::clamp(pitch, -0.9, 0.9));
        controls.forward = 1;
    };
    // In, over its deck, well inside: down and out (the use button, as a
    // player). (Its landing regions reach out past the hangar's mouth; and a
    // shelf at the deck's height out at the Mon Calamari cruiser's mouth
    // leads nowhere: Orbital Assault's.)
    const double deck = world.support_at(enemy->at.x, enemy->at.z, enemy->at.y, 0.5).height;
    const double below = world.ground_at(me.position.x, me.position.z, me.position.y, 0.5).height;
    if (enemy->contains(me.position) && field.in_landing_region(me.position) && std::abs(below - deck) < 2.0 &&
        horizontal_distance(me.position, enemy->at) < 25.0) {
        controls.forward = -1;
        controls.pitch = -0.3f;
        controls.yaw = float(yaw_toward(enemy->at - me.position));
        if (now >= next_use_) {
            use_until_ = now + 0.1;
            next_use_ = now + 0.5;
        }
        controls.use = now < use_until_;
        client.set_input(controls);
        return true;
    }
    // To a point well out in front of its hangar's mouth (its hangar's side
    // faces the town square on, plan_city_ships), then straight in, throttled back.
    const Vec3 out = city_hangar_out(*enemy, city->center);
    const Vec3 rel = me.position - enemy->at;
    const double along = rel.x * out.x + rel.z * out.z;
    const double across = std::hypot(rel.x - out.x * along, rel.z - out.z * along);
    const bool lined_up = along > 20 && across < 0.2 * along + 6 && std::abs(rel.y) < 0.2 * along + 6;
    if (lined_up) {
        const Vec3 d = enemy->at - eye;
        controls.yaw = float(yaw_toward(d));
        controls.pitch = float(std::clamp(std::atan2(d.y, std::max(1.0, std::hypot(d.x, d.z))), -0.9, 0.9));
        controls.forward = along < 250 ? throttle_back(me, cls) : 1;
    } else {
        fly_at(enemy->at + out * 350.0);
        controls.sprint = along > 600 && me.energy > 40.0;
    }
    client.set_input(controls);
    return true;
}

std::optional<Vec3> Bot::city_boarding(GameClient& client, const World& world, double now) {
    const CityFleet* fleet = client.city_fleet();
    const MoveState& me = client.predicted();
    const int side = client.self().pvp_side;
    const int ship = fleet != nullptr && me.vehicle < 0 ? ship_at(fleet->field(), me.position) : -1;
    leap_off_ = false;
    if (ship < 0 || ship == side) {
        board_system_ = -1;
        boarded_since_ = -1;
        return std::nullopt;
    }
    pilot_ = false;  // (on foot here: no pad of its own to go for)
    if (boarded_since_ < 0) boarded_since_ = now;
    const int sys = now - boarded_since_ > boarder_patience ? -1 : city_boarding_target(*fleet, ship, me.position);
    if (sys < 0) {
        board_system_ = -1;
        // Nothing left, or aboard too long: back to the battle, off the
        // ship's edge, out of its hangar's mouth the way it came in, to a
        // spot 30 m out past its box (its route there ends at the deck's
        // edge, and it goes on from there: leap_off_). Sent for a post on
        // the ground instead, its route ended on the deck, the nearest it
        // could get, and a Republic boarder walked about the Star
        // Destroyer's hangar over Mos Eisley for six minutes and more (bug
        // report 219).
        const CapitalShip* on = capital_ship(fleet->field(), ship);
        if (on == nullptr || !client.city_battle()) return std::nullopt;
        const Vec3 out = city_hangar_out(*on, client.city_battle()->center);
        const Vec3 deck{on->at.x, me.position.y + 1, on->at.z};
        double reach = 0;
        while (reach < 5000 && on->contains(deck + out * reach)) reach += 10;
        leap_off_ = true;
        const Vec3 spot = on->at + out * (reach + 30);
        return Vec3{spot.x, me.position.y, spot.z};
    }
    if (sys != board_system_) {
        board_system_ = sys;
        // The nearest floor it's in sight from (no walk tried: Orbital
        // Assault works those out for a battle; its route goes as near as it
        // can), else its middle.
        const Battlefield& field = fleet->field();
        board_spot_ = firing_spot(world, nullptr, field, sys, me.position, body_size(client.self()).eye)
                          .value_or(field.destructibles[size_t(sys)].center);
    }
    return board_spot_;
}

int Bot::boarding_target(const GameClient& client) const {
    const Battlefield& field = *client.config().battlefield;
    if (!client.match()) return -1;
    const MatchState& match = *client.match();
    const Vec3 at = client.predicted().position;
    const int ship = ship_at(field, at);
    if (ship < 0 || ship == int(client.self().team)) return -1;
    // The nearest standing inside it; its shield generator first (its
    // shields fall with it: the fighters' way in), the turret mainframe last
    // (it costs its side nothing).
    int best = -1;
    double best_score = 1e30;
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team != ship || !system_standing(field, match, sys) || !inside_system(field, sys)) continue;
        const Vec3 c = field.destructibles[size_t(sys.destructible)].center;
        if (ship_at(field, c) != ship) continue;
        const bool controller = std::any_of(field.shield_links.begin(), field.shield_links.end(),
                                            [&](const ShieldLink& s) { return s.controller == sys.destructible; });
        const double score = (c - at).length() * (controller ? 0.25 : sys.tickets > 0 ? 1.0 : 3.0);
        if (score < best_score) {
            best_score = score;
            best = sys.destructible;
        }
    }
    return best;
}

int Bot::find_breach(const GameClient& client, const World& world, Vec3 destination, Vec3 eye) const {
    constexpr double short_by = 4;  // m its route ends from where it's going
    constexpr double near_end = 6;  // m from that end the thing in the way is
    const auto& match = client.match();
    if (path_.empty() || !match || horizontal_distance(path_.back(), destination) < short_by) {
        return -1;
    }
    const auto& objects = client.config().battlefield->destructibles;
    int best = -1;
    double nearest = near_end;
    for (size_t i = 0; i < objects.size() && i < match->destructibles.size(); ++i) {
        if (match->destructibles[i] <= 0) {
            continue;
        }
        const double off = horizontal_distance(objects[i].nearest(path_.back()), path_.back());
        if (off >= nearest || (objects[i].center - eye).length() > skill_.fire_range) {
            continue;
        }
        const auto hit = world.raycast_hit(eye, objects[i].center);
        if (!hit || hit->destructible == int(i)) {
            nearest = off;
            best = int(i);
        }
    }
    return best;
}

std::optional<Bot::MendAim> Bot::choose_mend(const GameClient& client, Vec3 eye, double reach, double now) {
    constexpr double mend_reach = 30;      // m: further than this isn't worth leaving its way for
    constexpr double mend_climb = 6;       // m above or below it, at most
    constexpr double mend_approach = 15;   // s to get there before it gives up
    constexpr double mend_longest = 45;    // s at one thing, at most
    constexpr double parked = 3;           // m/s: a vehicle faster than this isn't chased
    const Battlefield& field = *client.config().battlefield;
    const auto& match = client.match();
    if (!match) {
        mend_kind_ = MendKind::none;
        return std::nullopt;
    }
    const int team = client.self().team;
    const MoveState& me = client.predicted();
    const auto classes = client.vehicle_classes();
    // As the server mends (GameServer::fire_repair): what's left to mend of
    // it, where to aim (none: whole, gone or not its side's to mend).
    const auto aim_of = [&](MendKind kind, uint32_t id) -> std::optional<MendAim> {
        if (kind == MendKind::vehicle) {
            for (const net::VehicleState& v : client.vehicles()) {
                if (v.id != id) continue;
                if (!v.alive || v.health >= v.max_health - 1 || v.vehicle >= classes.size() ||
                    !field.allied(team, v.team) || std::hypot(v.velocity.x, v.velocity.z) > parked) {
                    return std::nullopt;
                }
                // The point of its box nearest the eye, a little inside it
                // (its own frame: vehicle_to_world's turn undone).
                const VehicleClass& cls = classes[v.vehicle];
                const double t = double(v.yaw) + std::numbers::pi;
                const double c = std::cos(t), s = std::sin(t);
                const Vec3 d = eye - v.position;
                Vec3 local{d.x * c - d.z * s, d.y, d.x * s + d.z * c};
                const Vec3 mid = (cls.bounds_min + cls.bounds_max) * 0.5;
                const Vec3 half = (cls.bounds_max - cls.bounds_min) * 0.4;
                local.x = std::clamp(local.x, mid.x - half.x, mid.x + half.x);
                local.y = std::clamp(local.y, mid.y - half.y, mid.y + half.y);
                local.z = std::clamp(local.z, mid.z - half.z, mid.z + half.z);
                const Vec3 at = vehicle_to_world(v.position, v.yaw, local);
                return MendAim{{at.x, v.position.y, at.z}, at, distance_to_vehicle(eye, v.position, v.yaw, cls)};
            }
            return std::nullopt;
        }
        if (kind == MendKind::station) {
            if (id >= field.powerups.size() || id >= match->powerup_health.size() ||
                double(match->powerup_health[id]) >= field.powerups[id].max_health - 1) {
                return std::nullopt;
            }
            const PowerupStation& station = field.powerups[id];
            const Vec3 at = station.position + Vec3{0, 0.8, 0};
            return MendAim{station.position, at, std::max(0.0, (at - eye).length() - PowerupStation::hit_radius)};
        }
        // Something the battle is about that the enemy wants destroyed (not
        // scenery, not what its own side wants down): standing, or rebuilt.
        if (id >= field.destructibles.size() || id >= match->destructibles.size()) return std::nullopt;
        const Destructible& object = field.destructibles[id];
        if (object.invulnerable() || object.attackers.empty() ||
            std::find(object.attackers.begin(), object.attackers.end(), team) != object.attackers.end() ||
            double(match->destructibles[id]) >= object.max_health - 1) {
            return std::nullopt;
        }
        const Vec3 at = object.nearest(eye);
        return MendAim{{at.x, object.center.y - object.half_size.y, at.z}, at, (at - eye).length()};
    };
    if (mend_kind_ != MendKind::none) {
        const auto aim = aim_of(mend_kind_, mend_id_);
        if (aim && aim->distance < reach) {
            mend_until_ = std::max(mend_until_, std::min(mend_since_ + mend_longest, now + 2));
        }
        if (aim && now < mend_until_) return aim;
        mend_kind_ = MendKind::none;
        // Given up on: a while before it looks again. Whole (or gone): the
        // next thing now (a moment between, it took the speeder it had just
        // mended and drove off from the console it was to rebuild).
        if (aim) {
            next_mend_ = now + 8.0;
            return std::nullopt;
        }
        next_mend_ = now;
    }
    if (now < next_mend_) return std::nullopt;
    next_mend_ = now + 1;
    std::optional<MendAim> best;
    MendKind best_kind = MendKind::none;
    uint32_t best_id = 0;
    const auto consider = [&](MendKind kind, uint32_t id) {
        const auto aim = aim_of(kind, id);
        if (!aim || std::abs(aim->stand.y - me.position.y) > mend_climb ||
            horizontal_distance(aim->stand, me.position) > mend_reach || (best && aim->distance >= best->distance)) {
            return;
        }
        best = aim;
        best_kind = kind;
        best_id = id;
    };
    for (const net::VehicleState& v : client.vehicles()) consider(MendKind::vehicle, v.id);
    for (size_t i = 0; i < field.powerups.size(); ++i) consider(MendKind::station, uint32_t(i));
    for (size_t i = 0; i < field.destructibles.size(); ++i) consider(MendKind::object, uint32_t(i));
    if (best) {
        mend_kind_ = best_kind;
        mend_id_ = best_id;
        mend_since_ = now;
        mend_until_ = now + mend_approach;
    }
    return best;
}

BotPlayers::BotPlayers(int count, const World& world, const ClientConfig& base, LinkFactory open_link,
                       BotSkill skill)
    : BotPlayers([&] {
          std::vector<ClientConfig> cfgs;
          cfgs.reserve(size_t(std::max(0, count)));
          for (int i = 0; i < count; ++i) {
              ClientConfig c = base;
              c.name = std::format("Bot {}", i + 1);
              cfgs.push_back(std::move(c));
          }
          return cfgs;
      }(), world, base, std::move(open_link), skill) {}

// A bot sees the others a tenth of a second back, as it always has (its aim
// leads them by that): in the server's process, none of its snapshots is
// late or lost, so it needs none of the players' longer buffer.
constexpr double bot_interpolation_delay = 0.1;

Battlefield city_battle_ground(Vec3 center, double area_radius, std::span<const CityShip> ships) {
    Battlefield ground;
    double reach = area_radius + 60;
    for (const CityShip& ship : ships) {
        for (const double x : {ship.ship.box_min.x, ship.ship.box_max.x}) {
            for (const double z : {ship.ship.box_min.z, ship.ship.box_max.z}) {
                const Vec3 p = ship.ship.place({x, 0, z});
                reach = std::max(reach, std::max(std::abs(p.x - center.x), std::abs(p.z - center.z)) + 50);
            }
        }
    }
    ground.min_x = center.x - reach, ground.max_x = center.x + reach;
    ground.min_z = center.z - reach, ground.max_z = center.z + reach;
    return ground;
}

NavGrid::Settings city_navigation_settings() {
    NavGrid::Settings settings;
    settings.water_cost = city_water_cost;
    return settings;
}

BotNavigation prepare_bot_navigation(const World& world, const Battlefield& field) {
    BotNavigation out;
    auto grid = std::make_shared<NavGrid>(world, field);
    if (orbital(field) || !field.space_ships.empty()) {
        // (Now, while its grid still routes itself: plan_routes_apart.)
        out.boarding_spots = std::make_shared<const std::vector<std::optional<Vec3>>>(boarding_spots(world, *grid, field));
    }
    out.grid = std::move(grid);
    return out;
}

BotPlayers::BotPlayers(std::span<const ClientConfig> custom_bots, const World& world, const ClientConfig& base,
                       LinkFactory open_link, BotSkill skill, const BotNavigation* prepared)
    : world_(world), field_(base.battlefield) {
    std::shared_ptr<const std::vector<std::optional<Vec3>>> spots;
    if (base.battlefield) {
        const BotNavigation ways =
            prepared != nullptr && prepared->grid ? *prepared : prepare_bot_navigation(world, *base.battlefield);
        navigation_ = ways.grid;
        spots = ways.boarding_spots;
        destructibles_ = base.battlefield->destructibles;
        destroyed_.assign(destructibles_.size(), 0);
    }
    grids_.push_back(navigation_);
    for (size_t i = 0; i < custom_bots.size(); ++i) {
        ClientConfig config = custom_bots[i];
        config.interpolation_delay = bot_interpolation_delay;
        auto link = open_link ? open_link() : std::make_unique<net::UdpLink>();
        players_.push_back(std::make_unique<Player>(std::move(link), world, std::move(config), uint64_t(i + 1)));
        players_.back()->bot.set_navigation(navigation_);
        players_.back()->bot.set_boarding_spots(spots);
        players_.back()->bot.set_skill(skill);
    }
    // The battlefield's natives, on their own team.
    const int natives = base.battlefield && base.battlefield->natives ? base.battlefield->natives->count : 0;
    for (int i = 0; i < natives; ++i) {
        ClientConfig config = base;
        config.name = std::format("{} {}", base.battlefield->natives->team.name, i + 1);
        config.team = natives_team;
        config.interpolation_delay = bot_interpolation_delay;
        auto link = open_link ? open_link() : std::make_unique<net::UdpLink>();
        players_.push_back(std::make_unique<Player>(std::move(link), world, std::move(config),
                                                    uint64_t(custom_bots.size() + size_t(i) + 1)));
        players_.back()->bot.set_navigation(navigation_);
        players_.back()->bot.set_skill(skill);
    }
}

void BotPlayers::navigate_on(const Battlefield& field, const NavGrid::Settings& settings,
                             std::shared_ptr<NavGrid::Store> store) {
    field_ = field;
    nav_settings_ = settings;
    nav_store_ = std::move(store);
    navigation_ = std::make_shared<NavGrid>(world_, field, MoveParams{}, settings);
    navigation_->share(nav_store_);
    grids_.assign(1, navigation_);
    for (const auto& player : players_) player->bot.set_navigation(navigation_);
}

void BotPlayers::set_skill(BotSkill skill) {
    for (auto& player : players_) {
        player->bot.set_skill(skill);
    }
}

// The thinking threads' meeting place: update() starts a round and thinks
// its own group through; each thread thinks its group through and says so.
struct BotPlayers::Thinkers {
    std::mutex mutex;
    std::condition_variable go, done;
    uint64_t round = 0;
    size_t running = 0;  // threads still at this round
    double now = 0;
    bool stop = false;
    std::vector<Perf> perf;  // each group's, of this round
    std::string error;       // what a thread's bots threw, if they did
    std::vector<std::thread> threads;

    ~Thinkers() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        go.notify_all();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
};

BotPlayers::~BotPlayers() {
    thinkers_.reset();  // its threads are in the players
}

void BotPlayers::plan_routes_apart(int threads) {
    if (!field_ || simulated_clock_ || planner_) {
        return;
    }
    planner_ = std::make_shared<RoutePlanner>(world_, *field_, threads, nav_settings_, nav_store_);
    // One grid for all their thinking, its tiles from the planner: around
    // the posts first, where they'll look as soon as they've spawned.
    navigation_->build_apart();
    for (const CommandPost& post : field_->posts) {
        navigation_->want(post.position.x - post.radius, post.position.x + post.radius,
                          post.position.z - post.radius, post.position.z + post.radius);
    }
    grids_.resize(1);
    for (auto& player : players_) {
        player->bot.set_navigation(navigation_);
        player->bot.set_route_planner(planner_);
    }
}

void BotPlayers::think_on(int threads) {
    const size_t count = std::min(size_t(std::max(1, threads)), std::max<size_t>(1, players_.size()));
    if (count <= 1 || thinkers_) {
        return;
    }
    const bool one_grid = navigation_ && navigation_->builds_apart();
    while (!one_grid && grids_.size() < count) {
        auto grid = field_ ? std::make_shared<NavGrid>(world_, *field_, MoveParams{}, nav_settings_) : nullptr;
        if (grid) grid->share(nav_store_);
        grids_.push_back(std::move(grid));
    }
    for (size_t i = 0; i < players_.size(); ++i) {
        players_[i]->group = i % count;
        players_[i]->bot.set_navigation(grids_[one_grid ? 0 : players_[i]->group]);
    }
    thinkers_ = std::make_shared<Thinkers>();
    Thinkers* shared = thinkers_.get();
    shared->perf.resize(count);
    for (size_t group = 1; group < count; ++group) {
        shared->threads.emplace_back([this, shared, group] {
            uint64_t seen = 0;
            for (;;) {
                double now = 0;
                {
                    std::unique_lock lock(shared->mutex);
                    shared->go.wait(lock, [&] { return shared->stop || shared->round != seen; });
                    if (shared->stop) {
                        return;
                    }
                    seen = shared->round;
                    now = shared->now;
                }
                Perf perf;
                std::string error;
                try {
                    update_group(group, now, perf);
                } catch (const std::exception& e) {
                    error = e.what();
                }
                std::lock_guard lock(shared->mutex);
                shared->perf[group] = perf;
                if (!error.empty()) {
                    shared->error = error;
                }
                if (--shared->running == 0) {
                    shared->done.notify_all();
                }
            }
        });
    }
}

void BotPlayers::update_player(Player& player, double now, Perf& perf) {
    using clock = std::chrono::steady_clock;
    GameClient& client = player.client;
    if (!player.seated && seats_ && client.status() == GameClient::Status::connected && client.entity_id() != 0) {
        client.sit(seats_->take(client.entity_id()));
        player.seated = true;
    }
    const auto start = clock::now();
    double thinking = 0;
    if (player.seated) {
        // What the server has shown it since, then (once for each tick
        // shown) what it does about it: there for the server's next tick.
        client.update(now);
        if (client.latest_tick() != player.thought_tick) {
            player.thought_tick = client.latest_tick();
            const auto began = clock::now();
            player.bot.update(client, world_, now);
            thinking = std::chrono::duration<double>(clock::now() - began).count();
            ++perf.thinks;
        }
    } else {
        player.bot.update(client, world_, now);
        thinking = std::chrono::duration<double>(clock::now() - start).count();
        ++perf.thinks;
        client.update(now);
    }
    perf.thinking += thinking;
    perf.worst_bot = std::max(perf.worst_bot, thinking);
    perf.clients += std::chrono::duration<double>(clock::now() - start).count() - thinking;
}

void BotPlayers::update_group(size_t group, double now, Perf& perf) {
    using clock = std::chrono::steady_clock;
    const auto began = clock::now();
    auto heard = began;
    const auto tick_interval = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(
        1.0 / std::max(1.0, players_.empty() ? 30.0 : players_.front()->client.tick_rate())));
    for (auto& player : players_) {
        if (player->group != group) {
            continue;
        }
        update_player(*player, now, perf);
        // Bots not in a seat (joined over the network alone): a slow pass
        // (a long route worked out as one of them thinks, 200-250 ms every
        // few seconds on the live server) mustn't leave them silent: every
        // tick of it, they all hear from the server and send, at the time
        // it is by then, each its last chosen input. Once a second (as it
        // was), they went quiet a quarter second, then sent a burst the
        // server played three to a tick: every bot stopping and darting on,
        // which players saw as rubberbanding; past 5 s silent the server
        // dropped them all.
        if (!simulated_clock_ && !thinkers_ && clock::now() - heard > tick_interval) {
            heard = clock::now();
            const double at = now + std::chrono::duration<double>(heard - began).count();
            for (auto& other : players_) {
                if (!other->seated) {
                    other->client.update(at);
                }
            }
        }
    }
}

void BotPlayers::update(double now) {
    // Routes past what's been destroyed (or stands again), worked out anew:
    // all of them, since what its destruction moves (a gate, a bridge) may
    // be far from it.
    for (size_t i = 0; i < destructibles_.size() && navigation_; ++i) {
        const uint8_t gone = world_.destroyed(i) ? 1 : 0;
        if (gone != destroyed_[i]) {
            destroyed_[i] = gone;
            for (const auto& grid : grids_) {
                if (grid) {
                    grid->forget(-1e9, 1e9, -1e9, 1e9);
                }
            }
            if (planner_) {
                planner_->forget();
            }
        }
    }
    // The ground worked out for their grid since, and what they asked of it
    // that it hadn't (between their thinking: no one reads it now).
    if (planner_ && navigation_ && navigation_->builds_apart()) {
        for (NavGrid::Built& tile : planner_->take_tiles()) {
            navigation_->install(std::move(tile));
        }
        planner_->want_tiles(navigation_->take_wanted());
    }
    using clock = std::chrono::steady_clock;
    const auto began = clock::now();
    const auto add = [&](const Perf& one) {
        perf_.thinking += one.thinking;
        perf_.clients += one.clients;
        perf_.worst_bot = std::max(perf_.worst_bot, one.worst_bot);
        perf_.thinks += one.thinks;
    };
    if (thinkers_) {
        Thinkers& shared = *thinkers_;
        {
            std::lock_guard lock(shared.mutex);
            ++shared.round;
            shared.now = now;
            shared.running = shared.threads.size();
        }
        shared.go.notify_all();
        Perf own;
        std::string error;
        try {
            update_group(0, now, own);
        } catch (const std::exception& e) {
            error = e.what();
        }
        std::unique_lock lock(shared.mutex);
        shared.done.wait(lock, [&] { return shared.running == 0; });
        add(own);
        for (size_t group = 1; group < shared.perf.size(); ++group) {
            add(std::exchange(shared.perf[group], {}));
        }
        if (error.empty()) {
            error = std::exchange(shared.error, {});
        }
        if (!error.empty()) {
            throw std::runtime_error(error);
        }
    } else {
        Perf own;
        update_group(0, now, own);
        add(own);
    }
    perf_.worst = std::max(perf_.worst, std::chrono::duration<double>(clock::now() - began).count());
}

BotPlayers::Perf BotPlayers::take_perf() {
    if (planner_) {
        const RoutePlanner::Perf routes = planner_->take_perf();
        perf_.routes = routes.routes;
        perf_.route_seconds = routes.seconds;
        perf_.worst_route = routes.worst;
        perf_.worst_route_wait = routes.worst_wait;
        perf_.tiles = routes.tiles;
        perf_.tile_seconds = routes.tile_seconds;
        perf_.drops = routes.drops;
        perf_.drop_seconds = routes.drop_seconds;
    }
    return std::exchange(perf_, {});
}

void BotPlayers::disconnect() {
    for (auto& player : players_) {
        if (player->seated && seats_) {
            seats_->leave(player->client.entity_id());
        }
        player->client.disconnect();
    }
}

bool BotPlayers::retire(int team) {
    auto chosen = players_.end();
    for (auto it = players_.begin(); it != players_.end(); ++it) {
        if ((*it)->client.self().team != team) continue;
        chosen = it;
        if (!(*it)->client.alive()) break;  // waiting to spawn: nobody sees it go
    }
    if (chosen == players_.end()) return false;
    (*chosen)->bot.drop_route();
    if ((*chosen)->seated && seats_) {
        seats_->leave((*chosen)->client.entity_id());
    }
    (*chosen)->client.disconnect();
    players_.erase(chosen);
    return true;
}

} // namespace swbfo::core
