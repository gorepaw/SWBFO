// Player structures on a planet (docs/HOUSING.md): placed and taken away,
// put into the world (their collision, their flattened ground, the trees
// and rocks they clear), saved (StructureStore) and sent to every player as
// StructureSync. An admin's /place, /unplace and /deed; a player's deed
// (StructurePlaceRequest), under placement's rules and their lots; a
// construction site standing for its type's BuildSeconds before the
// structure does. docs/HOUSING.md, Placement overhaul: a house moved by its
// owner, decor and all; a Game Master's structures built without deeds,
// under looser rules, at any angle, and anyone's moved or packed up.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>
#include <numbers>
#include <optional>
#include <format>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double admin_gap = 1.0;      // meters kept between an admin's structure and another's ground
constexpr double unplace_reach = 5.0;  // meters from a structure's ground /unplace finds it
constexpr double place_reach = 64.0;   // meters from its owner a deed's structure may go up
constexpr double builder_reach = 300.0;  // ... a Game Master's (docs/HOUSING.md, Placement overhaul)
constexpr double standing_margin = 1.0;  // meters round a structure's ground nobody may stand in as it goes up

double snap_float(double v) { return double(float(v)); }  // as StructureSync carries it

// A yaw in [0, 2 pi), as a float: what StructureSync carries, so the server's
// collision is every client's.
double snap_yaw(double yaw) {
    const double turn = 2 * std::numbers::pi;
    double y = std::fmod(yaw, turn);
    if (y < 0) y += turn;
    return snap_float(y);
}

} // namespace

void GameServer::set_structure_book(std::shared_ptr<const StructureBook> book) {
    config_.structures = std::move(book);
    structures_.clear();
    if (!config_.structures) return;
    StructureStore* store = structure_store();
    if (store == nullptr) return;
    // The planet's saved structures, back where they stood.
    try {
        for (const StructureRecord& r : store->list_structures(config_.planet)) {
            const int type = config_.structures->index_of(r.type);
            if (type < 0) {
                say(std::format("structure {}: no type {} in structures.ini; left in the store", r.placed.id, r.type));
                continue;
            }
            PlacedStructure s = r.placed;
            s.type = type;
            s.placement.yaw = snap_yaw(s.placement.yaw);  // (as StructureSync carries it)
            structures_.push_back(std::move(s));
        }
    } catch (const std::exception& error) {
        say(std::format("structures load error: {}", error.what()));
    }
    if (!structures_.empty()) {
        say(std::format("{} structure(s) standing on {}", structures_.size(),
                        config_.planet.empty() ? "this world" : config_.planet));
        structures_changed();
    }
    load_decor();
    load_cities();
}

std::vector<PlacementKeepout> GameServer::placement_keepouts() const {
    std::vector<PlacementKeepout> out = keepouts_;
    for (const TownArea& town : towns_) out.push_back({town.name, town.center, town.radius + town_keepout_margin});
    for (const net::Vendor& v : vendors_) {
        if (v.kind == "travel" || v.kind == "travel_offworld") out.push_back({v.name, v.position, site_keepout});
    }
    const std::vector<PlacementKeepout>& sites = site_keepouts();
    out.insert(out.end(), sites.begin(), sites.end());
    return out;
}

const std::vector<PlacementKeepout>& GameServer::site_keepouts() const {
    // Made again when what it's made of changes (a town's shuttleport's
    // service added, the hub's lists set after a placement was asked).
    const size_t made_of = towns_.size() + quest_npcs_.size() * 3 + vendors_.size() * 5 + mission_terminals_.size() * 7 +
                           workbenches_.size() * 11 + recruiters_.size() * 13 + quartermasters_.size() * 17 +
                           gates_.size() * 19 + zones_.size() * 23 + (quest_book_ ? quest_book_->quests().size() * 29 : 0);
    if (site_keepouts_ && site_keepouts_made_of_ == made_of) return *site_keepouts_;
    site_keepouts_made_of_ = made_of;
    std::vector<PlacementKeepout> out;
    // Within a town's keepout already: left to it.
    const auto in_town = [&](Vec3 p) {
        return std::any_of(towns_.begin(), towns_.end(), [&](const TownArea& t) {
            return std::hypot(p.x - t.center.x, p.z - t.center.z) <= t.radius + town_keepout_margin;
        });
    };
    const auto point = [&](const std::string& name, Vec3 p, double radius) {
        if (!in_town(p)) out.push_back({name, p, radius});
    };
    for (const net::QuestNpc& n : quest_npcs_) point(n.name, n.position, point_keepout);
    for (const net::Vendor& v : vendors_) point(v.name, v.position, point_keepout);
    for (const net::MissionTerminal& m : mission_terminals_) point(m.name, m.position, point_keepout);
    for (const net::Workbench& w : workbenches_) point(w.name, w.position, point_keepout);
    for (const net::Recruiter& r : recruiters_) point(r.name, r.position, point_keepout);
    for (const net::Quartermaster& q : quartermasters_) point(q.name, q.position, point_keepout);
    for (const MapGate& g : gates_) {
        point(g.name, (g.from + g.to) * 0.5, point_keepout);
        point(g.name, g.outside, point_keepout);
    }
    for (const MapZone& z : zones_) {
        const Vec3 middle{(z.min_x + z.max_x) / 2, 0, (z.min_z + z.max_z) / 2};
        out.push_back({z.name, middle, std::hypot(z.max_x - z.min_x, z.max_z - z.min_z) / 2 + point_keepout});
    }
    // Where quests send players on this planet: a step's place and its objects.
    if (quest_book_ != nullptr) {
        for (const QuestDef& def : quest_book_->quests()) {
            for (const QuestStep& step : def.steps) {
                const std::string& planet = step.planet.empty() ? def.planet : step.planet;
                if (!planet.empty() && !quest_book_->planet().empty() && planet != quest_book_->planet()) continue;
                const std::string name = def.title.empty() ? std::string("a quest's goal") : def.title + "'s goal";
                if (step.where) point(name, *step.where, step.radius + point_keepout);
                for (const Vec3& spot : step.spots) point(name, spot, point_keepout);
            }
        }
    }
    site_keepouts_ = std::move(out);
    return *site_keepouts_;
}

std::optional<Vec3> GameServer::someone_on(const StructureBox& box, double margin, uint32_t except) const {
    for (const Client& c : clients_) {
        if (c.bot || c.entity == except || c.life != Life::alive) continue;
        const Vec3 p = c.state.position;
        if (p.x > box.min_x - margin && p.x < box.max_x + margin && p.z > box.min_z - margin &&
            p.z < box.max_z + margin) {
            return p;
        }
    }
    return std::nullopt;
}

PlacementProblem GameServer::placement_problem_for(const StructureType& t, const Placement& placement,
                                                   uint64_t ignore, bool builder, uint32_t placer) const {
    PlacementProblem problem =
        builder ? placement_problem(*config_.structures, t, placement, world_, structures_, {}, builder_rules, ignore)
                : placement_problem(*config_.structures, t, placement, world_, structures_, placement_keepouts(), {},
                                    ignore);
    if (problem) return problem;
    // Nobody else shut in its walls as it goes up (its placer walks out of
    // them: walls let anyone inside walk out). A city ship's are in the air.
    if (t.hover > 0) return {};
    if (const auto who = someone_on(structure_box(t, placement), standing_margin, placer)) {
        return {"someone is standing there", *who, 0};
    }
    return {};
}

