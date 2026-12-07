// Player structures on a planet (docs/HOUSING.md): placed and taken away,
// put into the world (their collision, their flattened ground, the trees
// and rocks they clear), saved (StructureStore) and sent to every player as
// StructureSync. An admin's /place, /unplace and /deed; a player's deed
// (StructurePlaceRequest), under placement's rules and their lots; a
// construction site standing for its type's BuildSeconds before the
// structure does.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double admin_gap = 1.0;      // meters kept between an admin's structure and another's ground
constexpr double unplace_reach = 5.0;  // meters from a structure's ground /unplace finds it
constexpr double place_reach = 64.0;   // meters from its owner a deed's structure may go up

double snap_float(double v) { return double(float(v)); }  // as StructureSync carries it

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
}

std::vector<PlacementKeepout> GameServer::placement_keepouts() const {
    std::vector<PlacementKeepout> out = keepouts_;
    for (const TownArea& town : towns_) out.push_back({town.name, town.center, town.radius + town_keepout_margin});
    for (const net::Vendor& v : vendors_) {
        if (v.kind == "travel" || v.kind == "travel_offworld") out.push_back({v.name, v.position, site_keepout});
    }
    return out;
}

int64_t GameServer::unix_now() const {
    if (unix_clock_) return unix_clock_();
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

Placement GameServer::ground_placement(Vec3 at, int quarter) const {
    // On the ground at its origin (Galaxies flattens to it), as floats: as
    // every client will have it.
    const Vec3 p{snap_float(at.x), 0, snap_float(at.z)};
    return {{p.x, snap_float(world_.terrain().height_at(p.x, p.z)), p.z}, structure_yaw(quarter)};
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
    if (s.is_public) return false;
    return std::find(s.entry.begin(), s.entry.end(), name) == s.entry.end();
}

void GameServer::save_structure(const PlacedStructure& s) {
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
    placed.placement = ground_placement(at, quarter);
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

std::string GameServer::place_from_deed(Client& client, uint64_t item_id, Vec3 at, int quarter, bool check_only) {
    if (!config_.structures || config_.structures->types().empty()) return "structures can't be placed here";
    if (conquest_) return "not in a battle";
    if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        return "structures need a saved character";
    }
    const auto item = std::find_if(client.items.begin(), client.items.end(),
                                   [&](const ItemInstance& inst) { return inst.id == item_id; });
    if (item == client.items.end()) return "you don't have that deed";
    const ItemDef* def = config_.catalog->find(item->def_id);
    if (def == nullptr || def->kind != ItemKind::deed) return "that isn't a deed";
    const StructureBook& book = *config_.structures;
    const int type = book.index_of(def->deed);
    if (type < 0) return "that deed's structure isn't known here";
    const StructureType& t = book.types()[size_t(type)];
    if (t.kind == StructureKind::civic) return "a city puts that up";
    if (client.life != Life::alive) return "not while you're down";
    const Vec3 me = client.state.position;
    if (std::hypot(at.x - me.x, at.z - me.z) > place_reach) return "too far from you";
    const int used = lots_of(client.character);
    if (used + t.lots > character_lots) {
        return std::format("it takes {} lot{}; you have {} of {} left", t.lots, t.lots == 1 ? "" : "s",
                           character_lots - used, character_lots);
    }
    const Placement placement = ground_placement(at, quarter);
    if (std::string why = check_placement(book, t, placement, world_, structures_, placement_keepouts());
        !why.empty()) {
        return why;
    }
    if (check_only) return {};

    // Up it goes: the deed spent, its construction site standing.
    const ItemInstance deed = *item;
    const bool spent = deed.quantity > 1 ? store_->update_item_quantity(deed.id, deed.quantity - 1)
                                         : store_->remove_item(deed.id);
    if (!spent) return "the deed couldn't be used";
    PlacedStructure placed;
    placed.type = type;
    placed.placement = placement;
    placed.owner = client.character;
    placed.owner_name = client.name;
    placed.state = StructureState::building;
    placed.deed = def->id;
    placed.grade = int(deed.grade);
    placed.placed_at = placed.accrued_at = unix_now();
    placed.ready_at = placed.placed_at + int64_t(std::ceil(std::max(0.0, t.build_seconds)));
    if (StructureStore* store = structure_store()) {
        try {
            placed.id = store->create_structure({config_.planet, t.id, placed}).placed.id;
        } catch (const std::exception& error) {
            store_->grant_item(deed);  // given back
            say(std::format("structure save error: {}", error.what()));
            return "it couldn't be saved";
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
    notify(client.entity, std::format("Your {} is going up: {} lot{} of your {} used", t.name, used + t.lots,
                                      used + t.lots == 1 ? "" : "s", character_lots));
    return {};
}

bool GameServer::remove_structure(uint64_t id) {
    const auto it = std::find_if(structures_.begin(), structures_.end(),
                                 [&](const PlacedStructure& s) { return s.id == id; });
    if (it == structures_.end()) return false;
    const PlacedStructure gone = *it;
    // An owner's: packed up, its deed back to them, wherever they are.
    if (gone.owner != 0 && store_ != nullptr && !gone.deed.empty()) {
        ItemInstance deed;
        deed.owner_id = gone.owner;
        deed.def_id = gone.deed;
        deed.grade = clamp_grade(gone.grade);
        try {
            store_->grant_item(deed);
        } catch (const std::exception& error) {
            say(std::format("structure {}: its deed couldn't be given back ({}); left standing", id, error.what()));
            return false;
        }
        for (Client& c : clients_) {
            if (c.character != gone.owner) continue;
            c.items = store_->list_items(c.character);
            ++c.inventory_rev;
            c.last_sync_tick = 0;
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
    say(std::format("structure {} taken away{}", id, gone.owner != 0 ? ", its deed back to " + gone.owner_name : ""));
    return true;
}

void GameServer::update_structures() {
    if (structures_.empty() || tick_ - structures_tick_ < uint32_t(std::max(1.0, config_.tick_rate))) return;
    structures_tick_ = tick_;
    const int64_t now = unix_now();
    bool changed = false;
    for (PlacedStructure& s : structures_) {
        if (s.state == StructureState::building && now >= s.ready_at) {
            s.state = StructureState::standing;
            save_structure(s);
            changed = true;
            for (const Client& c : clients_) {
                if (c.character == s.owner && s.owner != 0) {
                    notify(c.entity, std::format("Your {} is finished",
                                                 config_.structures->types()[size_t(s.type)].name));
                }
            }
        }
    }
    if (changed) {
        // Its walls and ground haven't moved: only what's sent.
        ++structures_rev_;
        for (Client& c : clients_) c.structures_sync_tick = 0;
    }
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
        const int64_t now = unix_now();
        sync.structures.reserve(structures_.size());
        for (const PlacedStructure& s : structures_) {
            net::StructureEntry e;
            e.id = s.id;
            e.type = config_.structures->types()[size_t(s.type)].id;
            e.position = s.placement.position;
            e.quarter = uint8_t(structure_quarter(s.placement.yaw));
            e.owner = s.owner_name;
            e.name = s.name;
            e.state = uint8_t(s.state);
            if (s.state == StructureState::building) e.ready_in = uint16_t(std::clamp<int64_t>(s.ready_at - now, 0, 65535));
            e.condition = uint8_t(std::clamp(std::lround(s.condition * 100), 0L, 100L));
            e.locked = locked_to(s, client.name);
            sync.structures.push_back(std::move(e));
        }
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
        if (deeds && t.kind == StructureKind::civic) continue;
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
