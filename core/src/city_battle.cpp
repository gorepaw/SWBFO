#include "swbfo/core/city_battle.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>

#include "swbfo/core/movement.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

bool CityBattleSetup::in_area(Vec3 p) const {
    const double dx = p.x - center.x, dz = p.z - center.z;
    return dx * dx + dz * dz <= area_radius * area_radius;
}

CityBattle::CityBattle(CityBattleSetup setup) : setup_(std::move(setup)) {
    state_.phase = CityPhase::forming;
    state_.town = setup_.town_name;
    state_.center = setup_.center;
    state_.area_radius = float(setup_.area_radius);
    state_.time_left = float(setup_.warning);
    state_.tickets.fill(float(setup_.tickets));
    if (setup_.defender >= 0 && setup_.defender < city_battle_sides && setup_.defender_tickets > 0) {
        state_.tickets[size_t(setup_.defender)] = float(setup_.defender_tickets);
    }
    // (A side not taking part has none: it never fights, Part 7.)
    for (int s = 0; s < city_battle_sides; ++s) {
        if (!setup_.taking_part[size_t(s)]) state_.tickets[size_t(s)] = 0;
    }
    state_.staging = setup_.staging;
    state_.ships = setup_.ships;
    const bool held = setup_.defender >= 0 && setup_.defender < city_battle_sides;
    for (const CommandPost& post : setup_.posts) {
        CityPostState p;
        p.name = post.shown_name();
        p.position = post.position;
        p.radius = float(post.radius);
        if (held) p.owner = p.holder = int8_t(setup_.defender), p.charge = 1;  // (a player city's own posts)
        state_.posts.push_back(std::move(p));
    }
}

bool CityBattle::fighting(int side) const {
    return side >= 0 && side < city_battle_sides && state_.phase != CityPhase::ended &&
           state_.tickets[size_t(side)] > 0;
}

bool CityBattle::can_spawn(int side, size_t post) const {
    return fighting(side) && post < state_.posts.size() && state_.posts[post].owner == side &&
           !state_.posts[post].contested;
}

Vec3 CityBattle::respawn_middle(int side, Vec3 near, double& ring) const {
    int best = -1;
    double best_d = 1e30;
    for (size_t i = 0; i < state_.posts.size(); ++i) {
        if (!can_spawn(side, i)) continue;
        const Vec3 d = state_.posts[i].position - near;
        const double dd = d.x * d.x + d.z * d.z;
        if (dd < best_d) best_d = dd, best = int(i);
    }
    ring = best >= 0 ? setup_.posts[size_t(best)].spawn_radius : 4.0;
    return best >= 0 ? state_.posts[size_t(best)].position
                     : state_.staging[size_t(std::clamp(side, 0, city_battle_sides - 1))];
}

namespace {
// On what's at p's x z, as GameServer::respawn stands a fighter: the floor or
// ground under a meter over `above` (or the terrain there).
Vec3 stood_spawn(const World& world, Vec3 p, double above, double step_up) {
    p = world.clamp(p);
    const double terrain = world.terrain().height_at(p.x, p.z);
    p.y = world.support_at(p.x, p.z, std::max(terrain, above) + 1.0, step_up).height;
    if (p.y < -1e8) p.y = terrain;
    return p;
}
}  // namespace