int64_t GameServer::unix_now() const {
    if (unix_clock_) return unix_clock_();
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

Placement GameServer::ground_placement(Vec3 at, int quarter) const {
    return ground_placement_yaw(at, structure_yaw(quarter));
}

Placement GameServer::ground_placement_yaw(Vec3 at, double yaw) const {
    // On the ground at its origin (Galaxies flattens to it), as floats: as
    // every client will have it.
    const Vec3 p{snap_float(at.x), 0, snap_float(at.z)};
    return {{p.x, snap_float(world_.terrain().height_at(p.x, p.z)), p.z}, snap_yaw(yaw)};
}

int GameServer::lots_of(uint64_t owner) const {
    if (!config_.structures || owner == 0) return 0;
    const StructureBook& book = *config_.structures;
    if (StructureStore* store = structure_store()) {
        int lots = 0;
        for (const StructureRecord& r : store->list_owned(owner)) {
            const StructureType* t = book.find(r.type);
            if (t != nullptr && t->kind != StructureKind::civic) lots += t->lots;
        }
        return lots;
    }
    return lots_used(book, structures_, owner);
}

bool GameServer::locked_to(const PlacedStructure& s, const std::string& name) const {
    if (s.owner == 0) return false;  // an admin's: open
    if (s.state == StructureState::condemned) return true;
    if (name == s.owner_name || std::find(s.admins.begin(), s.admins.end(), name) != s.admins.end()) return false;
    if (std::find(s.bans.begin(), s.bans.end(), name) != s.bans.end()) return true;
    if (city_banning(s.placement.position, 0, name) != nullptr) return true;  // its city's ban (H8d)
    if (s.is_public) return false;
    return std::find(s.entry.begin(), s.entry.end(), name) == s.entry.end();
}

void GameServer::refresh_locks(Client& client) const {
    if (client.locks_rev == structures_rev_) return;
    client.locks_rev = structures_rev_;
    client.locked_structures.clear();
    for (const PlacedStructure& s : structures_) {
        if (locked_to(s, client.name)) client.locked_structures.push_back(s.id);
    }
    for (size_t i = 0; i < gates_.size(); ++i) {
        if (!gates_[i].panel_alone() && gate_shut_to(i, client.name)) client.locked_structures.push_back(gate_id(i));
    }
}

void GameServer::save_structure(const PlacedStructure& s) {
    if (s.town) return;  // (put up again at each start)
    StructureStore* store = structure_store();
    if (store == nullptr || !config_.structures) return;
    try {
        store->save_structure({config_.planet, config_.structures->types()[size_t(s.type)].id, s});
    } catch (const std::exception& error) {
        say(std::format("structure {} save error: {}", s.id, error.what()));
    }
}

uint64_t GameServer::place_structure(int type, Vec3 at, int quarter, std::string* refusal) {
    const auto refuse = [&](const std::string& why) -> uint64_t {
        if (refusal) *refusal = why;
        return 0;
    };
    if (!config_.structures) return refuse("this server has no structures");
    const StructureBook& book = *config_.structures;
    if (type < 0 || size_t(type) >= book.types().size()) return refuse("no such structure");
    const StructureType& t = book.types()[size_t(type)];
    if (!t.exported) return refuse(t.id + " hasn't been exported (tools/assets/rebuild_imported_assets.py)");
    if (structures_.size() >= net::max_structures_synced) return refuse("this planet holds no more structures");
    PlacedStructure placed;
    placed.type = type;
    placed.placement = ground_placement(at, quarter);  // (snapped: as StructureSync carries it)
    const StructureBox box = structure_box(t, placed.placement);
    for (const PlacedStructure& other : structures_) {
        const StructureType& o = book.types()[size_t(other.type)];
        if (box.overlaps(structure_box(o, other.placement), admin_gap)) {
            return refuse(std::format("too close to another structure ({})", o.name));
        }
    }
    if (world_.near_structure(placed.placement.position, 2.0)) {
        return refuse("there's a building there");
    }
    placed.placed_at = placed.ready_at = placed.accrued_at = unix_now();
    placed.installation.harvested_at = placed.placed_at;
    if (StructureStore* store = structure_store()) {
        try {
            placed.id = store->create_structure({config_.planet, t.id, placed}).placed.id;
        } catch (const std::exception& error) {
            return refuse(std::string("it couldn't be saved: ") + error.what());
        }
    } else {
        placed.id = next_structure_id_++;
    }
    structures_.push_back(placed);
    structures_changed();
    say(std::format("structure {} ({}) placed at {:.1f} {:.1f} {:.1f}", placed.id, t.id, placed.placement.position.x,
                    placed.placement.position.y, placed.placement.position.z));
    return placed.id;
}

uint64_t GameServer::add_town_structure(const std::string& type_id, const Placement& placement,
                                        const std::string& town, std::string* refusal) {
    const auto refuse = [&](const std::string& why) -> uint64_t {
        if (refusal) *refusal = why;
        return 0;
    };
    if (!config_.structures) return refuse("this server has no structures");
    const StructureBook& book = *config_.structures;
    const int type = book.index_of(type_id);
    if (type < 0) return refuse("no structure " + type_id);
    const StructureType& t = book.types()[size_t(type)];
    if (!t.exported) return refuse(t.id + " hasn't been exported (tools/assets/rebuild_imported_assets.py)");
    if (structures_.size() >= net::max_structures_synced) return refuse("this planet holds no more structures");
    PlacedStructure placed;
    placed.id = town_structure_ids + next_town_structure_++;
    placed.type = type;
    placed.placement = placement;
    placed.is_public = true;
    placed.town = true;
    placed.name = town + (t.function == "shuttleport" ? " Shuttleport" : "");
    placed.placed_at = placed.ready_at = placed.accrued_at = unix_now();
    structures_.push_back(placed);
    structures_changed();
    // Its service, as a town's own: a shuttleport's travel terminal on the
    // planet's shuttle network (Detail: its town, as a town's shuttleport's).
    if (const CivicService svc = civic_service(t.function); !svc.kind.empty()) {
        const auto [at, reach] = civic_spot(t, placed);
        net::Vendor v;
        v.kind = svc.kind;
        v.name = town + " " + svc.name;
        v.position = at;
        v.radius = reach;
        if (svc.kind == "travel") v.detail = town;
        vendors_.insert(vendors_.begin() + std::ptrdiff_t(town_vendors_), std::move(v));
        ++town_vendors_;
    }
    say(std::format("{}'s {} put up at {:.1f} {:.1f} {:.1f}", town, t.id, placement.position.x, placement.position.y,
                    placement.position.z));
    return placed.id;
}

std::optional<Placement> GameServer::town_structure_spot(const std::string& type_id, Vec3 wanted, double reach,
                                                         const std::vector<std::pair<Vec3, double>>& clear_of) const {
    if (!config_.structures) return std::nullopt;
    const StructureBook& book = *config_.structures;
    const int type = book.index_of(type_id);
    if (type < 0) return std::nullopt;
    const StructureType& t = book.types()[size_t(type)];
    // A player's structure's rules for its ground and room, without the
    // keepouts (it stands in a town, as no player's may).
    const auto fits = [&](const Placement& placement, const PlacementRules& rules) {
        if (!check_placement(book, t, placement, world_, structures_, keepouts_, rules).empty()) return false;
        const StructureBox box = structure_box(t, placement);
        for (double x = box.min_x; x <= box.max_x + 1e-6; x += 3) {
            for (double z = box.min_z; z <= box.max_z + 1e-6; z += 3) {
                const Vec3 p{x, world_.terrain().height_at(x, z), z};
                if (world_.near_structure(p, 1.5)) return false;
                if (world_.floor_between(x, z, p.y + 0.5, p.y + 30)) return false;  // (under an arch or a roof)
            }
        }
        const double half = std::hypot(box.max_x - box.min_x, box.max_z - box.min_z) * 0.5;
        const Vec3 middle{(box.min_x + box.max_x) * 0.5, 0, (box.min_z + box.max_z) * 0.5};
        for (const ShipPad& pad : world_hangar_.pads) {
            if (std::hypot(pad.position.x - middle.x, pad.position.z - middle.z) < pad.radius + half + 4) return false;
        }
        for (const auto& [at, radius] : clear_of) {
            if (std::hypot(at.x - middle.x, at.z - middle.z) < radius + half) return false;
        }
        return true;
    };
    // Spots on rings 6 m apart, nearest first, four ways round each.
    const auto each_spot = [&](const auto& visit) {
        for (double r = 0; r <= reach; r += 6) {
            const int steps = r == 0 ? 1 : std::max(8, int(2 * std::numbers::pi * r / 6));
            for (int k = 0; k < steps; ++k) {
                const double a = k * (2 * std::numbers::pi / steps);
                const Vec3 at{wanted.x + std::cos(a) * r, 0, wanted.z + std::sin(a) * r};
                for (int quarter = 0; quarter < 4; ++quarter) {
                    if (visit(ground_placement(at, quarter))) return true;
                }
            }
        }
        return false;
    };
    PlacementRules player_rules;
    player_rules.whole_footprint = false;  // (as towns' structures were fitted: their spots stay)
    std::optional<Placement> found;
    if (each_spot([&](const Placement& placement) {
            if (!fits(placement, player_rules)) return false;
            found = placement;
            return true;
        })) {
        return found;
    }
    // None as even as a player's must be (Wayfar, among dunes: its evenest
    // open ground in reach varies 7.6 m): the evenest that's otherwise open,
    // up to town_structure_max_rise, its ground flattened to halfway between
    // its lowest and highest (dug in on one side, built up on the other).
    PlacementRules rough = player_rules;
    rough.max_rise = town_structure_max_rise;
    double least = rough.max_rise + 1e-9;
    each_spot([&](const Placement& placement) {
        if (!fits(placement, rough)) return false;
        const StructureBox box = structure_box(t, placement);
        double low = 1e300, high = -1e300;
        for (double x = box.min_x; x <= box.max_x + 1e-6; x += 2) {
            for (double z = box.min_z; z <= box.max_z + 1e-6; z += 2) {
                const double h = world_.terrain().height_at(x, z);
                low = std::min(low, h), high = std::max(high, h);
            }
        }
        if (high - low < least) {
            least = high - low;
            found = placement;
            found->position.y = snap_float((low + high) * 0.5);
        }
        return false;
    });
    return found;
}

net::StructurePlaceReply GameServer::place_request(Client& client, const net::StructurePlaceRequest& request) {
    net::StructurePlaceReply reply;
    reply.serial = request.serial;
    PlacementProblem problem;
    // A Game Master's reach and angles, but for a deed: a deed's rules are a
    // player's, whoever places it (a Game Master builds with /build).
    const bool builder = builds_freely(client) && request.item_id == 0;
    if (!config_.structures || config_.structures->types().empty()) {
        problem.why = "structures can't be placed here";
    } else if (conquest_) {
        problem.why = "not in a battle";
    } else if (client.life != Life::alive) {
        problem.why = "not while you're down";
    } else if (const Vec3 me = client.state.position;
               std::hypot(request.position.x - me.x, request.position.z - me.z) >
               (builder ? builder_reach : place_reach)) {
        problem.why = "too far from you";
    } else {
        // A player's turns by quarters (Galaxies' footprints are grids); a
        // Game Master's at any angle.
        const double yaw = builder ? double(request.yaw) : structure_yaw(structure_quarter(request.yaw));
        const Placement placement = ground_placement_yaw(request.position, yaw);
        if (request.move != 0) {
            problem = move_structure(client, request.move, placement, request.check_only);
        } else if (request.item_id != 0) {
            problem = place_from_deed(client, request.item_id, placement, request.check_only);
        } else {
            problem = build_structure(client, request.type, request.owner, placement, request.check_only);
        }
    }
    reply.ok = !problem;
    reply.placed = reply.ok && !request.check_only;
    reply.reason = problem.why;
    if (problem.at) {
        reply.has_blocker = true;
        reply.blocker = *problem.at;
        reply.blocker_radius = float(problem.radius);
    }
    return reply;
}

PlacementProblem GameServer::place_from_deed(Client& client, uint64_t item_id, const Placement& ground,
                                             bool check_only) {
    const auto no = [](std::string why) { return PlacementProblem{std::move(why), std::nullopt, 0}; };
    if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        return no("structures need a saved character");
    }
    const auto item = std::find_if(client.items.begin(), client.items.end(),
                                   [&](const ItemInstance& inst) { return inst.id == item_id; });
    if (item == client.items.end()) return no("you don't have that deed");
    const ItemDef* def = config_.catalog->find(item->def_id);
    if (def == nullptr || def->kind != ItemKind::deed) return no("that isn't a deed");
    const StructureBook& book = *config_.structures;
    const int type = book.index_of(def->deed);
    if (type < 0) return no("that deed's structure isn't known here");
    const StructureType& t = book.types()[size_t(type)];
    const Placement placement = floated(t, ground);  // (a city ship's in the air)
    // A city hall founds a city (H8a); its mayor puts up the other civic
    // buildings (H8b).
    const bool civic = t.kind == StructureKind::civic;
    const bool hall = civic && t.function == "city_hall";
    const int used = lots_of(client.character);
    if (used + t.lots > character_lots) {
        return no(std::format("it takes {} lot{}; you have {} of {} left", t.lots, t.lots == 1 ? "" : "s",
                              character_lots - used, character_lots));
    }
    // A deed's rules are a player's, whoever places it (a Game Master builds
    // with /build).
    if (PlacementProblem problem = placement_problem_for(t, placement, 0, false, client.entity)) return problem;
    if (hall) {
        if (std::string why = city_founding_problem(client, placement); !why.empty()) return no(why);
    } else if (civic) {
        if (std::string why = civic_placement_problem(client, t, placement); !why.empty()) return no(why);
    } else if (std::string why = zoning_problem(client, placement.position); !why.empty()) {
        return no(why);  // a zoned city's (H8e)
    }
    if (check_only) return {};

    // Up it goes: the deed spent, its construction site standing.
    const ItemInstance deed = *item;
    const bool spent = deed.quantity > 1 ? store_->update_item_quantity(deed.id, deed.quantity - 1)
                                         : store_->remove_item(deed.id);
    if (!spent) return no("the deed couldn't be used");
    PlacedStructure placed;
    placed.type = type;
    placed.placement = placement;
    placed.owner = client.character;
    placed.owner_name = client.name;
    placed.state = StructureState::building;
    placed.deed = def->id;
    placed.grade = int(deed.grade);
    placed.marks = deed.color_json == "{}" ? std::string() : deed.color_json;  // its maker's perks (structure_mark)
    placed.placed_at = placed.accrued_at = unix_now();
    placed.installation.harvested_at = placed.placed_at;
    placed.ready_at = placed.placed_at + int64_t(std::ceil(std::max(0.0, t.build_seconds)));
    if (StructureStore* store = structure_store()) {
        try {
            placed.id = store->create_structure({config_.planet, t.id, placed}).placed.id;
        } catch (const std::exception& error) {
            store_->grant_item(deed);  // given back
            say(std::format("structure save error: {}", error.what()));
            return no("it couldn't be saved");
        }
    } else {
        placed.id = next_structure_id_++;
    }
    structures_.push_back(placed);
    structures_changed();
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    say(std::format("{} placed structure {} ({}) at {:.1f} {:.1f} {:.1f}", client.name, placed.id, t.id,
                    placement.position.x, placement.position.y, placement.position.z));
    if (civic) {
        notify(client.entity, std::format("Your {} is going up (it takes none of your lots)", t.name));
    } else {
        notify(client.entity, std::format("Your {} is going up: {} lot{} of your {} used", t.name, used + t.lots,
                                          used + t.lots == 1 ? "" : "s", character_lots));
    }
    if (hall) {
        found_city(client, placed);
    } else if (civic) {
        civic_placed(client, structures_.back());
    }
    return {};
}

