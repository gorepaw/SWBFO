// Checks that a player can walk to everyone a galaxy's hubs place: each
// standing [npc] and each mission terminal, from where players come into its
// town (its travel point, else its center), over the planet's walkable ground
// (the grid bots and the hubs' crowds walk on, sized for a player: a body's
// radius from walls, no more; bots keep 0.15 m farther, which shut Watto's
// narrow shop door). One that can't be reached (stood in a walled yard, inside a solid model) is
// reported with how close a player gets. A terminal passes if a player can
// stand where it's used from (its radius + 1.5 m, as the server allows). Look
// before moving anyone: people in a building's rooms can read as shut in
// behind its doors.
//
//   swbfo_hub_audit [--galaxy <galaxy.ini>] [--planet <name>] [--town <name>] [--reach <m>]
//                   [--clearance <m>]
//
// Defaults: game/hubs/galaxy.ini, every planet and town, 1.2 m (beside them:
// farther, and the nearest a player gets may be the far side of a wall),
// clearance 0 (meters kept from walls beyond a body's radius: 0.15 checks
// what bots and crowds get to). Needs the planets' terrain bakes (game/imported_assets).
//
// --map <x> <z> <r> draws, instead, the ground r m around Galaxies x z, a
// character a meter: '.' reached from where players come into the town, 'x'
// walkable but not reached (shut in), ' ' not walkable, '~' deep water (a swim
// floor); its people as the letters listed.
//
// --quests checks, instead, what the planet's quests and spawns place out
// in the country (the Legacy's "still to check in game"): each use step's
// objects, each go_to step's spot, each camp and lair. Each must stand on
// walkable ground (a floor, if it has a height; not deep water) and be
// walked to from somewhere about 40 m round it, so nothing waits inside rock,
// a solid model, up a cliff or under a lake. Reported: WATER, NO GROUND
// (nothing walkable within its reach), SHUT IN (walkable, but nothing round
// it leads there). In a placed building's rooms that's worth a look, not
// proof: a room behind its doors reads as shut in.
// Exit code 0 if everything is reachable, 1 if not, 2 on bad arguments.

#include <cmath>
#include <cstdlib>
#include <format>
#include <iostream>
#include <string>
#include <vector>

#include <numbers>
#include <optional>

#include "swbfo/core/conquest.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

namespace {

namespace core = swbfo::core;

int usage() {
    std::cerr << "usage: swbfo_hub_audit [--galaxy <galaxy.ini>] [--planet <name>] [--town <name>] [--reach <m>]\n"
                 "                       [--clearance <m>] [--map <x> <z> <r>] [--quests]\n";
    return 2;
}

bool same_name(std::string a, std::string b) {
    for (char& c : a) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : b) c = char(std::tolower(static_cast<unsigned char>(c)));
    return a == b;
}

// Feet on what's at (x, z), as the hub stands its people (Hub::add_people's
// floor_reach): the floor under a given height, else a little over the terrain.
core::Vec3 on_ground(const core::World& world, core::Vec3 p) {
    const double terrain = world.terrain().height_at(p.x, p.z);
    const double reach = p.y != 0.0 ? p.y : terrain >= 0 && terrain < 6.0 ? 7.8 : terrain + 1.8;
    const core::World::Ground g = world.ground_at(p.x, p.z, reach, 0.5);
    p.y = g.on_floor ? g.height : world.terrain().height_at(p.x, p.z);
    return p;
}

// A terminal's floor, as the hub snaps it (Hub's snap_floor): one set against
// a wall has its middle in the wall, and where the floor under it is a storey
// or more down (Mos Eisley's Imperial mission terminal, over a house's cellar),
// it stands on the floor it's against.
core::Vec3 on_terminal_floor(const core::World& world, core::Vec3 p) {
    const double terrain = world.terrain().height_at(p.x, p.z);
    const double reach = p.y != 0.0 ? p.y : terrain >= 0 && terrain < 6.0 ? 7.8 : terrain + 1.8;
    const core::World::Ground g = world.ground_at(p.x, p.z, reach, 0.5);
    p = on_ground(world, p);
    if (g.on_floor && p.y < reach - 3.0) {
        constexpr double against = 0.5;  // m
        double best = p.y;
        for (int i = 0; i < 8; ++i) {
            const double a = i * std::numbers::pi / 4;
            const core::World::Ground near =
                world.ground_at(p.x + against * std::cos(a), p.z + against * std::sin(a), reach, 0.5);
            if (near.on_floor && near.height > best + 2.5) best = near.height;
        }
        p.y = best;
    }
    return p;
}

} // namespace

