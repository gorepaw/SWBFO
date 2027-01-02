// Checks that a player can walk to everyone a galaxy's hubs place: each
// standing [npc] and each mission terminal, from where players come into its
// town (its travel point, else the open ground nearest its center that leads
// out), over the planet's walkable ground; one past its town's area, out in
// the country, from round it, as --quests walks to a quest's spot
// (the grid bots and the hubs' crowds walk on, sized for a player: a body's
// radius from walls, no more; bots keep 0.15 m farther, which shut Watto's
// narrow shop door). One that can't be reached (stood in a walled yard, inside a solid model) is
// reported with how close a player gets. A terminal passes if a player can
// stand where it's used from (its radius + 1.5 m, as the server allows).
// Buildings' lifts within 300 m of one not walked to are ridden. Look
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
// floor); its people as the letters listed. With --walk, quickly: '#' walkable
// on the ground, '^' walkable higher up (a roof, an upper floor), no path
// searched to each (a big area, its reach worked out by the reader).
//
// --quests checks, instead, what the planet's quests and spawns place out
// in the country (the Legacy's "still to check in game"): each use step's
// objects, each go_to step's spot, each camp and lair, and each race's
// checkpoints and the legs between them (see check_race: each ring on open
// ground a speeder drives into, and each leg driven to its ring); --races,
// only the races. Each must stand on
// walkable ground (a floor, if it has a height; not deep water) and be
// walked to from somewhere about 40 m round it, so nothing waits inside rock,
// a solid model, up a cliff or under a lake. Reported: WATER, NO GROUND
// (nothing walkable within its reach), SHUT IN (walkable, but nothing round
// it leads there, nor any spot within 250 m that was walked to; lifts
// within 300 m are ridden, and a building's sill, or the porch or steps in
// front of it, within 150 m whose edge stands no more than a jump over the
// ground is jumped up onto). Walked as a player walks: up slopes as steep
// as a player climbs (no bot's margin), to anywhere in reach (a go_to step's
// whole radius, across, as the server finishes it; a used object from 10 m
// under its height to 3 m over it; one with no height from any floor, as
// the server asks only how far it is across).
// In a placed building's rooms that's worth a look, not proof: a room
// behind its doors reads as shut in.
// Each use step's object is also stood where the client draws it (core::
// quest_object_floor) and reported FLOATING, OFF ITS HEIGHT or UNDER A
// FLOOR when it isn't on its floor or can't be used there (admin report 390,
// see audit_quest_floors), and, drawn against a wall as the client draws it
// (core::quest_object_against_wall), IN A WALL, IN A DOORWAY or ON THE
// GROUND OVER A ROOM (player reports 398-400); --quest-floors does only that,
// quickly.
//
// --path <x> <y> <z> <x> <y> <z> prints, instead, the grid's route between
// two Galaxies points (feet at about y there; 0: on the ground): its corners and how close
// it ends, and the surfaces under each corner's cell (finding where a deep
// room's way in stops).
//
// --fit-objects: --quest-floors, and for each object drawn in a wall, in a
// doorway or over a room, the nearest spot round it (within 6 m, on its
// floor, not through a wall from it) where it's drawn right.
//
// --stand <x> <y> <z> prints, instead, where a quest object at that Galaxies
// point (y 0: no height) is drawn: its floor (core::quest_object_floor), and
// against a wall (core::quest_object_against_wall).
//
// --layers <x0> <z0> <x1> <z1> <y> draws, instead, the surfaces within 3 m
// of height y over that Galaxies box, a character a meter, north at the
// top: '.' walkable within half a meter of y, a to f (over it) or A to F
// (under it) walkable a half meter a letter off, '#' not walkable, ' ' none,
// the digit d where the nearest is 3 + d m off (a ramp's run between two levels).
//
// --fit-race <quest id> prints, instead, a race's checkpoints moved (the
// nearest spot within 45 m) where the way from the one before gets to them.
//
// --tops <x0> <z0> <x1> <z1> draws, instead, the highest surface over each
// meter of that Galaxies box (where a race's ring is drawn), north at the
// top: '.' the ground, a digit d (walkable) or a letter a to i (not) that
// surface d m over the terrain, '+' or '#' 10 m or more, ',' ground too
// steep to walk, '~' deep water.
//
// --shuttleports checks, instead, that a shuttle doesn't set players down
// shut in at a town's own shuttleport (see audit_shuttleports).
//
// --clone-bays checks, instead, that no one is cloned in a wall or shut in at
// a town's cloning facility (see audit_clone_bays).
//
// --swim measures, instead, how much of each city battle route from a
// town's staging points to its posts is swum, against the least a route
// there can swim (see audit_swim); --water-cost <c> and --most <n> route
// with water that dear and searches that big instead.
//
// --caves checks, instead, every building whose rooms lie under the terrain
// (a cave, a bunker, a cellar): its ways in walked into from the open ground,
// its rooms walked to, no terrain standing in them, shots between them and
// the ground round them stopped by the rock, and what the hub places in it
// on its rooms' floors, not in its rock (see audit_caves).
//
// --indoor-camps checks, instead, every camp and lair with a Height (on a
// building's or a cave's floor): that its middle stands on that floor, else
// its members put there stand on whatever's under it (a Height set over its
// floor, or for one since moved: OFF ITS FLOOR, when they're put there 1
// time in 10 or more); and how often its members are put at its very middle
// or by a wall, as WorldPopulation::random_point_around picks their spots
// (up to 0.65 x its Radius out, 0.7 walking; a spot on that floor 1 m clear
// of every wall, seen straight from its middle; else one seen from it, by a
// wall; else its middle; never one seen only through a wall). Members at
// their middle half the time or more are noted (crowded), not counted.
// (Admin report 369: a Tosche Station raider could be put behind a wall,
// between its room and the warehouse's outer wall, out of anyone's reach;
// a room's camp's radius was held at 5 m then, see wildlife.cpp.)
//
// --objects lists, instead (no terrain needed), every quest object a hub
// draws (each use step's objects, each dungeon panel; the instances' too,
// those aboard them): the model the client draws it with (the bake's
// .objects.json, as hub_ui.gd finds it) and that model's size, and flags
// one not a sane size for a quest object (core::quest_object_size_fault:
// over 10 m, under 0.15 m, or so wide its user stands inside it: admin
// report 347, a droid motivator drawn as a 29 m starship engine), with the
// size the client's guard draws it at instead.
//
// --terminals checks, instead (no terrain needed), that every Galaxies
// service terminal in the planet's world snapshot (the bake's .objects.json:
// what the client draws) is the service the hub makes it: a bank terminal a
// bank, a bazaar terminal the bazaar, a mission terminal its kind's (admin
// report 350: Mos Eisley's bazaar terminals were the hub's bank).
// Reported: WRONG (another service on it), UNSERVED (none in a town: E does
// nothing there; a starport's space terminals but one needn't be), out of
// town (none, out in the country: listed, not counted), and the hub's
// terminal services that stand on no Galaxies terminal (its own).
//
// --kills checks, instead (no terrain needed), that clearing where each
// quest step sends players is enough, never a wait on respawns: what the
// hub's fitting grows (QuestBook::fit_spawns) and what it can't fix (see
// audit_kills).
//
// --placements checks, instead, what the hub places standing where it's put
// and the buildings players walk into (the placement gate's own kinds, see
// audit_placements): people and terminals OFF ITS HEIGHT or IN WATER,
// buildings above the ground none of whose ways in a player walks up to
// (DOORS FLOATING, DOORS BURIED, DOORS SHUT), and LEDGE TRAPs (a person, a
// quest's spot, a camp or lair walked to from round it, with no way back).
// tools/test/placement_gate.py runs it with --quests, --kills, --caves and
// --indoor-camps on every planet before a release.
// Exit code 0 if everything is reachable, 1 if not, 2 on bad arguments.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <numbers>
#include <optional>

#include "swbfo/core/bot.h"
#include "swbfo/core/city_battle.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/json.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/quest_looks.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/terminal_services.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

namespace {

namespace core = swbfo::core;

int usage() {
    std::cerr << "usage: swbfo_hub_audit [--galaxy <galaxy.ini>] [--planet <name>] [--town <name>] [--reach <m>]\n"
                 "                       [--clearance <m>] [--map <x> <z> <r>] [--quests] [--quest-floors] [--kills]\n"
                 "                       [--path <x> <y> <z> <x> <y> <z>] [--layers <x0> <z0> <x1> <z1> <y>] [--races]\n"
                 "                       [--fit-race <quest id>] [--tops <x0> <z0> <x1> <z1>]\n"
                 "                       [--battle-posts] [--pads] [--pad-map] [--shuttleports] [--caves] [--objects] [--terminals]\n"
                 "                       [--swim [--water-cost <c>] [--most <n>]] [--clone-bays] [--indoor-camps]\n"
                 "                       [--placements] [--part <i>/<n> (--caves, --quests)] [--merge <file>... (--quests)]\n"
                 "                       [--times (--quests)]\n";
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

// What a race checkpoint's ring is drawn on (hub_ui's _update_race_gates
// casts down from 60 m over the racer): the highest surface over its middle,
// a roof or a wall's top if one's there.
core::World::Ground ring_floor(const core::World& world, double x, double z) {
    return world.ground_at(x, z, world.terrain().height_at(x, z) + 60, 0.5);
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

// --kills: whether clearing the foes where a quest sends players is enough
// (no waiting on respawns). The planet's lairs and camps are fitted to its
// quests as the hub fits them (QuestBook::fit_spawns: what grew is listed,
// GROWN, and BIG past 12 at once); then each step that takes foes
// (quest_step_prey: a kill step's, an apply step's that defeats, a collect
// step's DropFrom or Track, a use step's DropFrom) is checked against them:
// with an area, the matching foes of the camps and lairs reaching into it;
// without one, the place holding the most (the waypoint goes to the nearest
// holding enough). Reported: SHORT (fewer than QuestBook::clear_need, even
// fitted: only bosses of the kind there, or none in its area), NONE (no camp
// or lair has them, and no ambush brings enough), LOOT (a Track step whose
// item isn't in every kill's loot), GUARDED (a go_to step whose spot a
// later step's foes guard, the fight starting before that step: fine only
// for the step right after it, QuestBook::guards).
int audit_kills(const core::HubConfig& hub, const std::string& slug) {
    if (!hub.spawns) return 0;
    core::QuestBook book = hub.quests;
    book.set_planet(slug);
    core::WorldSpawns spawns = *hub.spawns;
    std::vector<std::string> grown = hub.spawns_grown;
    // Its quest-only foes gated first, as the hub does (admin report 348):
    // each step is fitted and checked with those it sees.
    std::vector<core::QuestOnlyFoe> foes;
    if (!hub.instance) foes = book.gate_spawns(spawns, &hub.sources);
    book.fit_spawns(spawns, &grown);
    // Whether a quest-only foe's gate keeps it from a step (unseen on it).
    const auto unseen = [](const std::shared_ptr<const core::QuestGate>& gate, const std::string& quest, size_t step) {
        return gate && std::find(gate->steps.begin(), gate->steps.end(), std::make_pair(quest, int(step))) ==
                           gate->steps.end();
    };
    // Its named foes made minibosses, their escorts a body fewer (admin
    // report 387, make_minibosses: load_hub's, before the fitting).
    for (const std::string& m : hub.minibosses) std::cout << std::format("  BOSS  {}\n", m);
    for (const std::string& g : grown) {
        const size_t arrow = g.rfind("-> ");
        const int now = arrow == std::string::npos ? 0 : std::atoi(g.c_str() + arrow + 3);
        std::cout << std::format("  {} {}\n", now > 12 ? "BIG  " : "GROWN", g);
    }
    // Then thinned to veterans and alphas, as the hub does (admin reports 380
    // and 383): each counts below for what it stands for (CampSpawn::worth,
    // lair_worth).
    for (const std::string& t : core::thin_ranged_packs(spawns)) std::cout << std::format("  THIN  {}\n", t);
    for (const std::string& t : core::thin_big_packs(spawns)) std::cout << std::format("  THIN  {}\n", t);
    const auto tags_of = [&](const std::string& id) -> std::optional<core::KillTags> {
        for (const core::CreatureArchetype& c : spawns.creatures) {
            if (c.id == id) return core::KillTags{c.id, "", false};
        }
        for (const core::BanditArchetype& b : spawns.bandits) {
            if (b.id == id) return core::KillTags{b.id, b.gang, true};
        }
        return std::nullopt;
    };
    struct Site {
        std::string name;
        core::Vec3 at;
        double radius;
        std::vector<core::KillTags> members;
        std::vector<std::shared_ptr<const core::QuestGate>> gates;  // each member's (a quest-only foe's)
    };
    std::vector<Site> sites;
    for (const core::LairSpawn& lair : spawns.lairs) {
        if (const auto tags = tags_of(lair.type_id)) {
            const size_t n = size_t(core::lair_worth(lair));  // (an alpha as two of its kind)
            sites.push_back({"lair of " + lair.type_id, lair.position, lair.radius,
                             std::vector<core::KillTags>(n, *tags),
                             std::vector<std::shared_ptr<const core::QuestGate>>(n, lair.gate)});
        }
    }
    for (const core::CampSpawn& camp : spawns.camps) {
        Site site{"camp " + camp.name, camp.position, camp.radius, {}, {}};
        for (size_t i = 0; i < camp.members.size(); ++i) {
            const std::string& m = camp.members[i];
            if (const auto tags = tags_of(m)) {
                // (A veteran as two of its kind.)
                for (int w = 0; w < core::camp_member_worth(camp, i); ++w) {
                    site.members.push_back(*tags);
                    const auto g = camp.gates.find(m);
                    site.gates.push_back(g != camp.gates.end() ? g->second : nullptr);
                }
            }
        }
        sites.push_back(std::move(site));
    }
    int problems = 0;
    for (const core::QuestDef& def : book.quests()) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const core::QuestStep& step = def.steps[s];
            if (!book.here(step) || (step.planet.empty() && !def.planet.empty() && def.planet != slug)) continue;
            const std::string& prey = core::quest_step_prey(step);
            if (prey.empty()) continue;
            const std::string label = std::format("{} step {} ({} x{})", def.id, s + 1, prey, core::quest_step_foes(step));
            // Items from loot tables: every kill must carry one.
            if (step.kind == core::QuestStepKind::collect && step.drop_from.empty()) {
                for (const core::CreatureArchetype& c : spawns.creatures) {
                    if (!core::target_matches(prey, {c.id, "", false})) continue;
                    double total = 0, mine = 0;
                    int rolls = 0;
                    if (const core::LootTable* t = hub.loot_tables.find(c.loot_table)) {
                        for (const core::LootEntry& e : t->junk_pool) {
                            total += e.weight;
                            if (e.item_id == step.target) mine += e.weight;
                        }
                        rolls = t->junk_rolls_min;
                    }
                    if (total <= 0 || mine < total || rolls < 1) {
                        ++problems;
                        std::cout << std::format("  LOOT {}: {} isn't in every {}'s loot ({:.0f}% a roll)\n", label,
                                                 step.target, c.id, total > 0 ? 100 * mine / total : 0.0);
                    }
                }
            }
            const int need = core::QuestBook::clear_need(def, s, &spawns);
            if (need <= 0) continue;
            const auto matching = [&](const Site& site) {
                int n = 0;
                for (size_t m = 0; m < site.members.size(); ++m) {
                    n += core::target_matches(prey, site.members[m]) && !unseen(site.gates[m], def.id, s) ? 1 : 0;
                }
                return n;
            };
            if (step.where && step.kind != core::QuestStepKind::use) {
                int there = 0;
                for (const Site& site : sites) {
                    if (std::hypot(site.at.x - step.where->x, site.at.z - step.where->z) <= step.radius + site.radius) {
                        there += matching(site);
                    }
                }
                if (there < need) {
                    ++problems;
                    std::cout << std::format("  {} {}: {} of {} in its area ({:.0f} m round {:.0f} {:.0f})\n",
                                             there == 0 ? "NONE " : "SHORT", label, there, need, step.radius,
                                             -step.where->x, step.where->z);
                }
                continue;
            }
            if (prey == "any" || prey == "creature" || prey == "bandit") continue;
            int most = 0;
            for (const Site& site : sites) {
                int n = matching(site);
                if (n > 0 && site.name.starts_with("camp ")) {  // with its neighbours (quest_camp_reach)
                    n = 0;
                    for (const Site& other : sites) {
                        if (other.name.starts_with("camp ") &&
                            std::hypot(other.at.x - site.at.x, other.at.z - site.at.z) <= core::quest_camp_reach) {
                            n += matching(other);
                        }
                    }
                }
                most = std::max(most, n);
            }
            if (most < need) {
                ++problems;
                std::cout << std::format("  {} {}: {} of {} at the most{}\n", most == 0 ? "NONE " : "SHORT", label,
                                         most, need, most == 0 ? " (no camp or lair has them)" : "");
            }
        }
        // GUARDED (bug reports 110 and 139): a go_to step whose spot the
        // quest's own later foes stand guard over (a camp or lair holding
        // them, its spread plus how far its members come at a player): the
        // fight starts before the step that asks for it, so the kills come
        // too early. The step right after it is fine as a kill (or a
        // DropFrom collect), a kill step (or DropFrom collect) after that
        // kill step, and a DropFrom collect after two: QuestBook::guards,
        // early and drops_early count those kills. Any later one needs
        // moving up.
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const core::QuestStep& go = def.steps[s];
            if (go.kind != core::QuestStepKind::go_to || !go.where || !book.here(go) ||
                (go.planet.empty() && !def.planet.empty() && def.planet != slug)) {
                continue;
            }
            for (size_t t = s + 1; t < def.steps.size(); ++t) {
                const core::QuestStep& later = def.steps[t];
                const std::string& prey = core::quest_step_prey(later);
                if (prey.empty() || prey == "any" || prey == "creature" || prey == "bandit") continue;
                if (t == s + 1 && go.instance.empty() && later.planet == go.planet &&
                    (later.kind == core::QuestStepKind::kill ||
                     (later.kind == core::QuestStepKind::collect && !later.drop_from.empty()))) {
                    continue;  // (QuestBook::guards)
                }
                const auto fight = [&](size_t i) {
                    return def.steps[i].kind == core::QuestStepKind::kill && def.steps[i].planet == go.planet;
                };
                if (t == s + 2 && go.instance.empty() && later.planet == go.planet && fight(s + 1) &&
                    (later.kind == core::QuestStepKind::kill ||
                     (later.kind == core::QuestStepKind::collect && !later.drop_from.empty()))) {
                    continue;  // (QuestBook::early, drops_early)
                }
                if (t == s + 3 && go.instance.empty() && later.planet == go.planet && fight(s + 1) && fight(s + 2) &&
                    later.kind == core::QuestStepKind::collect && !later.drop_from.empty()) {
                    continue;  // (QuestBook::drops_early, past the officers' step)
                }
                const auto reach = [&](const std::string& member) {
                    for (const core::CreatureArchetype& c : spawns.creatures) {
                        if (c.id != member) continue;
                        return c.behavior == core::CreatureBehavior::aggressive    ? c.aggro_radius
                               : c.behavior == core::CreatureBehavior::territorial ? std::min(12.0, c.aggro_radius)
                                                                                   : -1.0;
                    }
                    for (const core::BanditArchetype& b : spawns.bandits) {
                        if (b.id == member) return b.aggro_radius;
                    }
                    return -1.0;
                };
                std::string guard;
                for (const core::LairSpawn& lair : spawns.lairs) {
                    const auto tags = tags_of(lair.type_id);
                    const double r = reach(lair.type_id);
                    if (tags && r >= 0 && core::target_matches(prey, *tags) && !unseen(lair.gate, def.id, s) &&
                        std::hypot(lair.position.x - go.where->x, lair.position.z - go.where->z) <=
                            go.radius + lair.radius + r) {
                        guard = "lair of " + lair.type_id;
                    }
                }
                for (const core::CampSpawn& camp : spawns.camps) {
                    // (Indoors, a bunker's room: its members need to see a
                    // player to come at them, through no walls or floors.)
                    if (camp.height) continue;
                    double r = -1;
                    for (const std::string& m : camp.members) {
                        const auto tags = tags_of(m);
                        const auto g = camp.gates.find(m);
                        // (A quest-only foe unseen on the go step doesn't guard it.)
                        if (g != camp.gates.end() && unseen(g->second, def.id, s)) continue;
                        if (tags && core::target_matches(prey, *tags)) r = std::max(r, reach(m));
                    }
                    if (r >= 0 && std::hypot(camp.position.x - go.where->x, camp.position.z - go.where->z) <=
                                      go.radius + camp.radius + r) {
                        guard = "camp " + camp.name;
                    }
                }
                if (!guard.empty()) {
                    ++problems;
                    std::cout << std::format("  GUARDED {} step {} (go to {:.0f} {:.0f}): step {}'s {} at the {}\n",
                                             def.id, s + 1, -go.where->x, go.where->z, t + 1, prey, guard);
                    break;
                }
            }
        }
    }
    // Quest-only foes (admin report 348, QuestBook::gate_spawns): a boss or
    // story foe a quest names, placed for it. GATED: only players on its
    // steps, and their group, see and fight it. SHARED: left for everyone,
    // on purpose (a dungeon's; a gang's own in a camp mission terminals send
    // players to). HOSTILE (a problem): a boss a quest names, left for
    // everyone outside a dungeon, who goes for players near it before they
    // have the step (one a repeatable quest names, say).
    if (!hub.instance) {
        int hostile = 0, bosses = 0, gates = 0, shared = 0, left = 0;
        for (const core::QuestOnlyFoe& f : foes) {
            hostile += f.hostile ? 1 : 0;
            bosses += f.hostile && f.boss ? 1 : 0;
            std::string steps;
            for (const auto& [quest, step] : f.steps) {
                steps += std::format("{}{} step {}", steps.empty() ? "" : ", ", quest, step + 1);
            }
            const std::string what =
                std::format("{} ({}, {} placed{}): {}", f.type_id, f.name, f.placed, f.hostile ? ", hostile" : "", steps);
            if (f.shared.empty()) {
                ++gates;
                std::cout << std::format("  GATED  {}\n", what);
            } else if (f.hostile && f.boss && f.shared != "dungeon") {
                ++problems;
                ++left;
                std::cout << std::format("  HOSTILE {}: there for everyone ({})\n", what, f.shared);
            } else {
                ++shared;
                std::cout << std::format("  SHARED {} ({})\n", what, f.shared);
            }
        }
        std::cout << std::format("  quest-only foes: {} ({} hostile, {} of them bosses), {} gated, {} shared, {} bosses "
                                 "hostile before their step\n",
                                 foes.size(), hostile, bosses, gates, shared, left);
    }
    return problems;
}

// The hub's battles and planets on loopback links (nothing is sent: only the
// hub's start-up runs).
class LoopNetwork : public core::HubNetwork {
public:
    explicit LoopNetwork(core::net::LoopbackHub& hub) : hub_(hub) {}
    std::unique_ptr<core::net::Link> open_server(uint16_t& port) override {
        port = next_port_++;
        return std::make_unique<core::net::LoopbackLink>(hub_, core::net::Endpoint{1, port});
    }
    std::unique_ptr<core::net::Link> open_client() override {
        return std::make_unique<core::net::LoopbackLink>(hub_, core::net::Endpoint{next_client_++, 1});
    }
    core::net::Endpoint local(uint16_t port) const override { return {1, port}; }

private:
    core::net::LoopbackHub& hub_;
    uint16_t next_port_ = 100;
    uint32_t next_client_ = 1000;
};