PlacementProblem GameServer::move_structure(Client& client, uint64_t id, const Placement& ground,
                                            bool check_only) {
    const auto no = [](std::string why) { return PlacementProblem{std::move(why), std::nullopt, 0}; };
    PlacedStructure* found = find_structure(id);
    if (found == nullptr) return no("that structure isn't here");
    const StructureType& t = config_.structures->types()[size_t(found->type)];
    const Placement placement = floated(t, ground);  // (a city ship's in the air)
    const bool builder = builds_freely(client);
    if (found->town) return no("a town's own structure stands where its hub file puts it");
    if (!builder) {
        // Its owner, a house standing (an installation goes back to its deed
        // and is placed again: its spot is its harvest; a civic building is
        // its city's).
        if (found->owner == 0 || found->owner != client.character) return no("it isn't yours");
        if (t.kind != StructureKind::house && t.kind != StructureKind::guildhall &&
            t.kind != StructureKind::merchant_tent) {
            return no(t.kind == StructureKind::civic ? "a city's buildings stay where they went up"
                                                     : "redeed it at its terminal and place it again");
        }
        if (found->state != StructureState::standing) {
            return no(found->state == StructureState::building ? "not until it's finished" : "not while it's condemned");
        }
        // H11: a villager's home stays where it was given; a settlement's
        // house is where its limits are.
        if (!found->villager.empty()) return no(found->villager + " lives in it: it stays where it is");
        if (const City* c = city_of_hall(id)) return no(c->name + " was declared at it: it stays where it is");
        if (std::string why = zoning_problem(client, placement.position); !why.empty()) return no(why);
    } else if (t.kind == StructureKind::civic && t.function == "city_hall") {
        return no("a city hall stays where its city is (pack it up instead)");
    }
    if (PlacementProblem problem = placement_problem_for(t, placement, id, builder, client.entity)) return problem;
    // Nobody left inside it as it goes (they'd be left standing in the air).
    if (const auto who = someone_on(structure_box(t, found->placement), 0.0, 0)) {
        return {"someone is inside it", *who, 0};
    }
    if (check_only) return {};
    if (is_installation(t.kind)) run_installations_now();  // (worked out at the old spot first)
    const Placement from = found->placement;
    found->placement = placement;
    save_structure(*found);
    structures_changed();
    say(std::format("{}{} moved structure {} ({}) from {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}, yaw {:.3f}", client.name,
                    builder ? " (Game Master)" : "", id, t.id, from.position.x, from.position.z,
                    placement.position.x, placement.position.y, placement.position.z, placement.yaw));
    if (builder && found->owner != 0 && found->owner != client.character) {
        for (const Client& c : clients_) {
            if (c.character == found->owner) notify(c.entity, std::format("A Game Master moved your {}", t.name));
        }
    }
    return {};
}