int main(int argc, char** argv) {
    std::string galaxy_path = "game/hubs/galaxy.ini";
    std::string only, only_town;
    double reach = 1.2;
    double clearance = 0;  // m kept from walls beyond a body's radius (NavGrid::Settings)
    bool map = false;
    bool quests = false;
    double map_x = 0, map_z = 0, map_r = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--galaxy" && i + 1 < argc) {
            galaxy_path = argv[++i];
        } else if (arg == "--planet" && i + 1 < argc) {
            only = argv[++i];
        } else if (arg == "--town" && i + 1 < argc) {
            only_town = argv[++i];
        } else if (arg == "--map" && i + 3 < argc) {
            map = true;
            map_x = -std::atof(argv[++i]);  // game space
            map_z = std::atof(argv[++i]);
            map_r = std::atof(argv[++i]);
        } else if (arg == "--reach" && i + 1 < argc) {
            reach = std::atof(argv[++i]);
        } else if (arg == "--clearance" && i + 1 < argc) {
            clearance = std::atof(argv[++i]);
        } else if (arg == "--quests") {
            quests = true;
        } else {
            return usage();
        }
    }
    int unreachable = 0;
    try {
        const core::GalaxyConfig galaxy = core::load_galaxy(galaxy_path);
        for (const core::PlanetConfig& planet : galaxy.planets) {
            if (!only.empty() && !same_name(only, planet.name)) continue;
            const core::HubConfig hub = core::load_hub(planet.hub);
            const auto world = core::load_world(planet.bake);
            std::cout << std::format("{} ({}): {} people, {} terminals, {} towns\n", planet.name, hub.name,
                                     hub.people.size(), hub.mission_terminals.size(), hub.towns.size());
            core::Battlefield field;
            field.name = hub.name + " audit";
            core::NavGrid::Settings settings;
            settings.max_expansions = 2'000'000;
            settings.clearance = clearance;
            const core::NavGrid grid(*world, field, core::MoveParams{}, settings);

            // The nearest town (from where players come into it, or, if that's
            // in something, the nearest walkable place to it the grid finds).
            const auto start_for = [&](core::Vec3 at) {
                const core::HubTown* best = nullptr;
                for (const core::HubTown& t : hub.towns) {
                    if (!best || std::hypot(t.center.x - at.x, t.center.z - at.z) <
                                     std::hypot(best->center.x - at.x, best->center.z - at.z)) {
                        best = &t;
                    }
                }
                return best;
            };
            // Walked from where players come into it: its travel point (its
            // shuttleport or starport; the one nearest its center), else its
            // center. A center is only the middle of the town's area, and can
            // be in a walled garden (Bestine's).
            const auto arrival = [&](const core::HubTown& town) {
                const core::Vec3* best = nullptr;
                double nearest = town.radius;
                for (const auto& v : hub.vendors) {
                    if (v.kind != "travel") continue;
                    const double d = std::hypot(v.position.x - town.center.x, v.position.z - town.center.z);
                    if (d <= nearest) {
                        nearest = d;
                        best = &v.position;
                    }
                }
                return on_ground(*world, best ? core::Vec3{best->x, 0, best->z} : town.center);
            };
            if (map) {
                const core::HubTown* town = start_for({map_x, 0, map_z});
                if (!town) continue;
                const core::Vec3 from = arrival(*town);
                const core::NavGrid local(*world, field, core::MoveParams{}, settings);
                std::vector<std::pair<char, const core::HubPerson*>> marks;
                for (const core::HubPerson& p : hub.people) {
                    if (std::abs(p.position.x - map_x) <= map_r && std::abs(p.position.z - map_z) <= map_r) {
                        marks.push_back({char('A' + marks.size() % 26), &p});
                    }
                }
                const int n = int(map_r);
                for (int row = -n; row <= n; ++row) {  // north (Galaxies' +z) at the top, west at the left
                    std::string line;
                    for (int col = -n; col <= n; ++col) {
                        const core::Vec3 at = on_ground(*world, {map_x - col, 0, map_z - row});
                        char c = ' ';
                        for (const auto& [letter, p] : marks) {
                            if (std::abs(p->position.x - at.x) < 0.5 && std::abs(p->position.z - at.z) < 0.5) c = letter;
                        }
                        if (c == ' ' && local.walkable(at)) {
                            const std::vector<core::Vec3> path = local.find_path(from, at);
                            const bool got = !path.empty() && std::hypot(path.back().x - at.x, path.back().z - at.z) < 0.4;
                            c = got ? '.' : 'x';
                        }
                        if (c == ' ' || c == '.' || c == 'x') {
                            if (world->swim_floor_at(at.x, at.z)) c = '~';
                        }
                        line += c;
                    }
                    std::cout << line << '\n';
                }
                std::cout << std::format("(west at the left; rows {:.0f} to {:.0f})\n", map_z + n, map_z - n);
                for (const auto& [letter, p] : marks) {
                    std::cout << std::format("  {} {} at {:.0f} {:.0f}\n", letter, p->name, -p->position.x, p->position.z);
                }
                continue;
            }
            if (quests) {
                // Out in the country: stood on, and walked to from round it.
                const std::string slug = core::normalize_planet(hub.planet.empty() ? planet.name : hub.planet);
                int checked = 0;
                const auto check_spot = [&](const std::string& what, core::Vec3 at, bool has_height, double spot_reach) {
                    ++checked;
                    core::Vec3 feet = has_height ? at : core::Vec3{at.x, 0, at.z};
                    feet = on_ground(*world, feet);
                    const auto say = [&](const std::string& why) {
                        ++unreachable;
                        std::cout << std::format("  {} {} at {:.0f} {:.0f}{}\n", why, what, -at.x, at.z,
                                                 has_height ? std::format(" (height {:.1f})", at.y) : "");
                    };
                    if (!has_height && world->swim_floor_at(feet.x, feet.z)) {
                        say("WATER");
                        return;
                    }
                    // Its own spot, else the nearest walkable one in reach.
                    core::Vec3 target = feet;
                    if (!grid.walkable(target)) {
                        bool found = false;
                        for (double r = 1; r <= spot_reach && !found; r += 1) {
                            for (int k = 0; k < 16 && !found; ++k) {
                                const double a = k * std::numbers::pi / 8;
                                const core::Vec3 p = on_ground(
                                    *world, {feet.x + std::cos(a) * r, has_height ? at.y : 0.0, feet.z + std::sin(a) * r});
                                if (grid.walkable(p)) {
                                    target = p;
                                    found = true;
                                }
                            }
                        }
                        if (!found) {
                            say("NO GROUND");
                            return;
                        }
                    }
                    // Walked to from round it (the first walkable starts on
                    // rings 40, 60 and 25 m out, a few each): to within its
                    // reach (a use step's radius, a camp's or lair's spread),
                    // on its floor if it has a height.
                    int tried = 0;
                    for (const double ring : {40.0, 60.0, 25.0}) {
                        for (int k = 0; k < 12 && tried < 6; ++k) {
                            const double a = k * std::numbers::pi / 6;
                            const core::Vec3 from = on_ground(
                                *world, {target.x + std::cos(a) * ring, 0.0, target.z + std::sin(a) * ring});
                            if (!grid.walkable(from) || world->swim_floor_at(from.x, from.z)) continue;
                            ++tried;
                            const std::vector<core::Vec3> path = grid.find_path(from, target);
                            if (!path.empty() &&
                                std::hypot(path.back().x - feet.x, path.back().z - feet.z) <= std::max(spot_reach, 1.5) &&
                                (!has_height || std::abs(path.back().y - target.y) <= 2.5)) {
                                return;
                            }
                        }
                    }
                    say(tried == 0 ? "NO WAY IN (nothing walkable round it)" : "SHUT IN");
                };
                for (const core::QuestDef& def : hub.quests.quests()) {
                    for (size_t s = 0; s < def.steps.size(); ++s) {
                        const core::QuestStep& step = def.steps[s];
                        if (!step.planet.empty() && step.planet != slug) continue;
                        if (step.planet.empty() && !def.planet.empty() && def.planet != slug) continue;
                        const std::string where = std::format("{} step {}", def.id, s + 1);
                        if (step.kind == core::QuestStepKind::use) {
                            for (size_t i = 0; i < step.spots.size(); ++i) {
                                check_spot(std::format("{} ({})", where, core::QuestBook::object_name(step, int(i))),
                                           step.spots[i], step.spot_heights, std::max(step.radius, 2.0));
                            }
                        } else if (step.kind == core::QuestStepKind::go_to && step.where) {
                            check_spot(where + " (go to)", *step.where, false, std::min(step.radius, 20.0));
                        }
                    }
                }
                if (hub.spawns) {
                    for (const core::CampSpawn& camp : hub.spawns->camps) {
                        const core::Vec3 at{camp.position.x, camp.height.value_or(0.0), camp.position.z};
                        check_spot("camp " + camp.name, at, camp.height.has_value(), std::min(camp.radius, 15.0));
                    }
                    for (const core::LairSpawn& lair : hub.spawns->lairs) {
                        const core::Vec3 at{lair.position.x, lair.height.value_or(0.0), lair.position.z};
                        check_spot("lair of " + lair.type_id, at, lair.height.has_value(), std::min(lair.radius, 15.0));
                    }
                }
                std::cout << std::format("  {} spots checked\n", checked);
                continue;
            }
            // use_range: for a terminal, how far off it can be used (the
            // server's radius + 1.5 m, flat). It's a solid model, so its own
            // spot can't be walked to, and a search that fails ends wherever
            // it gave up, not at the nearest spot beside it: then, 16 ways
            // round it, the farthest walkable spot in that range on its floor
            // is tried (nearer ones can be a pocket inside its model), and one
            // walked to all the way passes.
            const auto check = [&](const std::string& what, core::Vec3 at, double use_range) {
                const core::HubTown* town = start_for(at);
                if (!town || (!only_town.empty() && !same_name(only_town, town->name))) return;
                at = use_range > 0 ? on_terminal_floor(*world, at) : on_ground(*world, at);
                const core::Vec3 from = arrival(*town);
                const std::vector<core::Vec3> path = grid.find_path(from, at);
                const core::Vec3 end = path.empty() ? from : path.back();
                const double off = std::hypot(end.x - at.x, end.z - at.z);
                // Where the way there ends within the use range (flat, as
                // the server checks) it's used from there: Bela Vistal's
                // artisan terminal from 1.9 m off on its platform.
                const auto fine = [&] {
                    return !path.empty() && off <= std::max(reach, use_range) && std::abs(end.y - at.y) <= 2.5;
                };
                if (!fine() && use_range > reach) {
                    for (int k = 0; k < 16; ++k) {
                        const double a = k * std::numbers::pi / 8;
                        std::optional<core::Vec3> spot;
                        for (double r = use_range; r >= 0.5 && !spot; r -= 0.5) {
                            const core::Vec3 p =
                                on_ground(*world, {at.x + std::cos(a) * r, at.y, at.z + std::sin(a) * r});
                            if (std::abs(p.y - at.y) <= 2.5 && grid.walkable(p)) spot = p;
                        }
                        if (!spot) continue;
                        const std::vector<core::Vec3> to = grid.find_path(from, *spot);
                        if (!to.empty() && std::hypot(to.back().x - spot->x, to.back().z - spot->z) < 0.4 &&
                            std::abs(to.back().y - spot->y) <= 2.5) {
                            return;
                        }
                    }
                }
                if (!fine()) {
                    ++unreachable;
                    // Galaxies coordinates (x z), as the hub files give them.
                    std::cout << std::format("  UNREACHABLE {} at {:.0f} {:.0f} ({}): closest {:.1f} m away at {:.1f} "
                                             "{:.1f}{}\n",
                                             what, -at.x, at.z, town->name, off, -end.x, end.z,
                                             path.empty() ? " (town center has no way out)" : "");
                }
            };
            for (const core::HubPerson& p : hub.people) {
                if (p.route.empty()) check(p.name, p.position, 0);
            }
            for (const auto& t : hub.mission_terminals) check(t.name, t.position, t.radius + 1.5);
        }
    } catch (const std::exception& e) {
        std::cerr << "swbfo_hub_audit: " << e.what() << '\n';
        return 2;
    }
    std::cout << std::format("{} unreachable\n", unreachable);
    return unreachable > 0 ? 1 : 0;
}
