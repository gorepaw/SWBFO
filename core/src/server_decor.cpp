// Decor in player structures (docs/HOUSING.md, Part 2): furniture an admin
// places in a structure's rooms (DecorEdit), sent to whoever's near
// (DecorSync); storage containers among it that hold items (ContainerRequest);
// private crafting stations that are workbenches for whoever may come in.
// Saved through StructureStore's structure items; given back to the owner's
// inventory when the structure packs up.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <numbers>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double decor_reach = 12.0;      // meters from the decorator a piece may go
constexpr double container_reach = 4.0;   // meters from a container to use it
constexpr double station_reach = 3.0;     // meters from a placed station to craft at it
constexpr double decor_push_range = 100.0;  // meters: who's sent a structure's decor as it changes

bool equipped(const std::vector<CharacterLoadout>& loadouts, uint64_t item_id) {
    for (const CharacterLoadout& cl : loadouts) {
        if (cl.primary_id == item_id || cl.sidearm_id == item_id || cl.secondary_id == item_id) return true;
        for (const auto& [slot, id] : cl.gear_ids) {
            if (id == item_id) return true;
        }
        for (const auto& [slot, id] : cl.appearance_ids) {
            if (id == item_id) return true;
        }
    }
    return false;
}

float wrap_angle(float a) {
    if (!std::isfinite(a)) return 0;
    const double pi = std::numbers::pi;
    return float(std::remainder(double(a), 2 * pi));
}

} // namespace

void GameServer::load_decor() {
    decor_.clear();
    StructureStore* store = structure_store();
    if (store == nullptr) return;
    size_t count = 0;
    try {
        for (const PlacedStructure& s : structures_) {
            std::vector<StructureItem> items = store->list_structure_items(s.id);
            migrate_structure_retired(s.owner, items);  // (report 349)
            if (items.empty()) continue;
            count += items.size();
            decor_[s.id].items = std::move(items);
        }
    } catch (const std::exception& error) {
        say(std::format("decor load error: {}", error.what()));
    }
    if (count > 0) say(std::format("{} piece(s) of decor and stored item(s) in {} structure(s)", count, decor_.size()));
}

void GameServer::migrate_structure_retired(uint64_t structure_owner, std::vector<StructureItem>& items) {
    StructureStore* store = structure_store();
    if (store == nullptr || store_ == nullptr || config_.catalog == nullptr) return;
    RetiredMigration migration;
    std::vector<uint64_t> given_back;
    for (StructureItem& i : items) {
        bool refund = false;
        const std::string to = retired_replacement(*config_.catalog, i.item.def_id, i.item.quantity, migration, &refund);
        if (!to.empty()) {
            i.item.def_id = to;
            store->save_structure_item(i);
            continue;
        }
        if (!refund) continue;
        // Refunded: back to its owner's inventory (a vendor's stock to whoever
        // stocked it), whose next login refunds it. Not a container with
        // things in it: that stays, and is said.
        if (std::any_of(items.begin(), items.end(), [&](const StructureItem& o) { return o.container == i.id; })) {
            say(std::format("structure {}: retired item {} holds items: left in place", i.structure, i.item.def_id));
            continue;
        }
        const uint64_t owner = i.owner != 0 ? i.owner : structure_owner;
        if (owner == 0) continue;
        ItemInstance back = i.item;
        back.id = 0;
        back.owner_id = owner;
        store_->grant_item(back);
        store->remove_structure_item(i.id);
        given_back.push_back(i.id);
        say(std::format("structure {}: retired item {} given back to character {} to be refunded", i.structure,
                        i.item.def_id, owner));
    }
    std::erase_if(items, [&](const StructureItem& i) {
        return std::find(given_back.begin(), given_back.end(), i.id) != given_back.end();
    });
    warn_unknown_items(migration, "a structure");
}

std::vector<StructureItem> GameServer::structure_items(uint64_t structure) const {
    const auto it = decor_.find(structure);
    return it == decor_.end() ? std::vector<StructureItem>{} : it->second.items;
}