PlacementProblem GameServer::build_structure(Client& client, const std::string& type_id, const std::string& owner,
                                             const Placement& ground, bool check_only) {
    const auto no = [](std::string why) { return PlacementProblem{std::move(why), std::nullopt, 0}; };
    if (!builds_freely(client)) return no("only a Game Master builds without a deed");
    const StructureBook& book = *config_.structures;
    const int type = book.index_of(type_id);
    if (type < 0) return no(std::format("no structure type {}", type_id));
    const StructureType& t = book.types()[size_t(type)];
    if (!t.exported) return no(t.id + " hasn't been exported (tools/assets/rebuild_imported_assets.py)");
    if (t.kind == StructureKind::civic && t.function == "city_hall") {
        return no("a city hall founds a city: place one from its deed");
    }
    const Placement placement = floated(t, ground);  // (a city ship's in the air)
    // Given to a player, or the world's.
    std::optional<CharacterRecord> to;
    if (!owner.empty()) {
        if (store_ == nullptr) return no("this server keeps no characters to give it to");
        to = store_->find_by_name(owner);
        if (!to) return no(std::format("nobody is called \"{}\"", owner));
    }
    if (structures_.size() >= net::max_structures_synced) return no("this planet holds no more structures");
    if (PlacementProblem problem = placement_problem_for(t, placement, 0, true, client.entity)) return problem;
    if (check_only) return {};
    PlacedStructure placed;
    placed.type = type;
    placed.placement = placement;
    placed.state = StructureState::standing;  // (a Game Master's go up at once)
    placed.placed_at = placed.ready_at = placed.accrued_at = unix_now();
    placed.installation.harvested_at = placed.placed_at;
    if (to) {
        placed.owner = to->id;
        placed.owner_name = to->name;
        // Its deed, if there's one, so it packs up like any other.
        if (config_.catalog != nullptr && config_.catalog->find("deed_" + t.id) != nullptr) placed.deed = "deed_" + t.id;
    } else {
        placed.is_public = true;
    }
    if (StructureStore* store = structure_store()) {
        try {
            placed.id = store->create_structure({config_.planet, t.id, placed}).placed.id;
        } catch (const std::exception& error) {
            return no(std::string("it couldn't be saved: ") + error.what());
        }
    } else {
        placed.id = next_structure_id_++;
    }
    structures_.push_back(placed);
    structures_changed();
    say(std::format("{} (Game Master) built structure {} ({}) for {} at {:.1f} {:.1f} {:.1f}, yaw {:.3f}", client.name,
                    placed.id, t.id, to ? to->name : std::string("the world"), placement.position.x,
                    placement.position.y, placement.position.z, placement.yaw));
    if (to) {
        for (const Client& c : clients_) {
            if (c.character == to->id) notify(c.entity, std::format("A Game Master built you a {}", t.name));
        }
    }
    return {};
}

bool GameServer::remove_structure(uint64_t id) { return pack_up(id, "taken away by an admin"); }

bool GameServer::pack_up(uint64_t id, const std::string& why) {
    const auto it = std::find_if(structures_.begin(), structures_.end(),
                                 [&](const PlacedStructure& s) { return s.id == id; });
    if (it == structures_.end() || it->town) return false;  // (a town's own stays)
    // An installation's hopper, worked out to now, into its owner's vault.
    run_installations_now();
    if (!empty_hopper_to_owner(*it)) {
        say(std::format("structure {}: its hopper couldn't be given back; left standing", id));
        return false;
    }
    // A factory's output hopper into its owner's inventory (H7).
    if (!empty_output_to_owner(*it)) {
        say(std::format("structure {}: its output couldn't be given back; left standing", id));
        save_structure(*it);
        return false;
    }
    if (!it->installation.hopper.empty() || !it->output.empty()) save_structure(*it);
    const PlacedStructure gone = *it;
    const bool had_decor = !structure_items(id).empty();
    const std::string type_name =
        config_.structures ? config_.structures->types()[size_t(gone.type)].name : std::string("structure");
    Client* owner = nullptr;
    for (Client& c : clients_) {
        if (gone.owner != 0 && c.character == gone.owner) owner = &c;
    }
    // An owner's: its decor and stored items back to them first (nothing is
    // lost: if they can't be, it stays standing).
    if (!return_decor(gone)) {
        say(std::format("structure {}: its decor couldn't all be given back; left standing", id));
        return false;
    }
    // An owner's: its deed back to them, wherever they are, and its pool.
    if (gone.owner != 0 && store_ != nullptr) {
        try {
            // (H11: a villager's house's deed was given up for them.)
            if (!gone.deed.empty() && gone.villager.empty()) {
                ItemInstance deed;
                deed.owner_id = gone.owner;
                deed.def_id = gone.deed;
                deed.grade = clamp_grade(gone.grade);
                if (!gone.marks.empty()) deed.color_json = gone.marks;
                store_->grant_item(deed);
            }
            const int64_t refund = int64_t(std::floor(gone.pool));
            if (owner != nullptr) {
                owner->credits += refund;
                store_->update_economy(owner->character, owner->credits, owner->faction_points, owner->experience,
                                       int(owner->loadout));
                owner->items = store_->list_items(owner->character);
                ++owner->inventory_rev;
                owner->last_sync_tick = 0;
            } else if (refund > 0) {
                // Collected at their next login (they may be on another planet now).
                const int64_t owed = std::atoll(store_->get_extra(gone.owner, "structure_refund").c_str());
                store_->set_extra(gone.owner, "structure_refund", std::to_string(owed + refund));
            }
            if (store_->get_extra(gone.owner, "residence") == std::to_string(id)) {
                store_->set_extra(gone.owner, "residence", "");
            }
        } catch (const std::exception& error) {
            say(std::format("structure {}: its deed couldn't be given back ({}); left standing", id, error.what()));
            return false;
        }
    }
    if (StructureStore* store = structure_store()) {
        try {
            store->remove_structure(id);
        } catch (const std::exception& error) {
            say(std::format("structure {} remove error: {}", id, error.what()));
        }
    }
    structures_.erase(std::find_if(structures_.begin(), structures_.end(),
                                   [&](const PlacedStructure& s) { return s.id == id; }));
    structures_changed();
    dissolve_city(id, why);  // (a city hall's: its city with it)
    if (owner != nullptr && !gone.villager.empty()) {
        notify(owner->entity, std::format("Your {} was packed up ({}): {} has gone, and its deed was given up for "
                                          "them{}",
                                          type_name, why, gone.villager,
                                          had_decor ? " (everything in it is in your inventory)" : ""));
    } else if (owner != nullptr) {
        notify(owner->entity, std::format("Your {} was packed up ({}): its deed{} in your inventory", type_name, why,
                                          had_decor ? " and everything in it are" : " is"));
    }
    say(std::format("structure {} packed up ({}){}", id, why,
                    gone.owner == 0          ? ""
                    : gone.villager.empty() ? ", its deed back to " + gone.owner_name
                                            : ", villager " + gone.villager + " gone (no deed back)"));
    return true;
}

double GameServer::maintenance_rate(const PlacedStructure& s) const {
    if (!config_.structures || s.type < 0 || s.owner == 0) return 0;
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    double rate = structure_maintenance(t, s);
    // In a city (H8c).
    if (t.kind == StructureKind::civic) {
        if (const City* city = civic_city(s)) {
            rate *= std::max(0.0, 1.0 - civic_upkeep_bonus(*city));
            if (city->hall == s.id && city->deadline == 0) {
                rate += double(city_rules_->weekly_upkeep(city->rank, city->registered)) / (7 * 24);
                // (H8f: its specialization's too.)
                if (const CitySpecialization* spec = city_rules_->specialization(city->specialization)) {
                    rate += double(spec->upkeep) / (7 * 24);
                }
            }
        }
        return rate;
    }
    // H11: a villager's house: a fifth of its upkeep, no property tax.
    if (!s.villager.empty()) return rate * city_rules_->villager_upkeep;
    if (const City* in = city_at(s.placement.position); in != nullptr && in->property_tax > 0) {
        rate *= 1.0 + in->property_tax / 100.0;
    }
    return rate;
}

void GameServer::update_structures() {
    if (!config_.structures || tick_ - structures_tick_ < uint32_t(std::max(1.0, config_.tick_rate))) return;
    structures_tick_ = tick_;
    const int64_t now = unix_now();
    bool changed = false;
    for (PlacedStructure& s : structures_) {
        if (s.state == StructureState::building && now >= s.ready_at) {
            s.state = StructureState::standing;
            s.accrued_at = s.ready_at;  // its upkeep starts now it stands
            save_structure(s);
            changed = true;
            for (const Client& c : clients_) {
                if (c.character == s.owner && s.owner != 0) {
                    notify(c.entity, std::format("Your {} is finished. Pay into its maintenance at its terminal",
                                                 config_.structures->types()[size_t(s.type)].name));
                }
            }
        }
    }
    if (changed || decor_dirty_) {
        // Its walls and ground haven't moved: only what's sent (and decor's
        // revisions, a second's changes at once).
        decor_dirty_ = false;
        ++structures_rev_;
        if (changed) refresh_structure_pads();  // (a landing pad finished)
        for (Client& c : clients_) c.structures_sync_tick = 0;
    }
    if (now - structures_swept_at_ >= 3600) {
        structures_swept_at_ = now;
        sweep_structures(now);
    }
    refresh_city_services();  // (H8b: a civic building finished, condemned or repaired; a city's rank)
}