// --shuttleports: every travel point of a planet (its shuttleports' and
// starports' ticket terminals, and a zone's camp flights), with its towns'
// own shuttleports (Hub's civic shuttleports, for towns without a travel
// point) put up as the hub puts them up (its server's world then holds
// their walls and flattened ground). For each (bug reports 57 and 58):
//  - from each spot a shuttle sets players down at (GameServer::
//    travel_set_down, all twelve), a way out: walked to 40 m or more off,
//    toward one of the spots on a ring 60 m round it (SHUT IN, with the
//    farthest it gets);
//  - its terminal used from there: a way from the first spot to where it
//    answers (within its radius; TERMINAL UNREACHABLE, with how close);
//  - one prompt there: no other travel point within 1 m of it (DUPLICATE),
//    and no player structure's terminal answering over it (a town's own
//    shuttleport's doesn't: scenes/hub_ui.gd at_service);
//  - NO SHUTTLEPORT: a town's that didn't go up.
// With --town, a shut in one's ground is drawn.
int audit_shuttleports(const core::PlanetConfig& planet, const std::string& only_town, double clearance) {
    core::HubConfig hub = core::load_hub(planet.hub);
    hub.planet = planet.stem();
    const std::shared_ptr<const core::StructureBook> book = hub.structures;
    const auto world = core::load_world(planet.bake);
    core::ServerConfig config;
    config.planet = planet.name;
    if (hub.spawn) config.spawn = *hub.spawn;
    core::net::LoopbackHub links;
    LoopNetwork network(links);
    uint16_t port = 0;
    const auto link = network.open_server(port);
    core::GameServer server(*link, *world, config, nullptr);
    std::vector<std::string> refused;
    server.log = [&](const std::string& line) {
        if (line.find("no shuttleport") != std::string::npos) refused.push_back(line);
    };
    const core::Hub running(server, port, *world, std::move(hub), network);
    for (const std::string& line : refused) std::cout << "  NO SHUTTLEPORT " << line << "\n";
    int problems = int(refused.size());
    core::Battlefield field;
    field.name = planet.name + " shuttleports";
    core::NavGrid::Settings settings;
    settings.max_expansions = 400'000;
    settings.clearance = clearance;
    const core::NavGrid grid(*world, field, core::MoveParams{}, settings);
    const core::MoveParams move;
    const std::vector<core::net::Vendor>& vendors = server.vendors();
    for (size_t i = 0; i < vendors.size(); ++i) {
        const core::net::Vendor& v = vendors[i];
        if (v.kind != "travel" && v.kind != "starport" && v.kind != "camp_travel") continue;
        if (!only_town.empty() && v.name.find(only_town) == std::string::npos && !same_name(only_town, v.detail)) continue;
        // How far out a way from `down` gets (40 m or more: out).
        const auto gets_out = [&](core::Vec3 down) {
            double farthest = 0;
            for (int k = 0; k < 12 && farthest < 40; ++k) {
                const double a = k * std::numbers::pi / 6;
                const core::Vec3 far = on_ground(*world, {down.x + std::cos(a) * 60, 0.0, down.z + std::sin(a) * 60});
                for (const core::Vec3& c : grid.find_path(down, far)) {
                    farthest = std::max(farthest, std::hypot(c.x - down.x, c.z - down.z));
                }
            }
            return farthest;
        };
        const core::Vec3 first = server.travel_set_down(v, move, 0);
        int shut = 0;
        double least = 1e9;
        for (uint32_t slot = 0; slot < 12; ++slot) {
            const double got = gets_out(server.travel_set_down(v, move, slot));
            if (got < 40) ++shut;
            least = std::min(least, got);
        }
        // Its terminal, from where the shuttle sets down: the nearest a way
        // gets to it (its floor: the terminal's height).
        double reach_gap = 1e9;
        {
            const std::vector<core::Vec3> path = grid.find_path(first, v.position);
            if (!path.empty()) reach_gap = std::hypot(path.back().x - v.position.x, path.back().z - v.position.z);
            if (std::hypot(first.x - v.position.x, first.z - v.position.z) < reach_gap) {
                reach_gap = std::hypot(first.x - v.position.x, first.z - v.position.z);
            }
        }
        const bool reached = reach_gap <= v.radius;
        int duplicates = 0;
        for (size_t j = 0; j < vendors.size(); ++j) {
            const core::net::Vendor& o = vendors[j];
            if (j == i || (o.kind != "travel" && o.kind != "starport" && o.kind != "camp_travel")) continue;
            if (std::hypot(o.position.x - v.position.x, o.position.z - v.position.z) < 1.0 &&
                std::abs(o.position.y - v.position.y) < 2.0) {
                ++duplicates;
            }
        }
        // A player structure's terminal answering where this one does (a
        // town's own doesn't: the client skips ids from town_structure_ids).
        int structure_prompts = 0;
        std::string civic;
        for (const core::PlacedStructure& s : server.structures()) {
            if (!book) break;
            const core::StructureType& t = book->types()[size_t(s.type)];
            const double d = std::hypot(s.placement.position.x - v.position.x, s.placement.position.z - v.position.z);
            if (s.town && t.function == "shuttleport" && s.name == v.name) {
                civic = std::format(" ({} at {:.1f} {:.1f}, quarter {})", t.id, -s.placement.position.x,
                                    s.placement.position.z, core::structure_quarter(s.placement.yaw));
            }
            if (s.town) continue;
            const double extent = std::max({std::abs(t.min_x), std::abs(t.max_x), std::abs(t.min_z), std::abs(t.max_z)});
            if (d <= extent + 3.5 + v.radius) ++structure_prompts;
        }
        const bool bad = shut > 0 || !reached || duplicates > 0 || structure_prompts > 0;
        if (bad) ++problems;
        std::string result;
        if (shut > 0) result += std::format("SHUT IN at {} of 12 spots (gets {:.0f} m out); ", shut, least);
        if (!reached) result += std::format("TERMINAL UNREACHABLE (closest {:.1f} m, radius {:.1f}); ", reach_gap, v.radius);
        if (duplicates > 0) result += std::format("DUPLICATE ({} more here); ", duplicates);
        if (structure_prompts > 0) result += std::format("{} structure terminal(s) answer here too; ", structure_prompts);
        if (result.empty()) result = "ok";
        std::cout << std::format("  {:<34} {:<11} at {:.1f} {:.1f}{}, set down at {:.1f} {:.1f} {:.1f}: {}\n", v.name,
                                 v.kind, -v.position.x, v.position.z, civic, -first.x, first.y, first.z, result);
        if (only_town.empty() || shut == 0) continue;
        // The ground 30 m round the first spot, a character a meter, north at
        // the top: '.' walked to from it, 'x' walkable but not, '#' not; 'o' it.
        for (int row = -30; row <= 30; ++row) {
            std::string line = "    ";
            for (int col = -30; col <= 30; ++col) {
                const core::Vec3 at = on_ground(*world, {first.x - col, first.y + 1.0, first.z - row});
                char c = '#';
                if (row == 0 && col == 0) {
                    c = 'o';
                } else if (grid.walkable(at)) {
                    const std::vector<core::Vec3> path = grid.find_path(first, at);
                    c = !path.empty() && std::hypot(path.back().x - at.x, path.back().z - at.z) < 0.4 ? '.' : 'x';
                }
                line += c;
            }
            std::cout << line << "\n";
        }
    }
    return problems;
}

// --clone-bays: every cloning facility of a planet's towns (a player's
// report, 2026-12-29, report 354: cloned inside the walls of Talus's Imperial
// Outpost's cloning facility, stuck). From each spot the dead stand at once
// cloned there (core::set_down_spot, as GameServer::respawn sets them down,
// all twelve), checked: IN A WALL (a body there overlaps one), WEDGED
// (it walks under 2 m in 1.5 s, the best of 16 ways), SHUT IN (no way 40
// m or more out, toward one of the spots on a ring 60 m round it).
int audit_clone_bays(const core::PlanetConfig& planet, const core::HubConfig& hub, const core::World& world,
                     const std::string& only_town, double clearance) {
    std::vector<std::pair<std::string, core::Vec3>> bays;
    if (hub.cloning_facility) bays.push_back({hub.name + " (the hub's own)", *hub.cloning_facility});
    for (const core::HubTown& town : hub.towns) {
        for (const core::Vec3& at : town.cloning) bays.push_back({town.name, at});
    }
    core::Battlefield field;
    field.name = planet.name + " clone bays";
    core::NavGrid::Settings settings;
    settings.max_expansions = 400'000;
    settings.clearance = clearance;
    const core::NavGrid grid(world, field, core::MoveParams{}, settings);
    const core::MoveParams move;
    int problems = 0;
    for (const auto& [name, at] : bays) {
        if (!only_town.empty() && name.find(only_town) == std::string::npos) continue;
        int in_wall = 0, wedged = 0, shut = 0;
        double least_walk = 1e9, least_out = 1e9;
        core::Vec3 first{};
        for (uint32_t slot = 0; slot < 12; ++slot) {
            const core::Vec3 spot = core::set_down_spot(world, move, at, slot);
            if (slot == 0) first = spot;
            if (world.overlaps_walls(spot, move.radius, move.height, move.step_up)) ++in_wall;
            core::MoveState state;
            state.position = spot;
            state.grounded = true;
            const double walked = core::walk_reach(world, move, state, 1.5);
            least_walk = std::min(least_walk, walked);
            if (walked < 2.0) ++wedged;
            double farthest = 0;
            for (int k = 0; k < 12 && farthest < 40; ++k) {
                const double a = k * std::numbers::pi / 6;
                const core::Vec3 far = on_ground(world, {spot.x + std::cos(a) * 60, 0.0, spot.z + std::sin(a) * 60});
                for (const core::Vec3& c : grid.find_path(spot, far)) {
                    farthest = std::max(farthest, std::hypot(c.x - spot.x, c.z - spot.z));
                }
            }
            least_out = std::min(least_out, farthest);
            if (farthest < 40) ++shut;
        }
        std::string result;
        if (in_wall > 0) result += std::format("IN A WALL at {} of 12 spots; ", in_wall);
        if (wedged > 0) result += std::format("WEDGED at {} of 12 spots (walks {:.1f} m); ", wedged, least_walk);
        if (shut > 0) result += std::format("SHUT IN at {} of 12 spots (gets {:.0f} m out); ", shut, least_out);
        if (!result.empty()) ++problems;
        std::cout << std::format("  {:<40} at {:.1f} {:.1f}, cloned at {:.1f} {:.1f} {:.1f}: {}\n", name, -at.x, at.z,
                                 -first.x, first.y, first.z, result.empty() ? "ok" : result);
    }
    return problems;
}

// Meters of a route swum: over deep water, at its swim floor (what a
// soldier there stands on, up to 3 m over the straight line between
// corners: a bridge's deck, arched over it, isn't).
double swum_length(const core::World& world, const std::vector<core::Vec3>& path, core::Vec3 from,
                   std::string* where = nullptr) {
    double wet = 0, stretch = 0;
    core::Vec3 began{};
    // (Each stretch swum 3 m or more: where it starts, Galaxies x z, and how long.)
    const auto close = [&] {
        if (where != nullptr && stretch >= 3) *where += std::format(" {:.0f} {:.0f} ({:.0f} m)", -began.x, began.z, stretch);
        stretch = 0;
    };
    core::Vec3 a = from;
    for (const core::Vec3& b : path) {
        const double run = std::hypot(b.x - a.x, b.z - a.z);
        const int steps = std::max(1, int(run / 0.5));
        for (int i = 0; i < steps; ++i) {
            const double t = (i + 0.5) / steps;
            const core::Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
            if (world.ground_at(p.x, p.z, p.y + 3, 0.5).water) {
                if (stretch == 0) began = p;
                wet += run / steps;
                stretch += run / steps;
            } else {
                close();
            }
        }
        a = b;
    }
    close();
    return wet;
}

double route_length(const std::vector<core::Vec3>& path, core::Vec3 from) {
    double length = 0;
    core::Vec3 a = from;
    for (const core::Vec3& b : path) {
        length += std::hypot(b.x - a.x, b.z - a.z);
        a = b;
    }
    return length;
}

// --swim: how much of each city battle route a town's fighters take is
// swum (docs/CITY_BATTLES.md): from each staging point to each post, as the
// hub's bots plan them (turn 0's posts, the battle's ground and grid
// settings: city_battle_ground, city_navigation_settings; its capital ships
// left out), against the least a route there can swim (water fifty times as
// dear, searched far). `water_cost` (0 or over) prices water instead, and
// `most` (over 0) caps each search as a bot with no planner's (a player's
// client's: city_route_budget) instead of the planner's own. A
// route swimming 20 m or more where one there swims less than half that is a
// problem; each town's shares are printed, and with --town each route.
int audit_swim(const core::World& world, const core::HubConfig& hub, const std::string& only_town, double water_cost,
               size_t most) {
    int problems = 0;
    for (const core::HubTown& town : hub.towns) {
        if (!only_town.empty() && !same_name(only_town, town.name) && !same_name(only_town, town.id)) continue;
        const core::Vec3 middle{town.center.x, world.terrain().height_at(town.center.x, town.center.z), town.center.z};
        core::Battlefield area;
        const double reach_out = core::city_area_radius(town.radius) + core::city_pad_reach + 60;
        area.min_x = middle.x - reach_out, area.max_x = middle.x + reach_out;
        area.min_z = middle.z - reach_out, area.max_z = middle.z + reach_out;
        const core::NavGrid area_grid(world, area);
        const auto walks = [&](core::Vec3 a, core::Vec3 b) {
            const std::vector<core::Vec3> path = area_grid.find_path(a, b, core::city_post_route_most);
            return !path.empty() && std::hypot(path.back().x - b.x, path.back().z - b.z) < 4;
        };
        const core::CityPostPlan plan =
            core::plan_city_posts(world, town.name, middle, town.radius, 0, walks, town.battle_posts, town.battle_staging);
        const core::Battlefield ground = core::city_battle_ground(middle, core::city_area_radius(town.radius), {});
        core::NavGrid::Settings settings = core::city_navigation_settings();
        if (water_cost >= 0) settings.water_cost = water_cost;
        const core::NavGrid grid(world, ground, core::MoveParams{}, settings);
        core::NavGrid::Settings driest = core::city_navigation_settings();
        driest.water_cost = 50;
        driest.max_expansions = 4'000'000;
        const core::NavGrid dry(world, ground, core::MoveParams{}, driest);
        double total = 0, wet = 0, least_wet = 0, dry_total = 0, slowest = 0;
        int routes = 0, swimming = 0, short_of = 0, needless = 0;
        for (const core::Vec3& st : plan.staging) {
            const core::Vec3 from = on_ground(world, st);
            for (const core::CommandPost& post : plan.posts) {
                const core::Vec3 to = on_ground(world, post.position);
                const auto began = std::chrono::steady_clock::now();
                const std::vector<core::Vec3> path = grid.find_path(from, to, most);
                const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
                slowest = std::max(slowest, took);
                std::string wet_at;
                const double length = route_length(path, from), swum = swum_length(world, path, from, &wet_at);
                const bool arrived = !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 4;
                const std::vector<core::Vec3> dry_path = dry.find_path(from, to);
                const double least = swum_length(world, dry_path, from);
                ++routes;
                total += length, wet += swum, least_wet += least, dry_total += route_length(dry_path, from);
                swimming += swum >= 5;
                short_of += !arrived;
                const bool problem = swum >= 20 && least < 0.5 * swum;
                needless += problem;
                if (!only_town.empty() || problem) {
                    std::cout << std::format("    {:>8.0f} {:>8.0f} -> {:<30} {:5.0f} m, {:4.0f} swum (least {:4.0f}, {:5.0f} m){}{}, {:.2f} s\n",
                                             -from.x, from.z, post.shown_name(), length, swum, least,
                                             route_length(dry_path, from), arrived ? "" : ", SHORT", problem ? ", NEEDLESS" : "",
                                             took);
                    if (!wet_at.empty()) std::cout << "      swum at" << wet_at << "\n";
                }
            }
        }
        problems += needless;
        std::cout << std::format("  {:<24} {:3} routes, {:6.0f} m, {:5.0f} swum ({:4.1f}%), least {:4.1f}%; {} swim, {} needlessly, {} short; slowest {:.2f} s\n",
                                 town.name, routes, total, wet, total > 0 ? 100 * wet / total : 0.0,
                                 dry_total > 0 ? 100 * least_wet / dry_total : 0.0, swimming, needless, short_of, slowest);
    }
    return problems;
}

// --caves: the places where a building's rooms lie under the terrain (a
// cave, a bunker, a cellar: the Legacy's sites and Galaxies' own), each
// checked the way a player meets it (a player's report, 2026-12-28, the sand
// splitters' cave: "alot of basements-caves and other dungeon type areas are
// broken ... im getting shot through the walls of the cave when i cant see
// enemys and i suspect i am unable to enter it due to theyre being a floor
// that shouldnt be there"). A building counts if one of its rooms' floors is
// cave_depth or more under the terrain. Reported:
//   ENTRANCE BLOCKED: no way on foot from the open ground 12 m out of one of
//     its ways in (a cell 0 portal) to just inside it (the terrain over its
//     mouth, a floor across it);
//   NO WAY OUT: a way in players drop into but can't climb back out of (the
//     sand splitters' cave's mouth: a 2 m drop off the hill in front of it);
//   ROOM NOT WALKED TO: a room no way reaches from its ways in (nor from
//     the rooms that are), but for those shut on purpose (locked_room);
//   TERRAIN IN ROOM: the terrain, not taken away, standing 0.3 to 2.2 m over
//     a room's floor (a false floor, a ceiling at head height);
//   ROOF OUT OF THE GROUND: a room's ceiling over the terrain there, with
//     nothing of the building over it (its outside: a bunker's hut, a cave's
//     rock): the room shows from outside through the hole the export takes
//     out of the ground over it, and the ground's flora and the sky show
//     inside (bug reports 393-395: the Skaak Tipper hideout on Naboo's beach,
//     its domes 9 m out of the sand). Ground over it, though taken away (a
//     ramp's or a stair's way in), isn't, and a room is out with two or more
//     of its spots 0.5 m or more out;
//   WATER IN ROOM: a room's floor under the surface of water standing there
//     (core::Heightfield::water_at: over terrain lower than it, not taken
//     away nor a lid, which a room hides, and its water with it) and its
//     ceiling over it: the sea drawn through the room;
//   SHOT THROUGH ROCK: a shot between a room deep under the terrain and
//     someone on the ground 30 m round it, either way, that nothing stops
//     though it passes through none of the building's ways in;
//   IN ITS ROCK: a quest object, a quest's place, a camp, lair or boss fight
//     standing where the hub puts it (its Height's floor, else the terrain's)
//     under the building's outside or its rooms' floors but on none of its
//     rooms' floors: inside its rock or its mound, where nobody gets to it and
//     whoever stands there shoots out through what's drawn (the sand
//     splitters' ledger, bell and camps stood on the hill over the cave's
//     first tunnel, inside the mound round its mouth); for a camp or lair
//     with no Height, also half or more of 8 spots round it its members may
//     stand on (a place to go to: all of them, and its middle);
//   SPOT NOT WALKED TO: one in a room that no way from its ways in reaches.
// Walked as a player's body: no wall margin, and, between rooms and to
// spots, also up slopes as steep as a player walks (no bot's slope margin). NO WAY OUT passes a way in whose
// sill the ground in front stands no more than a jump over (sill_jump),
// walked on from there out. Then each instance (galaxy.ini's [instance]s,
// or the one --planet names by id or name): only what its hub places (its
// foes, its panels), walked to from where its players arrive as well as
// from the ways in; the buildings' own faults are told on their planet's.

constexpr double cave_depth = 3.0;  // m of terrain over a room's floor
// Surfaces a search between its ways in, rooms and spots looks at: a big
// cave's floors are some 60000 half-meter cells.
constexpr size_t cave_search_most = 250'000;
// The highest sill a player jumps up onto (MoveParams' jump reaches 1.78 m).
constexpr double sill_jump = 1.5;  // m

// Rooms shut on purpose, not reported as not walked to: Jabba's jail cells
// and his rancor's pit (players fall in through the trapdoor; nobody walks in).
bool locked_room(std::string_view building, std::string_view cell) {
    return building == "shared_palace_tatooine_jabba" && (cell.starts_with("jail") || cell == "rancorpit");
}

// (The JSON reader, for a building's sidecar: swbfo/core/json.h.)
using core::Json;
using core::JsonReader;

// A building model's rooms and ways in, in its own space (game frame).
struct CaveModel {
    bool read = false;
    std::vector<core::BuildingCollision::Floor> floors;  // every cell's, with its cell
    struct Entrance {
        std::vector<core::Vec3> polygon;
        int cell = 0;  // the room it leads into
    };
    std::vector<Entrance> entrances;  // cell 0's portals
    std::vector<std::vector<core::Vec3>> portals;  // every portal (doorways between rooms too)
    std::vector<std::string> cell_names;
    // Each cell's drawn mesh's triangles (its <cell>_mesh, building space),
    // by cell: the glTF's root's children, one per cell in order, as
    // swgtool export-building writes them.
    std::vector<std::vector<std::array<core::Vec3, 3>>> drawn;
};

// A building glTF's cells' drawn triangles (CaveModel::drawn), empty if it
// can't be read. Its cell nodes carry no transform (swgtool writes the
// meshes in the building's space).
std::vector<std::vector<std::array<core::Vec3, 3>>> read_cell_meshes(const std::filesystem::path& gltf) {
    std::vector<std::vector<std::array<core::Vec3, 3>>> out;
    try {
        std::ifstream in(gltf);
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const Json doc = JsonReader(text).read();
        const Json* nodes = doc.get("nodes");
        const Json* meshes = doc.get("meshes");
        const Json* accessors = doc.get("accessors");
        const Json* views = doc.get("bufferViews");
        const Json* buffers = doc.get("buffers");
        const Json* scenes = doc.get("scenes");
        if (!nodes || !meshes || !accessors || !views || !buffers || buffers->items.empty() || !scenes || scenes->items.empty()) {
            return out;
        }
        const Json* uri = buffers->items[0].get("uri");
        if (uri == nullptr) return out;
        std::ifstream bin_in(gltf.parent_path() / uri->text, std::ios::binary);
        const std::vector<char> bin{std::istreambuf_iterator<char>(bin_in), std::istreambuf_iterator<char>()};
        const auto number = [](const Json& j, const char* key, double fallback) {
            const Json* v = j.get(key);
            return v != nullptr ? v->number : fallback;
        };
        // An accessor's values as doubles, `width` a value (VEC3: 3).
        const auto read = [&](size_t index, size_t width) {
            std::vector<double> values;
            if (index >= accessors->items.size()) return values;
            const Json& a = accessors->items[index];
            const size_t view_index = size_t(number(a, "bufferView", -1));
            if (view_index >= views->items.size()) return values;
            const Json& view = views->items[view_index];
            const int type = int(number(a, "componentType", 0));
            const size_t size = type == 5126 || type == 5125 ? 4 : type == 5123 ? 2 : type == 5121 ? 1 : 0;
            if (size == 0) return values;
            const size_t count = size_t(number(a, "count", 0));
            const size_t stride = size_t(number(view, "byteStride", double(size * width)));
            const size_t start = size_t(number(view, "byteOffset", 0)) + size_t(number(a, "byteOffset", 0));
            if (start + (count == 0 ? 0 : (count - 1) * stride + size * width) > bin.size()) return values;
            values.reserve(count * width);
            for (size_t i = 0; i < count; ++i) {
                for (size_t k = 0; k < width; ++k) {
                    const char* p = bin.data() + start + i * stride + k * size;
                    if (type == 5126) {
                        float f;
                        std::memcpy(&f, p, 4);
                        values.push_back(f);
                    } else if (type == 5125) {
                        uint32_t u;
                        std::memcpy(&u, p, 4);
                        values.push_back(u);
                    } else if (type == 5123) {
                        uint16_t u;
                        std::memcpy(&u, p, 2);
                        values.push_back(u);
                    } else {
                        values.push_back(uint8_t(*p));
                    }
                }
            }
            return values;
        };
        const Json* roots = scenes->items[0].get("nodes");
        if (roots == nullptr || roots->items.empty() || size_t(roots->items[0].number) >= nodes->items.size()) return out;
        const Json* cells = nodes->items[size_t(roots->items[0].number)].get("children");
        if (cells == nullptr) return out;
        for (const Json& cell_index : cells->items) {
            std::vector<std::array<core::Vec3, 3>>& tris = out.emplace_back();
            if (size_t(cell_index.number) >= nodes->items.size()) continue;
            const Json* parts = nodes->items[size_t(cell_index.number)].get("children");
            if (parts == nullptr || parts->items.empty() || size_t(parts->items[0].number) >= nodes->items.size()) continue;
            const Json& drawn = nodes->items[size_t(parts->items[0].number)];  // (<cell>_mesh, first)
            const Json* mesh = drawn.get("mesh");
            if (mesh == nullptr || size_t(mesh->number) >= meshes->items.size()) continue;
            const Json* primitives = meshes->items[size_t(mesh->number)].get("primitives");
            for (const Json& p : primitives != nullptr ? primitives->items : std::vector<Json>{}) {
                const Json* attributes = p.get("attributes");
                const Json* position = attributes != nullptr ? attributes->get("POSITION") : nullptr;
                if (position == nullptr) continue;
                const std::vector<double> v = read(size_t(position->number), 3);
                std::vector<double> idx;
                if (const Json* indices = p.get("indices")) {
                    idx = read(size_t(indices->number), 1);
                } else {
                    for (size_t i = 0; i < v.size() / 3; ++i) idx.push_back(double(i));
                }
                for (size_t t = 0; t + 2 < idx.size(); t += 3) {
                    std::array<core::Vec3, 3> tri;
                    bool ok = true;
                    for (size_t k = 0; k < 3; ++k) {
                        const size_t i = size_t(idx[t + k]);
                        if (i * 3 + 2 >= v.size()) {
                            ok = false;
                            break;
                        }
                        tri[k] = {v[i * 3], v[i * 3 + 1], v[i * 3 + 2]};
                    }
                    if (ok) tris.push_back(tri);
                }
            }
        }
    } catch (const std::exception&) {
        out.clear();
    }
    return out;
}

CaveModel read_cave_model(const std::filesystem::path& gltf) {
    CaveModel model;
    std::filesystem::path collision = gltf, sidecar = gltf;
    collision.replace_extension(".collision");
    sidecar.replace_extension(".json");
    if (!std::filesystem::exists(collision) || !std::filesystem::exists(sidecar)) return model;
    try {
        model.floors = core::load_building_collision(collision).floors;
        std::ifstream in(sidecar);
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const Json doc = JsonReader(text).read();
        const Json* cells = doc.get("cells");
        const Json* portals = doc.get("portals");
        if (cells == nullptr || portals == nullptr) return model;
        for (const Json& cell : cells->items) {
            const Json* name = cell.get("name");
            model.cell_names.push_back(name != nullptr ? name->text : std::string());
        }
        for (const Json& portal : portals->items) {
            std::vector<core::Vec3> polygon;
            for (const Json& v : portal.items) {
                if (v.items.size() == 3) polygon.push_back({v.items[0].number, v.items[1].number, v.items[2].number});
            }
            if (polygon.size() >= 3) model.portals.push_back(std::move(polygon));
        }
        if (!cells->items.empty()) {
            if (const Json* links = cells->items[0].get("portals")) {
                for (const Json& link : links->items) {
                    const Json* index = link.get("portal");
                    const Json* target = link.get("target_cell");
                    if (index == nullptr || target == nullptr) continue;
                    const size_t p = size_t(index->number);
                    if (p >= portals->items.size()) continue;
                    CaveModel::Entrance e;
                    e.cell = int(target->number);
                    for (const Json& v : portals->items[p].items) {
                        if (v.items.size() == 3) e.polygon.push_back({v.items[0].number, v.items[1].number, v.items[2].number});
                    }
                    if (e.polygon.size() >= 3) model.entrances.push_back(std::move(e));
                }
            }
        }
        model.drawn = read_cell_meshes(gltf);
        if (model.drawn.size() != model.cell_names.size()) model.drawn.clear();
        model.read = true;
    } catch (const std::exception& error) {
        std::cout << std::format("  ({}: {})\n", gltf.filename().string(), error.what());
    }
    return model;
}