uint16_t GameServer::decor_rev(uint64_t structure) const {
    const auto it = decor_.find(structure);
    return it == decor_.end() ? 0 : it->second.rev;
}

void GameServer::decor_changed(const PlacedStructure& s) {
    StructureDecor& decor = decor_[s.id];
    if (++decor.rev == 0) decor.rev = 1;
    // Everyone's StructureSync carries the new rev within a second
    // (update_structures); those near are sent it now.
    decor_dirty_ = true;
    for (Client& c : clients_) {
        if (c.bot) continue;
        const Vec3 d = c.state.position - s.placement.position;
        if (std::hypot(d.x, d.z) <= decor_push_range) send_decor_sync(c, s.id);
    }
}

void GameServer::send_decor_sync(Client& client, uint64_t structure) {
    net::DecorSync sync;
    sync.structure = structure;
    if (const auto it = decor_.find(structure); it != decor_.end()) {
        sync.rev = it->second.rev;
        QualityScore score;
        for (const StructureItem& i : it->second.items) {
            if (i.container != 0) continue;
            const ItemDef* def = config_.catalog ? config_.catalog->find(i.item.def_id) : nullptr;
            const int quality = def ? item_quality(*def, i.item.grade, i.item.color_json) : 0;
            score.add(quality);
            if (sync.pieces.size() >= net::max_decor_synced) continue;
            net::DecorPiece p;
            p.quality = uint8_t(quality);
            p.id = i.id;
            p.def_id = i.item.def_id;
            p.grade = uint8_t(i.item.grade);
            p.name = is_vendor(i) ? vendor_name(i) : i.item.custom_name;  // (a vendor's: H9)
            p.cell = uint8_t(std::clamp(i.cell, 0, 255));
            p.position = i.position;
            p.yaw = float(i.yaw);
            p.pitch = float(i.pitch);
            p.roll = float(i.roll);
            sync.pieces.push_back(std::move(p));
        }
        sync.quality_total = uint32_t(score.total);
        sync.quality_pieces = uint16_t(score.pieces);
    }
    link_.send(client.endpoint, net::encode(sync));
}

void GameServer::handle_decor_request(Client& client, const net::DecorRequest& request) {
    const auto it = std::find_if(structures_.begin(), structures_.end(),
                                 [&](const PlacedStructure& s) { return s.id == request.structure; });
    if (it == structures_.end()) return;
    send_decor_sync(client, request.structure);
}

bool GameServer::may_decorate(const Client& client, const PlacedStructure& s, std::string* why) const {
    const auto refuse = [&](const char* text) {
        if (why) *why = text;
        return false;
    };
    if (s.owner == 0) return refuse("Nobody owns this structure.");
    const bool admin = s.owner == client.character ||
                       std::find(s.admins.begin(), s.admins.end(), client.name) != s.admins.end();
    if (!admin) return refuse("Only its owner and admins decorate it.");
    if (s.state == StructureState::building) return refuse("It's still going up.");
    if (s.state == StructureState::condemned) return refuse("It's condemned: pay its repairs first.");
    return true;
}