void GameServer::sweep_structures(int64_t now) {
    if (structures_.empty()) return;
    run_installations_now();
    for (const PlacedStructure& s : structures_) {
        if (s.owner == 0 && is_installation(config_.structures->types()[size_t(s.type)].kind)) save_structure(s);
    }
    bool changed = false;
    std::vector<std::pair<uint64_t, std::string>> pack;  // id, why
    // Each owner's last login (with accounts: their account's latest, so an
    // alt playing keeps a main's house), asked once a sweep.
    std::map<uint64_t, int64_t> last_login;
    std::map<std::string, int64_t> account_login;
    bool accounts_read = false;
    const auto login_of = [&](uint64_t owner) -> int64_t {
        if (const auto it = last_login.find(owner); it != last_login.end()) return it->second;
        int64_t at = now;
        if (store_ != nullptr) {
            for (const Client& c : clients_) {
                if (c.character == owner) store_->set_extra(owner, "last_login", std::to_string(now));
            }
            const std::string own = store_->get_extra(owner, "last_login");
            if (own.empty()) {
                store_->set_extra(owner, "last_login", std::to_string(now));  // (from before it was kept)
            } else {
                at = std::atoll(own.c_str());
            }
            const std::string account = store_->get_extra(owner, "account");
            if (!account.empty()) {
                if (!accounts_read) {
                    accounts_read = true;
                    for (const CharacterRecord& r : store_->list_all()) {
                        const std::string a = store_->get_extra(r.id, "account");
                        if (a.empty()) continue;
                        const int64_t t = std::atoll(store_->get_extra(r.id, "last_login").c_str());
                        account_login[a] = std::max(account_login[a], t);
                    }
                }
                at = std::max(at, account_login[account]);
            }
        }
        last_login[owner] = at;
        return at;
    };
    for (PlacedStructure& s : structures_) {
        if (s.owner == 0) continue;
        const StructureState was = s.state;
        if (accrue(s, now)) {
            save_structure(s);
            changed = changed || s.state != was;
            if (s.state == StructureState::condemned && was != StructureState::condemned) {
                say(std::format("structure {} condemned (its owner {} let its maintenance run out)", s.id,
                                s.owner_name));
            }
        }
        if (s.state == StructureState::condemned && s.condemned_at > 0 &&
            now - s.condemned_at >= condemned_pack_up_seconds) {
            pack.emplace_back(s.id, "condemned for 30 days");
        } else if (now - login_of(s.owner) >= inactive_pack_up_seconds) {
            pack.emplace_back(s.id, "its owner away 90 days");
        }
    }
    for (const auto& [id, why] : pack) pack_up(id, why);
    accrue_vendors(now);  // H9
    sweep_city_quests(now);  // H12 (the board's server, once a minute)
    update_cities(now);
    if (changed) {
        ++structures_rev_;
        for (Client& c : clients_) c.structures_sync_tick = 0;
    }
}

void GameServer::structure_login(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    try {
        store_->set_extra(client.character, "last_login", std::to_string(unix_now()));
        if (const int64_t owed = std::atoll(store_->get_extra(client.character, "structure_refund").c_str());
            owed > 0) {
            client.credits += owed;
            store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                                   int(client.loadout));
            store_->set_extra(client.character, "structure_refund", "");
            chat_->notice(client.name, std::format("{} credits from your structures' maintenance pools, packed up "
                                                   "while you were away.",
                                                   owed));
        }
        // H12: what came back to them of their city quests while they were away.
        if (const int64_t back = std::atoll(store_->get_extra(client.character, "city_quest_refund").c_str()); back > 0) {
            client.credits += back;
            store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                                   int(client.loadout));
            store_->set_extra(client.character, "city_quest_refund", "");
            chat_->notice(client.name, std::format("{} credits back from your city quests while you were away.", back));
        }
        tidy_city_quests(client);  // (quests taken down while they were away)
        // H9: what their vendors sold while they were away (or on another planet).
        if (const int64_t sold = std::atoll(store_->get_extra(client.character, "vendor_sales").c_str()); sold > 0) {
            client.credits += sold;
            store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                                   int(client.loadout));
            store_->set_extra(client.character, "vendor_sales", "");
            chat_->notice(client.name, std::format("{} credits from your vendors' sales while you were away.", sold));
        }
        // After H9: what their cities told them while they were away.
        if (const std::string notices = store_->get_extra(client.character, "city_notices"); !notices.empty()) {
            store_->set_extra(client.character, "city_notices", "");
            for (size_t at = 0; at < notices.size();) {
                const size_t end = std::min(notices.find('\n', at), notices.size());
                if (end > at) chat_->notice(client.name, notices.substr(at, end - at));
                at = end + 1;
            }
        }
        StructureStore* store = structure_store();
        if (store == nullptr || !config_.structures) return;
        // Warnings: no mail, so at login.
        for (const StructureRecord& r : store->list_owned(client.character)) {
            const StructureType* t = config_.structures->find(r.type);
            if (t == nullptr) continue;
            const std::string what = std::format("Your {} on {}", r.placed.name.empty() ? t->name : r.placed.name,
                                                 r.planet.empty() ? "this world" : r.planet);
            const double rate =
                structure_maintenance(*t, r.placed) * (r.placed.villager.empty() ? 1.0 : city_rules_->villager_upkeep);
            if (r.placed.state == StructureState::condemned) {
                chat_->notice(client.name, what + " is condemned and locked: pay its repairs at its terminal.");
            } else if (r.placed.condition < 1) {
                chat_->notice(client.name, std::format("{} is decaying ({}%): its maintenance has run out.", what,
                                                       int(std::lround(r.placed.condition * 100))));
            } else if (r.placed.state == StructureState::standing && rate > 0 && r.placed.pool < rate * 24) {
                chat_->notice(client.name, std::format("{} has {} hours of maintenance left.", what,
                                                       int(r.placed.pool / rate)));
            }
            if (const std::string why = installation_warning(*t, r.placed, installation_spawn(r.placed), unix_now());
                !why.empty()) {
                chat_->notice(client.name, std::format("{} {}", what, why));
            }
        }
    } catch (const std::exception& error) {
        say(std::format("structure login error for {}: {}", client.name, error.what()));
    }
}

net::StructureDetail GameServer::structure_detail(const PlacedStructure& s, const std::string& planet,
                                                  const Client& client) const {
    net::StructureDetail d;
    d.id = s.id;
    d.type = config_.structures ? config_.structures->types()[size_t(s.type)].id : std::string();
    d.name = s.name;
    d.owner = s.owner_name;
    d.planet = planet;
    d.position = s.placement.position;
    d.state = uint8_t(s.state);
    d.condition = uint8_t(std::clamp(std::lround(s.condition * 100), 0L, 100L));
    d.is_public = s.is_public;
    d.is_owner = s.owner != 0 && s.owner == client.character;
    d.gm = builds_freely(client);
    d.can_manage = d.is_owner || d.gm || std::find(s.admins.begin(), s.admins.end(), client.name) != s.admins.end();
    if (config_.structures) {
        const StructureType& t = config_.structures->types()[size_t(s.type)];
        d.can_move = d.gm || (d.is_owner && s.state == StructureState::standing &&
                              (t.kind == StructureKind::house || t.kind == StructureKind::guildhall ||
                               t.kind == StructureKind::merchant_tent) &&
                              s.villager.empty() && city_of_hall(s.id) == nullptr);  // (H11: a villager's; a settlement's)
    }
    const double rate = maintenance_rate(s);
    d.pool = float(s.pool);
    d.maintenance = float(rate);
    d.repair = int32_t(std::ceil(repair_cost(rate, s.condition)));
    if (d.can_manage) {
        d.admins = s.admins;
        d.entry = s.entry;
        d.bans = s.bans;
        d.vendors = s.vendors;
    }
    if (store_ != nullptr && s.owner != 0) {
        d.residence = store_->get_extra(s.owner, "residence") == std::to_string(s.id);
    }
    installation_detail(d, s, client);
    factory_detail(d, s, client);
    city_detail(d, s, client);
    settlement_detail(d, s, client);  // H11
    return d;
}

