// Player structures on a planet (docs/HOUSING.md): placed and taken away,
// put into the world (their collision, their flattened ground, the trees
// and rocks they clear) and sent to every player as StructureSync. Phase H1:
// an admin's /place and /unplace; deeds, owners and the store come with H2.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double structure_gap = 1.0;     // meters kept between two structures' ground
constexpr double unplace_reach = 5.0;     // meters from a structure's ground /unplace finds it

double snap_float(double v) { return double(float(v)); }  // as StructureSync carries it

} // namespace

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
    placed.id = next_structure_id_;
    placed.type = type;
    // On the ground at its origin (Galaxies flattens to it), as floats: as
    // every client will have it.
    const Vec3 p{snap_float(at.x), 0, snap_float(at.z)};
    placed.placement = {{p.x, snap_float(world_.terrain().height_at(p.x, p.z)), p.z}, structure_yaw(quarter)};
    const StructureBox box = structure_box(t, placed.placement);
    for (const PlacedStructure& other : structures_) {
        const StructureType& o = book.types()[size_t(other.type)];
        if (box.overlaps(structure_box(o, other.placement), structure_gap)) {
            return refuse(std::format("too close to another structure ({})", o.name));
        }
    }
    if (world_.near_structure(placed.placement.position, 2.0)) {
        return refuse("there's a building there");
    }
    ++next_structure_id_;
    structures_.push_back(placed);
    structures_changed();
    say(std::format("structure {} ({}) placed at {:.1f} {:.1f} {:.1f}", placed.id, t.id, placed.placement.position.x,
                    placed.placement.position.y, placed.placement.position.z));
    return placed.id;
}

bool GameServer::remove_structure(uint64_t id) {
    const auto it = std::find_if(structures_.begin(), structures_.end(),
                                 [&](const PlacedStructure& s) { return s.id == id; });
    if (it == structures_.end()) return false;
    structures_.erase(it);
    structures_changed();
    say(std::format("structure {} taken away", id));
    return true;
}

std::optional<Heightfield::Area> GameServer::take_structure_changes() {
    std::optional<Heightfield::Area> changes;
    changes.swap(structure_changes_);
    return changes;
}

void GameServer::structures_changed() {
    ++structures_rev_;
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
        sync.structures.reserve(structures_.size());
        for (const PlacedStructure& s : structures_) {
            sync.structures.push_back({s.id, config_.structures->types()[size_t(s.type)].id, s.placement.position,
                                       uint8_t(structure_quarter(s.placement.yaw))});
        }
    }
    link_.send(client.endpoint, net::encode(sync));
    client.structures_sync_tick = tick_;
}

// /place <type> [quarter turns] and /unplace: admins only, until deeds (H2).
void GameServer::structure_command(Client& client, const ChatCommand& command) {
    // Answered, and logged (an admin changing the world).
    const auto tell = [&](const std::string& line) {
        chat_->notice(client.name, line);
        if (client.admin) say(std::format("{} /{}: {}", client.name,
                                          command.kind == ChatCommand::Kind::place ? "place" : "unplace", line));
    };
    if (!client.admin) {
        tell(std::format("No command or emote /{}. /help lists the commands.",
                         command.kind == ChatCommand::Kind::place ? "place" : "unplace"));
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
        remove_structure(nearest->id);
        tell(name + " taken away.");
        return;
    }
    // The type: an id, or the start of one only a type has.
    std::string word = command.text, rest;
    if (const size_t space = word.find(' '); space != std::string::npos) {
        rest = word.substr(space + 1);
        word.resize(space);
    }
    for (char& c : word) c = char(std::tolower(static_cast<unsigned char>(c)));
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
            tell(std::format("No structure type starts with \"{}\".", word));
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
        tell(std::format("{} types. /place <type> [quarter turns] places one in front of you.", matches.size()));
        return;
    }
    const StructureType& type = *matches[0];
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