void GameServer::handle_decor_edit(Client& client, const net::DecorEdit& edit) {
    if (client.decor_reply && client.decor_reply->serial == edit.serial && edit.serial != 0) {
        link_.send(client.endpoint, net::encode(*client.decor_reply));  // (our reply was lost)
        return;
    }
    net::DecorReply reply;
    reply.serial = edit.serial;
    const auto answer = [&](bool ok, const std::string& message, uint64_t piece = 0) {
        reply.ok = ok;
        reply.message = message;
        reply.piece = piece;
        client.decor_reply = reply;
        link_.send(client.endpoint, net::encode(reply));
    };
    if (!config_.structures || store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        return answer(false, "Decorating needs a saved character.");
    }
    if (client.life != Life::alive) return answer(false, "Not while you're down.");
    const auto sit = std::find_if(structures_.begin(), structures_.end(),
                                  [&](const PlacedStructure& s) { return s.id == edit.structure; });
    if (sit == structures_.end()) return answer(false, "That structure isn't here.");
    PlacedStructure& s = *sit;
    const StructureType& type = config_.structures->types()[size_t(s.type)];
    std::string refusal;
    const bool admin = may_decorate(client, s, &refusal);
    StructureDecor& decor = decor_[s.id];
    // A vendor (H9): put in by those on its Vendor list too, and moved or
    // picked up by its own owner.
    if (!admin) {
        bool allowed = false;
        if (edit.action == net::DecorEdit::place) {
            const auto item = std::find_if(client.items.begin(), client.items.end(),
                                           [&](const ItemInstance& i) { return i.id == edit.id; });
            const ItemDef* def = item == client.items.end() ? nullptr : config_.catalog->find(item->def_id);
            allowed = def != nullptr && def->decor_terminal == "vendor" && s.owner != 0 &&
                      s.state == StructureState::standing &&
                      std::find(s.vendors.begin(), s.vendors.end(), client.name) != s.vendors.end();
            if (def != nullptr && def->decor_terminal == "vendor" && !allowed) {
                refusal = "Only its owner, admins and its Vendor list put a vendor in it.";
            }
        } else {
            allowed = std::any_of(decor.items.begin(), decor.items.end(), [&](const StructureItem& i) {
                return i.id == edit.id && i.owner == client.character && is_vendor(i);
            });
        }
        if (!allowed) return answer(false, refusal);
    }
    const Vec3 me = structure_local(s.placement, client.state.position);
    if (decor_cell(type, me) < 0) return answer(false, "Stand inside it to decorate.");
    StructureStore* store = structure_store();

    // Where it goes: in a room, in reach.
    const auto where = [&](int& cell) -> std::string {
        const Vec3 p = edit.position;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return "That isn't anywhere.";
        const Vec3 d = p - me;
        if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > decor_reach) return "That's too far from you.";
        cell = decor_cell(type, p);
        if (cell < 0) return "That isn't inside a room.";
        return {};
    };
    const auto set_pose = [&](StructureItem& i, int cell) {
        i.cell = cell;
        i.position = {double(float(edit.position.x)), double(float(edit.position.y)), double(float(edit.position.z))};
        i.yaw = wrap_angle(edit.yaw);
        i.pitch = wrap_angle(edit.pitch);
        i.roll = wrap_angle(edit.roll);
    };

    switch (edit.action) {
    case net::DecorEdit::place: {
        const auto item = std::find_if(client.items.begin(), client.items.end(),
                                       [&](const ItemInstance& i) { return i.id == edit.id; });
        if (item == client.items.end()) return answer(false, "You don't have that.");
        const ItemDef* def = config_.catalog->find(item->def_id);
        if (def == nullptr || def->kind != ItemKind::decor) return answer(false, "Only decor is placed in a structure.");
        const int placed = int(std::count_if(decor.items.begin(), decor.items.end(),
                                             [](const StructureItem& i) { return i.container == 0; }));
        const int limit = decor_limit(type, s);
        if (placed >= limit) return answer(false, std::format("It holds {} pieces of decor, no more.", limit));
        // A vendor: as many out (every planet's) as their Merchant level allows.
        const bool vendor = def->decor_terminal == "vendor";
        if (vendor) {
            const int level = config_.professions
                                  ? profession_standing(*config_.professions, client.professions, "merchant").level
                                  : 0;
            const int most = vendor_count(level);
            int out = 0;
            if (galaxy_servers) {
                for (const GameServer* g : galaxy_servers()) out += g->vendors_owned(client.character);
            } else {
                out = vendors_owned(client.character);
            }
            if (out >= most) {
                return answer(false, std::format("You have {} vendor{} out, as many as a level {} Merchant may.", out,
                                                 out == 1 ? "" : "s", level));
            }
        }
        // A City Quest Terminal (docs/HOUSING.md, H12): in a building within
        // a player city's limits, as many in the city as its rank (a
        // settlement: one).
        if (def->decor_terminal == "city_quests") {
            const City* city = city_at(s.placement.position);
            if (city == nullptr) return answer(false, "A City Quest Terminal goes in a building inside a player city.");
            int out = 0;
            for (const PlacedStructure& other : structures_) {
                const City* there = city_at(other.placement.position);
                const auto d = decor_.find(other.id);
                if (there == nullptr || there->id != city->id || d == decor_.end()) continue;
                for (const StructureItem& i : d->second.items) {
                    const ItemDef* placed_def = i.container == 0 ? config_.catalog->find(i.item.def_id) : nullptr;
                    if (placed_def != nullptr && placed_def->decor_terminal == "city_quests") ++out;
                }
            }
            if (const int most = std::max(1, city->rank); out >= most) {
                return answer(false, std::format("{} has {} City Quest Terminal{}, as many as its rank allows.", city->name,
                                                 out, out == 1 ? "" : "s"));
            }
        }
        // A city's War Terminal (Civic structures): in a building within a
        // Township's limits or more's, city_war_terminals in the city.
        if (def->decor_terminal == "war") {
            const City* city = city_at(s.placement.position);
            if (city == nullptr) return answer(false, "A War Terminal goes in a building inside a player city.");
            if (city->rank < city_war_terminal_rank) {
                return answer(false, std::format("{} must be a {} for a War Terminal.", city->name,
                                                 city_rules_->rank_name(city_war_terminal_rank)));
            }
            int out = 0;
            for (const PlacedStructure& other : structures_) {
                const City* there = city_at(other.placement.position);
                const auto d = decor_.find(other.id);
                if (there == nullptr || there->id != city->id || d == decor_.end()) continue;
                for (const StructureItem& i : d->second.items) {
                    const ItemDef* placed_def = i.container == 0 ? config_.catalog->find(i.item.def_id) : nullptr;
                    if (placed_def != nullptr && placed_def->decor_terminal == "war") ++out;
                }
            }
            if (out >= city_war_terminals_a_city) return answer(false, std::format("{} has its War Terminal already.", city->name));
        }
        // A city's mission terminal (Civic structures): in a building within
        // a Village's limits or more's, one of each kind in the city.
        if (const std::string kind = city_mission_terminal_kind(def->decor_terminal); !kind.empty()) {
            const City* city = city_at(s.placement.position);
            if (city == nullptr) return answer(false, std::format("A {} goes in a building inside a player city.", def->display_name));
            if (city->rank < city_mission_terminal_rank) {
                return answer(false, std::format("{} must be a {} for its {}.", city->name,
                                                 city_rules_->rank_name(city_mission_terminal_rank), def->display_name));
            }
            for (const PlacedStructure& other : structures_) {
                const City* there = city_at(other.placement.position);
                const auto d = decor_.find(other.id);
                if (there == nullptr || there->id != city->id || d == decor_.end()) continue;
                for (const StructureItem& i : d->second.items) {
                    const ItemDef* placed_def = i.container == 0 ? config_.catalog->find(i.item.def_id) : nullptr;
                    if (placed_def != nullptr && placed_def->decor_terminal == def->decor_terminal) {
                        return answer(false, std::format("{} has its {} already.", city->name, def->display_name));
                    }
                }
            }
        }
        int cell = -1;
        if (std::string why = where(cell); !why.empty()) return answer(false, why);
        StructureItem piece;
        piece.structure = s.id;
        piece.item = *item;
        piece.item.id = 0;
        piece.item.owner_id = 0;
        piece.item.quantity = 1;
        if (vendor) piece.owner = client.character;
        set_pose(piece, cell);
        try {
            if (store != nullptr) piece = store->add_structure_item(piece);
            else piece.id = next_structure_item_++;
            const bool spent = item->quantity > 1 ? store_->update_item_quantity(item->id, item->quantity - 1)
                                                  : store_->remove_item(item->id);
            if (!spent) {
                if (store != nullptr) store->remove_structure_item(piece.id);
                return answer(false, "That couldn't be placed.");
            }
        } catch (const std::exception& error) {
            say(std::format("decor place error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be placed.");
        }
        decor.items.push_back(piece);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        decor_changed(s);
        return answer(true, std::format("{} placed ({} of {}).", item_name(def->id), placed + 1, limit), piece.id);
    }
    case net::DecorEdit::move:
    case net::DecorEdit::pickup: {
        const auto it = std::find_if(decor.items.begin(), decor.items.end(), [&](const StructureItem& i) {
            return i.id == edit.id && i.container == 0;
        });
        if (it == decor.items.end()) return answer(false, "That piece isn't here.");
        const Vec3 d = it->position - me;
        if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > decor_reach) return answer(false, "That's too far from you.");
        if (edit.action == net::DecorEdit::move) {
            int cell = -1;
            if (std::string why = where(cell); !why.empty()) return answer(false, why);
            StructureItem moved = *it;
            set_pose(moved, cell);
            try {
                if (store != nullptr) store->save_structure_item(moved);
            } catch (const std::exception& error) {
                say(std::format("decor move error for {}: {}", client.name, error.what()));
                return answer(false, "That couldn't be moved.");
            }
            *it = moved;
            decor_changed(s);
            return answer(true, "", moved.id);
        }
        const uint64_t id = it->id;
        // A vendor (H9): it and its stock back to its owner, wherever they
        // are, with its maintenance pool (an admin may pick up anyone's).
        if (it->owner != 0 && is_vendor(*it)) {
            const uint64_t owner = it->owner;
            const std::string name = vendor_name(*it);
            if (!return_vendor(decor, id)) return answer(false, "That couldn't be picked up.");
            decor_changed(s);
            return answer(true,
                          owner == client.character
                              ? name + " picked up, its stock with it."
                              : std::format("{} picked up: it and its stock are back with {}.", name, character_name(owner)),
                          id);
        }
        if (std::any_of(decor.items.begin(), decor.items.end(), [&](const StructureItem& i) { return i.container == id; })) {
            return answer(false, "Empty it first.");
        }
        const std::string name = item_name(it->item.def_id);
        try {
            ItemInstance back = it->item;
            back.id = 0;
            back.owner_id = client.character;
            store_->grant_item(back);
            if (store != nullptr) store->remove_structure_item(id);
        } catch (const std::exception& error) {
            say(std::format("decor pickup error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be picked up.");
        }
        decor.items.erase(it);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        decor_changed(s);
        return answer(true, name + " picked up.", id);
    }
    default:
        return answer(false, "That isn't something decorating does.");
    }
}