core::Vec3 vcross(const core::Vec3& a, const core::Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double triangle_area(const core::Vec3& a, const core::Vec3& b, const core::Vec3& c) {
    return vcross(b - a, c - a).length() / 2;
}

// The height of triangle t's plane over (x, z), if (x, z) is in it.
std::optional<double> height_in(const core::Vec3& a, const core::Vec3& b, const core::Vec3& c, double x, double z) {
    const double d = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
    if (std::abs(d) < 1e-12) return std::nullopt;
    const double wa = ((b.z - c.z) * (x - c.x) + (c.x - b.x) * (z - c.z)) / d;
    const double wb = ((c.z - a.z) * (x - c.x) + (a.x - c.x) * (z - c.z)) / d;
    const double wc = 1 - wa - wb;
    constexpr double e = -1e-6;
    if (wa < e || wb < e || wc < e) return std::nullopt;
    return wa * a.y + wb * b.y + wc * c.y;
}

// Each building a bake's objects.json places: its model (read once, by
// path), and a function placing a point of the model's space in the world.
void for_each_building(const std::filesystem::path& bake,
                       const std::function<void(const CaveModel&, const std::function<core::Vec3(const core::Vec3&)>&)>& fn) {
    std::ifstream listed(bake.string() + ".objects.json");
    std::map<std::string, CaveModel> models;
    for (std::string line; std::getline(listed, line);) {
        if (line.find("\"building\": true") == std::string::npos) continue;
        const auto text_of = [&](const char* key) {
            const std::string tag = std::format("\"{}\": \"", key);
            const size_t at = line.find(tag);
            if (at == std::string::npos) return std::string();
            const size_t from = at + tag.size();
            return line.substr(from, line.find('"', from) - from);
        };
        const auto numbers_of = [&](const char* key, size_t n) {
            std::vector<double> out;
            const std::string tag = std::format("\"{}\": [", key);
            const size_t at = line.find(tag);
            if (at == std::string::npos) return out;
            const char* p = line.c_str() + at + tag.size();
            for (size_t i = 0; i < n; ++i) {
                while (*p == ' ' || *p == ',') ++p;
                char* end = nullptr;
                const double v = std::strtod(p, &end);
                if (end == p) return std::vector<double>{};
                out.push_back(v);
                p = end;
            }
            return out;
        };
        const std::string model_path = text_of("model");
        const std::vector<double> position = numbers_of("position", 3);
        std::vector<double> basis = numbers_of("basis", 9);
        if (model_path.empty() || position.size() != 3) continue;
        if (basis.size() != 9) basis = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        auto found = models.find(model_path);
        if (found == models.end()) {
            found = models.emplace(model_path, read_cave_model(bake.parent_path() / model_path)).first;
        }
        if (!found->second.read) continue;
        const core::Vec3 origin{position[0], position[1], position[2]};
        fn(found->second, [&](const core::Vec3& v) {
            return origin + core::Vec3{basis[0] * v.x + basis[1] * v.y + basis[2] * v.z,
                                       basis[3] * v.x + basis[4] * v.y + basis[5] * v.z,
                                       basis[6] * v.x + basis[7] * v.y + basis[8] * v.z};
        });
    }
}

// A building's doorway (any upright portal: a way in, or between two of its
// rooms), in the world: its bottom edge a..b and its height.
struct Doorway {
    core::Vec3 a, b;
    double top = 0;
};

std::vector<Doorway> building_doorways(const std::filesystem::path& bake) {
    std::vector<Doorway> out;
    for_each_building(bake, [&](const CaveModel& model, const std::function<core::Vec3(const core::Vec3&)>& place) {
        for (const std::vector<core::Vec3>& polygon : model.portals) {
            std::vector<core::Vec3> p;
            for (const core::Vec3& v : polygon) p.push_back(place(v));
            double bottom = 1e30, top = -1e30;
            for (const core::Vec3& v : p) bottom = std::min(bottom, v.y), top = std::max(top, v.y);
            if (top - bottom < 1.5) continue;  // (a hatch in a floor, or a sliver)
            // Its bottom edge: its two lowest corners' ends, flat.
            core::Vec3 a = p[0], b = p[0];
            double span = 0;
            for (const core::Vec3& u : p) {
                for (const core::Vec3& v : p) {
                    if (u.y > bottom + 0.3 || v.y > bottom + 0.3) continue;
                    const double d = std::hypot(u.x - v.x, u.z - v.z);
                    if (d > span) span = d, a = u, b = v;
                }
            }
            if (span < 0.5 || span > 6.0) continue;  // (not a door: a whole room's side)
            a.y = b.y = bottom;
            out.push_back({a, b, top});
        }
    });
    return out;
}

// A building's way in (a cell 0 portal) where what's in front of it (its
// sill, or a porch or steps out from it) ends in a ledge over the ground
// more than a step high and no more than a jump (sill_jump), as --caves
// passes a sill: jumped up onto; or where the ground in front stands that
// much over its sill: dropped down into, and jumped back out of. The grid
// walks no jumps or drops, so --quests got to the ledge and called what's
// inside SHUT IN (Borvo's bunker by Theed, its door 1 m over the slope; an
// Anchorhead house's porch 1.1 m up; Talus's NSH Base, its door 0.8 m under
// the hillside).
struct SillHop {
    core::Vec3 foot;    // the ground under the ledge
    core::Vec3 inside;  // the floor 1.5 m in
};

// `doors`, if given, gets every way in's spot 12 m out in front of it (x and
// z only: where --caves starts a walk in from the open ground).
std::vector<SillHop> sill_hops(const core::World& world, const std::filesystem::path& bake,
                               std::vector<core::Vec3>* doors = nullptr) {
    std::vector<SillHop> hops;
    for_each_building(bake, [&](const CaveModel& model, const std::function<core::Vec3(const core::Vec3&)>& place) {
        if (model.entrances.empty()) return;
        for (const CaveModel::Entrance& entrance : model.entrances) {
            if (entrance.cell <= 0) continue;
            // The room it leads into: the middle of its biggest floor triangle.
            double best = 0;
            core::Vec3 room{};
            for (const core::BuildingCollision::Floor& f : model.floors) {
                if (f.cell != entrance.cell) continue;
                const double area = triangle_area(f.a, f.b, f.c);
                if (area > best) best = area, room = place((f.a + f.b + f.c) * (1.0 / 3));
            }
            if (best <= 0) continue;
            core::Vec3 middle{}, normal{};
            double bottom = 1e30;
            for (size_t i = 0; i < entrance.polygon.size(); ++i) {
                const core::Vec3 p = place(entrance.polygon[i]);
                const core::Vec3 q = place(entrance.polygon[(i + 1) % entrance.polygon.size()]);
                middle = middle + p * (1.0 / double(entrance.polygon.size()));
                normal = normal + core::Vec3{(p.y - q.y) * (p.z + q.z), (p.z - q.z) * (p.x + q.x), (p.x - q.x) * (p.y + q.y)};
                bottom = std::min(bottom, p.y);
            }
            normal.y = 0;
            if (normal.length() < 1e-9) continue;  // (a hatch in a floor)
            normal = normal * (1.0 / normal.length());
            if (std::hypot(middle.x + normal.x - room.x, middle.z + normal.z - room.z) <
                std::hypot(middle.x - normal.x - room.x, middle.z - normal.z - room.z)) {
                normal = normal * -1.0;  // (outward: away from its room)
            }
            const double in_x = middle.x - normal.x * 1.5, in_z = middle.z - normal.z * 1.5;
            const core::World::Ground in = world.ground_at(in_x, in_z, bottom + 1.0, 0.5);
            if (!in.on_floor || std::abs(in.height - bottom) > 2.5) continue;
            if (doors) doors->push_back({middle.x + normal.x * 12.0, 0.0, middle.z + normal.z * 12.0});
            // Out from its sill over what's in front, half a meter at a time,
            // to the first drop of more than a step (within 6 m); or the
            // ground in front over its sill by more than a step, which
            // players drop down off into it (Talus's NSH Base: its door
            // 0.8 m under the hillside in front of it).
            const double step_up = core::MoveParams{}.step_up;
            double last = bottom;
            for (double d = 0.5; d <= 6.0; d += 0.5) {
                const double x = middle.x + normal.x * d, z = middle.z + normal.z * d;
                const core::World::Ground g = world.ground_at(x, z, last + step_up + 0.1, 0.5);
                if (g.height < -1e8) break;
                if (g.height - last > step_up) {
                    if (g.height - last <= sill_jump) {
                        const double fx = x + normal.x * 0.5, fz = z + normal.z * 0.5;
                        const double fy = world.ground_at(fx, fz, g.height + step_up + 0.1, 0.5).height;
                        hops.push_back({{fx, fy, fz}, {in_x, in.height, in_z}});
                    }
                    break;
                }
                if (last - g.height > step_up) {
                    if (last - g.height <= sill_jump) {
                        // (Its foot half a meter on, clear of the ledge's edge.)
                        const double fx = x + normal.x * 0.5, fz = z + normal.z * 0.5;
                        const double fy = world.ground_at(fx, fz, g.height + step_up + 0.1, 0.5).height;
                        hops.push_back({{fx, fy, fz}, {in_x, in.height, in_z}});
                    }
                    break;
                }
                last = g.height;
            }
        }
    });
    return hops;
}

// Whether the segment a..b passes through the (convex, planar) polygon.
bool segment_through(const core::Vec3& a, const core::Vec3& b, const std::vector<core::Vec3>& polygon) {
    for (size_t i = 1; i + 1 < polygon.size(); ++i) {
        const core::Vec3 &p = polygon[0], &q = polygon[i], &r = polygon[i + 1];
        const core::Vec3 d = b - a, e1 = q - p, e2 = r - p;
        const core::Vec3 h = vcross(d, e2);
        const double det = e1.dot(h);
        if (std::abs(det) < 1e-12) continue;
        const core::Vec3 s = a - p;
        const double u = s.dot(h) / det;
        const core::Vec3 qq = vcross(s, e1);
        const double v = d.dot(qq) / det;
        const double t = e2.dot(qq) / det;
        // (A little past its edges: a shot along a mouth's rim.)
        if (u >= -0.05 && v >= -0.05 && u + v <= 1.1 && t >= 0 && t <= 1) return true;
    }
    return false;
}

struct CaveSpot {
    std::string what;
    core::Vec3 at;  // game x z; y its Height, if it has one
    bool has_height = false;
    double spread = 0;  // a camp's or lair's radius (its members' spots round it), with no Height
    double reach = 0;   // a go_to's radius: anywhere in it will do
};

// --objects: each quest object the hub draws, its model's size, and those
// not a sane size (see the comment at the top). Returns how many.
int audit_objects(const core::HubConfig& hub, const std::filesystem::path& bake, const std::string& planet,
                  const std::string& instance) {
    const core::LookModels models(bake);
    if (models.empty()) {
        std::cout << std::format("  (no {}.objects.json: nothing to measure)\n", bake.filename().string());
        return 0;
    }
    std::map<std::filesystem::path, std::optional<core::ModelBounds>> measured;
    int faults = 0, drawn = 0, holograms = 0;
    for (const core::QuestObjectSpot& spot : core::quest_object_spots(hub, planet, instance)) {
        const std::filesystem::path model = models.model_for(spot.look);
        if (model.empty()) {
            ++holograms;
            std::cout << std::format("  holo   {} ({}): no model for {}, a hologram\n", spot.name, spot.where, spot.look);
            continue;
        }
        auto it = measured.find(model);
        if (it == measured.end()) it = measured.emplace(model, core::gltf_bounds(model)).first;
        if (!it->second) {
            ++faults;
            std::cout << std::format("  CHECK  {} ({}): {} unread\n", spot.name, spot.where, model.filename().string());
            continue;
        }
        ++drawn;
        const core::ModelBounds& b = *it->second;
        const core::Vec3 size = b.size();
        const std::string fault = core::quest_object_size_fault(b, spot.reach);
        std::cout << std::format("  {}  {:5.2f} x {:5.2f} x {:5.2f} m  {} ({}): {}", fault.empty() ? "ok   " : "CHECK", size.x,
                                 size.y, size.z, spot.name, spot.where, model.filename().string());
        if (!fault.empty()) {
            ++faults;
            const double scale = core::quest_object_fit_scale(b, spot.reach);
            std::cout << std::format(" -- {}; drawn at x{:.2f} ({:.2f} m)", fault, scale, b.largest() * scale);
        }
        std::cout << '\n';
    }
    std::cout << std::format("  {} quest objects drawn as models, {} as holograms, {} to fix\n", drawn, holograms, faults);
    return faults;
}

// --terminals: each service terminal in the snapshot and what the hub makes
// of it (see the comment at the top). Returns how many are wrong or unserved.
int audit_terminals(const core::HubConfig& hub, const std::filesystem::path& bake) {
    const std::vector<core::TerminalCheck> checks = core::check_terminal_services(hub, bake);
    if (checks.empty()) {
        std::cout << std::format("  (no service terminals in {}.objects.json)\n", bake.filename().string());
        return 0;
    }
    std::map<core::TerminalCheck::Verdict, int> counts;
    int optional_unserved = 0, out_of_town = 0;
    for (const core::TerminalCheck& c : checks) {
        if (c.verdict == core::TerminalCheck::Verdict::unserved && c.service.optional) {
            ++optional_unserved;
            continue;
        }
        const bool country = c.verdict == core::TerminalCheck::Verdict::unserved && c.town.empty();
        if (country) {
            ++out_of_town;
        } else {
            ++counts[c.verdict];
        }
        if (c.verdict != core::TerminalCheck::Verdict::wrong && c.verdict != core::TerminalCheck::Verdict::unserved) continue;
        const std::string tpl = c.template_name.substr(c.template_name.rfind('/') + 1);
        std::cout << std::format("  {:8} {} at {:.2f} {:.2f} ({:.1f} m){}: should be {} {}",
                                 country ? "country" : core::verdict_name(c.verdict), tpl,
                                 -c.position.x, c.position.z, c.position.y, c.from_hub ? " (the hub's Template)" : "",
                                 c.service.section, c.service.kind);
        if (c.verdict == core::TerminalCheck::Verdict::wrong) {
            std::cout << std::format(", the hub has {} ({})", c.placed_name, c.placed_kind);
        }
        if (!c.town.empty()) std::cout << std::format(" [{}]", c.town);
        std::cout << '\n';
    }
    const std::vector<core::PlacedTerminal> own = core::terminals_on_nothing(hub, bake);
    std::map<std::string, int> own_kinds;
    for (const core::PlacedTerminal& p : own) ++own_kinds[p.section == "service" ? p.kind : "mission (" + p.kind + ")"];
    std::string own_list;
    for (const auto& [kind, n] : own_kinds) own_list += std::format("{}{} {}", own_list.empty() ? "" : ", ", n, kind);
    const int wrong = counts[core::TerminalCheck::Verdict::wrong], unserved = counts[core::TerminalCheck::Verdict::unserved];
    std::cout << std::format("  {} service terminals: {} ok, {} covered by an entry beside it, {} wrong, {} unserved in a town "
                             "(and {} out in the country, {} spare starport space terminals); the hub's own on no Galaxies "
                             "terminal: {}\n",
                             checks.size(), counts[core::TerminalCheck::Verdict::ok],
                             counts[core::TerminalCheck::Verdict::covered], wrong, unserved, out_of_town, optional_unserved,
                             own_list.empty() ? "none" : own_list);
    return wrong + unserved;
}

int audit_caves(const core::World& world, const core::HubConfig& hub, const std::filesystem::path& bake,
                const core::NavGrid& grid, const std::string& slug, const std::vector<core::Vec3>* arrivals,
                const core::NavGrid* steep = nullptr, int part = 0, int parts = 1) {
    int problems = 0;
    // What the hub places out in the country: its quests' objects and places
    // on this planet, its camps, lairs and boss fights.
    std::vector<CaveSpot> spots;
    for (const core::QuestDef& def : hub.quests.quests()) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const core::QuestStep& step = def.steps[s];
            const std::string& on = step.planet.empty() ? def.planet : step.planet;
            if (!on.empty() && on != slug) continue;
            if (!core::QuestBook::instance_of(def, int(s)).empty()) continue;
            const std::string where = std::format("{} step {}", def.id, s + 1);
            if (step.kind == core::QuestStepKind::use) {
                for (size_t i = 0; i < step.spots.size(); ++i) {
                    spots.push_back({std::format("{} ({})", where, core::QuestBook::object_name(step, int(i))),
                                     step.spots[i], step.spot_heights, 0});
                }
            } else if (step.kind == core::QuestStepKind::go_to && step.where) {
                spots.push_back({where + " (go to)", *step.where, false, 0, step.radius});
            }
        }
    }
    if (hub.spawns) {
        for (const core::CampSpawn& camp : hub.spawns->camps) {
            spots.push_back({"camp " + camp.name, {camp.position.x, camp.height.value_or(0.0), camp.position.z},
                             camp.height.has_value(), camp.height ? 0.0 : camp.radius});
        }
        for (const core::LairSpawn& lair : hub.spawns->lairs) {
            spots.push_back({"lair of " + lair.type_id, {lair.position.x, lair.height.value_or(0.0), lair.position.z},
                             lair.height.has_value(), lair.height ? 0.0 : lair.radius});
        }
        for (const core::EncounterConfig& e : hub.spawns->encounters) {
            spots.push_back({"encounter " + e.name, e.center, e.has_height, 0});
        }
    }

    const std::filesystem::path objects = bake.string() + ".objects.json";
    std::ifstream listed(objects);
    if (!listed) {
        std::cout << std::format("  no {}\n", objects.filename().string());
        return 0;
    }
    std::map<std::string, CaveModel> models;
    int buildings = 0, rooms_checked = 0, spots_checked = 0;
    int blocked = 0, trapped = 0, unwalked = 0, terrain_in = 0, leaks = 0, in_rock = 0, spots_unwalked = 0;
    int roofs_out = 0, wet = 0;
    int building_index = 0;  // (--part: every parts-th building, from the part-th)
    for (std::string line; std::getline(listed, line);) {
        if (line.find("\"building\": true") == std::string::npos) continue;
        if (parts > 1 && building_index++ % parts != part) continue;
        const auto text_of = [&](const char* key) {
            const std::string tag = std::format("\"{}\": \"", key);
            const size_t at = line.find(tag);
            if (at == std::string::npos) return std::string();
            const size_t from = at + tag.size();
            return line.substr(from, line.find('"', from) - from);
        };
        const auto numbers_of = [&](const char* key, size_t n) {
            std::vector<double> out;
            const std::string tag = std::format("\"{}\": [", key);
            const size_t at = line.find(tag);
            if (at == std::string::npos) return out;
            const char* p = line.c_str() + at + tag.size();
            for (size_t i = 0; i < n; ++i) {
                while (*p == ' ' || *p == ',') ++p;
                char* end = nullptr;
                const double v = std::strtod(p, &end);
                if (end == p) return std::vector<double>{};
                out.push_back(v);
                p = end;
            }
            return out;
        };
        const std::string model_path = text_of("model"), template_name = text_of("template");
        const std::vector<double> position = numbers_of("position", 3);
        std::vector<double> basis = numbers_of("basis", 9);
        if (model_path.empty() || position.size() != 3) continue;
        if (basis.size() != 9) basis = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        auto found = models.find(model_path);
        if (found == models.end()) {
            found = models.emplace(model_path, read_cave_model(bake.parent_path() / model_path)).first;
        }
        const CaveModel& model = found->second;
        if (!model.read) continue;
        const core::Vec3 origin{position[0], position[1], position[2]};
        const auto place = [&](const core::Vec3& v) {
            return origin + core::Vec3{basis[0] * v.x + basis[1] * v.y + basis[2] * v.z,
                                       basis[3] * v.x + basis[4] * v.y + basis[5] * v.z,
                                       basis[6] * v.x + basis[7] * v.y + basis[8] * v.z};
        };
        // Its floors in game space, by cell; its rooms' (cell > 0) bounds.
        struct Tri {
            core::Vec3 a, b, c;
            int cell;
        };
        std::vector<Tri> tris;
        double lo_x = 1e30, hi_x = -1e30, lo_z = 1e30, hi_z = -1e30;
        int cells = 0;
        for (const core::BuildingCollision::Floor& f : model.floors) {
            tris.push_back({place(f.a), place(f.b), place(f.c), f.cell});
            cells = std::max(cells, f.cell + 1);
            for (const core::Vec3& v : {tris.back().a, tris.back().b, tris.back().c}) {
                lo_x = std::min(lo_x, v.x), hi_x = std::max(hi_x, v.x);
                lo_z = std::min(lo_z, v.z), hi_z = std::max(hi_z, v.z);
            }
        }
        // Each room: its floor's area and a spot on its biggest triangle;
        // the deepest under the terrain says whether it's a cave's.
        struct Room {
            double area = 0, best = 0;
            core::Vec3 at;
            bool reached = false;
            // Spots on its three biggest floor triangles, each's middle and
            // halfway from it to each corner: tried in turn (one may be
            // against a wall, under a counter or a table).
            std::vector<std::pair<double, core::Vec3>> spots;
            // A lift's (an elevator cell's): a spot on each floor it stops
            // at, all reached once one is (ridden, as players do).
            std::vector<core::Vec3> levels;
        };
        std::vector<Room> rooms(size_t(std::max(cells, 1)));
        for (const Tri& t : tris) {
            if (t.cell <= 0) continue;
            const double area = triangle_area(t.a, t.b, t.c);
            Room& r = rooms[size_t(t.cell)];
            r.area += area;
            if (area > r.best) {
                r.best = area;
                r.at = (t.a + t.b + t.c) * (1.0 / 3);
            }
            const core::Vec3 m = (t.a + t.b + t.c) * (1.0 / 3);
            r.spots.push_back({area, m});
            for (const core::Vec3& v : {t.a, t.b, t.c}) r.spots.push_back({area, (m + v) * 0.5});
        }
        for (Room& r : rooms) {
            std::stable_sort(r.spots.begin(), r.spots.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            if (r.spots.size() > 12) r.spots.resize(12);
        }
        for (size_t c = 1; c < rooms.size(); ++c) {
            if (c >= model.cell_names.size() || model.cell_names[c].find("elevator") == std::string::npos) continue;
            std::vector<std::pair<double, core::Vec3>> best;  // (area, spot) a level
            for (const Tri& t : tris) {
                if (t.cell != int(c)) continue;
                const core::Vec3 m = (t.a + t.b + t.c) * (1.0 / 3);
                const double area = triangle_area(t.a, t.b, t.c);
                auto level = std::find_if(best.begin(), best.end(), [&](const auto& b) { return std::abs(b.second.y - m.y) < 1.0; });
                if (level == best.end()) {
                    best.push_back({area, m});
                } else if (area > level->first) {
                    *level = {area, m};
                }
            }
            for (const auto& [area, at] : best) rooms[c].levels.push_back(at);
        }
        double deepest = 0;
        for (size_t c = 1; c < rooms.size(); ++c) {
            if (rooms[c].area <= 0) continue;
            deepest = std::max(deepest, world.terrain().height_at(rooms[c].at.x, rooms[c].at.z) - rooms[c].at.y);
        }
        if (deepest < cave_depth) continue;
        ++buildings;
        const std::string name = std::filesystem::path(template_name).stem().string();
        std::vector<std::string> faults;
        // (An instance's: only what its hub places, the building's own
        // faults told on its planet's.)
        const auto fault = [&](int& kind, const std::string& text, bool spot = false) {
            if (arrivals && !spot) return;
            ++kind, ++problems;
            faults.push_back(text);
        };
        // The floors of this building over a point (x z), all cells.
        const auto floors_at = [&](double x, double z, bool rooms_only) {
            std::vector<double> out;
            for (const Tri& t : tris) {
                if (rooms_only && t.cell <= 0) continue;
                if (x < std::min({t.a.x, t.b.x, t.c.x}) || x > std::max({t.a.x, t.b.x, t.c.x}) ||
                    z < std::min({t.a.z, t.b.z, t.c.z}) || z > std::max({t.a.z, t.b.z, t.c.z})) {
                    continue;
                }
                if (const auto h = height_in(t.a, t.b, t.c, x, z)) out.push_back(*h);
            }
            return out;
        };
        const auto walks_on = [&](const core::NavGrid& on, core::Vec3 from, core::Vec3 to) {
            const std::vector<core::Vec3> path = on.find_path(from, to, cave_search_most);
            return !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) <= 1.5 &&
                   std::abs(path.back().y - to.y) <= 2.0;
        };
        // (Else up slopes as steep as a player walks, no bot's margin: the
        // Rancher's house's back bedroom's sill is a 52-degree bevel 0.37 m
        // high.)
        const auto walks = [&](core::Vec3 from, core::Vec3 to) {
            return walks_on(grid, from, to) || (steep && walks_on(*steep, from, to));
        };
        // 1. Its ways in: from the open ground 12 m out to just inside.
        std::vector<core::Vec3> inside_points;
        int out_ways = 0;
        std::vector<std::string> no_way_out;
        for (size_t e = 0; e < model.entrances.size(); ++e) {
            const CaveModel::Entrance& entrance = model.entrances[e];
            if (entrance.cell <= 0 || size_t(entrance.cell) >= rooms.size()) continue;
            std::vector<core::Vec3> polygon;
            for (const core::Vec3& v : entrance.polygon) polygon.push_back(place(v));
            core::Vec3 middle{}, normal{};
            double bottom = 1e30, top = -1e30;
            for (size_t i = 0; i < polygon.size(); ++i) {
                const core::Vec3& p = polygon[i];
                const core::Vec3& q = polygon[(i + 1) % polygon.size()];
                middle = middle + p * (1.0 / double(polygon.size()));
                normal = normal + core::Vec3{(p.y - q.y) * (p.z + q.z), (p.z - q.z) * (p.x + q.x), (p.x - q.x) * (p.y + q.y)};
                bottom = std::min(bottom, p.y), top = std::max(top, p.y);
            }
            normal.y = 0;
            if (normal.length() < 1e-9) continue;  // (a hatch in a floor: a lift's, a ladder's)
            normal = normal * (1.0 / normal.length());
            // Outward: away from the room it leads into.
            const core::Vec3 room = rooms[size_t(entrance.cell)].at;
            if (std::hypot(middle.x + normal.x - room.x, middle.z + normal.z - room.z) <
                std::hypot(middle.x - normal.x - room.x, middle.z - normal.z - room.z)) {
                normal = normal * -1.0;
            }
            const core::Vec3 in_at{middle.x - normal.x * 1.5, 0, middle.z - normal.z * 1.5};
            const core::World::Ground in_ground = world.ground_at(in_at.x, in_at.z, bottom + 1.0, 0.5);
            if (!in_ground.on_floor || std::abs(in_ground.height - bottom) > 2.5) continue;  // (no floor at its sill)
            const core::Vec3 inside{in_at.x, in_ground.height, in_at.z};
            // From 12 m out, else 6 or 3 (in a walled yard, 12 m out is in
            // the building over the way).
            bool in = false, back = false;
            for (const double out : {12.0, 6.0, 3.0}) {
                const core::Vec3 out_at{middle.x + normal.x * out, 0, middle.z + normal.z * out};
                const double out_terrain = world.terrain().height_at(out_at.x, out_at.z);
                const core::Vec3 outside{out_at.x,
                                         world.ground_at(out_at.x, out_at.z, std::max(out_terrain, bottom) + 1.8, 0.5).height,
                                         out_at.z};
                const std::vector<core::Vec3> way = grid.find_path(outside, inside, cave_search_most);
                if (way.empty()) continue;
                const core::Vec3 end = way.back();
                // In, or up onto its sill with a jump (a bunker's door 0.8 m
                // over the ground in front of it): the way ends at its foot,
                // under it by no more than a jump, and by enough that a jump
                // is what stopped it (level with it, something else did: the
                // Rancher's house's front door, its box's face across it).
                in = (std::hypot(end.x - inside.x, end.z - inside.z) <= 1.5 && std::abs(end.y - inside.y) <= 2.0) ||
                     (std::hypot(end.x - middle.x, end.z - middle.z) <= 2.5 && bottom - end.y > 0.25 &&
                      bottom - end.y <= sill_jump);
                if (!in) continue;
                // And back out to the open ground (anywhere 3 m or more out
                // from its mouth, on the terrain's side of it).
                const std::vector<core::Vec3> out_way = grid.find_path(inside, outside, cave_search_most);
                {
                    // Out, or to its sill with the ground in front no more
                    // than a jump over it (a step up out of a bunker's door),
                    // or under it (a drop). (No way found at all: from just
                    // inside, where it starts.)
                    const core::Vec3 last = out_way.empty() ? inside : out_way.back();
                    const double front_x = middle.x + normal.x * 3, front_z = middle.z + normal.z * 3;
                    const double front =
                        world.ground_at(front_x, front_z, std::max(world.terrain().height_at(front_x, front_z), bottom) + 1.8, 0.5)
                            .height;
                    back = (std::hypot(last.x - outside.x, last.z - outside.z) <= 1.5 && std::abs(last.y - outside.y) <= 2.0) ||
                           ((last.x - middle.x) * normal.x + (last.z - middle.z) * normal.z >= 3.0 &&
                            last.y >= world.terrain().height_at(last.x, last.z) - 0.6) ||
                           (std::hypot(last.x - middle.x, last.z - middle.z) <= 2.5 && front - last.y <= sill_jump);
                    // Or from its sill: the ground in front no more than a
                    // jump over it, and walked on from there out (a way
                    // that wandered off inside instead: the Naboo pirate
                    // bunker's door, 0.6 m under the ground in front).
                    if (!back && front - inside.y <= sill_jump) {
                        const core::Vec3 front_at{front_x, front, front_z};
                        const std::vector<core::Vec3> on = grid.find_path(front_at, outside, cave_search_most);
                        back = !on.empty() && std::hypot(on.back().x - outside.x, on.back().z - outside.z) <= 1.5 &&
                               std::abs(on.back().y - outside.y) <= 2.0;
                    }
                }
                break;
            }
            if (in) {
                inside_points.push_back(inside);
                if (back) {
                    ++out_ways;
                } else {
                    no_way_out.push_back(std::format("its way into {} at {:.0f} {:.0f} (sill {:.1f} m, the ground in front {:.1f} m)",
                                                     model.cell_names.size() > size_t(entrance.cell)
                                                         ? model.cell_names[size_t(entrance.cell)]
                                                         : std::to_string(entrance.cell),
                                                     -middle.x, middle.z, bottom,
                                                     world.ground_at(middle.x + normal.x * 3, middle.z + normal.z * 3,
                                                                     std::max(world.terrain().height_at(middle.x + normal.x * 3,
                                                                                                        middle.z + normal.z * 3),
                                                                              bottom) + 1.8,
                                                                     0.5).height));
                }
                continue;
            }
            const double over = world.terrain().height_at(middle.x, middle.z) - bottom;
            const bool buried = over > 1.8 && !world.terrain().cut_at(middle.x, middle.z);
            fault(blocked, std::format("ENTRANCE BLOCKED: its way into {} at {:.0f} {:.0f} (sill {:.1f} m){}",
                                       model.cell_names.size() > size_t(entrance.cell) ? model.cell_names[size_t(entrance.cell)]
                                                                                       : std::to_string(entrance.cell),
                                       -middle.x, middle.z, bottom,
                                       buried ? std::format(": the terrain stands {:.1f} m over its sill", over) : ""));
            inside_points.push_back(inside);  // (its rooms still checked from it)
        }
        // Dropped into, a building with another way out is left by it.
        if (out_ways == 0) {
            for (const std::string& way : no_way_out) fault(trapped, "NO WAY OUT: " + way);
        }
        // 2. Its rooms, from its ways in and from each other.
        std::vector<core::Vec3> reached = inside_points;
        if (arrivals) {  // (an instance's players arrive inside)
            for (const core::Vec3& a : *arrivals) {
                if (a.x < lo_x - 3 || a.x > hi_x + 3 || a.z < lo_z - 3 || a.z > hi_z + 3) continue;
                const core::World::Ground g = world.ground_at(a.x, a.z, a.y + 0.5, 0.5);
                reached.push_back({a.x, g.height, a.z});
            }
        }
        int room_count = 0;
        for (size_t c = 1; c < rooms.size(); ++c) {
            Room& r = rooms[c];
            if (r.area <= 0) continue;
            ++room_count;
            const core::World::Ground g = world.ground_at(r.at.x, r.at.z, r.at.y + 0.5, 0.5);
            r.at.y = g.on_floor ? g.height : r.at.y;
            for (auto& [area, spot] : r.spots) {
                const core::World::Ground sg = world.ground_at(spot.x, spot.z, spot.y + 0.5, 0.5);
                spot.y = sg.on_floor ? sg.height : spot.y;
            }
            for (core::Vec3& level : r.levels) {
                const core::World::Ground lg = world.ground_at(level.x, level.z, level.y + 0.5, 0.5);
                level.y = lg.on_floor ? lg.height : level.y;
            }
        }
        rooms_checked += room_count;
        for (bool more = true; more;) {
            more = false;
            for (size_t c = 1; c < rooms.size(); ++c) {
                Room& r = rooms[c];
                if (r.area <= 0 || r.reached) continue;
                if (c < model.cell_names.size() && locked_room(name, model.cell_names[c])) continue;
                std::vector<core::Vec3> targets = r.levels;
                if (targets.empty()) {
                    for (const auto& [area, spot] : r.spots) targets.push_back(spot);
                }
                for (const core::Vec3& target : targets) {
                    std::vector<std::pair<double, core::Vec3>> near;
                    for (const core::Vec3& w : reached) {
                        near.push_back({std::hypot(w.x - target.x, w.z - target.z) + 2 * std::abs(w.y - target.y), w});
                    }
                    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                    // (The nearest few: the nearest may be a lift's level, which no way
                    // leaves on foot: the association halls' dining rooms.)
                    for (size_t k = 0; k < near.size() && k < 12 && !r.reached; ++k) r.reached = walks(near[k].second, target);
                    if (r.reached) {
                        // (A lift's every floor; else the spot walked to.)
                        if (r.levels.empty()) {
                            reached.push_back(target);
                        } else {
                            reached.insert(reached.end(), targets.begin(), targets.end());
                        }
                        more = true;
                        break;
                    }
                }
            }
        }
        for (size_t c = 1; c < rooms.size(); ++c) {
            const Room& r = rooms[c];
            if (r.area <= 0 || r.reached || model.entrances.empty()) continue;
            if (c < model.cell_names.size() && locked_room(name, model.cell_names[c])) continue;
            fault(unwalked, std::format("ROOM NOT WALKED TO: {} ({:.0f} m2) at {:.0f} {:.0f} (floor {:.1f})",
                                        c < model.cell_names.size() ? model.cell_names[c] : std::to_string(c), r.area,
                                        -r.at.x, r.at.z, r.at.y));
        }
        // 3. The terrain standing in its rooms (not taken away).
        double terrain_area = 0;
        core::Vec3 terrain_at{};
        for (const Tri& t : tris) {
            if (t.cell <= 0) continue;
            const core::Vec3 m = (t.a + t.b + t.c) * (1.0 / 3);
            const double over = world.terrain().height_at(m.x, m.z) - m.y;
            // (A lid isn't there from under it: TerrainHoles::lid_cell.)
            if (over < 0.3 || over > 2.2 || world.terrain().cut_at(m.x, m.z) || world.terrain().lid_at(m.x, m.z)) {
                continue;
            }
            // (Another floor of it over this one, under the terrain: an upper storey's.)
            bool covered = false;
            for (const double h : floors_at(m.x, m.z, false)) covered = covered || (h > m.y + 0.3 && h < m.y + over);
            if (covered) continue;
            if (terrain_area == 0) terrain_at = m;
            terrain_area += triangle_area(t.a, t.b, t.c);
        }
        if (terrain_area >= 1.0) {
            fault(terrain_in, std::format("TERRAIN IN ROOM: {:.0f} m2 of its rooms' floors have the terrain 0.3 to 2.2 m over "
                                          "them, e.g. at {:.1f} {:.1f} (floor {:.1f}, terrain {:.1f})",
                                          terrain_area, -terrain_at.x, terrain_at.z, terrain_at.y,
                                          world.terrain().height_at(terrain_at.x, terrain_at.z)));
        }
        // 3b. Its rooms' roofs under the ground (or under its outside), and
        // no water standing in them. Over each room's spots on its floor:
        // its ceiling, the lowest of its own drawn mesh over a body's feet;
        // over that, the terrain (not taken away) or another cell's mesh
        // (its outside: a bunker's hut, a cave's rock; a room over it). Its
        // own mesh over its ceiling doesn't count: a dome's outside is its
        // own (the hideout's domes, drawn on the beach).
        if (!model.drawn.empty()) {
            struct Drawn {
                core::Vec3 a, b, c;
                double lo_x, hi_x, lo_z, hi_z;
                size_t cell;
            };
            std::vector<Drawn> drawn;
            double min_x = 1e18, min_z = 1e18, max_x = -1e18, max_z = -1e18;
            for (size_t c = 0; c < model.drawn.size(); ++c) {
                for (const auto& t : model.drawn[c]) {
                    Drawn d{place(t[0]), place(t[1]), place(t[2]), 0, 0, 0, 0, c};
                    d.lo_x = std::min({d.a.x, d.b.x, d.c.x}), d.hi_x = std::max({d.a.x, d.b.x, d.c.x});
                    d.lo_z = std::min({d.a.z, d.b.z, d.c.z}), d.hi_z = std::max({d.a.z, d.b.z, d.c.z});
                    min_x = std::min(min_x, d.lo_x), max_x = std::max(max_x, d.hi_x);
                    min_z = std::min(min_z, d.lo_z), max_z = std::max(max_z, d.hi_z);
                    drawn.push_back(d);
                }
            }
            // Bucketed on a 4 m grid (a big cave is a million triangles).
            constexpr double bucket = 4.0;
            const int columns = drawn.empty() ? 0 : int((max_x - min_x) / bucket) + 1;
            const int rows = drawn.empty() ? 0 : int((max_z - min_z) / bucket) + 1;
            std::vector<std::vector<uint32_t>> buckets(size_t(columns) * size_t(rows));
            for (size_t i = 0; i < drawn.size(); ++i) {
                const Drawn& d = drawn[i];
                for (int z = int((d.lo_z - min_z) / bucket); z <= int((d.hi_z - min_z) / bucket); ++z) {
                    for (int x = int((d.lo_x - min_x) / bucket); x <= int((d.hi_x - min_x) / bucket); ++x) {
                        buckets[size_t(z) * size_t(columns) + size_t(x)].push_back(uint32_t(i));
                    }
                }
            }
            static const std::vector<uint32_t> none;
            const auto near = [&](double x, double z) -> const std::vector<uint32_t>& {
                if (x < min_x || z < min_z || x > max_x || z > max_z) return none;
                return buckets[size_t((z - min_z) / bucket) * size_t(columns) + size_t((x - min_x) / bucket)];
            };
            int wet_spots = 0, spots_seen = 0;
            std::set<size_t> wet_rooms;
            std::string wet_example;
            // By room: its spots out, the most and where (a room counts with
            // two or more spots 0.5 m or more out: one alone is a wall's edge
            // on a slope, or a house's sunken room under its own floor's lip,
            // and less is within the ground's samples).
            struct Out {
                int spots = 0;
                double most = -1e9;
                std::string example;
            };
            std::map<size_t, Out> outs;
            for (size_t c = 1; c < rooms.size(); ++c) {
                const Room& r = rooms[c];
                if (r.area <= 0) continue;
                const std::string room_name = c < model.cell_names.size() ? model.cell_names[c] : std::to_string(c);
                for (const auto& [area, spot] : r.spots) {
                    ++spots_seen;
                    // Its ceiling: its own mesh's lowest over head-free feet.
                    std::optional<double> ceiling;
                    const std::vector<uint32_t>& here = near(spot.x, spot.z);
                    for (const uint32_t i : here) {
                        const Drawn& d = drawn[i];
                        if (d.cell != c || spot.x < d.lo_x || spot.x > d.hi_x || spot.z < d.lo_z || spot.z > d.hi_z) continue;
                        if (const auto h = height_in(d.a, d.b, d.c, spot.x, spot.z); h && *h > spot.y + 1.0) {
                            ceiling = ceiling ? std::min(*ceiling, *h) : *h;
                        }
                    }
                    const double top = ceiling.value_or(spot.y + 3.0);
                    const double terrain = world.terrain().height_at(spot.x, spot.z);
                    const bool cut = world.terrain().cut_at(spot.x, spot.z);
                    // (Ground over it, though taken away, is a way in from
                    // outside over a ramp or a stair, not the room out of it.)
                    bool covered = terrain >= top - 0.05;
                    for (const uint32_t i : here) {
                        const Drawn& d = drawn[i];
                        if (covered) break;
                        if (d.cell == c || spot.x < d.lo_x || spot.x > d.hi_x || spot.z < d.lo_z || spot.z > d.hi_z) continue;
                        if (const auto h = height_in(d.a, d.b, d.c, spot.x, spot.z); h && *h > top - 0.05) covered = true;
                    }
                    if (const double by = top - terrain; !covered && by >= 0.5) {
                        Out& out = outs[c];
                        ++out.spots;
                        if (by > out.most) {
                            out.most = by;
                            out.example = std::format("{} at {:.0f} {:.0f}: its {} at {:.1f}, the ground at {:.1f}{}", room_name,
                                                      -spot.x, spot.z, ceiling ? "roof" : "head room (no roof)", top, terrain,
                                                      cut ? " (taken away)" : "");
                        }
                    }
                    const std::optional<double> surface = world.terrain().water_at(spot.x, spot.z);
                    // (Over a lid, hidden from a room, so is its water.)
                    if (surface && !cut && !world.terrain().lid_at(spot.x, spot.z) && *surface > spot.y + 0.1 &&
                        *surface < top) {
                        ++wet_spots;
                        wet_rooms.insert(c);
                        if (wet_example.empty()) {
                            wet_example = std::format("{} at {:.0f} {:.0f}: floor {:.1f}, water at {:.1f}", room_name, -spot.x,
                                                      spot.z, spot.y, *surface);
                        }
                    }
                }
            }
            int out_spots = 0;
            size_t out_rooms = 0;
            double out_most = -1e9;
            std::string out_example;
            for (const auto& [room, out] : outs) {
                if (out.spots < 2) continue;
                out_spots += out.spots;
                ++out_rooms;
                if (out.most > out_most) out_most = out.most, out_example = out.example;
            }
            if (out_rooms > 0) {
                fault(roofs_out, std::format("ROOF OUT OF THE GROUND: {} of {} spots in {} rooms, up to {:.1f} m over it, e.g. {}",
                                             out_spots, spots_seen, out_rooms, out_most, out_example));
            }
            if (wet_spots > 0) {
                fault(wet, std::format("WATER IN ROOM: {} of {} spots in {} rooms, e.g. {}", wet_spots, spots_seen,
                                       wet_rooms.size(), wet_example));
            }
        }
        // 4. Shots between its deep rooms and the ground round them.
        int leak_count = 0;
        std::string leak_example;
        for (size_t c = 1; c < rooms.size(); ++c) {
            const Room& r = rooms[c];
            if (r.area <= 0) continue;
            const core::Vec3 eye = r.at + core::Vec3{0, 1.5, 0};
            if (world.terrain().height_at(eye.x, eye.z) - eye.y < 1.0 || world.terrain().cut_at(eye.x, eye.z)) continue;
            for (int k = 0; k < 8; ++k) {
                const double a = k * std::numbers::pi / 4;
                const double x = eye.x + std::cos(a) * 30, z = eye.z + std::sin(a) * 30;
                const double terrain = world.terrain().height_at(x, z);
                if (world.swim_floor_at(x, z)) continue;
                const core::Vec3 other{x, world.ground_at(x, z, terrain + 40, 0.5).height + 1.5, z};
                if (world.raycast(eye, other) && world.raycast(other, eye)) continue;
                bool by_a_way_in = false;
                for (const CaveModel::Entrance& entrance : model.entrances) {
                    std::vector<core::Vec3> polygon;
                    for (const core::Vec3& v : entrance.polygon) polygon.push_back(place(v));
                    by_a_way_in = by_a_way_in || segment_through(eye, other, polygon);
                }
                if (by_a_way_in) continue;
                if (leak_count++ == 0) {
                    // Where it comes up out of the ground (through a cut in
                    // the terrain, or not: a hole in the rock's collision).
                    std::string out = "";
                    for (int i = 1; i <= 240; ++i) {
                        const core::Vec3 p = eye + (other - eye) * (i / 240.0);
                        if (p.y < world.terrain().height_at(p.x, p.z)) continue;
                        out = std::format(", out of the ground at {:.1f} {:.1f} {:.1f}{}", -p.x, p.z, p.y,
                                          world.terrain().cut_at(p.x, p.z) ? " through a cut" : "");
                        break;
                    }
                    leak_example = std::format("{} at {:.0f} {:.0f} (eye {:.1f}) and {:.0f} {:.0f} (eye {:.1f}){}",
                                               c < model.cell_names.size() ? model.cell_names[c] : std::to_string(c),
                                               -eye.x, eye.z, eye.y, -other.x, other.z, other.y, out);
                }
            }
        }
        if (leak_count > 0) {
            fault(leaks, std::format("SHOT THROUGH ROCK: {} of its rooms' shots to the ground round them go through, "
                                     "by none of its ways in, e.g. {}",
                                     leak_count, leak_example));
        }
        // 5. What the hub places within it.
        for (const CaveSpot& spot : spots) {
            if (spot.at.x < lo_x - 3 || spot.at.x > hi_x + 3 || spot.at.z < lo_z - 3 || spot.at.z > hi_z + 3) continue;
            ++spots_checked;
            const auto stood = [&](core::Vec3 p) {
                return on_ground(world, spot.has_height ? p : core::Vec3{p.x, 0, p.z});
            };
            const auto rock = [&](core::Vec3 p) {
                // On one of its rooms' floors (within half a meter): in it.
                for (const double h : floors_at(p.x, p.z, true)) {
                    if (std::abs(h - p.y) <= 0.6) return false;
                }
                for (const double h : floors_at(p.x, p.z, false)) {
                    if (h > p.y + 2.0 && h < p.y + 60) return true;
                }
                return false;
            };
            const core::Vec3 at = stood(spot.at);
            int rock_spots = rock(at) ? 1 : 0;
            int round = 0;
            const double ring = spot.spread > 0 ? spot.spread * 0.6 : spot.reach * 0.5;
            if (ring > 0) {
                for (int k = 0; k < 8; ++k) {
                    const double a = k * std::numbers::pi / 4;
                    const core::Vec3 p = stood({spot.at.x + std::cos(a) * ring, spot.at.y, spot.at.z + std::sin(a) * ring});
                    round += rock(p);
                }
            }
            // A camp's members stand where they're walked to from its middle
            // (WorldPopulation::random_point_around), so a few spots round it
            // in the rock are passed over; a place to go to, anywhere in it.
            if (spot.reach > 0 ? rock_spots + round == 9 : rock_spots > 0 || round >= 4) {
                fault(in_rock, std::format("IN ITS ROCK: {} at {:.0f} {:.0f} stands at {:.1f}{}{}", spot.what, -spot.at.x,
                                           spot.at.z, at.y, rock_spots > 0 ? ", under its outside, on none of its rooms' floors" : "",
                                           round > 0 ? std::format(" ({} of 8 spots round it in its rock)", round) : ""),
                      true);
                continue;
            }
            // In one of its rooms: walked to from its ways in or rooms.
            bool in_room = false;
            for (const double h : floors_at(at.x, at.z, true)) in_room = in_room || std::abs(h - at.y) <= 0.6;
            if (!in_room || reached.empty()) continue;
            std::vector<std::pair<double, core::Vec3>> near;
            for (const core::Vec3& w : reached) near.push_back({std::hypot(w.x - at.x, w.z - at.z) + 2 * std::abs(w.y - at.y), w});
            std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            bool walked = false;
            for (size_t k = 0; k < near.size() && k < 6 && !walked; ++k) walked = walks(near[k].second, at);
            if (!walked) {
                fault(spots_unwalked,
                      std::format("SPOT NOT WALKED TO: {} at {:.0f} {:.0f} (floor {:.1f})", spot.what, -spot.at.x, spot.at.z, at.y),
                      true);
            }
        }
        if (!faults.empty()) {
            std::cout << std::format("  {} at {:.0f} {:.0f} ({} rooms, {:.0f} m deep):\n", name, -origin.x, origin.z,
                                     room_count, deepest);
            for (const std::string& f : faults) std::cout << "    " << f << "\n";
        }
    }
    std::cout << std::format("  {} buildings with rooms under the terrain, {} rooms, {} spots in them checked: "
                             "{} entrances blocked, {} with no way out, {} rooms and {} spots not walked to, {} with terrain in their rooms, "
                             "{} with roofs out of the ground, {} with water in their rooms, {} with shots through rock, {} spots in rock\n",
                             buildings, rooms_checked, spots_checked, blocked, trapped, unwalked, spots_unwalked, terrain_in, roofs_out,
                             wet, leaks, in_rock);
    return problems;
}