void GameServer::handle_structure_request(Client& client, const net::StructureRequest& request) {
    using A = net::StructureRequest;
    net::StructureReply reply;
    reply.serial = ++structure_reply_serial_;
    const auto answer = [&](bool ok, const std::string& message) {
        reply.ok = ok;
        reply.message = message;
        reply.lots_used = uint8_t(std::clamp(lots_of(client.character), 0, 255));
        reply.at_network = at_network(client);
        // The resources its details name (perhaps another planet's spawns).
        std::vector<std::string> ids;
        for (const net::StructureDetail& d : reply.structures) {
            if (!d.resource.empty()) ids.push_back(d.resource);
            for (const auto& h : d.hopper) ids.push_back(h.resource);
            for (const auto& h : d.factory_materials) ids.push_back(h.resource);
            for (const std::string& c : d.choices) ids.push_back(c);
        }
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        for (const std::string& id : ids) {
            if (reply.resources.size() >= net::max_resource_active) break;
            const ResourceDef* r =
                config_.crafting ? config_.crafting->find_resource(id) : ResourceRegistry::shared().find(id);
            if (r != nullptr) reply.resources.push_back(*r);
        }
        link_.send(client.endpoint, net::encode(reply));
    };
    if (!config_.structures || store_ == nullptr || client.character == 0) {
        answer(false, "Structures need a saved character.");
        return;
    }
    const StructureBook& book = *config_.structures;
    if (request.action == A::mine) {
        // Every planet's: those we own, admin or collect from, as they stand
        // on their planets' servers (worked out to now); then any of ours on
        // a planet not running here, from the store.
        std::vector<std::string> live;
        for (GameServer* g : all_servers()) {
            if (!g->config_.structures) continue;
            live.push_back(g->config_.planet);
            g->run_installations_now();
            for (const PlacedStructure& s : g->structures_) {
                if (reply.structures.size() >= net::max_structure_details) break;
                const bool mine = s.owner != 0 && s.owner == client.character;
                const auto on = [&](const std::vector<std::string>& list) {
                    return std::find(list.begin(), list.end(), client.name) != list.end();
                };
                if (mine || on(s.admins) || on(s.hoppers)) {
                    reply.structures.push_back(g->structure_detail(s, g->config_.planet, client));
                }
            }
        }
        if (StructureStore* store = structure_store()) {
            for (const StructureRecord& r : store->list_owned(client.character)) {
                if (reply.structures.size() >= net::max_structure_details) break;
                if (std::find(live.begin(), live.end(), r.planet) != live.end()) continue;
                PlacedStructure s = r.placed;
                s.type = book.index_of(r.type);
                if (s.type < 0) continue;
                reply.structures.push_back(structure_detail(s, r.planet, client));
            }
        }
        answer(true, reply.structures.empty() ? "You own no structures." : "");
        return;
    }
    // Here, or on another planet's server (the datapad's Structures tab).
    GameServer* home = this;
    PlacedStructure* found = find_structure(request.structure);
    if (found == nullptr) {
        for (GameServer* g : all_servers()) {
            if (g == this || !g->config_.structures) continue;
            if ((found = g->find_structure(request.structure)) != nullptr) {
                home = g;
                break;
            }
        }
    }
    if (found == nullptr) {
        answer(false, "That structure isn't here.");
        return;
    }
    const bool remote = home != this;
    home->run_installations_now();
    PlacedStructure& s = *found;
    const StructureType& t = home->config_.structures->types()[size_t(s.type)];
    const std::string sign = s.name.empty() ? t.name : s.name;
    const bool owner = s.owner != 0 && s.owner == client.character;
    const bool gm = builds_freely(client);  // (docs/HOUSING.md, Placement overhaul: every structure's admin)
    const bool admin = owner || gm || std::find(s.admins.begin(), s.admins.end(), client.name) != s.admins.end();
    const auto detail = [&] {
        net::StructureDetail d = home->structure_detail(s, home->config_.planet, client);
        if (d.can_manage) home->installation_choices(d, s);
        reply.structures.push_back(std::move(d));
    };
    const auto done = [&](const std::string& message) {
        home->save_structure(s);
        ++home->structures_rev_;  // (its doors, its sign: everyone's StructureSync)
        for (Client& c : home->clients_) c.structures_sync_tick = 0;
        detail();
        answer(true, message);
    };
    const auto refuse = [&](const std::string& message) {
        detail();
        answer(false, message);
    };
    if (request.action == A::info) {
        detail();
        answer(true, "");
        return;
    }
    if (request.action == A::city_ship_board) {
        // A city ship (docs/CITY_BATTLES.md Part 8): aboard from under it,
        // set down in its Board room; down from there to the ground under it.
        const auto said = [&](bool ok, const std::string& message) {
            notify(client.entity, message);
            answer(ok, message);
        };
        const std::optional<Vec3> spot = t.hover > 0 ? city_ship_board_spot(t) : std::nullopt;
        if (remote || !spot) return said(false, "That isn't a ship you can board here.");
        if (client.life != Life::alive) return said(false, "Not while you're down.");
        if (s.state != StructureState::standing) {
            return said(false, s.state == StructureState::building ? sign + " isn't finished yet." : sign + " is condemned.");
        }
        const Vec3 aboard = place_point(s.placement, *spot);
        const Vec3 me = client.state.position;
        const auto jump = [&](Vec3 to) {
            client.state.position = to;
            client.state.velocity = {};
            client.history.clear();
            ++client.spawn_count;  // (clients jump there rather than glide)
            client.extract_started = -1.0;
            client.switching_to = -1;
        };
        if (request.amount != 0) {
            if (city_banning(s.placement.position, 0, client.name) != nullptr) {
                return said(false, std::format("You're banned from its city: {} won't take you aboard.", sign));
            }
            const Vec3 local = structure_local(s.placement, me);
            if (local.x < t.min_x || local.x > t.max_x || local.z < t.min_z || local.z > t.max_z ||
                me.y > s.placement.position.y + t.bottom) {
                return said(false, std::format("Stand under {} to board it.", sign));
            }
            jump(Vec3{aboard.x, aboard.y + 0.1, aboard.z});
            say(std::format("{} boarded {} ({})", client.name, sign, s.id));
            return said(true, std::format("You're aboard {}.", sign));
        }
        if (std::hypot(me.x - aboard.x, me.z - aboard.z) > city_ship_board_reach || std::abs(me.y - aboard.y) > 2.5) {
            return said(false, std::format("Go back to where you came aboard to leave {}.", sign));
        }
        const double ground =
            world_.support_at(aboard.x, aboard.z, s.placement.position.y + t.bottom - 1, client.stats.move.step_up).height;
        jump(Vec3{aboard.x, ground, aboard.z});
        return said(true, std::format("You're back on the ground under {}.", sign));
    }
    if ((request.action >= A::collect && request.action <= A::stop) ||
        (request.action >= A::factory_load && request.action <= A::factory_unload)) {
        std::string message;
        const std::string why = t.kind == StructureKind::factory
                                    ? factory_action(client, *home, s, request, message)
                                    : installation_action(client, *home, s, request, message);
        if (!why.empty()) return refuse(why);
        return done(message);
    }
    if (remote && (request.action == A::transfer || request.action == A::residence || request.action == A::redeed ||
                   request.action == A::gm_pack_up)) {
        return refuse(std::format("That's done at its terminal, on {}.", home->config_.planet));
    }
    if (request.action == A::gm_pack_up) {
        if (!gm) return refuse("Only a Game Master packs up another's structure.");
        const std::string whose = s.owner_name;
        const uint64_t id = s.id;
        say(std::format("{} (Game Master) packed up structure {} ({}, {})", client.name, id, t.id,
                        whose.empty() ? "the world's" : whose + "'s"));
        if (!pack_up(id, "packed up by a Game Master")) return refuse(sign + " couldn't be packed up (see the server's log).");
        answer(true, sign + " packed up" + (whose.empty() ? "." : ", its deed back to " + whose + "."));
        return;
    }
    if (s.owner == 0) {
        refuse("Nobody owns this structure.");
        return;
    }
    // A name for a list: a character who exists.
    std::string who = request.text;
    who.erase(0, who.find_first_not_of(' '));
    who.erase(who.find_last_not_of(' ') + 1);
    const auto known = [&]() -> std::optional<CharacterRecord> {
        if (who.empty()) return std::nullopt;
        return store_->find_by_name(who);
    };
    const auto list_edit = [&](std::vector<std::string>& list, bool add, const char* what) {
        if (!admin) return refuse("Only its owner and admins may change who comes in.");
        const auto found = std::find(list.begin(), list.end(), who);
        if (!add) {
            if (found == list.end()) return refuse(std::format("{} isn't on its {} list.", who, what));
            list.erase(found);
            return done(std::format("{} taken off its {} list.", who, what));
        }
        const auto character = known();
        if (!character) return refuse(std::format("Nobody is called \"{}\".", who));
        who = character->name;
        if (std::find(list.begin(), list.end(), who) != list.end()) {
            return refuse(std::format("{} is on its {} list already.", who, what));
        }
        if (who == s.owner_name) return refuse("That's its owner.");
        if (list.size() >= net::max_structure_list) return refuse(std::format("Its {} list is full.", what));
        list.push_back(who);
        done(std::format("{} added to its {} list.", who, what));
    };
    switch (request.action) {
    case A::rename: {
        if (!admin) return refuse("Only its owner and admins may name it.");
        std::string name = request.text;
        name.erase(0, name.find_first_not_of(' '));
        name.erase(name.find_last_not_of(' ') + 1);
        if (name.size() > net::max_structure_name) {
            return refuse(std::format("A sign holds {} characters at most.", net::max_structure_name));
        }
        for (const char c : name) {
            if (c < 32 || c > 126) return refuse("A sign takes letters, numbers and punctuation.");
        }
        s.name = name;
        return done(name.empty() ? "Its sign shows its kind again." : "Its sign reads \"" + name + "\".");
    }
    case A::city_rename: {
        std::string message;
        if (std::string why = home->city_rename(client, s, request.text, message); !why.empty()) return refuse(why);
        return done(message);
    }
    case A::settlement_declare:
    case A::villager_house:
    case A::senate_appeal:
    case A::appeal_pay: {
        // H11: at the house itself (as a residence is declared), but an appeal.
        if (remote && request.action != A::senate_appeal && request.action != A::appeal_pay) {
            return refuse(std::format("That's done at its terminal, on {}.", home->config_.planet));
        }
        std::string message;
        if (std::string why = home->settlement_request(client, s, request, message); !why.empty()) return refuse(why);
        return done(message);
    }
    case A::city_stand:
    case A::city_vote:
    case A::city_militia_add:
    case A::city_militia_remove:
    case A::city_ban_add:
    case A::city_ban_remove:
    case A::city_zoning:
    case A::city_permit_add:
    case A::city_permit_remove:
    case A::city_specialize: {
        if (const City* c = home->city_of_hall(s.id); c != nullptr && is_settlement(*c)) {
            return refuse(std::format("{} is a settlement: a city hall makes it an Outpost, with elections.", c->name));
        }
        std::string message;
        if (std::string why = home->city_politics_request(client, s, request, message); !why.empty()) return refuse(why);
        return done(message);
    }
    case A::city_deposit:
    case A::city_tax:
    case A::city_register:
    case A::city_perk: {
        if (const City* c = home->city_of_hall(s.id); c != nullptr && is_settlement(*c)) {
            return refuse(std::format("{} is a settlement: a city hall makes it an Outpost, with a treasury.", c->name));
        }
        std::string message;
        if (std::string why = home->city_treasury_request(client, s, request, message); !why.empty()) return refuse(why);
        return done(message);
    }
    case A::set_public:
    case A::set_private:
        if (!admin) return refuse("Only its owner and admins may open or close it.");
        if (!t.building) return refuse("It has no doors.");
        s.is_public = request.action == A::set_public;
        return done(s.is_public ? "It's open to everyone not banned." : "It's open only to its Entry list.");
    case A::entry_add: return list_edit(s.entry, true, "Entry");
    case A::entry_remove: return list_edit(s.entry, false, "Entry");
    case A::ban_add: return list_edit(s.bans, true, "Ban");
    case A::ban_remove: return list_edit(s.bans, false, "Ban");
    case A::admin_add:
    case A::admin_remove:
        if (!owner) return refuse("Only its owner chooses its admins.");
        return list_edit(s.admins, request.action == A::admin_add, "Admin");
    case A::hopper_add:
    case A::hopper_remove:
        if (!is_installation(t.kind)) return refuse("It has no hopper.");
        return list_edit(s.hoppers, request.action == A::hopper_add, "Hopper");
    case A::vendor_add:
    case A::vendor_remove:
        // (A vendor already in it stays: its owner, or an admin, picks it up.)
        if (!t.building) return refuse("Vendors go inside a building.");
        return list_edit(s.vendors, request.action == A::vendor_add, "Vendor");
    case A::transfer: {
        if (!owner) return refuse("Only its owner may give it away.");
        if (!s.villager.empty()) return refuse(s.villager + " lives here: its deed was given up for them.");
        // (A city's are its mayor's while they're mayor: H8b.)
        if (t.kind == StructureKind::civic) return refuse("A city's buildings stay with its mayor.");
        const auto character = known();
        if (!character) return refuse(std::format("Nobody is called \"{}\".", who));
        if (character->id == s.owner) return refuse("It's yours already.");
        if (std::find(s.bans.begin(), s.bans.end(), character->name) != s.bans.end()) {
            return refuse(character->name + " is banned from it.");
        }
        if (lots_of(character->id) + t.lots > character_lots) {
            return refuse(std::format("{} hasn't the {} lot{} for it.", character->name, t.lots, t.lots == 1 ? "" : "s"));
        }
        if (store_->get_extra(s.owner, "residence") == std::to_string(s.id)) store_->set_extra(s.owner, "residence", "");
        const std::string from = s.owner_name;
        s.owner = character->id;
        s.owner_name = character->name;
        std::erase(s.admins, character->name);
        std::erase(s.entry, character->name);
        say(std::format("structure {} given by {} to {}", s.id, from, s.owner_name));
        for (const Client& c : clients_) {
            if (c.character == s.owner) notify(c.entity, std::format("{} gave you their {}", from, sign));
        }
        return done(std::format("{} is {}'s now.", sign, s.owner_name));
    }
    case A::residence: {
        if (!owner) return refuse("Only its owner may live here.");
        if (t.kind != StructureKind::house && t.kind != StructureKind::guildhall) return refuse("Nobody lives in that.");
        if (!s.villager.empty()) return refuse(s.villager + " lives here.");
        const int64_t now = unix_now();
        const int64_t last = std::atoll(store_->get_extra(client.character, "residence_at").c_str());
        if (store_->get_extra(client.character, "residence") == std::to_string(s.id)) {
            return refuse("It's your home already.");
        }
        if (last > 0 && now - last < residence_cooldown_seconds) {
            return refuse(std::format("You moved home lately: again in {} hours.",
                                      (residence_cooldown_seconds - (now - last) + 3599) / 3600));
        }
        store_->set_extra(client.character, "residence", std::to_string(s.id));
        store_->set_extra(client.character, "residence_at", std::to_string(now));
        // Within a city's limits: its citizen now (H8a), its mayor's experience.
        if (const City* city = city_at(s.placement.position)) {
            const std::string name = city->name;
            // In full the first time this character lives in this city; moving
            // in again, the floor (alts moving between houses were a loop:
            // docs/XP_BALANCE.md).
            const bool first = first_time(client.character, std::format("citizen:{}", city->id));
            const XpSource xp_from(*this, "civic");
            earn_xp_anywhere(city->mayor, "politician", first ? city_citizen_xp : xp_floor(city_citizen_xp));
            update_cities(now, false);  // (founded, perhaps; nothing packed up under `s`)
            return done(std::format("{} is your home: you're a citizen of {}.", sign, name));
        }
        return done(sign + " is your home.");
    }
    case A::pay: {
        if (!admin) return refuse("Only its owner and admins pay into it.");
        const int64_t amount = std::min(request.amount, client.credits);
        if (amount <= 0) return refuse(client.credits <= 0 ? "You have no credits." : "Pay how much?");
        home->accrue(s, unix_now());  // (up to now first; installations were)
        const int64_t room = int64_t(max_structure_pool - s.pool + repair_cost(maintenance_rate(s), s.condition));
        const int64_t paid = std::min(amount, std::max<int64_t>(0, room));
        if (paid <= 0) return refuse("Its pool is full.");
        const bool was_condemned = s.state == StructureState::condemned;
        const double repairs = pay_upkeep(s, maintenance_rate(s), double(paid));
        client.credits -= paid;
        store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                               int(client.loadout));
        client.last_sync_tick = 0;
        std::string message = std::format("{} credits paid in", paid);
        if (repairs >= 0.5) message += std::format(" ({:.0f} to repairs)", repairs);
        if (was_condemned && s.state != StructureState::condemned) message += ": it's unlocked again";
        else if (s.state == StructureState::condemned) message += std::format(": {} more to unlock it",
                                                                           int(std::ceil(repair_cost(maintenance_rate(s), s.condition))));
        return done(message + ".");
    }
    case A::redeed: {
        if (!owner) return refuse("Only its owner may take it back to its deed.");
        if (!s.villager.empty()) {
            return refuse(s.villager + " lives here, and its deed was given up for them: only the Galactic Senate "
                          "evicts a villager (Appeal).");
        }
        if (s.state == StructureState::condemned) return refuse("It's condemned: pay its repairs first.");
        if (!structure_items(s.id).empty()) return refuse("Pick up its decor and empty its storage first.");
        if (t.kind == StructureKind::factory &&
            (!s.output.empty() || hopper_total(s.installation) >= 1.0 || !s.factory.module_stock.empty())) {
            return refuse("Collect its output and unload it first.");
        }
        if (hopper_total(s.installation) >= 1.0) return refuse("Collect what's in its hopper first.");
        home->accrue(s, unix_now());
        const uint64_t id = s.id;
        if (!pack_up(id, "redeeded")) return refuse("It couldn't be packed up.");
        answer(true, sign + " is a deed again, in your inventory; its pool is back in your credits.");
        return;
    }
    default:
        refuse("The terminal doesn't do that.");
        return;
    }
}
std::optional<Heightfield::Area> GameServer::take_structure_changes() {
    std::optional<Heightfield::Area> changes;
    changes.swap(structure_changes_);
    return changes;
}