Vec3 city_spawn_spot(const World& world, Vec3 middle, double ring, uint32_t salt, double step_up) {
    const Vec3 mid = stood_spawn(world, middle, middle.y, step_up);
    const Vec3 chest{0, 1.0, 0}, knee{0, 0.6, 0};
    MoveParams move;
    move.step_up = step_up;
    // Ground a bots' grid stands on (NavGrid::stands), at the spot and round
    // it out to half a cell each way (a grid's cells lie where its
    // battlefield puts them: whichever holds the spot, its middle is in
    // there): Coronet's South-East Outskirts, Central Panshee's North and
    // nine more posts and staging points put a fighter or three against a
    // wall or among props that passed the probes below.
    const auto grid_stands = [&](Vec3 p) {
        const double half = NavGrid::Settings{}.cell * 0.5;
        for (int c = 0; c < 9; ++c) {
            const Vec3 q{p.x + (c % 3 - 1) * half, p.y, p.z + (c / 3 - 1) * half};
            if (!NavGrid::stands(world, q, move)) return false;
        }
        return true;
    };
    // First as strictly as bots' routes judge ground (within a meter of the
    // middle's level, under 40 degrees, half a meter clear of walls and props
    // all round); where nothing round passes, as loosely as one can still
    // stand there (1.5 m, 55 degrees), before everyone on the middle.
    for (const bool strict : {true, false}) {
        const double level = strict ? 1.0 : 1.5;  // m off the middle's ground, at most
        const double min_normal_y = std::cos((strict ? 40 : MoveParams{}.max_slope_degrees) * std::numbers::pi / 180);
        constexpr double body = 0.5;
        for (uint32_t k = 0; k < 16; ++k) {
            const double angle = double((salt + k) % 16) * (std::numbers::pi / 8);
            const Vec3 p = stood_spawn(
                world, {middle.x + std::cos(angle) * ring, middle.y, middle.z + std::sin(angle) * ring}, middle.y, step_up);
            const World::Ground g = world.ground_at(p.x, p.z, p.y, 0.05);
            if (g.water || std::abs(p.y - mid.y) > level) continue;
            if (!g.on_floor && g.normal.y < min_normal_y) continue;
            if (world.walk_blocked(mid + chest, p + chest)) continue;
            bool clear = true;
            for (int d = 0; d < 8 && clear && strict; ++d) {
                const double a = d * (std::numbers::pi / 4);
                clear = !world.walk_blocked(p + knee, p + knee + Vec3{std::cos(a) * body, 0, std::sin(a) * body});
            }
            if (clear && strict) clear = grid_stands(p);
            if (clear) return p;
        }
    }
    return mid;
}

Vec3 CityBattle::respawn_point(int side, Vec3 near, uint32_t salt) const {
    int best = -1;
    double best_d = 1e30;
    for (size_t i = 0; i < state_.posts.size(); ++i) {
        if (!can_spawn(side, i)) continue;
        const Vec3 d = state_.posts[i].position - near;
        const double dd = d.x * d.x + d.z * d.z;
        if (dd < best_d) best_d = dd, best = int(i);
    }
    Vec3 at = best >= 0 ? state_.posts[size_t(best)].position
                        : state_.staging[size_t(std::clamp(side, 0, city_battle_sides - 1))];
    // Spread round it (a post's spawn ring, as Battlefront's posts without
    // spawn points): `salt` turns each fighter a different way.
    const double angle = double(salt % 16) * (std::numbers::pi / 8);
    const double ring = best >= 0 ? setup_.posts[size_t(best)].spawn_radius : 4.0;
    at.x += std::cos(angle) * ring;
    at.z += std::sin(angle) * ring;
    return at;
}

void CityBattle::finish(int winner, std::vector<CityBattleEvent>& events) {
    if (state_.phase == CityPhase::ended) return;
    state_.phase = CityPhase::ended;
    state_.winner = int8_t(winner);
    state_.time_left = float(setup_.results);
    events.push_back({CityBattleEvent::ended, winner, -1});
}

void CityBattle::abandon(std::vector<CityBattleEvent>& events) { finish(-1, events); }

int CityBattle::placement(int side) const {
    if (state_.phase != CityPhase::ended || state_.winner < 0 || side < 0 || side >= city_battle_sides) return 0;
    if (uncontested_) return 0;
    if (side == state_.winner) return 1;
    const auto it = std::find(out_order_.begin(), out_order_.end(), side);
    if (it == out_order_.end()) return 0;
    return city_battle_sides - int(it - out_order_.begin());
}

