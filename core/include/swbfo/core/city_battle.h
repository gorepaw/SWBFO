#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "swbfo/core/conquest.h"
#include "swbfo/core/pvp.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

class World;

// City battles (docs/CITY_BATTLES.md, Part 2): a four-way conquest over a
// Galaxies town, in the open world. The four sides are pvp sides (pvp.h:
// 0 the Rebellion .. 3 the Separatists), each against the other three.
inline constexpr int city_battle_sides = pvp_side_count;

// A city battle's vehicle spawn (docs/CITY_BATTLES.md, Part 4): beside
// post `post`, giving the side holding it a light vehicle, or a medium one.
// Or (Part 6, bug report 208) a capital ship's hangar's loaner: side
// `hangar`'s ship of class `cls`, while its ship's hangar is its side's,
// the next one `respawn` seconds after it's flown out or destroyed.
struct CityVehicleSpawn {
    Vec3 position;  // game space, on the ground (a hangar's: on its deck)
    double yaw = 0;
    int post = -1;
    bool medium = false;
    int hangar = -1;   // the side whose hangar it's in; -1: a post's
    std::string cls;   // a hangar's: its class (ships.h's world_ship_classes)
    double respawn = 0;  // s; 0: city_vehicle_respawn
};

// A big town's capital ship (docs/CITY_BATTLES.md, Part 6), as clients see
// it: its side's ship (city_ship_battlefield's), its hangar's middle at
// `at`, turned `yaw` (a game yaw: CapitalShip's). Server and clients lift
// it the same way from this (lift_city_ship, city_ships.h).
struct CityShipPlacement {
    int8_t side = -1;
    Vec3 at;
    float yaw = 0;
    friend bool operator==(const CityShipPlacement&, const CityShipPlacement&) = default;
};

struct CityBattleSetup {
    std::string town_id;    // its HubTown's id
    std::string town_name;  // "Theed"
    Vec3 center;            // game space
    double area_radius = 200;  // m: inside it, everyone fights
    // Its command posts (neutral at the start), and each side's staging
    // point: where its fighters respawn holding no post (outside the town).
    std::vector<CommandPost> posts;
    std::array<Vec3, city_battle_sides> staging{};
    std::vector<CityVehicleSpawn> vehicle_spawns;  // Part 4
    std::vector<CityShipPlacement> ships;          // Part 6: a big town's
    double tickets = 150;          // reinforcements a side
    // The defenders' own (a player city's: a Stronghold's more, Part 7); 0: `tickets`.
    double defender_tickets = 0;
    double bleed = 1.0 / 30;       // a second, per post held fewer than the side holding the most
    double warning = 60;           // seconds from its announcement to its going live
    double results = 20;           // seconds the result shows before it's over
    double abandon_after = 600;    // seconds live with no fighter in the area: it ends, no winner
    // A player city's battle (Part 7): the city's id (0: a town's), the side
    // whose city it is (its posts start held by it; -1: none, all neutral),
    // the sides taking part (the rest never fight in it: no reinforcements,
    // no place; a player city's has all four, the user's 2026-12-25), and
    // seconds live with no attacker (player or bot) ever in the area before
    // its defenders win it uncontested (0: never).
    uint64_t city = 0;
    int defender = -1;
    std::array<bool, city_battle_sides> taking_part{true, true, true, true};
    double uncontested_after = 0;

    bool in_area(Vec3 p) const;
};

enum class CityPhase : uint8_t { forming = 0, live = 1, ended = 2 };

// A post as clients see it (net's: in the snapshot's city_battle).
struct CityPostState {
    std::string name;
    Vec3 position;
    float radius = 8;
    int8_t owner = -1;   // side holding it; -1: neutral
    int8_t holder = -1;  // side the charge belongs to
    float charge = 0;    // 0..1
    bool contested = false;
    friend bool operator==(const CityPostState&, const CityPostState&) = default;
};

// A city battle as the server runs it and clients draw it.
struct CityBattleState {
    CityPhase phase = CityPhase::forming;
    std::string town;   // its name
    Vec3 center;
    float area_radius = 0;
    float time_left = 0;  // forming: seconds to going live; ended: to its end
    float elapsed = 0;    // seconds live
    std::array<float, city_battle_sides> tickets{};
    std::array<uint16_t, city_battle_sides> fighters{};  // in the area now (players and bots)
    std::array<Vec3, city_battle_sides> staging{};
    std::vector<CityPostState> posts;
    std::vector<CityShipPlacement> ships;  // Part 6 (the setup's)
    int8_t winner = -1;  // when ended: the side left; -1: none (abandoned)
    friend bool operator==(const CityBattleState&, const CityBattleState&) = default;
};