// WorldPopulation::random_point_around's (core/src/wildlife.cpp:
// wander_clearance, wander_clearance_height, wander_sight_height,
// indoor_floor_slack and its 8 tries; keep these in step with it).
constexpr double indoor_clearance = 1.0, indoor_clearance_height = 1.5, indoor_sight = 1.0, indoor_slack = 1.5;
constexpr int indoor_tries = 8;
// Noted (not counted): a camp whose members stand at its very middle this
// often or more (no spot round it on its floor seen from there).
constexpr double indoor_crowd_note = 0.5;
// Counted: a camp whose middle is off its floor, its members put there this
// often or more.
constexpr double indoor_off_most = 0.1;

// --indoor-camps: each camp and lair with a Height (on a building's or a
// cave's floor, not the terrain): its middle on that floor, and where round
// it its members are put and walk to (see the comment at the top). Returns
// how many stand off their floor.
int audit_indoor_camps(const core::World& world, const core::HubConfig& hub) {
    if (!hub.spawns) return 0;
    struct Spot {
        std::string what;
        core::Vec3 center;  // game x z
        double floor = 0, radius = 0;
        double put = 0, walk = 0;  // how far out its members are put, and walk to
    };
    std::vector<Spot> spots;
    for (const core::CampSpawn& camp : hub.spawns->camps) {
        if (camp.height) spots.push_back({"camp " + camp.name, camp.position, *camp.height, camp.radius, 0.65, 0.7});
    }
    for (const core::LairSpawn& lair : hub.spawns->lairs) {
        if (lair.height) spots.push_back({"lair of " + lair.type_id, lair.position, *lair.height, lair.radius, 0.7, 0.6});
    }
    // As random_point_around stands a try: on the highest floor under 1 m
    // over its Height, else at its Height.
    const auto feet_at = [&](double x, double z, double floor) {
        const core::Vec3 c = world.clamp({x, 0, z});
        double y = world.ground_at(c.x, c.z, floor + 1.0, 0.5).height;
        if (y < -1e8) y = floor;
        return core::Vec3{c.x, y, c.z};
    };
    // Spots spread evenly over the disc random_point_around draws from
    // (127: its middle and 6 rings), sorted as it sorts its tries: open (1 m
    // clear of the walls, seen straight from the middle), seen (from the
    // middle, by a wall), behind a wall (seen only through one: never used),
    // and the rest (off its floor, in water: never used indoors).
    struct Tries {
        int spots = 0, open = 0, seen = 0, behind = 0;
        double at_middle = 1;  // the chance a member's put at its very middle
        double by_wall = 0;    // ... at a spot by a wall
    };
    const auto tries = [&](const Spot& s, double r) {
        Tries t;
        const core::Vec3 middle = feet_at(s.center.x, s.center.z, s.floor) + core::Vec3{0, indoor_sight, 0};
        constexpr int rings = 6;
        for (int k = 0; k <= rings; ++k) {
            const int n = k == 0 ? 1 : 6 * k;
            for (int i = 0; i < n; ++i) {
                ++t.spots;
                const double a = 2 * std::numbers::pi * i / n, d = r * k / rings;
                const core::Vec3 p = feet_at(s.center.x + std::cos(a) * d, s.center.z + std::sin(a) * d, s.floor);
                if (std::abs(p.y - s.floor) > indoor_slack) continue;  // (another storey, or outside)
                if (world.swim_floor_at(p.x, p.z, p.y)) continue;
                if (world.walk_blocked(middle, p + core::Vec3{0, indoor_sight, 0})) {
                    ++t.behind;
                } else if (world.overlaps_walls(p, indoor_clearance, indoor_clearance_height, 0.4)) {
                    ++t.seen;
                } else {
                    ++t.open;
                }
            }
        }
        const double open = double(t.open) / t.spots, seen = double(t.seen) / t.spots;
        t.at_middle = std::pow(1.0 - open - seen, indoor_tries);
        t.by_wall = std::pow(1.0 - open, indoor_tries) - t.at_middle;
        return t;
    };
    int faults = 0, crowded = 0;
    for (const Spot& s : spots) {
        // Its middle: where none round it will do (and where it's walked
        // back to), on its floor, else its members stand on whatever's under
        // its Height there (its Height set for a floor since moved).
        const core::Vec3 middle = feet_at(s.center.x, s.center.z, s.floor);
        const Tries put = tries(s, s.radius * s.put), walk = tries(s, s.radius * s.walk);
        const bool off = std::abs(middle.y - s.floor) > indoor_slack && put.at_middle >= indoor_off_most;
        const bool crowd = put.at_middle >= indoor_crowd_note;
        if (!off && !crowd) continue;
        faults += off ? 1 : 0;
        crowded += crowd ? 1 : 0;
        std::cout << std::format("  {} {} at {:.1f} {:.1f} (Height {:.2f}, Radius {:g}){}: put at its middle {:.0f}% of the time, "
                                 "by a wall {:.0f}% ({} of {} spots open, {} by a wall, {} behind a wall); walking to its "
                                 "middle {:.0f}%\n",
                                 off ? "OFF ITS FLOOR:" : "crowded:", s.what, -s.center.x, s.center.z, s.floor, s.radius,
                                 off ? std::format(", its middle's floor at {:.2f}", middle.y) : "", 100 * put.at_middle,
                                 100 * put.by_wall, put.open, put.spots, put.seen, put.behind, 100 * walk.at_middle);
    }
    std::cout << std::format("  {} camps and lairs on floors checked: {} off their floor, {} crowded at their middle (noted)\n",
                             spots.size(), faults, crowded);
    return faults;
}