void CityBattle::check_out(int side, std::vector<CityBattleEvent>* events) {
    if (state_.phase != CityPhase::live) return;
    std::vector<CityBattleEvent> local;
    std::vector<CityBattleEvent>& out = events != nullptr ? *events : local;
    // A side out loses its posts (no one left to hold them).
    for (CityPostState& post : state_.posts) {
        if (post.owner == side) post.owner = -1, post.charge = 0;
        if (post.holder == side) post.holder = -1, post.charge = 0;
    }
    out.push_back({CityBattleEvent::side_out, side, -1});
    if (std::find(out_order_.begin(), out_order_.end(), side) == out_order_.end()) out_order_.push_back(side);
    int left = -1, count = 0;
    for (int s = 0; s < city_battle_sides; ++s) {
        if (state_.tickets[size_t(s)] > 0) left = s, ++count;
    }
    if (count <= 1) finish(count == 1 ? left : -1, out);
}

std::vector<CityBattleEvent> CityBattle::killed(int side) { return lose(side, 1); }

std::vector<CityBattleEvent> CityBattle::lose(int side, double tickets) {
    std::vector<CityBattleEvent> events;
    if (state_.phase != CityPhase::live || !fighting(side) || tickets <= 0) return events;
    float& t = state_.tickets[size_t(side)];
    t = float(std::max(0.0, double(t) - tickets));
    if (t <= 0) check_out(side, &events);
    return events;
}

void CityBattle::capture(double dt, std::span<const Unit> units, std::vector<CityBattleEvent>& events) {
    for (size_t i = 0; i < state_.posts.size(); ++i) {
        const CommandPost& def = setup_.posts[i];
        CityPostState& post = state_.posts[i];
        std::array<int, city_battle_sides> present{};
        for (const Unit& unit : units) {
            // (Soldiers on foot only: a vehicle's riders count for nothing.)
            if (unit.on_foot && fighting(unit.side) && def.contains(unit.position)) ++present[size_t(unit.side)];
        }
        int sides_in = 0, side = -1;
        for (int s = 0; s < city_battle_sides; ++s) {
            if (present[size_t(s)] > 0) ++sides_in, side = s;
        }
        post.contested = sides_in > 1;
        if (sides_in != 1) continue;  // nobody, or contested: it keeps its charge
        const double soldiers = std::min(present[size_t(side)], max_capturing_soldiers);
        if (post.owner == side) {
            post.charge = float(std::min(1.0, post.charge + soldiers * dt / def.neutralize_time));
        } else if (post.owner >= 0) {
            post.charge = float(post.charge - soldiers * dt / def.neutralize_time);
            if (post.charge <= 0) {
                post.owner = post.holder = -1;
                post.charge = 0;
                events.push_back({CityBattleEvent::neutralized, side, int(i)});
            }
        } else if (post.holder >= 0 && post.holder != side) {
            post.charge = float(post.charge - soldiers * dt / def.capture_time);
            if (post.charge <= 0) post.holder = -1, post.charge = 0;
        } else {
            post.holder = int8_t(side);
            post.charge = float(post.charge + soldiers * dt / def.capture_time);
            if (post.charge >= 1) {
                post.owner = int8_t(side);
                post.charge = 1;
                events.push_back({CityBattleEvent::captured, side, int(i)});
            }
        }
    }
}

std::vector<CityBattleEvent> CityBattle::step(double dt, std::span<const Unit> units) {
    std::vector<CityBattleEvent> events;
    switch (state_.phase) {
    case CityPhase::forming:
        state_.time_left = float(std::max(0.0, state_.time_left - dt));
        if (state_.time_left <= 0) {
            state_.phase = CityPhase::live;
            events.push_back({CityBattleEvent::went_live, -1, -1});
        }
        return events;
    case CityPhase::ended:
        state_.time_left = float(std::max(0.0, state_.time_left - dt));
        return events;
    case CityPhase::live:
        break;
    }
    state_.elapsed += float(dt);
    // A player city's battle no attacker ever came to (Part 7): its
    // defenders' once uncontested_after passes.
    for (const Unit& unit : units) attacked_ = attacked_ || unit.side != setup_.defender;
    if (setup_.uncontested_after > 0 && !attacked_ && state_.elapsed >= setup_.uncontested_after &&
        fighting(setup_.defender)) {
        uncontested_ = true;
        finish(setup_.defender, events);
        return events;
    }
    empty_for_ = units.empty() ? empty_for_ + dt : 0;
    // (One no attacker ever came to goes uncontested, above, not abandoned.)
    const bool awaiting = setup_.uncontested_after > 0 && !attacked_ && fighting(setup_.defender);
    if (empty_for_ >= setup_.abandon_after && !awaiting) {
        abandon(events);
        return events;
    }
    capture(dt, units, events);
    // Bleed: each side loses `bleed` a second for each post it holds fewer
    // than the side holding the most.
    std::array<int, city_battle_sides> held{};
    for (const CityPostState& post : state_.posts) {
        if (post.owner >= 0 && post.owner < city_battle_sides) ++held[size_t(post.owner)];
    }
    const int most = *std::max_element(held.begin(), held.end());
    for (int s = 0; s < city_battle_sides && state_.phase == CityPhase::live; ++s) {
        float& t = state_.tickets[size_t(s)];
        if (t <= 0 || held[size_t(s)] >= most) continue;
        t = float(std::max(0.0, t - setup_.bleed * (most - held[size_t(s)]) * dt));
        if (t <= 0) check_out(s, &events);
    }
    return events;
}