// The planet's next city battle (bug report 24): the town picked for the
// coming :00 or :30 and how long until then, for the map.
struct NextCityBattle {
    std::string town;  // its name; empty: none coming
    Vec3 center;
    float area_radius = 0;
    uint32_t starts_in = 0;  // s from the snapshot it came in to the slot (a battle on there holds it)
    friend bool operator==(const NextCityBattle&, const NextCityBattle&) = default;
};

struct CityBattleEvent {
    enum Kind : uint8_t { went_live, captured, neutralized, side_out, ended };
    Kind kind = went_live;
    int side = -1;  // who took or neutralized it; who's out; ended: the winner (-1 none)
    int post = -1;
};

// The rules, without networking: Conquest's capturing (one side alone in a
// post takes it, more soldiers faster, up to max_capturing_soldiers; two or
// more sides in it: contested), reinforcements spent by deaths and bled for
// holding fewer posts than the leader, a side with none left out, and the
// last side left the winner. No time limit (the user's): a battle nobody
// fights in for abandon_after ends with no winner.
class CityBattle {
public:
    explicit CityBattle(CityBattleSetup setup);

    struct Unit {
        int side = -1;
        Vec3 position;
        // In any seat of a vehicle (a mount or speeder too) it counts for
        // nothing at a post: it neither captures nor contests one (bug report
        // 195). It still keeps the battle from being abandoned.
        bool on_foot = true;
        // A player (not a bot or a villager).
        bool player = false;
    };
    // Advances by `dt`. `units`: the living fighters in the area.
    std::vector<CityBattleEvent> step(double dt, std::span<const Unit> units);
    // A fighter of `side` died in the battle: one reinforcement spent.
    // Returns what that did (the side out; the battle won).
    std::vector<CityBattleEvent> killed(int side);
    // `side` loses `tickets` reinforcements (its capital ship's systems, C9).
    std::vector<CityBattleEvent> lose(int side, double tickets);
    // Whether `side` still fights (has reinforcements, the battle not over).
    bool fighting(int side) const;
    // Whether a fighter of `side` may respawn at post `post` now.
    bool can_spawn(int side, size_t post) const;
    // Where a fighter of `side` respawns, dead at `near`: the nearest post
    // its side holds (not contested), else its staging point.
    Vec3 respawn_point(int side, Vec3 near, uint32_t salt = 0) const;
    // The same post or staging point (its middle), and the ring m round it
    // fighters are spread on: city_spawn_spot picks their spot on it.
    Vec3 respawn_middle(int side, Vec3 near, double& ring) const;
    // Every fighter count, for the state (the server's tally).
    void set_fighters(const std::array<uint16_t, city_battle_sides>& fighters) { state_.fighters = fighters; }
    // Over and its result shown: the server takes it down.
    bool finished() const { return state_.phase == CityPhase::ended && state_.time_left <= 0; }
    // Ends it now (abandoned, the server stopping): no winner.
    void abandon(std::vector<CityBattleEvent>& events);
    // Where `side` finished (bug report 43): 1 the winner, then the side out
    // last 2nd, and so on (the first out last of the four); 0 while it's
    // still fighting, or in a battle that ended with no winner.
    // (Won uncontested, Part 7: placement 0 for everyone, as with no winner.)
    int placement(int side) const;
    // Whether its defenders won it with no attacker ever in the area
    // (CityBattleSetup::uncontested_after).
    bool uncontested() const { return uncontested_; }

    const CityBattleState& state() const { return state_; }
    const CityBattleSetup& setup() const { return setup_; }

private:
    void capture(double dt, std::span<const Unit> units, std::vector<CityBattleEvent>& events);
    void finish(int winner, std::vector<CityBattleEvent>& events);
    void check_out(int side, std::vector<CityBattleEvent>* events);

    CityBattleSetup setup_;
    CityBattleState state_;
    double empty_for_ = 0;  // seconds live with no fighter in the area
    std::vector<int> out_order_;  // the sides out, in the order they went
    bool attacked_ = false;     // an attacker has been in the area (Part 7)
    bool uncontested_ = false;  // won uncontested
};

// Faction Points a city battle's player who fought earns by where their side
// finished (bug report 43; 1st raised from 400 by bug report 225): 500 for 1st,
// 300 for 2nd, 200 for 3rd, 100 for 4th; and 100 in a battle that ended with no
// winner (placement 0). Reputation with the side is the same number
// (city_reputation_reward, planet_control.h).
inline constexpr std::array<int64_t, 5> city_placement_points{100, 500, 300, 200, 100};
inline int64_t city_placement_reward(int placement) {
    return city_placement_points[size_t(std::clamp(placement, 0, int(city_placement_points.size()) - 1))];
}