void GameServer::structures_changed() {
    ++structures_rev_;
    refresh_structure_pads();
    for (Client& c : clients_) c.structures_sync_tick = 0;  // now, not at the next resend
    if (!config_.structures) return;
    Heightfield::Area changed = apply_structures(world_, *config_.structures, structures_);
    // The walls too: the boxes of every structure (cheap: placing is rare).
    for (const PlacedStructure& s : structures_) {
        const StructureBox b = structure_box(config_.structures->types()[size_t(s.type)], s.placement);
        if (changed.empty) {
            changed = {b.min_x, b.min_z, b.max_x, b.max_z, false};
            continue;
        }
        changed.min_x = std::min(changed.min_x, b.min_x), changed.min_z = std::min(changed.min_z, b.min_z);
        changed.max_x = std::max(changed.max_x, b.max_x), changed.max_z = std::max(changed.max_z, b.max_z);
    }
    if (changed.empty) return;
    if (!structure_changes_) {
        structure_changes_ = changed;
        return;
    }
    Heightfield::Area& a = *structure_changes_;
    a.min_x = std::min(a.min_x, changed.min_x), a.min_z = std::min(a.min_z, changed.min_z);
    a.max_x = std::max(a.max_x, changed.max_x), a.max_z = std::max(a.max_z, changed.max_z);
}