// Placement ------------------------------------------------------------------

bool open_ground_for_post(const World& world, Vec3 at, double& ground) {
    const double terrain = world.terrain().height_at(at.x, at.z);
    if (world.terrain().water_at(at.x, at.z).value_or(-1e9) > terrain + 0.3) return false;  // in water
    const World::Ground g = world.ground_at(at.x, at.z, terrain + 1.0, 0.45);
    if (g.on_floor || g.water || g.height < -1e8 || g.normal.y < std::cos(18.0 * std::numbers::pi / 180)) {
        return false;  // on a building's floor, swimming, a hole, or too steep
    }
    // Under no roof or arch, and clear of buildings, walls and trees round
    // its console and capture ring.
    if (world.floor_between(at.x, at.z, g.height + 0.5, g.height + 40)) return false;
    if (world.near_structure(Vec3{at.x, g.height, at.z}, 5.0)) return false;
    for (int k = 0; k < 9; ++k) {
        const double a = k * (2 * std::numbers::pi / 8);
        const double r = k == 8 ? 0.0 : 4.0;
        const Vec3 feet{at.x + std::cos(a) * r, g.height, at.z + std::sin(a) * r};
        const World::Ground here = world.ground_at(feet.x, feet.z, g.height + 1.0, 0.45);
        if (here.on_floor || std::abs(here.height - g.height) > 1.5) return false;
        if (world.overlaps_walls(Vec3{feet.x, here.height, feet.z}, 0.6, 1.8, 0.45)) return false;
    }
    ground = g.height;
    return true;
}

std::string compass_name(double dx, double dz) {
    // Game x is Galaxies' -x: east is -x, north +z.
    const double east = -dx, north = dz;
    double deg = std::atan2(east, north) * 180 / std::numbers::pi;  // 0 north, 90 east
    if (deg < 0) deg += 360;
    static constexpr const char* names[8] = {"North", "North-East", "East", "South-East",
                                             "South", "South-West", "West", "North-West"};
    return names[int(std::floor((deg + 22.5) / 45.0)) % 8];
}

double city_staging_post_gap(std::span<const CommandPost> posts, Vec3 at) {
    double best = 1e300;
    for (const CommandPost& post : posts) best = std::min(best, std::hypot(post.position.x - at.x, post.position.z - at.z));
    return best;
}