// Where a quest object on its floor `put` is drawn against a wall, and what's
// wrong there (audit_quest_floors' ON THE GROUND OVER A ROOM, IN A WALL, IN
// A DOORWAY; empty: nothing). `modelled`: drawn with a model (a marker is
// drawn through walls: only the first applies).
struct StandFault {
    std::string kind;
    core::QuestObjectStand stand;
};
StandFault stand_fault(const core::World& world, const std::vector<Doorway>& doors, const core::Vec3& put,
                       bool has_height, bool modelled) {
    StandFault out{{}, core::quest_object_against_wall(world, put)};
    const core::QuestObjectStand& stand = out.stand;
    const core::Vec3 front = stand.against_wall ? stand.toward * -1.0 : core::Vec3{0, 0, 1};
    const core::Vec3 side{-front.z, 0, front.x};
    const double terrain = world.terrain().height_at(put.x, put.z);
    if (has_height && std::abs(put.y - terrain) < 0.15 && !world.ground_at(put.x, put.z, put.y + 0.3, 0.5).on_floor) {
        const core::World::Ground below = world.ground_at(put.x, put.z, put.y - 0.5, 0.5);
        if (below.on_floor && below.height < put.y - 3.0 && below.height > put.y - 30.0) {
            out.kind = std::format("ON THE GROUND OVER A ROOM (its floor {:.1f} m under)", put.y - below.height);
            return out;
        }
    }
    if (!modelled) return out;
    // Against a wall: seen from in front of its screen. In the open: from
    // any side (a crate), its middle on its spot.
    const core::Vec3 face = stand.at + core::Vec3{0, 0.9, 0} + (stand.against_wall ? front * 0.3 : core::Vec3{});
    bool seen = false;
    if (stand.against_wall) {
        for (const double turn : {0.0, 0.61, -0.61}) {
            const core::Vec3 way = front * std::cos(turn) + side * std::sin(turn);
            if (!world.raycast(face + way * 1.2, face)) seen = true;
        }
    } else {
        for (int k = 0; k < 8 && !seen; ++k) {
            const double a = k * std::numbers::pi / 4;
            if (!world.raycast(face + core::Vec3{std::cos(a), 0, std::sin(a)} * 1.5, face)) seen = true;
        }
    }
    if (!seen) {
        out.kind = "IN A WALL (nothing in front of it reaches its screen)";
        return out;
    }
    if (world.overlaps_walls(stand.at + (stand.against_wall ? front * 0.45 : core::Vec3{}), 0.3, 1.8, 0.4)) {
        out.kind = "IN A WALL (its body in one)";
        return out;
    }
    double nearest = 1e30;
    for (const Doorway& door : doors) {
        if (std::abs(door.a.y - stand.at.y) > 1.2) continue;
        if (std::hypot(door.a.x - stand.at.x, door.a.z - stand.at.z) > 10.0) continue;
        const core::Vec3 ab = door.b - door.a;
        const double len2 = ab.x * ab.x + ab.z * ab.z;
        const core::Vec3 half = side * core::quest_wall_half_width;
        for (const core::Vec3& q : {stand.at, stand.at + half, stand.at - half, stand.at + front * 0.8}) {
            const double u = std::clamp(((q.x - door.a.x) * ab.x + (q.z - door.a.z) * ab.z) / len2, 0.0, 1.0);
            nearest = std::min(nearest, std::hypot(q.x - (door.a.x + ab.x * u), q.z - (door.a.z + ab.z * u)));
        }
    }
    if (nearest < 0.45) out.kind = std::format("IN A DOORWAY ({:.1f} m from it)", nearest);
    return out;
}

// A use step's object as the client stands it (core::quest_object_floor;
// admin report 390: the Shock Rods' Sarlacc drum stood 21 m up on the pit's
// unseen rim floor), each on the planet (see the comment at the top):
//   FLOATING: given a height with nothing under it in 30 m;
//   OFF ITS HEIGHT: drawn on a floor more than 2.8 m under its Height, so
//     whoever stands by it there can't use it (hub_ui's at_quest_object:
//     within 2.8 m of that height);
//   UNDER A FLOOR: a surface within quest_object_headroom over where it's drawn.
// (Under the terrain is no fault: a bunker's or a cave's rooms lie under it.)
// Then where the client draws it against a wall (core::quest_object_
// against_wall: its back to a wall as wide as it, facing out):
//   ON THE GROUND OVER A ROOM: given a height, but drawn on the terrain with
//     a building's floor 3 to 30 m under it, a room's height or more: on its
//     roof (player report 398: the Darkwalker cave's antenna panel stood on
//     the hillside in the cave's rock, over the room it was meant for; not
//     Corellia's comm dish, on the slope in front of a cave's mouth with its
//     first tunnel 2.1 m under);
//   IN A WALL: every way to it from 1.2 m in front (straight, and 35 degrees
//     to each side; in the open, from 1.5 m out on 8 sides) runs into
//     something before its screen, or a wall overlaps its body (0.3 m
//     round, 0.45 m out from its back, 1.8 m high: report 400, the
//     Mummers' panel stood in their bunker's wall, on the terrain under
//     it); not a marker (no Template), which is drawn through walls;
//   IN A DOORWAY: its back edge or its front within 0.45 m of a building's
//     doorway (any upright portal up to 6 m wide) at its floor (report 399:
//     the Skaak Tippers' panel stood in their bunker's inner doorway; not
//     hot_honor's Intercom, 0.5 m beside the house's door it answers).
// And noted, not counted: a floor over one without a height, more than 1 m
// up, which a cast down from a player's height (the client's before report
// 390) could have stood it on. Returns how many are off their floor.
int audit_quest_floors(const core::World& world, const core::HubConfig& hub, const std::string& slug,
                       const std::filesystem::path& bake, bool fit_objects = false) {
    int faults = 0, over_it = 0, checked = 0;
    std::optional<std::vector<Doorway>> doors;  // (read when first needed)
    for (const core::QuestDef& def : hub.quests.quests()) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const core::QuestStep& step = def.steps[s];
            if (step.kind != core::QuestStepKind::use) continue;
            if (!step.planet.empty() && step.planet != slug) continue;
            if (step.planet.empty() && !def.planet.empty() && def.planet != slug) continue;
            if (!core::QuestBook::instance_of(def, int(s)).empty()) continue;  // (aboard an instance: its own world)
            for (size_t i = 0; i < step.spots.size(); ++i) {
                ++checked;
                const std::string what =
                    std::format("{} step {} ({})", def.id, s + 1, core::QuestBook::object_name(step, int(i)));
                const bool has_height = step.spot_heights;
                const core::Vec3 at = has_height ? step.spots[i] : core::Vec3{step.spots[i].x, 0, step.spots[i].z};
                const core::Vec3 put = core::quest_object_floor(world, at, has_height);
                const int before = faults;
                const auto say = [&](const std::string& why) {
                    ++faults;
                    std::cout << std::format("  {} {} at {:.0f} {:.0f}{}: drawn at {:.1f} (terrain {:.1f})\n", why, what,
                                             -at.x, at.z, has_height ? std::format(" (height {:.1f})", at.y) : "",
                                             put.y, world.terrain().height_at(put.x, put.z));
                };
                if (has_height && !world.raycast({at.x, at.y + 1.5, at.z}, {at.x, at.y - 30.0, at.z})) {
                    say("FLOATING (nothing under it in 30 m)");
                } else if (has_height && put.y < at.y - 2.8) {
                    say(std::format("OFF ITS HEIGHT (drawn {:.1f} m under it)", at.y - put.y));
                } else if (const auto t = world.raycast({put.x, put.y + 0.2, put.z},
                                                        {put.x, put.y + core::quest_object_headroom, put.z})) {
                    say(std::format("UNDER A FLOOR ({:.1f} m over it)", 0.2 + (core::quest_object_headroom - 0.2) * *t));
                } else if (!has_height) {
                    const core::World::Ground high = world.ground_at(put.x, put.z, put.y + 40.0, 0.0);
                    if (high.on_floor && high.height > put.y + 1.0) {
                        ++over_it;
                        std::cout << std::format("  (over it) {} at {:.0f} {:.0f}: a floor {:.1f} m over it\n", what,
                                                 -at.x, at.z, high.height - put.y);
                    }
                }
                if (faults != before) continue;
                // (A marker, with no model, is drawn through walls.)
                const std::string& look = i < step.spot_looks.size() && !step.spot_looks[i].empty() ? step.spot_looks[i]
                                                                                                     : step.look;
                if (!doors) doors = building_doorways(bake);
                const StandFault fault = stand_fault(world, *doors, put, has_height, !look.empty());
                if (fault.kind.empty()) continue;
                ++faults;
                std::cout << std::format("  {} {} at {:.0f} {:.0f}{}: drawn at {:.1f} {:.1f} {:.1f} ({})\n", fault.kind, what,
                                         -at.x, at.z, has_height ? std::format(" (height {:.1f})", at.y) : "",
                                         -fault.stand.at.x, fault.stand.at.z, fault.stand.at.y,
                                         fault.stand.against_wall ? "against a wall" : "in the open");
                if (fit_objects) {
                    // The nearest spot round it, on its floor, where it's drawn right.
                    bool fitted = false;
                    for (double r = 0.5; r <= 6.0 && !fitted; r += 0.5) {
                        for (int k = 0; k < 16 && !fitted; ++k) {
                            const double a = k * std::numbers::pi / 8;
                            const core::Vec3 try_at{put.x + std::cos(a) * r, put.y + 0.5, put.z + std::sin(a) * r};
                            const core::Vec3 floor = core::quest_object_floor(world, try_at, true);
                            // (Given a height, on the floor at it, not whatever it's drawn on.)
                            if (has_height ? std::abs(floor.y - at.y) > 1.0 : std::abs(floor.y - put.y) > 0.6) continue;
                            const StandFault there = stand_fault(world, *doors, floor, true, !look.empty());
                            if (!there.kind.empty()) continue;
                            // (Half a meter clear of walls round its body, not a sliver.)
                            const core::Vec3 out =
                                there.stand.against_wall ? there.stand.toward * -0.45 : core::Vec3{};
                            if (world.overlaps_walls(there.stand.at + out, 0.5, 1.8, 0.4)) continue;
                            if (world.walk_blocked(put + core::Vec3{0, 1.0, 0}, floor + core::Vec3{0, 1.0, 0})) continue;
                            fitted = true;
                            std::cout << std::format("    fit: Position = {:.1f} {:.1f} {:.2f} ({:.1f} m off)\n", -floor.x, floor.z,
                                                     floor.y, r);
                        }
                    }
                    if (!fitted) std::cout << "    fit: none within 6 m\n";
                }
            }
        }
    }
    std::cout << std::format("  {} quest objects stood as the client does: {} off their floor, {} with a floor over "
                             "them (noted)\n",
                             checked, faults, over_it);
    return faults;
}

// --placements: what the hub places, standing where it's put, and the
// buildings players walk into (see the comment at the top). Each fault is a
// line "  <KIND>: <what> at <Galaxies x z> ...", which the release's
// placement gate (tools/test/placement_gate.py) keys by its kind and what.
//   OFF ITS HEIGHT: a person or terminal with a Height that stands (as the
//     hub stands it: the floor under its Height, else the terrain) more than
//     2.8 m off it (a quest object's slack, audit_quest_floors): its floor moved, or nothing's under it (it hangs over
//     what it was put on), or the terrain over it (a buried room's
//     height with the room gone);
//   IN WATER: a person or terminal standing under deep water's surface (a
//     swim floor there; not on a pier over it);
//   DOORS FLOATING / DOORS BURIED / DOORS SHUT: a building above the ground
//     (none of its rooms cave_depth under the terrain: --caves walks those)
//     with a way in, none of whose ways in a player walks up to: each sill
//     more than a jump (sill_jump) over what's in front of it, within 4 m
//     (the Cave-Dwellers' Cave's mouth hung 23 m over the slope, 2093e99c),
//     or the terrain standing 1.8 m over it, or a rise more than a jump
//     high in front of it;
//   LEDGE TRAP: somewhere the hub sends players (a person, a quest's object
//     or go-to spot, a camp, a lair) walked to from round it (30 m out) that
//     no way leads back out of, nor to a lift within 150 m (dropped into: a
//     pit, a ledge, a cellar with its stairs gone).
int audit_placements(const core::World& world, const core::HubConfig& hub, const std::filesystem::path& bake,
                     const core::NavGrid& grid, const std::string& slug,
                     const std::function<bool(core::Vec3)>& from_town) {
    int faults = 0;
    const auto say = [&](const std::string& kind, const std::string& text) {
        ++faults;
        std::cout << std::format("  {}: {}\n", kind, text);
    };
    // 1. People and terminals on their heights, out of the water.
    int stood = 0;
    const auto stand = [&](const std::string& what, core::Vec3 at, bool terminal, bool drawn = true) {
        ++stood;
        const bool has_height = at.y != 0.0;
        const core::Vec3 put = terminal ? on_terminal_floor(world, at) : on_ground(world, at);
        const double off = put.y - at.y;
        if (has_height && std::abs(off) > 2.8) {
            const bool floor = world.ground_at(put.x, put.z, at.y, 0.5).on_floor;
            say("OFF ITS HEIGHT", std::format("{} at {:.0f} {:.0f} (height {:.1f}): stands on {} at {:.1f}, {:.1f} m {} it",
                                              what, -at.x, at.z, at.y, floor ? "a floor" : "the terrain", put.y,
                                              std::abs(off), off < 0 ? "under" : "over"));
            return;
        }
        // With no height, on the terrain under a floor players walk on (a
        // raised plaza: Pooja Naberrie and the RSF Quartermaster stood 8 m
        // under Theed palace's, report 396): the first walkable floor over
        // them, 2.5 to 15 m up, with that floor round them too (a plaza, not
        // a beam or an awning), walked to from their town (not a roof over
        // the room they stand in, on its ground).
        if (drawn && !has_height && !world.ground_at(put.x, put.z, put.y + 0.5, 0.5).on_floor) {
            double probe = put.y + 15.0;
            std::optional<double> over;
            for (int k = 0; k < 12 && probe > put.y + 2.5; ++k) {
                const core::World::Ground g = world.ground_at(put.x, put.z, probe, 0.5);
                if (!g.on_floor || g.height <= put.y + 2.5 || g.height > probe + 0.5) break;
                if (grid.walkable({put.x, g.height, put.z})) over = g.height;
                probe = g.height - 1.0;
            }
            if (over) {
                int round = 0;
                for (int k = 0; k < 8; ++k) {
                    const double a = k * std::numbers::pi / 4;
                    const double x = put.x + std::cos(a) * 3.0, z = put.z + std::sin(a) * 3.0;
                    const core::World::Ground g = world.ground_at(x, z, *over + 0.5, 0.5);
                    if (g.on_floor && std::abs(g.height - *over) <= 0.6 && grid.walkable({x, g.height, z})) ++round;
                }
                // (Walked onto from the town's arrival, else from the open
                // ground 40 or 70 m round: a town's way can run out of
                // search first.)
                const core::Vec3 up{put.x, *over, put.z};
                const auto from_round = [&] {
                    int tried = 0;
                    for (const double ring : {40.0, 70.0}) {
                        for (int k = 0; k < 12 && tried < 6; ++k) {
                            const double a = k * std::numbers::pi / 6;
                            const double x = put.x + std::cos(a) * ring, z = put.z + std::sin(a) * ring;
                            const double terrain = world.terrain().height_at(x, z);
                            if (world.ground_at(x, z, terrain + 60, 0.5).on_floor) continue;  // (under a roof, on a floor)
                            const core::Vec3 p{x, terrain, z};
                            if (!grid.walkable(p) || world.swim_floor_at(x, z)) continue;
                            ++tried;
                            const std::vector<core::Vec3> path = grid.find_path(p, up, 200'000);
                            if (!path.empty() && std::hypot(path.back().x - up.x, path.back().z - up.z) <= 1.5 &&
                                std::abs(path.back().y - up.y) <= 1.0)
                                return true;
                        }
                    }
                    return false;
                };
                if (round >= 6 && (from_town(up) || from_round())) {
                    say("UNDER A FLOOR", std::format("{} at {:.0f} {:.0f} (no height): stands on the terrain at {:.1f}, "
                                                     "{:.1f} m under a floor walked on at {:.1f}",
                                                     what, -at.x, at.z, put.y, *over - put.y, *over));
                    return;
                }
            }
        }
        const std::optional<double> surface = world.terrain().water_at(put.x, put.z);
        if (surface && put.y < *surface - 0.3 && world.swim_floor_at(put.x, put.z, put.y + 0.5)) {
            say("IN WATER", std::format("{} at {:.0f} {:.0f}: stands at {:.1f}, the water's surface at {:.1f}", what, -at.x,
                                        at.z, put.y, *surface));
        }
    };
    for (const core::HubPerson& p : hub.people) stand("person " + p.name, p.position, false);
    for (const core::net::MissionTerminal& t : hub.mission_terminals) {
        stand(std::format("terminal {} ({})", t.name, t.kind), t.position, true);
    }
    // (A vendor is a point used from within its radius, flat: the one who
    // stands at it is one of the people, its look export-city's.)
    for (const core::net::Vendor& v : hub.vendors) {
        stand(std::format("vendor {} ({})", v.name, v.kind), v.position, true, false);
    }

    // 2. Buildings above the ground: a way in a player walks up to.
    int buildings = 0, doors = 0;
    {
        std::ifstream listed(bake.string() + ".objects.json");
        std::map<std::string, CaveModel> models;
        const double step_up = core::MoveParams{}.step_up;
        for (std::string line; std::getline(listed, line);) {
            if (line.find("\"building\": true") == std::string::npos) continue;
            const auto text_of = [&](const char* key) {
                const std::string tag = std::format("\"{}\": \"", key);
                const size_t at = line.find(tag);
                if (at == std::string::npos) return std::string();
                const size_t from = at + tag.size();
                return line.substr(from, line.find('"', from) - from);
            };
            const auto numbers_of = [&](const char* key, size_t n) {
                std::vector<double> out;
                const std::string tag = std::format("\"{}\": [", key);
                const size_t at = line.find(tag);
                if (at == std::string::npos) return out;
                const char* p = line.c_str() + at + tag.size();
                for (size_t i = 0; i < n; ++i) {
                    while (*p == ' ' || *p == ',') ++p;
                    char* end = nullptr;
                    const double v = std::strtod(p, &end);
                    if (end == p) return std::vector<double>{};
                    out.push_back(v);
                    p = end;
                }
                return out;
            };
            const std::string model_path = text_of("model"), template_name = text_of("template");
            const std::vector<double> position = numbers_of("position", 3);
            std::vector<double> basis = numbers_of("basis", 9);
            if (model_path.empty() || position.size() != 3) continue;
            if (basis.size() != 9) basis = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            auto found = models.find(model_path);
            if (found == models.end()) {
                found = models.emplace(model_path, read_cave_model(bake.parent_path() / model_path)).first;
            }
            const CaveModel& model = found->second;
            if (!model.read || model.entrances.empty()) continue;
            const core::Vec3 origin{position[0], position[1], position[2]};
            const auto place = [&](const core::Vec3& v) {
                return origin + core::Vec3{basis[0] * v.x + basis[1] * v.y + basis[2] * v.z,
                                           basis[3] * v.x + basis[4] * v.y + basis[5] * v.z,
                                           basis[6] * v.x + basis[7] * v.y + basis[8] * v.z};
            };
            // Each room's biggest floor triangle's middle; a room deep under
            // the terrain makes it --caves' (a cave, a bunker, a cellar).
            std::map<int, std::pair<double, core::Vec3>> rooms;
            for (const core::BuildingCollision::Floor& f : model.floors) {
                if (f.cell <= 0) continue;
                const double area = triangle_area(f.a, f.b, f.c);
                auto& r = rooms[f.cell];
                if (area > r.first) r = {area, place((f.a + f.b + f.c) * (1.0 / 3))};
            }
            double deepest = 0;
            for (const auto& [cell, r] : rooms) {
                deepest = std::max(deepest, world.terrain().height_at(r.second.x, r.second.z) - r.second.y);
            }
            if (deepest >= cave_depth) continue;
            int ok = 0, floating = 0, buried = 0, shut = 0;
            double most_up = 0, most_buried = 0;
            core::Vec3 example{};
            for (const CaveModel::Entrance& entrance : model.entrances) {
                if (entrance.cell <= 0 || !rooms.contains(entrance.cell)) continue;
                core::Vec3 middle{}, normal{};
                double bottom = 1e30;
                for (size_t i = 0; i < entrance.polygon.size(); ++i) {
                    const core::Vec3 p = place(entrance.polygon[i]);
                    const core::Vec3 q = place(entrance.polygon[(i + 1) % entrance.polygon.size()]);
                    middle = middle + p * (1.0 / double(entrance.polygon.size()));
                    normal = normal + core::Vec3{(p.y - q.y) * (p.z + q.z), (p.z - q.z) * (p.x + q.x), (p.x - q.x) * (p.y + q.y)};
                    bottom = std::min(bottom, p.y);
                }
                normal.y = 0;
                if (normal.length() < 1e-9) continue;  // (a hatch in a floor)
                normal = normal * (1.0 / normal.length());
                const core::Vec3 room = rooms[entrance.cell].second;
                if (std::hypot(middle.x + normal.x - room.x, middle.z + normal.z - room.z) <
                    std::hypot(middle.x - normal.x - room.x, middle.z - normal.z - room.z)) {
                    normal = normal * -1.0;  // (outward: away from its room)
                }
                const double in_x = middle.x - normal.x * 1.5, in_z = middle.z - normal.z * 1.5;
                const core::World::Ground in = world.ground_at(in_x, in_z, bottom + 1.0, 0.5);
                if (!in.on_floor || std::abs(in.height - bottom) > 2.5) continue;  // (no floor at its sill)
                ++doors;
                // The terrain over its sill just outside, not taken away.
                const double ox = middle.x + normal.x * 0.6, oz = middle.z + normal.z * 0.6;
                const double over = world.terrain().height_at(ox, oz) - bottom;
                if (over > 1.8 && !world.terrain().cut_at(ox, oz)) {
                    ++buried;
                    if (over > most_buried) most_buried = over, example = middle;
                    continue;
                }
                // Out from its sill over what's in front, half a meter at a
                // time, as players walk: a drop of more than a jump, or a
                // rise of more than one, stops them coming in.
                double last = bottom;
                bool fine = true, up_high = false;
                double up = 0;
                for (double d = 0.5; d <= 4.0; d += 0.5) {
                    const double x = middle.x + normal.x * d, z = middle.z + normal.z * d;
                    const core::World::Ground g = world.ground_at(x, z, last + step_up + 0.1, 0.5);
                    if (g.height < -1e8) {  // (deep under the terrain: shut)
                        fine = false;
                        break;
                    }
                    if (g.height - last > step_up) {
                        fine = g.height - last <= sill_jump;
                        break;
                    }
                    if (last - g.height > step_up) {
                        // (The ground there, not a floor's edge under it.)
                        const double drop = bottom - g.height;
                        fine = drop <= sill_jump;
                        if (!fine) up_high = true, up = drop;
                        break;
                    }
                    last = g.height;
                }
                if (fine) {
                    ++ok;
                } else if (up_high) {
                    ++floating;
                    if (up > most_up) most_up = up, example = middle;
                } else {
                    ++shut;
                    if (most_up == 0 && most_buried == 0) example = middle;
                }
            }
            if (ok + floating + buried + shut == 0) continue;
            ++buildings;
            if (ok > 0) continue;
            const std::string name = std::filesystem::path(template_name).stem().string();
            const int bad = floating + buried + shut;
            const std::string kind = floating == bad ? "DOORS FLOATING" : buried == bad ? "DOORS BURIED" : "DOORS SHUT";
            say(kind, std::format("{} at {:.0f} {:.0f}: none of its {} ways in walked up to ({} floating{}, {} buried{}, "
                                  "{} with a rise in front), e.g. at {:.0f} {:.0f}",
                                  name, -origin.x, origin.z, bad, floating,
                                  floating > 0 ? std::format(" up to {:.1f} m", most_up) : "", buried,
                                  buried > 0 ? std::format(" up to {:.1f} m", most_buried) : "", shut, -example.x,
                                  example.z));
        }
    }

    // 3. Ledge traps: walked to from round it, and back out.
    int spots = 0;
    constexpr size_t local_most = 60'000;
    const auto feet_near = [&](core::Vec3 at, bool has_height, double reach) -> std::optional<core::Vec3> {
        core::Vec3 feet = on_ground(world, has_height ? at : core::Vec3{at.x, 0, at.z});
        if (has_height && std::abs(feet.y - at.y) > 2.5) return std::nullopt;  // (OFF ITS HEIGHT's, or the others')
        if (grid.walkable(feet)) return feet;
        for (double r = 1; r <= reach; r += 1) {
            for (int k = 0; k < 16; ++k) {
                const double a = k * std::numbers::pi / 8;
                const core::Vec3 p =
                    on_ground(world, {feet.x + std::cos(a) * r, has_height ? at.y : 0.0, feet.z + std::sin(a) * r});
                if (has_height && std::abs(p.y - at.y) > 2.5) continue;
                if (grid.walkable(p)) return p;
            }
        }
        return std::nullopt;
    };
    const auto arrives = [](const std::vector<core::Vec3>& path, core::Vec3 to) {
        return !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) <= 1.5 &&
               std::abs(path.back().y - to.y) <= 2.0;
    };
    const auto trap = [&](const std::string& what, core::Vec3 at, bool has_height, double reach) {
        const std::optional<core::Vec3> feet = feet_near(at, has_height, std::min(reach, 4.0));
        if (!feet || world.swim_floor_at(feet->x, feet->z, feet->y + 0.5)) return;
        ++spots;
        std::vector<core::Vec3> starts;
        for (int k = 0; k < 12; ++k) {
            const double a = k * std::numbers::pi / 6;
            const core::Vec3 p = on_ground(world, {feet->x + std::cos(a) * 30.0, 0.0, feet->z + std::sin(a) * 30.0});
            if (grid.walkable(p) && !world.swim_floor_at(p.x, p.z, p.y + 0.5)) starts.push_back(p);
        }
        // (From the first 6 that walk; then back to where it came from, or
        // to 2 others, and last farther round.)
        std::optional<core::Vec3> came;
        for (size_t i = 0; i < starts.size() && i < 6 && !came; ++i) {
            if (arrives(grid.find_path(starts[i], *feet, local_most), *feet)) came = starts[i];
        }
        if (!came) return;  // (not walked to from round it: --quests' SHUT IN, or a building's room)
        // Out: there, or 15 m or more off on the open ground (not under the
        // terrain): out of any pocket (a way's end can stop short of a start
        // on a ledge it was dropped from).
        const auto out = [&](const std::vector<core::Vec3>& path, core::Vec3 to) {
            if (arrives(path, to)) return true;
            if (path.empty()) return false;
            const core::Vec3 end = path.back();
            return std::hypot(end.x - feet->x, end.z - feet->z) >= 15.0 &&
                   end.y >= world.terrain().height_at(end.x, end.z) - 1.0;
        };
        if (out(grid.find_path(*feet, *came, local_most), *came)) return;
        int others = 0;
        for (const core::Vec3& s : starts) {
            if (s.x == came->x && s.z == came->z) continue;
            if (others++ == 2) break;
            if (out(grid.find_path(*feet, s, local_most), s)) return;
        }
        if (out(grid.find_path(*feet, *came, 600'000), *came)) return;
        // Or to a building's lift within 150 m (an elevator cell: the
        // warren's, a bunker's), which players ride up (the grid doesn't).
        for (const core::Lift& lift : world.lifts()) {
            const core::Vec3 middle{(lift.min_x + lift.max_x) / 2, 0, (lift.min_z + lift.max_z) / 2};
            if (std::hypot(middle.x - feet->x, middle.z - feet->z) > 150.0) continue;
            for (const double level : lift.levels) {
                const core::Vec3 stop{middle.x, level, middle.z};
                const std::vector<core::Vec3> way = grid.find_path(*feet, stop, local_most);
                if (!way.empty() && way.back().x >= lift.min_x - 0.5 && way.back().x <= lift.max_x + 0.5 &&
                    way.back().z >= lift.min_z - 0.5 && way.back().z <= lift.max_z + 0.5 &&
                    std::abs(way.back().y - level) <= 1.5) {
                    return;
                }
            }
        }
        say("LEDGE TRAP", std::format("{} at {:.0f} {:.0f}{}: walked to from {:.0f} {:.0f}, no way back out", what, -at.x,
                                      at.z, has_height ? std::format(" (height {:.1f})", at.y) : "", -came->x, came->z));
    };
    for (const core::HubPerson& p : hub.people) {
        if (p.route.empty()) trap("person " + p.name, p.position, p.position.y != 0.0, 3.0);
    }
    for (const core::QuestDef& def : hub.quests.quests()) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const core::QuestStep& step = def.steps[s];
            if (!step.planet.empty() && step.planet != slug) continue;
            if (step.planet.empty() && !def.planet.empty() && def.planet != slug) continue;
            if (!core::QuestBook::instance_of(def, int(s)).empty()) continue;
            const std::string where = std::format("{} step {}", def.id, s + 1);
            if (step.kind == core::QuestStepKind::use) {
                for (size_t i = 0; i < step.spots.size(); ++i) {
                    trap(std::format("{} ({})", where, core::QuestBook::object_name(step, int(i))), step.spots[i],
                         step.spot_heights, std::max(step.radius, 2.0));
                }
            } else if (step.kind == core::QuestStepKind::go_to && step.where) {
                trap(where + " (go to)", *step.where, false, std::min(step.radius, 4.0));
            }
        }
    }
    if (hub.spawns) {
        for (const core::CampSpawn& camp : hub.spawns->camps) {
            trap("camp " + camp.name, {camp.position.x, camp.height.value_or(0.0), camp.position.z}, camp.height.has_value(),
                 std::min(camp.radius, 4.0));
        }
        for (const core::LairSpawn& lair : hub.spawns->lairs) {
            trap("lair of " + lair.type_id, {lair.position.x, lair.height.value_or(0.0), lair.position.z},
                 lair.height.has_value(), std::min(lair.radius, 4.0));
        }
    }
    std::cout << std::format("  {} people and terminals stood, {} buildings above the ground ({} ways in) and {} spots "
                             "walked to and back: {} to look at\n",
                             stood, buildings, doors, spots, faults);
    return faults;
}

} // namespace