void GameServer::handle_container_request(Client& client, const net::ContainerRequest& request) {
    if (client.container_reply && client.container_reply->serial == request.serial && request.serial != 0 &&
        request.action != net::ContainerRequest::open) {
        link_.send(client.endpoint, net::encode(*client.container_reply));  // (our reply was lost)
        return;
    }
    net::ContainerSync reply;
    reply.serial = request.serial;
    reply.structure = request.structure;
    reply.piece = request.piece;
    const StructureItem* box = nullptr;
    StructureDecor* decor = nullptr;
    const auto answer = [&](bool ok, const std::string& message) {
        reply.ok = ok;
        reply.message = message;
        if (box != nullptr && decor != nullptr) {
            for (const StructureItem& i : decor->items) {
                if (i.container != box->id || reply.items.size() >= net::max_container_items) continue;
                ItemInstance shown = i.item;
                shown.id = i.id;
                reply.items.push_back(std::move(shown));
            }
        }
        client.container_reply = reply;
        link_.send(client.endpoint, net::encode(reply));
    };
    if (!config_.structures || store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        return answer(false, "Storage needs a saved character.");
    }
    const auto sit = std::find_if(structures_.begin(), structures_.end(),
                                  [&](const PlacedStructure& s) { return s.id == request.structure; });
    if (sit == structures_.end()) return answer(false, "That structure isn't here.");
    PlacedStructure& s = *sit;
    if (std::string why; !may_decorate(client, s, &why)) {
        return answer(false, why == "Only its owner and admins decorate it." ? "Only its owner and admins use its storage."
                                                                             : why);
    }
    decor = &decor_[s.id];
    const auto bit = std::find_if(decor->items.begin(), decor->items.end(), [&](const StructureItem& i) {
        return i.id == request.piece && i.container == 0;
    });
    if (bit == decor->items.end()) return answer(false, "That isn't here.");
    const ItemDef* box_def = config_.catalog->find(bit->item.def_id);
    if (box_def == nullptr || box_def->decor_container <= 0) return answer(false, "That doesn't hold anything.");
    const Vec3 at = place_point(s.placement, bit->position);
    const Vec3 d = client.state.position - at;
    if (std::hypot(d.x, d.z) > container_reach || std::abs(d.y) > 3) return answer(false, "Stand by it to use it.");
    box = &*bit;
    const uint64_t box_id = box->id;
    const int capacity = container_capacity(box_def->decor_container, int(box->item.grade));
    reply.capacity = uint16_t(std::clamp(capacity, 0, 65535));
    StructureStore* store = structure_store();
    // (`box` points into decor->items: refound after the vector changes.)
    const auto refind = [&] {
        box = nullptr;
        for (const StructureItem& i : decor->items) {
            if (i.id == box_id) box = &i;
        }
    };

    switch (request.action) {
    case net::ContainerRequest::open: return answer(true, "");
    case net::ContainerRequest::put: {
        const auto item = std::find_if(client.items.begin(), client.items.end(),
                                       [&](const ItemInstance& i) { return i.id == request.item; });
        if (item == client.items.end()) return answer(false, "You don't have that.");
        const ItemDef* def = config_.catalog->find(item->def_id);
        if (def == nullptr || item_no_trade(*def)) return answer(false, "That stays with you.");
        if (def->id == rescue_beacon_item) return answer(false, "Your rescue beacon stays with you.");
        if (def->kind == ItemKind::decor && def->decor_container > 0) return answer(false, "Storage doesn't go in storage.");
        if (equipped(client.char_loadouts, item->id) || item_in_ship_loadouts(client.ship_loadouts, item->id)) {
            return answer(false, "Unequip that first.");
        }
        const int held = int(std::count_if(decor->items.begin(), decor->items.end(),
                                           [&](const StructureItem& i) { return i.container == box_id; }));
        if (held >= capacity) return answer(false, std::format("It's full ({} items).", capacity));
        StructureItem kept;
        kept.structure = s.id;
        kept.container = box_id;
        kept.item = *item;
        kept.item.id = 0;
        kept.item.owner_id = 0;
        try {
            if (store != nullptr) kept = store->add_structure_item(kept);
            else kept.id = next_structure_item_++;
            if (!store_->remove_item(item->id)) {
                if (store != nullptr) store->remove_structure_item(kept.id);
                return answer(false, "That couldn't be put away.");
            }
        } catch (const std::exception& error) {
            say(std::format("storage put error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be put away.");
        }
        const std::string name = item_name(def->id);
        decor->items.push_back(std::move(kept));
        refind();
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        return answer(true, name + " put away.");
    }
    case net::ContainerRequest::take: {
        const auto it = std::find_if(decor->items.begin(), decor->items.end(), [&](const StructureItem& i) {
            return i.id == request.item && i.container == box_id;
        });
        if (it == decor->items.end()) return answer(false, "That isn't in it.");
        const std::string name = item_name(it->item.def_id);
        try {
            ItemInstance back = it->item;
            back.id = 0;
            back.owner_id = client.character;
            store_->grant_item(back);
            if (store != nullptr) store->remove_structure_item(it->id);
        } catch (const std::exception& error) {
            say(std::format("storage take error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be taken.");
        }
        decor->items.erase(it);
        refind();
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        return answer(true, "Took " + name + ".");
    }
    default:
        return answer(false, "That isn't something storage does.");
    }
}

bool GameServer::return_decor(const PlacedStructure& s) {
    const auto it = decor_.find(s.id);
    if (it == decor_.end() || it->second.items.empty()) {
        decor_.erase(s.id);
        return true;
    }
    std::vector<StructureItem>& items = it->second.items;
    // Vendors (H9), with their stock, back to their own owners.
    for (;;) {
        const auto v = std::find_if(items.begin(), items.end(),
                                    [&](const StructureItem& i) { return i.owner != 0 && is_vendor(i); });
        if (v == items.end()) break;
        if (!return_vendor(it->second, v->id)) return false;
    }
    if (items.empty()) {
        decor_.erase(it);
        return true;
    }
    if (s.owner == 0 || store_ == nullptr) return false;
    StructureStore* store = structure_store();
    // One by one: what's given back leaves the structure at once, so a
    // failure part way leaves the rest where they were, nothing twice.
    while (!items.empty()) {
        StructureItem& i = items.back();
        ItemInstance back = i.item;
        back.id = 0;
        back.owner_id = s.owner;
        try {
            store_->grant_item(back);
            if (store != nullptr) store->remove_structure_item(i.id);
        } catch (const std::exception& error) {
            say(std::format("structure {}: decor couldn't be given back ({})", s.id, error.what()));
            return false;
        }
        items.pop_back();
    }
    decor_.erase(it);
    return true;
}

size_t GameServer::placed_decor(uint64_t structure) const {
    const auto it = decor_.find(structure);
    if (it == decor_.end()) return 0;
    return size_t(std::count_if(it->second.items.begin(), it->second.items.end(),
                                [](const StructureItem& i) { return i.container == 0; }));
}

void GameServer::decor_command(Client& client, const std::string& text) {
    const auto tell = [&](const std::string& line) {
        chat_->notice(client.name, line);
        if (client.admin) say(std::format("{} /decor: {}", client.name, line));
    };
    if (!client.admin) {
        tell("No command or emote /decor. /help lists the commands.");
        return;
    }
    if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        tell("Decor needs a saved character.");
        return;
    }
    std::string word = text;
    word.erase(0, word.find_first_not_of(' '));
    word.erase(word.find_last_not_of(' ') + 1);
    for (char& c : word) c = char(std::tolower(static_cast<unsigned char>(c)));
    std::vector<const ItemDef*> matches;
    for (const ItemDef& def : config_.catalog->all()) {
        if (def.kind != ItemKind::decor) continue;
        if (def.id == word) {
            matches = {&def};
            break;
        }
        if (!word.empty() && def.id.starts_with(word)) matches.push_back(&def);
    }
    if (matches.size() != 1) {
        if (matches.empty()) {
            tell(word.empty() ? "/decor <item>: a decor item's id (decor_...), or the start of one."
                              : std::format("No decor item starts with \"{}\".", word));
            return;
        }
        std::string line;
        size_t shown = 0;
        for (const ItemDef* d : matches) {
            if (shown == 24) break;
            line += (line.empty() ? "" : ", ") + d->id;
            ++shown;
            if (line.size() > chat_max_length - 40) {
                tell(line);
                line.clear();
            }
        }
        if (!line.empty()) tell(line);
        tell(std::format("{} items{}. /decor <item> gives you one.", matches.size(),
                         matches.size() > shown ? std::format(" ({} shown)", shown) : std::string()));
        return;
    }
    give_item(client, matches[0]->id);
    tell(std::format("{} given. Use it from your inventory's Decor tab inside a structure of yours.",
                     item_name(matches[0]->id)));
}

std::vector<net::Workbench> GameServer::placed_stations(const Client& client, std::vector<int>* grades) const {
    std::vector<net::Workbench> out;
    if (!config_.structures || config_.catalog == nullptr) return out;
    for (const PlacedStructure& s : structures_) {
        const auto it = decor_.find(s.id);
        if (it == decor_.end() || s.state != StructureState::standing || locked_to(s, client.name)) continue;
        const Vec3 d = client.state.position - s.placement.position;
        if (std::hypot(d.x, d.z) > 200) continue;
        for (const StructureItem& i : it->second.items) {
            if (i.container != 0) continue;
            const ItemDef* def = config_.catalog->find(i.item.def_id);
            if (def == nullptr || def->decor_station.empty()) continue;
            net::Workbench wb;
            wb.name = def->display_name;
            wb.position = place_point(s.placement, i.position);
            wb.radius = station_reach;
            wb.kind = def->decor_station;
            out.push_back(std::move(wb));
            if (grades != nullptr) grades->push_back(int(i.item.grade));
        }
    }
    return out;
}

} // namespace swbfo::core