// Where a town's eight posts go (docs/CITY_BATTLES.md, Posts): four inside
// (at 40% of `radius`), four on the outskirts (at `radius`), the rings 45
// degrees apart and the set turned by `turn` radians; each moved to the
// nearest open ground (terrain one walks on, under no roof, clear of walls
// and buildings, out of deep water) within 80 m, else left out. Named from
// the town and the compass ("Theed North", "Theed South-East Outskirts").
// The staging points: at the four compass points turned the same way, side
// 0 first, on the ground inside the battle's area (city_area_radius), at
// 1.35 times the radius (at most city_staging_past_town past it, and within
// city_staging_post_reach of a post) or, with `reachable`, nearer where a route walks
// in from there to a post (its nearest, or `hub`). Game space.
struct CityPostPlan {
    std::vector<CommandPost> posts;
    std::array<Vec3, city_battle_sides> staging{};
    std::vector<CityVehicleSpawn> vehicle_spawns;  // plan_city_vehicle_spawns'
    // With `reachable`, the post the others (and the staging points) are
    // reached from; else the first.
    Vec3 hub{};
};
// With `reachable` (whether one walks from a to b: a NavGrid's routes), a
// post no route reaches from the inner post reaching the most others (a
// walled yard's) is placed again where one does, or left out. Short of 8
// then (hills, walls, water), more spots are tried, between the rings and
// inside and outside them, until there are 8 or none is left to try.
// `placed`, a town file's BattlePost lines, are its posts instead (set on
// the ground there; the hub the one nearest its middle), and its staging
// points are planned round them. `staging`, its BattleStaging lines (at
// least city_battle_sides of them), are its staging points instead, handed
// round the sides by the turn. (A hub plans every battle at turn 0, and
// hands the staging points round with turn_city_staging: bug report 41.)
using PostReachable = std::function<bool(Vec3 from, Vec3 to)>;
// A city battle's area round a town of `town_radius` m: 1.5 times it, at
// least 200 m.
inline double city_area_radius(double town_radius) { return std::max(200.0, 1.5 * town_radius); }
// A player city's battle (docs/CITY_BATTLES.md Part 7, proposals): its area
// 1.25 times the city's limits, at least 150 m; 100 reinforcements a side;
// won by its defenders after 10 minutes live with no attacker ever in the
// area (its bots only play while a player is near: nobody came).
inline double player_city_area_radius(double limits) { return std::max(150.0, 1.25 * limits); }
inline constexpr double player_city_tickets = 100;
inline constexpr double player_city_uncontested_after = 600;
// Meters past a town's radius its staging points are wanted, at most (else
// 1.35 times the radius): a big town's were far out in the desert.
inline constexpr double city_staging_past_town = 80;
// Meters from its nearest post a staging point is wanted, at most: pulled in
// along its way from the town's edge until it is.
inline constexpr double city_staging_post_reach = 150;
// Meters a staging point keeps from every post, at least: one on a post
// brought a side holding none back on it (the Trade Outpost's, a mountain at
// its back, fell back to the first open ground: its square's post), and at
// 30 m Bestine's north point stood 38 m from Bestine North, a side's fighters
// coming back in the post's fight (admin report 277: "the staging point is
// like right next to a command post, too close"). 75 m: a Battlefront II
// conquest spawn's nearest other post is 97 m off at the median (54 m at the
// tenth percentile), its posts 95 m apart, a town's 129 m; with
// city_staging_post_reach a point stands 75 to 150 m from its nearest post.
// The planner keeps it; a town file's BattleStaging line breaking it is
// planned again (plan_city_posts), and the town files are held to it
// (city_battle_test, swbfo_hub_audit --battle-posts).
inline constexpr double city_staging_post_clear = 75;
// Meters from `at` to the nearest of `posts` along the ground (x z), 1e300
// with none.
double city_staging_post_gap(std::span<const CommandPost> posts, Vec3 at);
// Meters past a city battle's area a bot's flyer may go (Part 5, proposal).
inline constexpr double city_flight_margin = 800;
// Its reach (bug reports 29 and 33): a fighter stays in the battle, at any
// height, out to city_flight_margin past its area or this far past its
// farthest capital ship's hull, whichever is farther (GameServer::city_battle_reach).
// Joining one still takes walking into the area (or aboard a ship).
inline constexpr double city_reach_past_ships = 500;
// Bot pilots (Part 5, proposals, Orbital Assault's share): a quarter of a
// side's bots fly while fewer than a quarter of its fighters are up, from a
// starport pad this far past the battle's area at most.
inline constexpr double city_air_share = 0.25;
inline constexpr double city_pad_reach = 600;
// Whether a world pad at `pad` serves a city battle's pilots.
inline bool city_pad_in_reach(const CityBattleState& battle, Vec3 pad) {
    return std::hypot(pad.x - battle.center.x, pad.z - battle.center.z) <= battle.area_radius + city_pad_reach;
}
// The surfaces a reachability check's route may look at
// (NavGrid::find_path's `most`): a failed one otherwise searched all of a
// town's grid, and planning a hilly town took minutes. A route not found in
// them counts as none: the post is tried somewhere else.
inline constexpr size_t city_post_route_most = 250000;
// Where a fighter coming back round `middle` (a post, a staging point) on a
// `ring` m ring stands: the spot `salt` turns it to (one of 16 round), on
// what's there as GameServer::respawn stands it, if that's ground to stand
// on at the middle's level (not deep water, not down a bank or up on a roof,
// not a slope steeper than 40 degrees, nothing solid between it and the
// middle nor within half a meter of it, and ground a bots' grid stands on:
// NavGrid::stands, there and a half cell round); else the next round that is; else
// the same, judged as loosely as one can still stand (1.5 m off level, 55
// degrees, no clearance); else the middle itself. Spots off its level put
// fighters on Theed's channel banks and on ledges under Deeja Peak's posts.
Vec3 city_spawn_spot(const World& world, Vec3 middle, double ring, uint32_t salt, double step_up);
CityPostPlan plan_city_posts(const World& world, const std::string& town_name, Vec3 center, double radius,
                             double turn, const PostReachable& reachable = {},
                             const std::vector<CommandPost>& placed = {},
                             const std::vector<Vec3>& staging = {});