void GameServer::send_structure_sync(Client& client) {
    net::StructureSync sync;
    sync.revision = structures_rev_;
    if (config_.structures) {
        const int64_t now = unix_now();
        sync.structures.reserve(structures_.size());
        for (const PlacedStructure& s : structures_) {
            net::StructureEntry e;
            e.id = s.id;
            e.type = config_.structures->types()[size_t(s.type)].id;
            e.position = s.placement.position;
            e.yaw = float(s.placement.yaw);
            e.owner = s.owner_name;
            e.name = s.name;
            e.state = uint8_t(s.state);
            if (s.state == StructureState::building) e.ready_in = uint16_t(std::clamp<int64_t>(s.ready_at - now, 0, 65535));
            e.condition = uint8_t(std::clamp(std::lround(s.condition * 100), 0L, 100L));
            e.locked = locked_to(s, client.name);
            e.decor_rev = decor_rev(s.id);
            sync.structures.push_back(std::move(e));
        }
        sync.services = civic_services_;
        sync.cities = city_marks_;
        sync.villagers = villager_entries();  // H11
    }
    for (size_t i = 0; i < gates_.size() && i < net::max_gates_synced; ++i) {
        const MapGate& g = gates_[i];
        // A console's three settings in its name (its keypad takes one, D3).
        const bool choice = g.console && !g.console->choice.empty();
        const std::string name = choice ? std::format("{} ({}% / {}% / {}%)", g.name, g.console->values[0],
                                                      g.console->values[1], g.console->values[2])
                                        : g.name;
        sync.gates.push_back({name, g.from, g.to, float(g.height), g.outside, g.has_panel, g.panel, g.panel_look,
                              !g.panel_alone() && gate_shut_to(i, client.name), g.code > 0 || choice});
    }
    link_.send(client.endpoint, net::encode(sync));
    client.structures_sync_tick = tick_;
}

// /place <type> [quarter turns], /unplace and /deed <type>: admins only.
void GameServer::structure_command(Client& client, const ChatCommand& command) {
    const char* word_of = command.kind == ChatCommand::Kind::place     ? "place"
                          : command.kind == ChatCommand::Kind::unplace ? "unplace"
                                                                       : "deed";
    // Answered, and logged (an admin changing the world).
    const auto tell = [&](const std::string& line) {
        chat_->notice(client.name, line);
        if (client.admin) say(std::format("{} /{}: {}", client.name, word_of, line));
    };
    if (!client.admin) {
        tell(std::format("No command or emote /{}. /help lists the commands.", word_of));
        return;
    }
    if (!config_.structures || config_.structures->types().empty()) {
        tell("No structures here (game/structures/structures.ini wasn't loaded).");
        return;
    }
    const StructureBook& book = *config_.structures;
    const Vec3 me = client.state.position;
    if (command.kind == ChatCommand::Kind::unplace) {
        const PlacedStructure* nearest = nullptr;
        double best = unplace_reach;
        for (const PlacedStructure& s : structures_) {
            const StructureBox b = structure_box(book.types()[size_t(s.type)], s.placement);
            const double dx = std::max({b.min_x - me.x, 0.0, me.x - b.max_x});
            const double dz = std::max({b.min_z - me.z, 0.0, me.z - b.max_z});
            const double d = std::hypot(dx, dz);
            if (d <= best) best = d, nearest = &s;
        }
        if (nearest == nullptr) {
            tell(std::format("No structure within {:.0f} m.", unplace_reach));
            return;
        }
        const std::string name = book.types()[size_t(nearest->type)].name;
        const std::string owner = nearest->owner_name;
        tell(remove_structure(nearest->id)
                 ? name + " taken away" + (owner.empty() ? "." : ", its deed back to " + owner + ".")
                 : name + " couldn't be taken away (see the server's log).");
        return;
    }
    // The type: an id, or the start of one only a type has.
    std::string word = command.text, rest;
    if (const size_t space = word.find(' '); space != std::string::npos) {
        rest = word.substr(space + 1);
        word.resize(space);
    }
    for (char& c : word) c = char(std::tolower(static_cast<unsigned char>(c)));
    const bool deeds = command.kind == ChatCommand::Kind::deed;
    std::vector<const StructureType*> matches;
    for (const StructureType& t : book.types()) {
        if (t.id == word) {
            matches = {&t};
            break;
        }
        if (t.id.starts_with(word)) matches.push_back(&t);
    }
    if (word.empty() || matches.size() != 1) {
        if (matches.empty()) {
            tell(std::format("No {}structure type starts with \"{}\".", deeds ? "placeable " : "", word));
            return;
        }
        std::string line;
        for (const StructureType* t : matches) {
            if (!line.empty() && line.size() + t->id.size() + 2 > chat_max_length) {
                tell(line);
                line.clear();
            }
            line += (line.empty() ? "" : ", ") + t->id;
        }
        tell(line);
        tell(deeds ? std::format("{} types. /deed <type> gives you its deed.", matches.size())
                   : std::format("{} types. /place <type> [quarter turns] places one in front of you.",
                                 matches.size()));
        return;
    }
    const StructureType& type = *matches[0];
    if (deeds) {
        const std::string id = "deed_" + type.id;
        if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr ||
            config_.catalog->find(id) == nullptr) {
            tell(store_ == nullptr || client.character == 0 ? "Deeds need a saved character."
                                                             : "No deed item " + id + " (game/items/deeds.ini).");
            return;
        }
        ItemInstance deed;
        deed.owner_id = client.character;
        deed.def_id = id;
        store_->grant_item(deed);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        tell(std::format("Deed for a {} given. Use it from your inventory to place it.", type.name));
        return;
    }
    int turns = 0;
    if (!rest.empty()) {
        try {
            turns = std::stoi(rest);
        } catch (const std::exception&) {
            tell("Quarter turns are a number: /place <type> [quarter turns].");
            return;
        }
    }
    // In front of you, its +Z side toward you (0 yaw faces -Z), clear of you.
    const double yaw = client.state.yaw;
    const int quarter = structure_quarter(yaw) + turns;
    const double reach = std::max({-type.min_x, type.max_x, -type.min_z, type.max_z}) + 3;
    const Vec3 at{me.x - std::sin(yaw) * reach, me.y, me.z - std::cos(yaw) * reach};
    std::string refusal;
    const int index = book.index_of(type.id);
    const uint64_t id = place_structure(index, at, quarter, &refusal);
    tell(id != 0 ? std::format("{} placed ({}). /unplace near it takes it away.", type.name, id)
                 : std::format("Can't place {}: {}.", type.name, refusal));
}

} // namespace swbfo::core