namespace {

// Each side's staging point (plan_city_posts), round `plan`'s posts.
void plan_staging(const World& world, CityPostPlan& plan, Vec3 center, double radius, double turn,
                  const std::optional<Vec3>& hub, const PostReachable& reachable) {
    // Each side's staging point, where its fighters come back while it
    // holds no post: open ground inside the battle's area (outside it one
    // fights for no side), from which a route walks in to a post (the
    // nearest, or the one the others are reached from: one taken, they come
    // back there). Wanted at 1.35 times the radius, but no more than
    // city_staging_past_town past it, and nearer in along its way while its
    // nearest post is farther than city_staging_post_reach (a big town's
    // inner posts stand at 40% of its radius: Mos Eisley's points were 500 m
    // and more from any, a long walk back). None there walking in (a hill's
    // far side, a dell: Bela Vistal's), pulled in a step at a time; none
    // walking in at all, the first open ground; no open ground
    // city_staging_post_clear from every post (a town hemmed in by cliffs or
    // water), the open ground farthest from them.
    const double area = city_area_radius(radius) - 15;
    const double beyond = std::min(radius * 1.35, radius + city_staging_past_town);
    for (int s = 0; s < city_battle_sides; ++s) {
        const double a = turn + s * std::numbers::pi / 2;
        const auto nearest_post = [&](double out) {
            const Vec3 p{center.x + std::cos(a) * out, 0, center.z + std::sin(a) * out};
            double best = 1e300;
            for (const CommandPost& post : plan.posts) {
                best = std::min(best, std::hypot(post.position.x - p.x, post.position.z - p.z));
            }
            return best;
        };
        double first = beyond;
        while (!plan.posts.empty() && first > 20 && nearest_post(first) > city_staging_post_reach) first -= 10;
        if (first <= 20) first = beyond;  // (no post near its way in at all: as it was)
        std::optional<Vec3> chosen, open, crowded;
        double crowded_gap = -1;  // (crowded's nearest post, m)
        for (const double share : {1.35, 1.15, 0.95, 0.75, 0.55, 0.35}) {
            if (share < 1.35 && radius * share >= first) continue;  // (no farther than the first)
            const double out = std::min(share == 1.35 ? first : radius * share, area - 10);
            const Vec3 wanted{center.x + std::cos(a) * out, 0, center.z + std::sin(a) * out};
            int tried = 0;  // routes looked for (at most 8 a step, 20 m apart)
            std::vector<Vec3> failed;
            for (double r = 0; r <= 120 && !chosen && tried < 8; r += 6) {
                const int steps = std::max(1, int(r / 3));
                for (int k = 0; k < steps && !chosen && tried < 8; ++k) {
                    const double b = k * (2 * std::numbers::pi / steps);
                    const Vec3 p{wanted.x + std::cos(b) * r, 0, wanted.z + std::sin(b) * r};
                    if (std::hypot(p.x - center.x, p.z - center.z) > area) continue;
                    double ground = 0;
                    if (!open_ground_for_post(world, p, ground)) continue;
                    const double gap = city_staging_post_gap(plan.posts, p);
                    if (gap < city_staging_post_clear) {  // (in a post's fight)
                        if (gap > crowded_gap) crowded_gap = gap, crowded = Vec3{p.x, ground, p.z};
                        continue;
                    }
                    const Vec3 at{p.x, ground, p.z};
                    if (!open) open = at;
                    if (!hub || !reachable) {
                        chosen = at;
                        continue;
                    }
                    const bool near_failed = std::any_of(failed.begin(), failed.end(), [&](const Vec3& f) {
                        return std::hypot(f.x - at.x, f.z - at.z) < 20;
                    });
                    if (near_failed) continue;
                    ++tried;
                    const CommandPost* nearest = nullptr;
                    for (const CommandPost& post : plan.posts) {
                        if (nearest == nullptr || std::hypot(post.position.x - at.x, post.position.z - at.z) <
                                                      std::hypot(nearest->position.x - at.x, nearest->position.z - at.z)) {
                            nearest = &post;
                        }
                    }
                    const bool to_nearest = nearest != nullptr && std::hypot(nearest->position.x - hub->x,
                                                                             nearest->position.z - hub->z) > 1;
                    if ((to_nearest && reachable(at, nearest->position)) || reachable(at, *hub)) {
                        chosen = at;
                    } else {
                        failed.push_back(at);
                    }
                }
            }
            if (chosen || !hub || !reachable) break;
        }
        if (!chosen) chosen = open;
        if (!chosen) chosen = crowded;
        if (!chosen) {
            const double out = std::min(beyond, area - 10);
            Vec3 at{center.x + std::cos(a) * out, 0, center.z + std::sin(a) * out};
            at.y = world.terrain().height_at(at.x, at.z);
            chosen = at;
        }
        plan.staging[size_t(s)] = *chosen;
    }
}

}  // namespace