// Bug report 41: a town's posts and its four staging points are the same
// every battle, so its fights can be tuned: its file's BattlePost and
// BattleStaging lines (every town has them; `swbfo_hub_audit --battle-posts`
// checks them, and prints a town without them its lines), else
// plan_city_posts' at turn 0. Only which side starts from which point goes
// round: each battle hands them on `quarters` quarter turns (side s gets the
// point side s + quarters had at turn 0).
inline void turn_city_staging(CityPostPlan& plan, int quarters) {
    const std::array<Vec3, city_battle_sides> was = plan.staging;
    const int n = city_battle_sides;
    for (int s = 0; s < n; ++s) plan.staging[size_t(s)] = was[size_t(((s + quarters) % n + n) % n)];
}
// Ground vehicles at the posts (docs/CITY_BATTLES.md, Part 4, proposals):
// a spawn this far from its post (clear of its capture ring), a medium one
// at an outskirts post of a town this big, and Battlefront's SpawnTime and
// ExpireTimeField.
inline constexpr double city_vehicle_spawn_near = 12, city_vehicle_spawn_far = 30;
inline constexpr double city_medium_vehicle_town = 250;
inline constexpr double city_vehicle_respawn = 60;
inline constexpr double city_vehicle_expire = 40;
// A spawn's wait for its next vehicle: its own (a hangar's, Battlefront's
// SpawnTime), else city_vehicle_respawn.
inline double city_vehicle_wait(const CityVehicleSpawn& spawn) {
    return spawn.respawn > 0 ? spawn.respawn : city_vehicle_respawn;
}
// The Battlefront classes a side's light or medium spawn gives (one at
// random each time; ships.h's world_ground_classes).
std::span<const std::string_view> city_vehicle_classes(int side, bool medium);
// A spawn beside each post: open ground city_vehicle_spawn_near to _far
// from it, clear of every post's ring and the others' spawns, and with
// `reachable`, walked to from it. A post with none gets none. Medium at an
// outskirts post (70% of `radius` and more out) of a town of
// city_medium_vehicle_town m and more. Faces away from the post.
std::vector<CityVehicleSpawn> plan_city_vehicle_spawns(const World& world, std::span<const CommandPost> posts,
                                                       Vec3 center, double radius,
                                                       const PostReachable& reachable = {});
// Whether a post may stand at `at` (game x, z; y found): open ground as
// plan_city_posts wants it. Sets `ground` to the height there.
bool open_ground_for_post(const World& world, Vec3 at, double& ground);
// The compass word for a direction in game space (x east... game x is
// Galaxies' -x, so the compass is read in Galaxies' frame): "North",
// "South-East"...
std::string compass_name(double dx, double dz);

}  // namespace swbfo::core