int main(int argc, char** argv) {
    std::string galaxy_path = "game/hubs/galaxy.ini";
    std::string only, only_town;
    double reach = 1.2;
    double clearance = 0;  // m kept from walls beyond a body's radius (NavGrid::Settings)
    bool map = false;
    bool quests = false;
    bool times = false;  // --quests: slow spots' times, on stderr
    int part = 0, parts = 1;  // --part i/n
    std::vector<std::string> merge_files;  // --quests --merge <file>...
    bool quest_floors = false;
    bool fit_objects = false;  // --fit-objects (with --quest-floors)
    bool races_only = false;
    std::string fit_race;
    bool kills = false;
    bool battle_posts = false;
    bool pads = false, pad_map = false;
    bool shuttleports = false;
    bool swim = false;
    bool caves = false;
    bool objects = false;
    bool terminals = false;
    bool clone_bays = false;
    bool indoor_camps = false;
    bool placements = false;
    double swim_water_cost = -1;  // --water-cost (below 0: the city battles' own)
    size_t swim_most = 0;         // --most: surfaces a route's search looks at (0: the grid's own)
    double map_x = 0, map_z = 0, map_r = 0;
    bool map_walk = false;  // --walk: walkable only, no path to each cell
    std::optional<std::pair<core::Vec3, core::Vec3>> route;
    std::optional<core::Vec3> stand_probe;  // --stand
    double layer_box[5] = {};
    bool layers = false;
    double tops_box[4] = {};
    bool tops = false;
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
        } else if (arg == "--walk") {
            map_walk = true;
        } else if (arg == "--reach" && i + 1 < argc) {
            reach = std::atof(argv[++i]);
        } else if (arg == "--clearance" && i + 1 < argc) {
            clearance = std::atof(argv[++i]);
        } else if (arg == "--stand" && i + 3 < argc) {
            const double x = std::atof(argv[++i]), y = std::atof(argv[++i]), z = std::atof(argv[++i]);
            stand_probe = core::Vec3{-x, y, z};  // game space
        } else if (arg == "--path" && i + 6 < argc) {
            double v[6];
            for (double& d : v) d = std::atof(argv[++i]);
            route = std::pair{core::Vec3{-v[0], v[1], v[2]}, core::Vec3{-v[3], v[4], v[5]}};  // game space
        } else if (arg == "--layers" && i + 5 < argc) {
            layers = true;
            for (double& d : layer_box) d = std::atof(argv[++i]);
        } else if (arg == "--tops" && i + 4 < argc) {
            tops = true;
            for (double& d : tops_box) d = std::atof(argv[++i]);
        } else if (arg == "--part" && i + 1 < argc) {
            // --caves: only every n-th building, from the i-th (0-based):
            // "--part 2/4"; --quests: every n-th spot, and what it walked to
            // and didn't printed for --merge (tools/test/placement_gate.py
            // splits a slow planet's run so).
            const std::string v = argv[++i];
            const size_t slash = v.find('/');
            part = std::atoi(v.c_str());
            parts = slash == std::string::npos ? 1 : std::max(1, std::atoi(v.c_str() + slash + 1));
            if (part < 0 || part >= parts) {
                std::cerr << "--part i/n: 0 <= i < n\n";
                return 2;
            }
        } else if (arg == "--merge") {
            // --quests: the spots --part runs of it didn't walk to (their
            // output, in files), tried again from those they did, as one
            // whole run does (tools/test/placement_gate.py).
            while (i + 1 < argc && argv[i + 1][0] != '-') merge_files.push_back(argv[++i]);
        } else if (arg == "--times") {
            times = true;
        } else if (arg == "--quests") {
            quests = true;
        } else if (arg == "--fit-objects") {
            fit_objects = quest_floors = true;
        } else if (arg == "--quest-floors") {
            quest_floors = true;
        } else if (arg == "--fit-race" && i + 1 < argc) {
            fit_race = argv[++i];
        } else if (arg == "--races") {
            quests = races_only = true;
        } else if (arg == "--kills") {
            kills = true;
        } else if (arg == "--battle-posts") {
            battle_posts = true;
        } else if (arg == "--pads") {
            pads = true;
        } else if (arg == "--pad-map") {
            pads = pad_map = true;
        } else if (arg == "--shuttleports") {
            shuttleports = true;
        } else if (arg == "--caves") {
            caves = true;
        } else if (arg == "--objects") {
            objects = true;
        } else if (arg == "--terminals") {
            terminals = true;
        } else if (arg == "--clone-bays") {
            clone_bays = true;
        } else if (arg == "--indoor-camps") {
            indoor_camps = true;
        } else if (arg == "--placements") {
            placements = true;
        } else if (arg == "--swim") {
            swim = true;
        } else if (arg == "--water-cost" && i + 1 < argc) {
            swim_water_cost = std::atof(argv[++i]);
        } else if (arg == "--most" && i + 1 < argc) {
            swim_most = size_t(std::atoll(argv[++i]));
        } else {
            return usage();
        }
    }
    int unreachable = 0;
    try {
        const core::GalaxyConfig galaxy = core::load_galaxy(galaxy_path);
        for (const core::PlanetConfig& planet : galaxy.planets) {
            if (!only.empty() && !same_name(only, planet.name)) continue;
            if (shuttleports) {
                std::cout << std::format("{}:\n", planet.name);
                unreachable += audit_shuttleports(planet, only_town, clearance);
                continue;
            }
            const core::HubConfig hub = core::load_hub(planet.hub);
            if (kills) {
                std::cout << std::format("{} ({}):\n", planet.name, hub.name);
                unreachable += audit_kills(hub, core::normalize_planet(hub.planet.empty() ? planet.name : hub.planet));
                continue;
            }
            if (terminals) {
                std::cout << std::format("{} ({}):\n", planet.name, hub.name);
                unreachable += audit_terminals(hub, planet.bake);
                continue;
            }
            if (objects) {
                std::cout << std::format("{} ({}):\n", planet.name, hub.name);
                unreachable += audit_objects(hub, planet.bake,
                                             core::normalize_planet(hub.planet.empty() ? planet.name : hub.planet), "");
                continue;
            }
            const auto world = core::load_world(planet.bake);
            std::cout << std::format("{} ({}): {} people, {} terminals, {} towns\n", planet.name, hub.name,
                                     hub.people.size(), hub.mission_terminals.size(), hub.towns.size());
            if (stand_probe) {
                const core::Vec3 at = *stand_probe;
                const core::Vec3 put = core::quest_object_floor(*world, at, at.y != 0.0);
                const core::QuestObjectStand stand = core::quest_object_against_wall(*world, put);
                const StandFault fault = stand_fault(*world, building_doorways(planet.bake), put, at.y != 0.0, true);
                std::cout << std::format("{}\n", fault.kind.empty() ? "drawn right" : fault.kind);
                std::cout << std::format("floor {:.2f} {:.2f} {:.2f}; drawn {:.2f} {:.2f} {:.2f}, {} (to the wall {:.2f} {:.2f}), "
                                         "yaw {:.0f} deg; terrain {:.2f}\n",
                                         -put.x, put.y, put.z, -stand.at.x, stand.at.y, stand.at.z,
                                         stand.against_wall ? "against a wall" : "in the open", -stand.toward.x,
                                         stand.toward.z, stand.yaw * 180 / std::numbers::pi,
                                         world->terrain().height_at(put.x, put.z));
                continue;
            }
            if (quest_floors) {
                unreachable += audit_quest_floors(
                    *world, hub, core::normalize_planet(hub.planet.empty() ? planet.name : hub.planet), planet.bake, fit_objects);
                continue;
            }
            if (clone_bays) {
                unreachable += audit_clone_bays(planet, hub, *world, only_town, clearance);
                continue;
            }
            if (indoor_camps) {
                unreachable += audit_indoor_camps(*world, hub);
                continue;
            }
            if (pads) {
                // The starports' landing pads (docs/CITY_BATTLES.md, Part 3),
                // as the hub plans them: where (Galaxies x z), how big, and
                // how long each starport took.
                const std::vector<core::VehicleClass> ships = core::load_world_ships(
                    std::filesystem::path(galaxy_path).parent_path().parent_path() / "imported_assets" / "vehicles");
                std::vector<std::pair<std::string, std::vector<core::Vec3>>> ports;
                for (const auto& v : hub.vendors) {
                    if (v.kind != "starport") continue;
                    auto found = std::find_if(ports.begin(), ports.end(), [&](const auto& p) { return p.first == v.name; });
                    if (found == ports.end()) found = ports.insert(ports.end(), {v.name, {}});
                    found->second.push_back(v.position);
                }
                double large_hw = 0, large_hl = 0;  // (a pad this wide is a large one)
                core::starport_pad_size(ships, true, large_hw, large_hl);
                // (A game yaw as a hub file's: Galaxies degrees, 0..360.)
                const auto file_yaw = [](double yaw) {
                    double deg = 180 - yaw * 180 / std::numbers::pi;
                    deg = std::fmod(deg, 360.0);
                    return deg < 0 ? deg + 360 : deg;
                };
                for (const auto& [name, at] : ports) {
                    core::Vec3 middle{};
                    for (const core::Vec3& p : at) middle = middle + p * (1.0 / double(at.size()));
                    if (!only_town.empty() && name.find(only_town) == std::string::npos) continue;
                    // Placed by hand (LandingPad in a town round it): each checked
                    // as the planner would, and nothing planned.
                    const core::HubTown* placed = nullptr;
                    for (const core::HubTown& town : hub.towns) {
                        if (!town.landing_pads.empty() &&
                            std::hypot(middle.x - town.center.x, middle.z - town.center.z) <= town.radius) {
                            placed = &town;
                        }
                    }
                    if (placed != nullptr) {
                        std::cout << std::format("  {} ({:.0f} {:.0f}): {} pads, placed by {}'s file\n", name, -middle.x,
                                                 middle.z, placed->landing_pads.size(), placed->name);
                        // (Walked to from the starport, as a planned one must be.)
                        core::Battlefield around;
                        around.min_x = middle.x - 500, around.max_x = middle.x + 500;
                        around.min_z = middle.z - 500, around.max_z = middle.z + 500;
                        const core::NavGrid walk(*world, around);
                        for (const core::HubTown::LandingPad& hand : placed->landing_pads) {
                            core::ShipPad p;
                            p.position = hand.position;
                            p.yaw = hand.yaw;
                            core::starport_pad_size(ships, hand.large, p.half_width, p.half_length);
                            double height = 0;
                            const char strict = core::pad_ground_fault(*world, p, 1.0, 1.0, 10.0, &height, true);
                            const char loose = core::pad_ground_fault(*world, p, 0.0, 1.5, 15.0, nullptr, true);
                            if (strict != 0 && loose != 0) ++unreachable;
                            // (Its height as the hub sets it: the terrain, or a town's floor.)
                            core::ShipPad on = p;
                            on.position.y = world->ground_at(p.position.x, p.position.z,
                                                             world->terrain().height_at(p.position.x, p.position.z) +
                                                                 core::pad_floor_rise,
                                                             0.45)
                                                .height;
                            const bool walked = core::pad_walked_to(walk, middle, on);
                            if (!walked) {
                                ++unreachable;
                                std::cout << std::format("    NOT WALKED TO from the starport: {:.0f} {:.0f}\n", -p.position.x,
                                                         p.position.z);
                            }
                            const double rise = height - world->terrain().height_at(p.position.x, p.position.z);
                            std::cout << std::format("    LandingPad = {:.0f} {:.0f} {:.0f} {}  ; {:.0f} m out, {}\n", -p.position.x,
                                                     p.position.z, file_yaw(p.yaw), hand.large ? "large" : "small",
                                                     std::hypot(p.position.x - middle.x, p.position.z - middle.z),
                                                     strict == 0  ? std::format("open and level, {:.1f} m over the terrain", rise)
                                                     : loose == 0 ? std::format("rougher ({})", strict)
                                                                  : std::format("CHECK: {}", loose));
                        }
                        continue;
                    }
                    const auto started = std::chrono::steady_clock::now();
                    const std::vector<core::ShipPad> planned = core::plan_starport_pads(*world, middle, ships);
                    const double ms =
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                    std::cout << std::format("  {} ({:.0f} {:.0f}): {} pads, planned in {:.0f} ms\n", name, -middle.x,
                                             middle.z, planned.size(), ms);
                    if (planned.size() < 4) ++unreachable;
                    for (const core::ShipPad& p : planned) {
                        std::cout << std::format("    {:8.0f} {:8.0f}  {:5.0f} m out, {:.0f} x {:.0f} m, yaw {:.0f}\n", -p.position.x,
                                                 p.position.z, std::hypot(p.position.x - middle.x, p.position.z - middle.z),
                                                 2 * p.half_width, 2 * p.half_length, p.yaw * 180 / std::numbers::pi);
                        std::cout << std::format("      LandingPad = {:.0f} {:.0f} {:.0f} {}\n", -p.position.x, p.position.z,
                                                 file_yaw(p.yaw), p.half_width >= large_hw - 1e-6 ? "large" : "small");
                    }
                    // Out far: hand-placed ones suggested (plazas, packed tighter).
                    double farthest = 0;
                    for (const core::ShipPad& p : planned) {
                        farthest = std::max(farthest, std::hypot(p.position.x - middle.x, p.position.z - middle.z));
                    }
                    if (farthest > 150) {
                        std::cout << "    suggested for its town's file (plazas, packed tighter):\n";
                        const std::vector<core::ShipPad> hand = core::suggest_starport_pads(*world, middle, ships);
                        for (const core::ShipPad& p : hand) {
                            std::cout << std::format("      LandingPad = {:.1f} {:.1f} {:.0f} {}  ; {:.0f} m out, {:.1f} m over the terrain\n",
                                                     -p.position.x, p.position.z, file_yaw(p.yaw),
                                                     p.half_width >= large_hw - 1e-6 ? "large" : "small",
                                                     std::hypot(p.position.x - middle.x, p.position.z - middle.z),
                                                     p.position.y - world->terrain().height_at(p.position.x, p.position.z));
                        }
                    }
                    if (pad_map) {
                        // Why a small pad, facing away from the starport, can't
                        // stand at each spot 6 m apart round it.
                        double hw = 0, hl = 0;
                        core::starport_pad_size(ships, false, hw, hl);
                        const int cells = 34;  // 204 m each way
                        std::cout << "      (north up, 6 m a character: S the starport, 1-4 its pads; . open, level;"
                                     " , rougher; F open, level floor; ~ water; ^ uneven; r roof; w walls;"
                                     " s structure; on a floor, R W S and ^ as ^)\n";
                        for (int row = cells; row >= -cells; --row) {
                            std::string line = "      ";
                            for (int col = -cells; col <= cells; ++col) {
                                // (Galaxies x grows east: game x = -Galaxies x.)
                                const double x = middle.x - col * 6.0, z = middle.z + row * 6.0;
                                char c = 0;
                                for (size_t k = 0; k < planned.size() && c == 0; ++k) {
                                    if (std::abs(planned[k].position.x - x) <= 3 && std::abs(planned[k].position.z - z) <= 3) {
                                        c = char('1' + k);
                                    }
                                }
                                if (c == 0 && row == 0 && col == 0) c = 'S';
                                if (c == 0) {
                                    core::ShipPad p;
                                    p.position = {x, 0, z};
                                    p.yaw = std::atan2(-(x - middle.x), -(z - middle.z));
                                    p.half_width = hw;
                                    p.half_length = hl;
                                    const char strict = core::pad_ground_fault(*world, p, 1.0, 1.0, 10.0);
                                    // (On a floor: what keeps it off that floor, F nothing.)
                                    const char floor = strict == 'f' ? core::pad_ground_fault(*world, p, 1.0, 1.0, 10.0,
                                                                                              nullptr, true)
                                                                     : strict;
                                    c = strict == 0                                              ? '.'
                                        : core::pad_ground_fault(*world, p, 1.0, 1.5, 15.0) == 0 ? ','
                                        : floor == 0                                             ? 'F'
                                        : strict == 'f'                                          ? char(std::toupper(floor))
                                                                                                 : strict;
                                }
                                line += c;
                            }
                            std::cout << line << "\n";
                        }
                    }
                }
                continue;
            }
            if (swim) {
                unreachable += audit_swim(*world, hub, only_town, swim_water_cost, swim_most);
                continue;
            }
            core::Battlefield field;
            field.name = hub.name + " audit";
            core::NavGrid::Settings settings;
            settings.max_expansions = 2'000'000;
            settings.clearance = clearance;
            // --quests walks as a player does, up slopes as steep as a player
            // walks (as --caves walks to its rooms and spots), no bot's
            // margin: the Squill cave's bowl by Mos Eisley is walked down
            // into at 50 to 55 degrees.
            if (quests || placements) settings.slope_margin = 0;
            const core::NavGrid grid(*world, field, core::MoveParams{}, settings);
            if (caves) {
                core::NavGrid::Settings steep_settings = settings;
                steep_settings.slope_margin = 0;
                const core::NavGrid steep(*world, field, core::MoveParams{}, steep_settings);
                unreachable += audit_caves(*world, hub, planet.bake, grid,
                                           core::normalize_planet(hub.planet.empty() ? planet.name : hub.planet), nullptr,
                                           &steep, part, parts);
                continue;
            }
            if (battle_posts) {
                // Each town's city battle posts and staging points
                // (docs/CITY_BATTLES.md): the same every battle (bug report
                // 41), its file's BattlePost and BattleStaging lines. Laid out
                // as the hub lays them (turn 0, on the battle's own grid: the
                // area, out to the pads its pilots walk to, and 60 m): where
                // (Galaxies x z), whether each post is walkable and reached to
                // and from the others, and whether each staging point is in
                // the area and walked in from. A town without the lines is a
                // problem (its battles would be planned, not tuned): its
                // planned ones are printed, for its [town] (or [hub]) section.
                for (const core::HubTown& town : hub.towns) {
                    if (!only_town.empty() && !same_name(only_town, town.name) && !same_name(only_town, town.id)) continue;
                    const core::Vec3 middle{town.center.x, world->terrain().height_at(town.center.x, town.center.z),
                                            town.center.z};
                    core::Battlefield area;
                    area.name = town.name + " battle";
                    const double reach_out = core::city_area_radius(town.radius) + core::city_pad_reach + 60;
                    area.min_x = middle.x - reach_out, area.max_x = middle.x + reach_out;
                    area.min_z = middle.z - reach_out, area.max_z = middle.z + reach_out;
                    const core::NavGrid area_grid(*world, area);
                    const auto walks = [&](core::Vec3 a, core::Vec3 b) {
                        const std::vector<core::Vec3> path = area_grid.find_path(a, b, core::city_post_route_most);
                        return !path.empty() && std::hypot(path.back().x - b.x, path.back().z - b.z) < 4;
                    };
                    const bool fixed = !town.battle_posts.empty() && town.battle_staging.size() >= size_t(core::city_battle_sides);
                    const auto started = std::chrono::steady_clock::now();
                    const core::CityPostPlan plan = core::plan_city_posts(*world, town.name, middle, town.radius, 0, walks,
                                                                          town.battle_posts, town.battle_staging);
                    const double planned_ms =
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                    std::cout << std::format("  {} (radius {:.0f}): {} posts, {}, in {:.0f} ms\n", town.name, town.radius,
                                             plan.posts.size(), fixed ? "fixed (its file's)" : "NOT FIXED (planned)", planned_ms);
                    if (plan.posts.size() < 8) ++unreachable;
                    // Reached from one another, both ways (a post on a ledge
                    // reaches those below, and none of them reaches it): to
                    // and from the post that does so with the most.
                    const size_t n = plan.posts.size();
                    std::vector<core::Vec3> at(n);
                    for (size_t i = 0; i < n; ++i) at[i] = on_ground(*world, plan.posts[i].position);
                    std::vector<std::vector<char>> reaches(n, std::vector<char>(n, 0));
                    for (size_t i = 0; i < n; ++i) {
                        for (size_t j = 0; j < n; ++j) {
                            if (i == j) continue;
                            const std::vector<core::Vec3> path = grid.find_path(at[i], at[j]);
                            reaches[i][j] = !path.empty() && std::hypot(path.back().x - at[j].x, path.back().z - at[j].z) < 4;
                        }
                    }
                    size_t hub_post = 0;
                    int best = -1;
                    for (size_t i = 0; i < n; ++i) {
                        int count = 0;
                        for (size_t j = 0; j < n; ++j) count += i != j && reaches[i][j] && reaches[j][i];
                        if (count > best) best = count, hub_post = i;
                    }
                    for (size_t i = 0; i < n; ++i) {
                        const bool reached = i == hub_post || (reaches[hub_post][i] && reaches[i][hub_post]);
                        if (!reached) ++unreachable;
                        std::cout << std::format("    {:<34} {:8.0f} {:8.0f}  {}{}\n", plan.posts[i].shown_name(),
                                                 -at[i].x, at[i].z, grid.walkable(at[i]) ? "walkable" : "NOT WALKABLE",
                                                 reached ? "" : ", NO WAY TO AND FROM the others");
                    }
                    // The four staging points (whichever side a battle hands
                    // each), as a battle's bots find their way: inside the
                    // area and walked in from to a post (its nearest, or the
                    // one the others are reached from).
                    const auto short_by = [&](core::Vec3 a, core::Vec3 b) {
                        const std::vector<core::Vec3> path = area_grid.find_path(a, b, core::city_post_route_most);
                        return path.empty() ? -1.0 : std::hypot(path.back().x - b.x, path.back().z - b.z);
                    };
                    int stranded = 0;
                    for (int s = 0; s < core::city_battle_sides && !plan.posts.empty(); ++s) {
                        const core::Vec3 st = plan.staging[size_t(s)];
                        const double out = std::hypot(st.x - middle.x, st.z - middle.z);
                        const bool inside = out <= core::city_area_radius(town.radius);
                        const auto nearest = std::min_element(plan.posts.begin(), plan.posts.end(), [&](const auto& a, const auto& b) {
                            return std::hypot(a.position.x - st.x, a.position.z - st.z) <
                                   std::hypot(b.position.x - st.x, b.position.z - st.z);
                        });
                        const bool in = inside && (walks(st, nearest->position) || walks(st, plan.hub));
                        if (!in) ++stranded, ++unreachable;
                        const double left = in ? 0 : short_by(st, plan.hub);
                        const double gap = std::hypot(nearest->position.x - st.x, nearest->position.z - st.z);
                        std::cout << std::format("    staging {}                          {:8.0f} {:8.0f}  {:.0f} m out, {:.0f} m from {}{}\n",
                                                 s + 1, -st.x, st.z, out, gap, nearest->shown_name(),
                                                 in        ? std::string()
                                                 : !inside ? std::string(", PAST THE AREA")
                                                 : left < 0 ? std::string(", NO WAY IN")
                                                            : std::format(", NO WAY IN (ends {:.0f} m short)", left));
                    }
                    std::cout << std::format("    staging reached: {} of {}\n", core::city_battle_sides - stranded,
                                             core::city_battle_sides);
                    // Its file's staging points each city_staging_post_clear
                    // from every post (admin report 277: Bestine's north
                    // point stood 38 m from Bestine North). A battle plans
                    // one nearer again (core::plan_city_posts): the
                    // planner's, printed above, is the line to put in.
                    for (size_t s = 0; fixed && s < size_t(core::city_battle_sides); ++s) {
                        const core::Vec3 line = town.battle_staging[s];
                        const double gap = core::city_staging_post_gap(plan.posts, line);
                        if (gap >= core::city_staging_post_clear) continue;
                        ++unreachable;
                        const core::Vec3 st = plan.staging[s];
                        std::cout << std::format("    staging {}: its line {:.1f} {:.1f} is {:.0f} m from a post, under {:.0f}: "
                                                 "BattleStaging = {:.1f} {:.1f} ({:.0f} m)\n",
                                                 s + 1, -line.x, line.z, gap, core::city_staging_post_clear, -st.x, st.z,
                                                 core::city_staging_post_gap(plan.posts, st));
                    }
                    // Where fighters come back: round each post (its spawn
                    // ring) and each staging point (4 m), the spot each of 16
                    // fighters gets (core::city_spawn_spot, as the server
                    // picks them). Each must be walkable ground (not deep
                    // water, not a cliff's face) and walk to its middle.
                    // Then the straight way from each staging point to its
                    // nearest post (where a fighter heads first): no drop on
                    // it more than 20 m under both ends (Theed's
                    // north point ran a fighter off the falls' cliff, 60 m).
                    const double step_up = core::MoveParams{}.step_up;
                    const auto stood = [&](core::Vec3 spot, double middle_y) {
                        core::Vec3 pos = world->clamp(spot);
                        const double terrain = world->terrain().height_at(pos.x, pos.z);
                        pos.y = world->support_at(pos.x, pos.z, std::max(terrain, middle_y) + 1.0, step_up).height;
                        if (pos.y < -1e8) pos.y = terrain;
                        return pos;
                    };
                    int bad_spots = 0;
                    const auto ring_check = [&](const std::string& what, core::Vec3 middle, double ring) {
                        const core::Vec3 mid = stood(middle, middle.y);
                        std::string faults;
                        int on_middle = 0;
                        for (uint32_t k = 0; k < 16; ++k) {
                            const core::Vec3 p = core::city_spawn_spot(*world, middle, ring, k, step_up);
                            on_middle += std::hypot(p.x - mid.x, p.z - mid.z) < 0.01;
                            const core::World::Ground g = world->ground_at(p.x, p.z, p.y, 0.05);
                            const char* fault = g.water                  ? "in deep water"
                                                : !area_grid.walkable(p) ? "not walkable"
                                                : !walks(p, mid)         ? "no way to its middle"
                                                                         : nullptr;
                            if (fault == nullptr) continue;
                            ++bad_spots, ++unreachable;
                            faults += std::format("\n      fighter {:2} {:8.1f} {:8.1f} {:6.1f} m (middle {:.1f} m): {}", k,
                                                  -p.x, p.z, p.y, mid.y, fault);
                        }
                        if (on_middle == 16) faults += "\n      (no ground round it: every fighter on its middle)";
                        if (!faults.empty()) std::cout << std::format("    {} spawn ring:{}\n", what, faults);
                    };
                    for (const core::CommandPost& post : plan.posts) {
                        ring_check(post.shown_name(), post.position, post.spawn_radius);
                    }
                    for (int s = 0; s < core::city_battle_sides && !plan.posts.empty(); ++s) {
                        const core::Vec3 st = plan.staging[size_t(s)];
                        ring_check(std::format("staging {}", s + 1), st, 4.0);
                        const auto nearest = std::min_element(plan.posts.begin(), plan.posts.end(), [&](const auto& a, const auto& b) {
                            return std::hypot(a.position.x - st.x, a.position.z - st.z) <
                                   std::hypot(b.position.x - st.x, b.position.z - st.z);
                        });
                        const core::Vec3 from = stood(st, st.y), to = stood(nearest->position, nearest->position.y);
                        const double length = std::hypot(to.x - from.x, to.z - from.z);
                        double lowest = 1e300;
                        core::Vec3 low_at = from;
                        for (double d = 0; d <= length; d += 2) {
                            const double t = length > 0 ? d / length : 0;
                            core::Vec3 p = from + (to - from) * t;
                            p.y = std::max(from.y, to.y);
                            const core::Vec3 q = stood(p, p.y);
                            if (q.y < lowest) lowest = q.y, low_at = q;
                        }
                        const double drop = std::min(from.y, to.y) - lowest;
                        if (drop > 20) {
                            ++bad_spots, ++unreachable;
                            std::cout << std::format("    staging {}: the straight way to {} drops {:.0f} m, at {:.0f} {:.0f}\n",
                                                     s + 1, nearest->shown_name(), drop, -low_at.x, low_at.z);
                        }
                    }
                    std::cout << std::format("    spawn spots: {}\n", bad_spots == 0 ? std::string("all on the ground")
                                                                                     : std::format("{} FAULTS", bad_spots));
                    // Its file's staging points each within
                    // city_staging_post_reach of their nearest post (Theed's
                    // east point stood 431 m from Theed East: a side with no
                    // posts walked back from the country). For one farther,
                    // the nearest spot to its line that keeps 80 to 145 m
                    // from its nearest post, inside the area, on open ground,
                    // walked in from, its 16 spawn spots on the ground and no
                    // drop on the straight way in: the line to put in.
                    const auto spot_fits = [&](core::Vec3 at) {
                        const core::Vec3 mid = stood(at, at.y);
                        for (uint32_t k = 0; k < 16; ++k) {
                            const core::Vec3 p = core::city_spawn_spot(*world, at, 4.0, k, step_up);
                            if (world->ground_at(p.x, p.z, p.y, 0.05).water || !area_grid.walkable(p) || !walks(p, mid)) {
                                return false;
                            }
                        }
                        const auto nearest = std::min_element(plan.posts.begin(), plan.posts.end(), [&](const auto& a, const auto& b) {
                            return std::hypot(a.position.x - at.x, a.position.z - at.z) <
                                   std::hypot(b.position.x - at.x, b.position.z - at.z);
                        });
                        const core::Vec3 to = stood(nearest->position, nearest->position.y);
                        const double length = std::hypot(to.x - mid.x, to.z - mid.z);
                        double lowest = 1e300;
                        for (double d = 0; d <= length; d += 2) {
                            core::Vec3 p = mid + (to - mid) * (length > 0 ? d / length : 0);
                            p.y = std::max(mid.y, to.y);
                            lowest = std::min(lowest, stood(p, p.y).y);
                        }
                        if (std::min(mid.y, to.y) - lowest > 20) return false;
                        return walks(at, nearest->position) || walks(at, plan.hub);
                    };
                    for (size_t s = 0; fixed && s < size_t(core::city_battle_sides); ++s) {
                        const core::Vec3 line = town.battle_staging[s];
                        const double gap = core::city_staging_post_gap(plan.posts, line);
                        if (gap <= core::city_staging_post_reach) continue;
                        ++unreachable;
                        std::cout << std::format("    staging {}: its line {:.1f} {:.1f} is {:.0f} m from its nearest post, over {:.0f}",
                                                 s + 1, -line.x, line.z, gap, core::city_staging_post_reach);
                        std::optional<core::Vec3> fit;
                        std::vector<core::Vec3> failed;
                        int tried = 0;
                        for (double r = 5; r <= 600 && !fit && tried < 40; r += 5) {
                            const int steps = std::max(8, int(r / 4));
                            for (int k = 0; k < steps && !fit && tried < 40; ++k) {
                                const double b = k * (2 * std::numbers::pi / steps);
                                const core::Vec3 p{line.x + std::cos(b) * r, 0, line.z + std::sin(b) * r};
                                if (std::hypot(p.x - middle.x, p.z - middle.z) > core::city_area_radius(town.radius) - 15) continue;
                                const double g = core::city_staging_post_gap(plan.posts, p);
                                if (g < 80 || g > 145) continue;
                                bool crowded = false;  // (another side's point within 150 m)
                                for (size_t o = 0; o < town.battle_staging.size(); ++o) {
                                    const core::Vec3 other = town.battle_staging[o];
                                    crowded = crowded || (o != s && std::hypot(other.x - p.x, other.z - p.z) < 150);
                                }
                                if (crowded) continue;
                                double ground = 0;
                                if (!core::open_ground_for_post(*world, p, ground)) continue;
                                const core::Vec3 at{p.x, ground, p.z};
                                if (std::any_of(failed.begin(), failed.end(), [&](const core::Vec3& f) {
                                        return std::hypot(f.x - at.x, f.z - at.z) < 15;
                                    })) {
                                    continue;
                                }
                                ++tried;
                                if (spot_fits(at)) {
                                    fit = at;
                                } else {
                                    failed.push_back(at);
                                }
                            }
                        }
                        if (fit) {
                            std::cout << std::format(": BattleStaging = {:.1f} {:.1f} ({:.0f} m from its nearest post, {:.0f} m "
                                                     "from the line)\n",
                                                     -fit->x, fit->z, core::city_staging_post_gap(plan.posts, *fit),
                                                     std::hypot(fit->x - line.x, fit->z - line.z));
                        } else {
                            std::cout << ": no spot found near it\n";
                        }
                    }
                    if (!fixed) {
                        ++unreachable;
                        std::cout << std::format("    for {}'s [town] (or [hub]) section:\n", town.name);
                        for (const core::CommandPost& post : plan.posts) {
                            std::cout << std::format("      BattlePost = {:.1f} {:.1f} {}\n", -post.position.x, post.position.z,
                                                     post.shown_name());
                        }
                        for (const core::Vec3& st : plan.staging) {
                            std::cout << std::format("      BattleStaging = {:.1f} {:.1f}\n", -st.x, st.z);
                        }
                    }
                }
                continue;
            }
            // A race checkpoint's ring (drawn on the highest surface over its
            // middle: ring_floor) and whether a speeder drives into it: over
            // deep water (it skims), or on a walkable surface, not a roof, a
            // wall's top or a rock's (bug report 330: the Race of Navigation's
            // second ring stood on Mos Entha starport's wall); and whether a
            // way on foot (a speeder climbs no steeper) ends in it: within
            // half its radius, at its height (not at the foot of a wall it's on).
            struct Ring {
                core::Vec3 at;
                bool wet = false, open = false;
            };
            const auto race_ring = [&](core::Vec3 p) {
                const core::Vec3 g = on_ground(*world, {p.x, 0.0, p.z});
                if (world->swim_floor_at(g.x, g.z)) return Ring{g, true, true};
                const core::Vec3 at{p.x, ring_floor(*world, p.x, p.z).height, p.z};
                return Ring{at, false, grid.walkable(at)};
            };
            const auto leg_ends_in = [&](const std::vector<core::Vec3>& path, const Ring& ring, double radius) {
                if (path.empty()) return false;
                const core::Vec3 end = path.back();
                return std::hypot(end.x - ring.at.x, end.z - ring.at.z) <= radius * 0.5 &&
                       (ring.wet || std::abs(end.y - ring.at.y) <= 2.5);
            };
            if (!fit_race.empty()) {
                // A race's checkpoints moved where its legs can be driven:
                // from the first, each in turn kept if its ring is open and
                // the way from where the last leg ended gets into it, else
                // the nearest spot (rings 3 to 45 m out) that does, printed
                // as Position lines.
                const core::QuestDef* def = hub.quests.find(fit_race);
                if (def == nullptr) continue;
                for (const core::QuestStep& step : def->steps) {
                    if (step.kind != core::QuestStepKind::race || step.spots.empty()) continue;
                    std::cout << "; " << step.text << "\n";
                    core::Vec3 reached{};  // where the last reaching way ended
                    double reached_by = 0, driven = 0;  // its length; all the legs'
                    const auto reaches = [&](core::Vec3 a, const Ring& b) {
                        if (!b.open) return false;
                        const std::vector<core::Vec3> path = grid.find_path(a, b.at);
                        if (!leg_ends_in(path, b, step.radius)) return false;
                        reached = path.back();
                        reached_by = 0;
                        core::Vec3 from = a;
                        for (const core::Vec3& c : path) {
                            reached_by += std::hypot(c.x - from.x, c.z - from.z);
                            from = c;
                        }
                        return true;
                    };
                    core::Vec3 last = race_ring(step.spots[0]).at;
                    const core::Vec3 first = last;
                    std::cout << std::format("Position = {:.0f} {:.0f}\n", -last.x, last.z);
                    for (size_t i = 1; i < step.spots.size(); ++i) {
                        const Ring ring = race_ring(step.spots[i]);
                        const core::Vec3 want = ring.at;
                        const bool closing = i + 1 == step.spots.size() &&
                                             std::hypot(want.x - first.x, want.z - first.z) < 1;
                        std::optional<core::Vec3> got;
                        if (reaches(last, ring)) got = want;
                        for (double r = 3; !got && !closing && r <= 45; r += 3) {
                            for (int k = 0; k < 16 && !got; ++k) {
                                // (On whole meters, as the Position line has it: by
                                // a cliff's edge a fraction can be the slope.)
                                const double a = k * std::numbers::pi / 8;
                                const Ring c = race_ring({std::round(want.x + std::cos(a) * r), 0.0,
                                                          std::round(want.z + std::sin(a) * r)});
                                if (reaches(last, c)) got = c.at;
                            }
                        }
                        if (!got) {
                            std::cout << std::format("; checkpoint {} ({:.0f} {:.0f}): nothing reached within 45 m{}\n",
                                                     i + 1, -want.x, want.z, closing ? " (the start)" : "");
                            std::cout << std::format("Position = {:.0f} {:.0f}\n", -want.x, want.z);
                            last = want;
                            continue;
                        }
                        const double moved = std::hypot(got->x - want.x, got->z - want.z);
                        driven += reached_by;
                        std::cout << std::format("Position = {:.0f} {:.0f}  ; {:.0f} m driven{}\n", -got->x, got->z,
                                                 reached_by,
                                                 moved > 0.5 ? std::format(", moved {:.0f} m", moved) : "");
                        last = reached;
                    }
                    // (A speeder bike's top speed is 26 m/s: Legacy races give
                    // about twice the time that takes, round the turns.)
                    std::cout << std::format("; {:.0f} m driven: {:.0f} s at a speeder bike's 26 m/s; Time = {}\n",
                                             driven, driven / 26, step.time);
                }
                continue;
            }
            if (tops) {
                const double x0 = std::min(tops_box[0], tops_box[2]), x1 = std::max(tops_box[0], tops_box[2]);
                const double z0 = std::min(tops_box[1], tops_box[3]), z1 = std::max(tops_box[1], tops_box[3]);
                for (double gz = z1; gz >= z0; gz -= 1) {
                    std::string line;
                    for (double gx = x0; gx <= x1; gx += 1) {
                        const double x = -gx, z = gz;
                        const double terrain = world->terrain().height_at(x, z);
                        if (world->swim_floor_at(x, z)) {
                            line += '~';
                            continue;
                        }
                        const double top = ring_floor(*world, x, z).height;
                        const bool walk = grid.walkable({x, top, z});
                        const int up = int(std::lround(std::max(0.0, top - terrain)));
                        line += up == 0   ? (walk ? '.' : ',')
                                : up < 10 ? char((walk ? '0' : 'a' - 1) + up)
                                          : (walk ? '+' : '#');
                    }
                    std::cout << std::format("{:6.0f} {}\n", gz, line);
                }
                std::cout << std::format("(columns {:.0f} to {:.0f}, west at the left)\n", x0, x1);
                continue;
            }
            if (layers) {
                const double x0 = std::min(layer_box[0], layer_box[2]), x1 = std::max(layer_box[0], layer_box[2]);
                const double z0 = std::min(layer_box[1], layer_box[3]), z1 = std::max(layer_box[1], layer_box[3]);
                const double y = layer_box[4];
                for (double gz = z1; gz >= z0; gz -= 1) {
                    std::string line;
                    for (double gx = x0; gx <= x1; gx += 1) {
                        const double x = -gx, z = gz;
                        double best = 1e9, best_h = 0;
                        double probe = std::max(world->terrain().height_at(x, z) + 60, world->top() + 0.5);
                        for (int k = 0; k < 24; ++k) {
                            const core::World::Ground g = world->ground_at(x, z, probe, 0.5);
                            if (g.height > probe + 0.5 + 1e-6 || g.height < -1e8) break;
                            if (std::abs(g.height - y) < best) {
                                best = std::abs(g.height - y);
                                best_h = g.height;
                            }
                            probe = g.water ? std::min(g.height, world->terrain().height_at(x, z) - core::World::under_bed) - 0.51
                                            : g.height - 1.0;
                        }
                        char c = ' ';
                        if (best <= 3) {
                            // Walkable: '.' within half a meter of y, else a letter a
                            // half meter a step, lower case over y, upper case under it.
                            const double off = best_h - y;
                            c = !grid.walkable({x, best_h, z}) ? '#'
                                : std::abs(off) < 0.5           ? '.'
                                : off > 0                       ? char('a' + std::min(5, int(off / 0.5) - 1))
                                                                : char('A' + std::min(5, int(-off / 0.5) - 1));
                        } else if (best < 13) {
                            c = char('0' + int(best - 3));
                        }
                        line += c;
                    }
                    std::cout << std::format("{:6.0f} {}\n", gz, line);
                }
                continue;
            }
            if (route) {
                // (A height of 0: on the ground there.)
                auto [a, b] = *route;
                if (a.y == 0) a = on_ground(*world, a);
                if (b.y == 0) b = on_ground(*world, b);
                const auto surfaces = [&](double x, double z) {
                    std::string out;
                    double probe = std::max(world->terrain().height_at(x, z) + 60, world->top() + 0.5);
                    for (int k = 0; k < 16; ++k) {
                        const core::World::Ground g = world->ground_at(x, z, probe, 0.5);
                        if (g.height > probe + 0.5 + 1e-6 || g.height < -1e8) break;
                        out += std::format(" {:.1f}{}{}", g.height, g.on_floor ? "f" : "t",
                                           grid.walkable({x, g.height, z}) ? "" : "!");
                        probe = g.water ? std::min(g.height, world->terrain().height_at(x, z) - core::World::under_bed) - 0.51
                                        : g.height - 2.5;
                    }
                    return out;
                };
                std::cout << std::format("from {:.1f} {:.1f} {:.1f} (walkable {}):{}\n", -a.x, a.y, a.z,
                                         grid.walkable(a), surfaces(a.x, a.z));
                std::cout << std::format("to   {:.1f} {:.1f} {:.1f} (walkable {}):{}\n", -b.x, b.y, b.z,
                                         grid.walkable(b), surfaces(b.x, b.z));
                const std::vector<core::Vec3> path = grid.find_path(a, b);
                for (const core::Vec3& c : path) {
                    std::cout << std::format("  {:.1f} {:.1f} {:.1f}:{}\n", -c.x, c.y, c.z, surfaces(c.x, c.z));
                }
                if (!path.empty()) {
                    std::cout << std::format("ends {:.1f} m from it ({:.1f} m below)\n",
                                             std::hypot(path.back().x - b.x, path.back().z - b.z), path.back().y - b.y);
                }
                continue;
            }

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
            // shuttleport or starport; the one nearest its center), else (no
            // shuttle: they walk in) the open ground nearest its center that
            // leads out, 25 m or more toward a spot 50 m farther off. A center
            // is only the middle of the town's area: in a walled garden
            // (Bestine's), a shut room or courtyard (Dathomir's Imperial
            // Prison's station).
            std::map<const core::HubTown*, core::Vec3> arrivals;
            const auto arrival = [&](const core::HubTown& town) {
                if (const auto found = arrivals.find(&town); found != arrivals.end()) return found->second;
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
                core::Vec3 from = on_ground(*world, best ? core::Vec3{best->x, 0, best->z} : town.center);
                for (double r = 0; !best && r <= town.radius; r += 4) {
                    bool found = false;
                    for (int k = 0; k < (r == 0 ? 1 : 16) && !found; ++k) {
                        const double a = k * std::numbers::pi / 8;
                        const double x = town.center.x + std::cos(a) * r, z = town.center.z + std::sin(a) * r;
                        const double terrain = world->terrain().height_at(x, z);
                        if (world->ground_at(x, z, terrain + 60, 0.5).on_floor) continue;  // under a roof or on a floor
                        const core::Vec3 p{x, terrain, z};
                        if (!grid.walkable(p) || world->swim_floor_at(x, z)) continue;
                        const double out = r + 50;
                        const core::Vec3 far = on_ground(
                            *world, {town.center.x + std::cos(a) * out, 0.0, town.center.z + std::sin(a) * out});
                        const std::vector<core::Vec3> path = grid.find_path(p, far);
                        if (!path.empty() && std::hypot(path.back().x - p.x, path.back().z - p.z) >= 25) {
                            from = p;
                            found = true;
                        }
                    }
                    if (found) break;
                }
                arrivals[&town] = from;
                return from;
            };
            // Walked to all the way (to within 0.4 m, on its floor).
            const auto walked = [&](core::Vec3 from, core::Vec3 to) {
                const std::vector<core::Vec3> path = grid.find_path(from, to);
                return !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 0.4 &&
                       std::abs(path.back().y - to.y) <= 2.5;
            };
            // Lifts (buildings' elevators, ridden from any of their levels to
            // the others): the grid walks one level at a time, so where a spot
            // isn't walked to from town, the lifts within 300 m of it are
            // ridden, each from a level walked to from town or from a level
            // of one already ridden, and the spot walked to from their levels
            // (the Slave Bunker's captives, on its lower level).
            const auto stop_of = [&](const core::Lift& lift, double level) {
                return on_ground(*world, {(lift.min_x + lift.max_x) / 2, level + 0.5, (lift.min_z + lift.max_z) / 2});
            };
            const auto ridden_near = [&](core::Vec3 from, core::Vec3 at) {
                std::vector<const core::Lift*> near;
                for (const core::Lift& lift : world->lifts()) {
                    if (std::hypot((lift.min_x + lift.max_x) / 2 - at.x, (lift.min_z + lift.max_z) / 2 - at.z) <= 300) {
                        near.push_back(&lift);
                    }
                }
                std::vector<core::Vec3> sources{from}, stops;
                std::vector<bool> ridden(near.size(), false);
                for (bool more = true; more;) {
                    more = false;
                    for (size_t i = 0; i < near.size(); ++i) {
                        if (ridden[i]) continue;
                        for (const double level : near[i]->levels) {
                            const core::Vec3 stop = stop_of(*near[i], level);
                            bool got = false;
                            for (const core::Vec3& source : sources) {
                                if (walked(source, stop)) {
                                    got = true;
                                    break;
                                }
                            }
                            if (!got) continue;
                            ridden[i] = more = true;
                            for (const double other : near[i]->levels) {
                                sources.push_back(stop_of(*near[i], other));
                                stops.push_back(sources.back());
                            }
                            break;
                        }
                    }
                }
                return stops;
            };
            // (Read when a spot first needs them.)
            std::vector<SillHop> hops;
            std::vector<core::Vec3> doors;
            bool hops_read = false;
            // Walked to from round a spot out in the country (the first
            // walkable starts on rings 40, 60 and 25 m out, a few each, then
            // the lifts near it ridden from the first two, then the sills
            // jumped up onto near it, then the doors near it), `there` saying
            // whether a way ends close enough: how many starts were tried,
            // and whether one got there.
            // `also`: other spots in its reach, on its floor, tried after it
            // from each place (the Emperor, by his throne, where the grid's
            // cell under him has only the floor 20 m down).
            const auto walk_in = [&](core::Vec3 target, const auto& there, const std::vector<core::Vec3>& also = {}) {
                const auto gets_there = [&](core::Vec3 from) {
                    if (there(grid.find_path(from, target))) return true;
                    for (const core::Vec3& other : also) {
                        if (there(grid.find_path(from, other))) return true;
                    }
                    return false;
                };
                int tried = 0;
                std::vector<core::Vec3> starts;
                // Then 90 m out, with as many tries again: over a building's
                // deep rooms (Stonewell Labs' critter cell, 47 m under its
                // hill) what's nearer is the hill.
                // (Each ring's tries spread round it, not its first half only:
                // with slopes as steep as a player climbs walkable, the six
                // first starts round Talus's NSH Base were all on the hill
                // behind it, cut off from its door.)
                for (const double ring : {40.0, 60.0, 25.0, 90.0}) {
                    for (const int k : {0, 6, 3, 9, 1, 7, 4, 10, 2, 8, 5, 11}) {
                        if (tried >= (ring > 60.0 ? 12 : 6)) break;
                        const double a = k * std::numbers::pi / 6;
                        const core::Vec3 from =
                            on_ground(*world, {target.x + std::cos(a) * ring, 0.0, target.z + std::sin(a) * ring});
                        if (!grid.walkable(from) || world->swim_floor_at(from.x, from.z)) continue;
                        ++tried;
                        if (starts.size() < 2) starts.push_back(from);
                        if (gets_there(from)) return std::pair{tried, true};
                    }
                }
                for (const core::Vec3& start : starts) {
                    for (const core::Vec3& stop : ridden_near(start, target)) {
                        if (gets_there(stop)) return std::pair{tried, true};
                    }
                }
                // Then jumped up onto a building's sill (or the porch in
                // front of it) within 150 m: a way from a start that ends at
                // the ledge's foot, and on from inside.
                if (!hops_read) {
                    hops = sill_hops(*world, planet.bake, &doors);
                    hops_read = true;
                }
                for (const SillHop& hop : hops) {
                    if (std::hypot(hop.foot.x - target.x, hop.foot.z - target.z) > 150) continue;
                    if (!gets_there(hop.inside)) continue;
                    for (const core::Vec3& start : starts) {
                        const std::vector<core::Vec3> way = grid.find_path(start, hop.foot);
                        if (way.empty()) continue;
                        const core::Vec3 end = way.back();
                        if (std::hypot(end.x - hop.foot.x, end.z - hop.foot.z) <= 1.0 &&
                            std::abs(end.y - hop.foot.y) <= 0.6) {
                            return std::pair{tried, true};
                        }
                    }
                }
                // Then from the open ground 12 m out from a building's door
                // within 300 m, as --caves walks in: a cave's deep room whose
                // mouth is farther off than the rings, which stand on the
                // hill over it (Karl Eckner, 255 m into the Darkwalker cave
                // by Theed; a way from the hill to its mouth, on the far
                // side, is longer than the search goes).
                std::vector<std::pair<double, core::Vec3>> near_doors;
                for (const core::Vec3& door : doors) {
                    const double d = std::hypot(door.x - target.x, door.z - target.z);
                    if (d <= 300) near_doors.push_back({d, door});
                }
                std::sort(near_doors.begin(), near_doors.end(),
                          [](const auto& a, const auto& b) { return a.first < b.first; });
                if (near_doors.size() > 4) near_doors.resize(4);
                for (const auto& [d, door] : near_doors) {
                    const core::Vec3 from = on_ground(*world, door);
                    if (!grid.walkable(from) || world->swim_floor_at(from.x, from.z)) continue;
                    ++tried;
                    if (gets_there(from)) return std::pair{tried, true};
                }
                return std::pair{tried, false};
            };
            if (placements) {
                // (Walked to from where players come into the nearest town,
                // onto its floor: to within 1.5 m, a meter up or down.)
                const auto from_town = [&](core::Vec3 to) {
                    const core::HubTown* town = start_for(to);
                    if (!town) return false;
                    const std::vector<core::Vec3> path = grid.find_path(arrival(*town), to);
                    return !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) <= 1.5 &&
                           std::abs(path.back().y - to.y) <= 1.0;
                };
                unreachable += audit_placements(*world, hub, planet.bake, grid,
                                                core::normalize_planet(hub.planet.empty() ? planet.name : hub.planet),
                                                from_town);
                continue;
            }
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
                        if (c == ' ' && map_walk && local.walkable(at)) {
                            c = at.y - world->terrain().height_at(at.x, at.z) > 1.5 ? '^' : '#';
                        } else if (c == ' ' && local.walkable(at)) {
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
                // Spots walked to, and those not (yet): one walked to from a
                // spot that was is reached too (a cave's far chamber, from
                // its near one: round it is only the mountain over it).
                struct Unwalked {
                    std::string line;
                    core::Vec3 at, feet, target;
                    bool has_height, used;
                    double spot_reach;
                    std::vector<core::Vec3> also;  // (check_spot's other spots in its reach)
                };
                // Where a way there may end: within the spot's reach (a use
                // step's radius, a camp's or lair's spread), on its floor if
                // it has a height; a used object with a height, as the
                // server allows, from 10 m under that height to 3 m over it
                // (Corellia's ryll crates, at Galaxies' heights, were 11 m
                // under our bunker's floors), not only on its floor (a
                // terminal 2.7 m over the floor of the Darkwalker cave by
                // Theed is used from that floor).
                const auto ends_at = [](const std::vector<core::Vec3>& path, core::Vec3 at, core::Vec3 feet,
                                        core::Vec3 target, bool has_height, bool used, double spot_reach) {
                    if (path.empty()) return false;
                    const core::Vec3 end = path.back();
                    return std::hypot(end.x - feet.x, end.z - feet.z) <= std::max(spot_reach, 1.5) &&
                           (!has_height || used || std::abs(end.y - target.y) <= 2.5) &&
                           (!has_height || !used || (end.y <= at.y + 3.0 && end.y >= at.y - 10.0));
                };
                std::vector<core::Vec3> walked_to;
                std::vector<Unwalked> unwalked;
                int spot_index = 0;  // (--part: every parts-th spot, from the part-th)
                const auto check_spot = [&](const std::string& what, core::Vec3 at, bool has_height, double spot_reach,
                                            bool used) {
                    if (!merge_files.empty() || (parts > 1 && spot_index++ % parts != part)) return;
                    ++checked;
                    // (--times: each spot that took a second or more, on stderr.)
                    struct Timed {
                        bool on;
                        const std::string& what;
                        std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
                        ~Timed() {
                            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
                            if (on && s >= 1.0) std::cerr << std::format("  [{:.1f} s] {}\n", s, what);
                        }
                    } timed{times, what};
                    core::Vec3 feet = has_height ? at : core::Vec3{at.x, 0, at.z};
                    feet = on_ground(*world, feet);
                    // (Just off a floor's edge on_ground falls back to the terrain,
                    // a cave's hilltop: keep its height, for the search round it.)
                    if (has_height && std::abs(feet.y - at.y) > 2.5) feet.y = at.y;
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
                                // (With a height, on its floor: off the floor's edge
                                // on_ground falls back to the terrain, a cave's hilltop.)
                                if (has_height && std::abs(p.y - at.y) > 2.5) continue;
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
                    // Else up to 3 other walkable spots in its reach (half and
                    // nine tenths of it out, spread round it), on its floor:
                    // what the grid's cell round one spot holds isn't what a
                    // player standing in reach of it has (the Emperor's throne
                    // room's floor, 2.5 m from him).
                    // With no height, the server asks only how far it is flat,
                    // so a floor under the top one counts too: up to 2 more spots
                    // on the floor a man's height over the terrain (the Warren's
                    // Access Panel, by its door in the hall, under its roof).
                    std::vector<core::Vec3> also;
                    const auto low_floor = [&](double x, double z) {
                        const double terrain = world->terrain().height_at(x, z);
                        const core::World::Ground g =
                            world->ground_at(x, z, terrain + 1.8 != 0.0 ? terrain + 1.8 : 1e-3, 0.5);
                        return core::Vec3{x, g.on_floor ? g.height : terrain, z};
                    };
                    size_t low = 0;
                    for (const double r : {0.0, spot_reach * 0.5, spot_reach * 0.9}) {
                        if (r > 0.0 && r < 1.0) continue;
                        for (const int k : {0, 4, 2, 6, 1, 5, 3, 7}) {
                            if (r == 0.0 && k != 0) break;
                            const double a = k * std::numbers::pi / 4;
                            const double x = feet.x + std::cos(a) * r, z = feet.z + std::sin(a) * r;
                            if (r > 0.0 && also.size() - low < 3) {
                                const core::Vec3 p = on_ground(*world, {x, has_height ? at.y : 0.0, z});
                                if ((!has_height || std::abs(p.y - at.y) <= 2.5) && grid.walkable(p) &&
                                    (has_height || !world->swim_floor_at(p.x, p.z)))
                                    also.push_back(p);
                            }
                            if (!has_height && low < 2) {
                                const core::Vec3 p = low_floor(x, z);
                                if (std::abs(p.y - on_ground(*world, {x, 0.0, z}).y) > 1.0 && grid.walkable(p) &&
                                    !world->swim_floor_at(p.x, p.z)) {
                                    also.push_back(p);
                                    ++low;
                                }
                            }
                        }
                    }
                    // Walked to from round it.
                    const auto [tried, in] = walk_in(
                        target,
                        [&](const std::vector<core::Vec3>& path) {
                            return ends_at(path, at, feet, target, has_height, used, spot_reach);
                        },
                        also);
                    if (in) {
                        walked_to.push_back(target);
                        return;
                    }
                    unwalked.push_back(
                        {std::format("  {} {} at {:.0f} {:.0f}{}",
                                     tried == 0 ? "NO WAY IN (nothing walkable round it)" : "SHUT IN", what, -at.x,
                                     at.z, has_height ? std::format(" (height {:.1f})", at.y) : ""),
                         at, feet, target, has_height, used, spot_reach, also});
                };
                // A race (raced on a speeder, which hovers over water): each
                // checkpoint's ring open to a speeder (race_ring: on walkable
                // ground or water, not up on a roof, a wall or a rock), and a
                // way on foot from each to the next that ends in its ring (a
                // speeder climbs no steeper; deep water a soldier swims, a
                // speeder skims), or on a rim over it, to drive off.
                const auto check_race = [&](const std::string& where, const core::QuestStep& step) {
                    core::Vec3 racer = race_ring(step.spots[0]).at;
                    for (size_t i = 0; i < step.spots.size(); ++i) {
                        ++checked;
                        const Ring ring = race_ring(step.spots[i]);
                        if (!ring.open) {
                            ++unreachable;
                            const double up = ring.at.y - world->terrain().height_at(ring.at.x, ring.at.z);
                            std::cout << std::format(
                                "  UNDRIVABLE {} checkpoint {} at {:.0f} {:.0f}: its ring is {}\n", where, i + 1,
                                -ring.at.x, ring.at.z,
                                up > 2.0 ? std::format("{:.0f} m up, on something not driven on (a roof, a wall, a rock)", up)
                                         : std::string("on ground too steep to drive"));
                        }
                        if (i + 1 >= step.spots.size()) continue;
                        // The leg: from where the racer is (the last leg's end,
                        // in its ring) to the next ring.
                        const Ring next = race_ring(step.spots[i + 1]);
                        const core::Vec3 to = next.at;
                        const std::vector<core::Vec3> path = grid.find_path(racer, to);
                        const core::Vec3 end = path.empty() ? racer : path.back();
                        const double short_by = std::hypot(end.x - to.x, end.z - to.z);
                        // Ending on a rim over the checkpoint: a speeder drives off
                        // and falls (hovering vehicles take no fall damage).
                        const double drop = end.y - to.y;
                        if (leg_ends_in(path, next, step.radius)) {
                            racer = end;
                        } else if (short_by > step.radius * 0.5 && drop > 5 && short_by < 2 * drop + 20) {
                            std::cout << std::format("  (drop) {} leg {}-{}: {:.0f} m down off the rim at {:.0f} {:.0f}\n",
                                                     where, i + 1, i + 2, drop, -end.x, end.z);
                            racer = to;
                        } else {
                            if (next.open) {  // (else said: undrivable)
                                ++unreachable;
                                std::cout << std::format(
                                    "  BLOCKED {} leg {}-{}: the way ends {:.0f} m off its ring, at {:.0f} {:.0f} ({:.0f} m {})\n",
                                    where, i + 1, i + 2, short_by, -end.x, end.z, std::abs(drop),
                                    drop >= 0 ? "above" : "below");
                            }
                            // (Near an undrivable ring, on from where the way
                            // got to: not from up on the wall or slope it's on.)
                            racer = short_by <= step.radius ? end : to;
                        }
                    }
                };
                for (const core::QuestDef& def : hub.quests.quests()) {
                    for (size_t s = 0; s < def.steps.size(); ++s) {
                        const core::QuestStep& step = def.steps[s];
                        if (!step.planet.empty() && step.planet != slug) continue;
                        if (step.planet.empty() && !def.planet.empty() && def.planet != slug) continue;
                        const std::string where = std::format("{} step {}", def.id, s + 1);
                        if (races_only && step.kind != core::QuestStepKind::race) continue;
                        if (step.kind == core::QuestStepKind::use) {
                            for (size_t i = 0; i < step.spots.size(); ++i) {
                                check_spot(std::format("{} ({})", where, core::QuestBook::object_name(step, int(i))),
                                           step.spots[i], step.spot_heights, std::max(step.radius, 2.0), true);
                            }
                        } else if (step.kind == core::QuestStepKind::go_to && step.where) {
                            // (Anywhere within its radius, across, finishes it:
                            // QuestBook's flat_distance. Blueleaf Temple's
                            // middle, 100 m, is inside its solid core.)
                            check_spot(where + " (go to)", *step.where, false, step.radius, false);
                        } else if (step.kind == core::QuestStepKind::race) {
                            if (merge_files.empty() && part == 0) check_race(where, step);
                        }
                    }
                }
                if (hub.spawns && !races_only) {
                    for (const core::CampSpawn& camp : hub.spawns->camps) {
                        const core::Vec3 at{camp.position.x, camp.height.value_or(0.0), camp.position.z};
                        check_spot("camp " + camp.name, at, camp.height.has_value(), std::min(camp.radius, 15.0),
                                   false);
                    }
                    for (const core::LairSpawn& lair : hub.spawns->lairs) {
                        const core::Vec3 at{lair.position.x, lair.height.value_or(0.0), lair.position.z};
                        check_spot("lair of " + lair.type_id, at, lair.height.has_value(),
                                   std::min(lair.radius, 15.0), false);
                    }
                    // Boss fights (docs/DUNGEONS.md, E2): each room, and each boss's spot in reach.
                    for (const core::EncounterConfig& e : hub.spawns->encounters) {
                        check_spot("encounter " + e.name, e.center, e.has_height, std::min(e.radius, 15.0), false);
                        for (const core::EncounterBoss& b : e.bosses) {
                            check_spot(std::format("encounter {} (boss {})", e.name, b.type), b.at, b.has_height,
                                       4.0, false);
                        }
                    }
                }
                // Panels alone out in the country (docs/DUNGEONS.md: a container,
                // a console, a switch; the Corvette's documents), used as quest
                // objects are: within 4 m.
                if (!races_only) {
                    for (const core::MapGate& gate : hub.gates) {
                        if (!gate.has_panel || !gate.panel_alone() || gate.forge) continue;
                        const bool has_height = !std::isnan(gate.panel.y);
                        check_spot("panel " + gate.name, {gate.panel.x, has_height ? gate.panel.y : 0.0, gate.panel.z},
                                   has_height, 4.0, true);
                    }
                    // The people the planet's quests send players to (givers, a
                    // step's Npc: the Corvette's givers and pilots), talked to from
                    // within 3 m. A person's height of 0 is none (floor_reach).
                    std::set<std::string> people_seen;
                    const auto check_person = [&](const std::string& name, const std::string& planet,
                                                  const std::string& quest) {
                        if (name.empty() || (!planet.empty() && planet != slug) || !people_seen.insert(name).second) {
                            return;
                        }
                        for (const core::HubPerson& p : hub.people) {
                            if (p.name != name) continue;
                            check_spot(std::format("person {} ({})", name, quest), p.position, p.position.y != 0.0,
                                       3.0, true);
                            break;
                        }
                    };
                    for (const core::QuestDef& def : hub.quests.quests()) {
                        check_person(def.giver, def.planet, def.id);
                        for (const core::QuestStep& step : def.steps) {
                            if (!core::QuestBook::instance_of(def, int(&step - def.steps.data())).empty()) continue;
                            check_person(step.npc, step.planet.empty() ? def.planet : step.planet, def.id);
                        }
                    }
                }
                // --part: what this share walked to and didn't, for --merge
                // (each spot's numbers as read back, its line last).
                if (parts > 1) {
                    for (const core::Vec3& w : walked_to) std::cout << std::format("  @WALKED {} {} {}\n", w.x, w.y, w.z);
                    for (const Unwalked& u : unwalked) {
                        std::string also;
                        for (const core::Vec3& a : u.also) also += std::format(" {} {} {}", a.x, a.y, a.z);
                        std::cout << std::format("  @UNWALKED {} {} {} {} {} {} {} {} {} {} {} {} {}{} |{}\n",
                                                 int(u.has_height), int(u.used), u.spot_reach, u.at.x, u.at.y, u.at.z,
                                                 u.feet.x, u.feet.y, u.feet.z, u.target.x, u.target.y, u.target.z,
                                                 u.also.size(), also, u.line);
                    }
                    std::cout << std::format("  {} spots checked (part {}/{})\n", checked, part, parts);
                    if (!races_only && part == 0) unreachable += audit_quest_floors(*world, hub, slug, planet.bake);
                    continue;
                }
                // --merge: the parts' (all of this planet's spots), read back.
                for (const std::string& file : merge_files) {
                    std::ifstream in(file);
                    if (!in) throw std::runtime_error("--merge: no " + file);
                    for (std::string line; std::getline(in, line);) {
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        std::istringstream words(line);
                        std::string tag;
                        words >> tag;
                        if (tag == "@WALKED") {
                            core::Vec3 w;
                            words >> w.x >> w.y >> w.z;
                            walked_to.push_back(w);
                        } else if (tag == "@UNWALKED") {
                            Unwalked u;
                            int has_height = 0, used = 0;
                            size_t n = 0;
                            words >> has_height >> used >> u.spot_reach >> u.at.x >> u.at.y >> u.at.z >> u.feet.x >>
                                u.feet.y >> u.feet.z >> u.target.x >> u.target.y >> u.target.z >> n;
                            u.has_height = has_height != 0;
                            u.used = used != 0;
                            for (size_t k = 0; k < n; ++k) {
                                core::Vec3 a;
                                words >> a.x >> a.y >> a.z;
                                u.also.push_back(a);
                            }
                            const size_t bar = line.find('|');
                            if (!words || bar == std::string::npos) throw std::runtime_error("--merge: can't read " + line);
                            u.line = line.substr(bar + 1);
                            unwalked.push_back(std::move(u));
                        }
                    }
                }
                // Then from the spots walked to, the nearest few within 250 m
                // (a meter of height counting as two across: in a cave under a
                // hill, the hillside over a room isn't near it), until no more
                // are reached.
                const auto spread_from = std::chrono::steady_clock::now();
                const size_t unwalked_first = unwalked.size();
                for (bool more = true; more;) {
                    more = false;
                    for (auto it = unwalked.begin(); it != unwalked.end();) {
                        std::vector<std::pair<double, core::Vec3>> near;
                        for (const core::Vec3& w : walked_to) {
                            const double d = std::hypot(w.x - it->target.x, w.z - it->target.z);
                            if (d <= 250.0) near.push_back({d + 2 * std::abs(w.y - it->target.y), w});
                        }
                        std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                        if (near.size() > 8) near.resize(8);
                        bool in = false;
                        for (size_t n = 0; n < near.size(); ++n) {
                            const core::Vec3 from = near[n].second;
                            if (ends_at(grid.find_path(from, it->target), it->at, it->feet, it->target,
                                        it->has_height, it->used, it->spot_reach)) {
                                in = true;
                                break;
                            }
                            // (Its other spots from the nearest three only.)
                            if (n >= 3) continue;
                            for (const core::Vec3& other : it->also) {
                                in = in || ends_at(grid.find_path(from, other), it->at, it->feet, it->target,
                                                   it->has_height, it->used, it->spot_reach);
                            }
                            if (in) break;
                        }
                        if (in) {
                            walked_to.push_back(it->target);
                            it = unwalked.erase(it);
                            more = true;
                        } else {
                            ++it;
                        }
                    }
                }
                if (times) {
                    std::cerr << std::format("  [{:.1f} s] {} spots not walked to in from round them, from those walked to\n",
                                             std::chrono::duration<double>(std::chrono::steady_clock::now() - spread_from).count(),
                                             unwalked_first);
                }
                for (const Unwalked& u : unwalked) {
                    ++unreachable;
                    std::cout << u.line << '\n';
                }
                std::cout << std::format("  {} spots checked\n", checked);
                if (!races_only && merge_files.empty()) unreachable += audit_quest_floors(*world, hub, slug, planet.bake);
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
                // Out in the country, past its town's area (Boss Nass at the
                // Gungan ruins, kept in Moenia's file 3.5 km off): walked to
                // from round it, as a quest's spot is; a way from town is
                // longer than the search goes.
                if (std::hypot(at.x - town->center.x, at.z - town->center.z) > town->radius) {
                    const auto [tried, in] = walk_in(at, [&](const std::vector<core::Vec3>& path) {
                        return !path.empty() &&
                               std::hypot(path.back().x - at.x, path.back().z - at.z) <= std::max(reach, use_range) &&
                               std::abs(path.back().y - at.y) <= 2.5;
                    });
                    if (in) return;
                    ++unreachable;
                    std::cout << std::format("  UNREACHABLE {} at {:.0f} {:.0f} (out in the country, {} m from {}): "
                                             "{}\n",
                                             what, -at.x, at.z,
                                             int(std::hypot(at.x - town->center.x, at.z - town->center.z)),
                                             town->name, tried == 0 ? "nothing walkable round it" : "shut in");
                    return;
                }
                const core::Vec3 from = arrival(*town);
                const std::vector<core::Vec3> path = grid.find_path(from, at);
                const core::Vec3 end = path.empty() ? from : path.back();
                const double off = std::hypot(end.x - at.x, end.z - at.z);
                // Where the way there ends within the use range (flat, as
                // the server checks) it's used from there: Bela Vistal's
                // artisan terminal from 1.9 m off on its platform.
                const auto ends_in_range = [&](const std::vector<core::Vec3>& way) {
                    if (way.empty()) return false;
                    const core::Vec3 last = way.back();
                    return std::hypot(last.x - at.x, last.z - at.z) <= std::max(reach, use_range) &&
                           std::abs(last.y - at.y) <= 2.5;
                };
                // Else, 16 ways round a terminal, the farthest walkable spot
                // in its use range on its floor, walked to all the way.
                const auto used_from = [&](core::Vec3 source) {
                    if (use_range <= reach) return false;
                    for (int k = 0; k < 16; ++k) {
                        const double a = k * std::numbers::pi / 8;
                        std::optional<core::Vec3> spot;
                        for (double r = use_range; r >= 0.5 && !spot; r -= 0.5) {
                            const core::Vec3 p =
                                on_ground(*world, {at.x + std::cos(a) * r, at.y, at.z + std::sin(a) * r});
                            if (std::abs(p.y - at.y) <= 2.5 && grid.walkable(p)) spot = p;
                        }
                        if (spot && walked(source, *spot)) return true;
                    }
                    return false;
                };
                if (ends_in_range(path) || used_from(from)) return;
                for (const core::Vec3& stop : ridden_near(from, at)) {
                    if (ends_in_range(grid.find_path(stop, at)) || used_from(stop)) return;
                }
                {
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
        // --objects, the instances' too (what's drawn aboard each).
        if (objects) {
            for (const core::InstanceConfig& instance : galaxy.instances) {
                if (!only.empty() && !same_name(only, instance.id) && !same_name(only, instance.name)) continue;
                const core::HubConfig hub = core::load_hub(instance.hub);
                std::cout << std::format("Instance {} ({}):\n", instance.id, hub.name);
                unreachable += audit_objects(hub, instance.bake, instance.stem(), instance.id);
            }
        }
        // --indoor-camps, the instances' too (the corvette's, the heroics').
        if (indoor_camps) {
            for (const core::InstanceConfig& instance : galaxy.instances) {
                if (!only.empty() && !same_name(only, instance.id) && !same_name(only, instance.name)) continue;
                const core::HubConfig hub = core::load_hub(instance.hub);
                const auto world = core::load_world(instance.bake);
                std::cout << std::format("Instance {} ({}):\n", instance.id, hub.name);
                unreachable += audit_indoor_camps(*world, hub);
            }
        }
        // --caves, the instances too (galaxy.ini's [instance]s: the heroics'
        // temples and forts, the corvette): what each one's hub places in
        // them (its foes, its way out's panels), walked to from where its
        // players arrive. (Not with --planet, but one naming the instance,
        // by id or name.)
        if (caves) {
            for (const core::InstanceConfig& instance : galaxy.instances) {
                if (!only.empty() && !same_name(only, instance.id) && !same_name(only, instance.name)) continue;
                const core::HubConfig hub = core::load_hub(instance.hub);
                const auto world = core::load_world(instance.bake);
                std::cout << std::format("Instance {} ({}):\n", instance.id, hub.name);
                std::vector<core::Vec3> arrivals;
                if (instance.arrival) arrivals.push_back(*instance.arrival);
                if (hub.spawn) arrivals.push_back(*hub.spawn);
                core::HubConfig placed = hub;
                if (placed.spawns) {  // (its panels: switches, consoles, containers, its way out)
                    for (const core::MapGate& gate : hub.gates) {
                        if (!gate.has_panel || std::isnan(gate.panel.y)) continue;
                        core::EncounterConfig panel;
                        panel.name = "panel " + gate.name;
                        panel.center = gate.panel;
                        panel.has_height = true;
                        placed.spawns->encounters.push_back(panel);
                    }
                }
                core::Battlefield field;
                field.name = hub.name + " audit";
                core::NavGrid::Settings settings;
                settings.max_expansions = 2'000'000;
                settings.clearance = clearance;
                const core::NavGrid grid(*world, field, core::MoveParams{}, settings);
                core::NavGrid::Settings steep_settings = settings;
                steep_settings.slope_margin = 0;
                const core::NavGrid steep(*world, field, core::MoveParams{}, steep_settings);
                unreachable += audit_caves(*world, placed, instance.bake, grid, "", &arrivals, &steep);
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "swbfo_hub_audit: " << e.what() << '\n';
        return 2;
    }
    std::cout << (kills     ? std::format("{} to look at\n", unreachable)
                  : objects ? std::format("{} quest objects to fix\n", unreachable)
                            : std::format("{} unreachable\n", unreachable));
    return unreachable > 0 ? 1 : 0;
}