std::span<const std::string_view> city_vehicle_classes(int side, bool medium) {
    // (pvp.h's sides: the Rebellion, the Empire, the Republic, the Separatists.)
    static constexpr std::array<std::string_view, 1> rebel_light{"imp_hover_speederbike"};
    static constexpr std::array<std::string_view, 1> rebel_medium{"all_hover_combatspeeder"};
    static constexpr std::array<std::string_view, 1> empire_light{"imp_hover_speederbike"};
    static constexpr std::array<std::string_view, 2> empire_medium{"imp_walk_atst", "imp_hover_fightertank"};
    static constexpr std::array<std::string_view, 2> republic_light{"rep_hover_barcspeeder", "rep_walk_oneman_atst"};
    static constexpr std::array<std::string_view, 1> republic_medium{"rep_hover_fightertank"};
    static constexpr std::array<std::string_view, 1> cis_light{"cis_hover_stap"};
    static constexpr std::array<std::string_view, 2> cis_medium{"cis_hover_aat", "cis_tread_hailfire"};
    switch (side) {
        case 0: return medium ? std::span<const std::string_view>(rebel_medium) : rebel_light;
        case 1: return medium ? std::span<const std::string_view>(empire_medium) : empire_light;
        case 2: return medium ? std::span<const std::string_view>(republic_medium) : republic_light;
        case 3: return medium ? std::span<const std::string_view>(cis_medium) : cis_light;
        default: return {};
    }
}

std::vector<CityVehicleSpawn> plan_city_vehicle_spawns(const World& world, std::span<const CommandPost> posts,
                                                       Vec3 center, double radius, const PostReachable& reachable) {
    std::vector<CityVehicleSpawn> out;
    for (size_t i = 0; i < posts.size(); ++i) {
        const CommandPost& post = posts[i];
        int tried = 0;  // routes looked for (at most 6 a post)
        std::optional<CityVehicleSpawn> found;
        for (double r = city_vehicle_spawn_near; r <= city_vehicle_spawn_far && !found && tried < 6; r += 3) {
            for (int k = 0; k < 16 && !found && tried < 6; ++k) {
                // (Starting outward, away from the town's middle.)
                const double out_angle = std::atan2(post.position.z - center.z, post.position.x - center.x);
                const double a = out_angle + k * (2 * std::numbers::pi / 16);
                const Vec3 p{post.position.x + std::cos(a) * r, 0, post.position.z + std::sin(a) * r};
                const bool crowded =
                    std::any_of(posts.begin(), posts.end(), [&](const CommandPost& other) {
                        return std::hypot(other.position.x - p.x, other.position.z - p.z) <
                               city_vehicle_spawn_near - 1;
                    }) ||
                    std::any_of(out.begin(), out.end(), [&](const CityVehicleSpawn& other) {
                        return std::hypot(other.position.x - p.x, other.position.z - p.z) < 10;
                    });
                if (crowded) continue;
                double ground = 0;
                if (!open_ground_for_post(world, p, ground)) continue;
                const Vec3 at{p.x, ground, p.z};
                if (reachable) {
                    ++tried;
                    if (!reachable(post.position, at)) continue;
                }
                CityVehicleSpawn spawn;
                spawn.position = at;
                // Facing away from its post (game yaw: forward is -sin, -cos).
                spawn.yaw = std::atan2(-(at.x - post.position.x), -(at.z - post.position.z));
                spawn.post = int(i);
                spawn.medium = radius >= city_medium_vehicle_town &&
                               std::hypot(post.position.x - center.x, post.position.z - center.z) >= 0.7 * radius;
                found = spawn;
            }
        }
        if (found) out.push_back(*found);
    }
    return out;
}

