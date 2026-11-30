// Checks that a player can walk to everyone a galaxy's hubs place: each
// standing [npc] and each mission terminal, from its town's center, over the
// planet's walkable ground (the grid bots and the hubs' crowds walk on). One
// that can't be reached (stood in a walled yard, inside a solid model) is
// reported with how close a player gets. Look before moving anyone: a
// terminal is a solid model (1-3 m is its side), and people in a building's
// rooms can read as shut in behind its doors.
//
//   swbfo_hub_audit [--galaxy <galaxy.ini>] [--planet <name>] [--town <name>] [--reach <m>]
//
// Defaults: game/hubs/galaxy.ini, every planet and town, 1.2 m (beside them:
// farther, and the nearest a player gets may be the far side of a wall). Needs the planets' terrain bakes (game/imported_assets).
//
// --map <x> <z> <r> draws, instead, the ground r m around Galaxies x z, a
// character a meter: '.' reached from the town's center, 'x' walkable but
// not reached (shut in), ' ' not walkable; its people as the letters listed.
// Exit code 0 if everything is reachable, 1 if not, 2 on bad arguments.

#include <cmath>
#include <cstdlib>
#include <format>
#include <iostream>
#include <string>
#include <vector>

#include "swbfo/core/conquest.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/world.h"

namespace {

namespace core = swbfo::core;

int usage() {
    std::cerr << "usage: swbfo_hub_audit [--galaxy <galaxy.ini>] [--planet <name>] [--town <name>] [--reach <m>]\n"
                 "                       [--map <x> <z> <r>]\n";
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

} // namespace

int main(int argc, char** argv) {
    std::string galaxy_path = "game/hubs/galaxy.ini";
    std::string only, only_town;
    double reach = 1.2;
    bool map = false;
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
            const core::NavGrid grid(*world, field, core::MoveParams{}, settings);

            // From the nearest town's center (or, if that's in something,
            // the nearest walkable place to it the grid finds).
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
            if (map) {
                const core::HubTown* town = start_for({map_x, 0, map_z});
                if (!town) continue;
                const core::Vec3 from = on_ground(*world, town->center);
                const core::NavGrid local(*world, field);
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
            const auto check = [&](const std::string& what, core::Vec3 at) {
                const core::HubTown* town = start_for(at);
                if (!town || (!only_town.empty() && !same_name(only_town, town->name))) return;
                at = on_ground(*world, at);
                const core::Vec3 from = on_ground(*world, town->center);
                const std::vector<core::Vec3> path = grid.find_path(from, at);
                const core::Vec3 end = path.empty() ? from : path.back();
                const double off = std::hypot(end.x - at.x, end.z - at.z);
                if (path.empty() || off > reach || std::abs(end.y - at.y) > 2.5) {
                    ++unreachable;
                    // Galaxies coordinates (x z), as the hub files give them.
                    std::cout << std::format("  UNREACHABLE {} at {:.0f} {:.0f} ({}): closest {:.1f} m away at {:.1f} "
                                             "{:.1f}{}\n",
                                             what, -at.x, at.z, town->name, off, -end.x, end.z,
                                             path.empty() ? " (town center has no way out)" : "");
                }
            };
            for (const core::HubPerson& p : hub.people) {
                if (p.route.empty()) check(p.name, p.position);
            }
            for (const auto& t : hub.mission_terminals) check(t.name, t.position);
        }
    } catch (const std::exception& e) {
        std::cerr << "swbfo_hub_audit: " << e.what() << '\n';
        return 2;
    }
    std::cout << std::format("{} unreachable\n", unreachable);
    return unreachable > 0 ? 1 : 0;
}