CityPostPlan plan_city_posts(const World& world, const std::string& town_name, Vec3 center, double radius,
                             double turn, const PostReachable& reachable, const std::vector<CommandPost>& placed,
                             const std::vector<Vec3>& staging) {
    CityPostPlan plan;
    radius = std::max(radius, 60.0);
    // The town file's staging points, a side each, handed round by the turn
    // (the side whose way the turn points first), on the ground there. One
    // within city_staging_post_clear of a post (admin report 277: Bestine's
    // north point, 38 m from Bestine North) is the planner's instead, for
    // its side (the town files are held to it: city_battle_test).
    const bool staged = staging.size() >= size_t(city_battle_sides);
    const auto hand_staging = [&](const std::optional<Vec3>& hub) {
        const double quarter = std::numbers::pi / 2;
        const auto k = size_t(std::floor(std::fmod(std::fmod(turn, 4 * quarter) + 4 * quarter, 4 * quarter) / quarter));
        bool too_near = false;
        for (int s = 0; s < city_battle_sides; ++s) {
            Vec3 at = staging[(size_t(s) + k) % staging.size()];
            const double terrain = world.terrain().height_at(at.x, at.z);
            const World::Ground g = world.ground_at(at.x, at.z, terrain + 3.0, 0.45);
            at.y = g.height < -1e8 ? terrain : g.height;
            plan.staging[size_t(s)] = at;
            too_near = too_near || city_staging_post_gap(plan.posts, at) < city_staging_post_clear;
        }
        if (!too_near) return;
        CityPostPlan planned = plan;
        plan_staging(world, planned, center, radius, turn, hub, reachable);
        for (int s = 0; s < city_battle_sides; ++s) {
            const double gap = city_staging_post_gap(plan.posts, plan.staging[size_t(s)]);
            if (gap < city_staging_post_clear && city_staging_post_gap(plan.posts, planned.staging[size_t(s)]) > gap) {
                plan.staging[size_t(s)] = planned.staging[size_t(s)];
            }
        }
    };
    if (!placed.empty()) {
        // Placed by hand (a town built over all its open ground: the
        // Trade Outpost's slab and buildings), on the ground players stand
        // on there: a floor's, if it's on one.
        plan.posts = placed;
        for (CommandPost& post : plan.posts) {
            const double terrain = world.terrain().height_at(post.position.x, post.position.z);
            const World::Ground g = world.ground_at(post.position.x, post.position.z, terrain + 3.0, 0.45);
            post.position.y = g.height < -1e8 ? terrain : g.height;
            post.low = post.position.y - 4;
            post.high = post.position.y + 6;
        }
        const auto nearest = std::min_element(plan.posts.begin(), plan.posts.end(), [&](const CommandPost& a, const CommandPost& b) {
            return std::hypot(a.position.x - center.x, a.position.z - center.z) <
                   std::hypot(b.position.x - center.x, b.position.z - center.z);
        });
        plan.hub = nearest->position;
        if (staged) {
            hand_staging(plan.hub);
        } else {
            plan_staging(world, plan, center, radius, turn, plan.hub, reachable);
        }
        plan.vehicle_spawns = plan_city_vehicle_spawns(world, plan.posts, center, radius, reachable);
        return plan;
    }
    // Searches outward from a wanted spot, on rings 4 m apart, for open
    // ground not too near a post placed already (and, with `must_reach`,
    // reached from there and reaching it: at most a dozen such spots tried).
    std::optional<Vec3> must_reach;
    const auto place = [&](Vec3 wanted, Vec3& out) {
        int tried = 0;
        for (double r = 0; r <= 80; r += 4) {
            const int steps = r == 0 ? 1 : std::max(8, int(2 * std::numbers::pi * r / 4));
            for (int k = 0; k < steps; ++k) {
                const double a = k * (2 * std::numbers::pi / steps);
                const Vec3 at{wanted.x + std::cos(a) * r, 0, wanted.z + std::sin(a) * r};
                double ground = 0;
                if (!open_ground_for_post(world, at, ground)) continue;
                const bool crowded = std::any_of(plan.posts.begin(), plan.posts.end(), [&](const CommandPost& p) {
                    return std::hypot(p.position.x - at.x, p.position.z - at.z) < 30;
                });
                if (crowded) continue;
                if (must_reach) {
                    if (++tried > 12) return false;
                    const Vec3 spot{at.x, ground, at.z};
                    if (!reachable(*must_reach, spot) || !reachable(spot, *must_reach)) continue;
                }
                out = Vec3{at.x, ground, at.z};
                return true;
            }
        }
        return false;
    };
    std::vector<std::pair<double, double>> wanted_at;  // each post's angle and distance
    const auto add = [&](double angle, double distance, bool outskirts) {
        const Vec3 wanted{center.x + std::cos(angle) * distance, 0, center.z + std::sin(angle) * distance};
        Vec3 at;
        if (!place(wanted, at)) return;
        wanted_at.emplace_back(angle, distance);
        CommandPost post;
        post.name = std::format("cp{}", plan.posts.size() + 1);
        post.label = std::format("{} {}{}", town_name, compass_name(at.x - center.x, at.z - center.z),
                                 outskirts ? " Outskirts" : "");
        post.position = at;
        post.radius = 8;
        post.spawn_radius = 5;
        post.low = at.y - 4;
        post.high = at.y + 6;
        plan.posts.push_back(std::move(post));
    };
    for (int i = 0; i < 4; ++i) add(turn + i * std::numbers::pi / 2, radius * 0.4, false);
    for (int i = 0; i < 4; ++i) add(turn + std::numbers::pi / 4 + i * std::numbers::pi / 2, radius, true);
    if (reachable && plan.posts.size() > 1) {
        // The inner post reaching the most others and reached from them
        // (both ways: one on a ledge reaches all below it, and none reaches
        // it) is where the rest are reached from; one it doesn't reach so
        // is placed again.
        const size_t inner = std::min<size_t>(4, plan.posts.size());
        size_t from = 0;
        int best = -1;
        std::vector<std::vector<char>> reaches(inner, std::vector<char>(plan.posts.size(), 1));
        for (size_t i = 0; i < inner; ++i) {
            int count = 0;
            for (size_t j = 0; j < plan.posts.size(); ++j) {
                if (i == j) continue;
                reaches[i][j] = reachable(plan.posts[i].position, plan.posts[j].position) &&
                                reachable(plan.posts[j].position, plan.posts[i].position);
                count += reaches[i][j];
            }
            if (count > best) best = count, from = i;
        }
        must_reach = plan.posts[from].position;
        std::vector<CommandPost> kept;
        for (size_t j = 0; j < plan.posts.size(); ++j) {
            if (j == from || reaches[from][j]) {
                kept.push_back(plan.posts[j]);
                continue;
            }
            // Searched again from where it was wanted, the others standing.
            CommandPost post = plan.posts[j];
            std::vector<CommandPost> others = plan.posts;
            others.erase(others.begin() + std::ptrdiff_t(j));
            std::swap(plan.posts, others);
            const auto [angle, distance] = wanted_at[j];
            const Vec3 wanted{center.x + std::cos(angle) * distance, 0, center.z + std::sin(angle) * distance};
            Vec3 at;
            const bool found = place(wanted, at);
            std::swap(plan.posts, others);
            if (!found) continue;
            post.position = at;
            post.low = at.y - 4;
            post.high = at.y + 6;
            kept.push_back(std::move(post));
        }
        plan.posts = std::move(kept);
    }
    // Short of 8: more spots, between the rings' (inside them, then
    // outside), reached from the same post.
    for (const double share : {0.7, 0.2, 1.2}) {
        for (int k = 0; k < 8 && plan.posts.size() < 8; ++k) {
            add(turn + std::numbers::pi / 8 + k * std::numbers::pi / 4, radius * share, share > 1);
        }
    }
    const std::optional<Vec3> hub = must_reach;  // (the post the others are reached from)
    must_reach.reset();
    if (hub) {
        plan.hub = *hub;
    } else if (!plan.posts.empty()) {
        plan.hub = plan.posts.front().position;
    }
    // The same label twice (two posts the same way): number them.
    for (size_t i = 0; i < plan.posts.size(); ++i) {
        int n = 1;
        for (size_t j = i + 1; j < plan.posts.size(); ++j) {
            if (plan.posts[j].label == plan.posts[i].label) plan.posts[j].label += std::format(" {}", ++n);
        }
    }
    if (staged) {
        hand_staging(hub);
    } else {
        plan_staging(world, plan, center, radius, turn, hub, reachable);
    }
    plan.vehicle_spawns = plan_city_vehicle_spawns(world, plan.posts, center, radius, reachable);
    return plan;
}

}  // namespace swbfo::core
