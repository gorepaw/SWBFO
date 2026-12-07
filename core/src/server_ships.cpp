// Ships (docs/SHIPS.md): ship loadouts saved in a hub and handed to its
// battles, and in a space battle, ships summoned onto the hangars' pads,
// their derived classes and their shields.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double ship_classes_burst = 1.0;     // s: sent every snapshot this long after a change...
constexpr double ship_classes_interval = 2.0;  // ...and every this many s after that
constexpr double wreck_time = 3;               // as server_vehicles.cpp's: a vehicle this long gone is taken away

} // namespace

std::vector<ShipSpec> GameServer::build_player_ships(uint32_t entity) const {
    const Client* client = find(entity);
    if (client == nullptr || config_.catalog == nullptr) return {};
    return resolve_ships(client->ship_loadouts, client->items, *config_.catalog);
}

void GameServer::set_player_ships(uint32_t entity, std::vector<ShipSpec> ships) {
    if (Client* client = find(entity)) client->ships = std::move(ships);
}

void GameServer::save_ship_loadout(Client& client, std::string_view encoded) {
    if (conquest_ || store_ == nullptr || config_.catalog == nullptr || client.character == 0) {
        notify(client.entity, "Ship loadouts are changed out of battle");
        return;
    }
    const std::vector<ShipLoadout> got = decode_ship_loadouts(encoded);
    if (got.size() != 1) return;
    const ShipLoadout clean = clean_ship_loadout(got.front(), client.items, *config_.catalog);
    std::erase_if(client.ship_loadouts, [&](const ShipLoadout& lo) { return lo.slot_index == clean.slot_index; });
    client.ship_loadouts.push_back(clean);
    std::sort(client.ship_loadouts.begin(), client.ship_loadouts.end(),
              [](const ShipLoadout& a, const ShipLoadout& b) { return a.slot_index < b.slot_index; });
    try {
        store_->set_extra(client.character, "ship_loadouts", encode_ship_loadouts(client.ship_loadouts));
    } catch (const std::exception& e) {
        say(std::format("ship loadout save error for {}: {}", client.name, e.what()));
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    // A ship ready to fly: a chassis with guns (the Wings quest's step).
    if (clean.chassis_id != 0) {
        for (const ItemInstance& inst : client.items) {
            if (inst.id == clean.chassis_id) quest_event(client, "ship", inst.def_id);
        }
    }
}

void GameServer::scrub_item_from_ship_loadouts(Client& client, uint64_t item_id) {
    if (item_id == 0 || !item_in_ship_loadouts(client.ship_loadouts, item_id)) return;
    for (ShipLoadout& lo : client.ship_loadouts) {
        if (lo.chassis_id == item_id) lo.chassis_id = 0;
        std::erase_if(lo.part_ids, [&](const auto& part) { return part.second == item_id; });
    }
    if (store_ != nullptr && client.character != 0) {
        try {
            store_->set_extra(client.character, "ship_loadouts", encode_ship_loadouts(client.ship_loadouts));
        } catch (const std::exception& e) {
            say(std::format("ship loadout save error for {}: {}", client.name, e.what()));
        }
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
}

bool GameServer::item_in_any_loadout(const Client& client, uint64_t item_id) {
    return item_equipped_in_loadouts(client.char_loadouts, item_id) || item_in_ship_loadouts(client.ship_loadouts, item_id);
}

int GameServer::derive_class(int base, const ShipMods& mods) {
    if (!config_.battlefield || base < 0 || size_t(base) >= config_.battlefield->vehicles.size()) return base;
    const size_t own = config_.battlefield->vehicles.size();
    // A free index (its ship gone), else a new one while a class index
    // (MoveState::vehicle, int8) holds it; full, the stock class.
    size_t index = own + derived_.size();
    for (size_t i = 0; i < derived_.size(); ++i) {
        if (derived_[i].first < 0) {
            index = own + i;
            break;
        }
    }
    if (index > 127) return base;
    const VehicleClass cls = derive_ship_class(match_classes_[size_t(base)], mods);
    if (index - own < derived_.size()) {
        derived_[index - own] = {base, mods};
        match_classes_[index] = cls;
    } else {
        derived_.push_back({base, mods});
        match_classes_.push_back(cls);
    }
    ship_classes_changed_at_ = perk_clock();
    return int(index);
}

void GameServer::release_ship_classes() {
    if (derived_.empty() || !config_.battlefield) return;
    const size_t own = config_.battlefield->vehicles.size();
    bool changed = false;
    for (size_t i = 0; i < derived_.size(); ++i) {
        if (derived_[i].first < 0) continue;
        const int index = int(own + i);
        const bool used = std::any_of(vehicles_.begin(), vehicles_.end(), [&](const Vehicle& v) { return v.cls == index; }) ||
                          std::any_of(clients_.begin(), clients_.end(),
                                      [&](const Client& c) { return c.state.vehicle == index; });
        if (!used) {
            derived_[i].first = -1;
            changed = true;
        }
    }
    while (!derived_.empty() && derived_.back().first < 0) {
        derived_.pop_back();
        match_classes_.pop_back();
    }
    if (changed) ship_classes_changed_at_ = perk_clock();
}

void GameServer::put_ship_classes(net::Snapshot& snapshot) {
    if (!config_.battlefield || !config_.battlefield->is_space()) return;  // (ships fly only in space)
    const double now = perk_clock();
    const double since = now - ship_classes_changed_at_;
    const double period_ticks = std::max(1.0, ship_classes_interval * std::max(1.0, config_.tick_rate));
    if (since > ship_classes_burst && tick_ % uint32_t(period_ticks) != 0) return;
    snapshot.ship_classes_sent = true;
    const size_t own = config_.battlefield->vehicles.size();
    for (size_t i = 0; i < derived_.size(); ++i) {
        if (derived_[i].first < 0) continue;
        net::Snapshot::ShipClass c;
        c.index = uint8_t(own + i);
        c.base = uint8_t(derived_[i].first);
        c.mods = pack_ship_mods(derived_[i].second);
        snapshot.ship_classes.push_back(c);
    }
}

double GameServer::shield_vehicle(Vehicle& v, double amount) {
    const auto classes = vehicle_classes();
    if (size_t(v.cls) >= classes.size()) return amount;
    const VehicleClass& cls = classes[size_t(v.cls)];
    if (cls.max_shield <= 0) return amount;
    v.shield_wait = cls.shield_delay;
    const double taken = std::min(v.shield, amount);
    v.shield -= taken;
    return amount - taken;
}

void GameServer::summon_ship(Client& client, int64_t which) {
    if (!conquest_ || !hangar_) {
        notify(client.entity, "Ships are summoned on a hangar's pads in a space battle");
        return;
    }
    if (client.life != Life::alive || client.state.vehicle >= 0 || client.team < 0 || client.team > 1) return;
    const Battlefield& field = conquest_->battlefield();
    const double now = perk_clock();
    if (now < client.summon_ready_at) {
        notify(client.entity, std::format("Your next ship is ready in {:.0f} s", std::ceil(client.summon_ready_at - now)));
        return;
    }
    const auto pad = pad_at(*hangar_, client.state.position, client.team);
    if (!pad) {
        notify(client.entity, "Stand on a summon pad in your hangar");
        return;
    }
    const ShipPad& at = hangar_->pads[*pad];

    // Which ship: a bot's flat one of a role, or one of the player's.
    int cls = -1;
    std::string name;
    if (which >= summon_stock_base && which < summon_stock_base + int64_t(ship_roles.size())) {
        if (!client.bot) return;  // players fly the loaners for a stock ship
        if (const auto stock = stock_ship_class(field, client.team, ship_roles[size_t(which - summon_stock_base)])) {
            cls = *stock;
        }
    } else {
        const auto spec = std::find_if(client.ships.begin(), client.ships.end(),
                                       [&](const ShipSpec& s) { return s.slot == int(which); });
        if (spec == client.ships.end()) {
            notify(client.entity, "No ship in that ship loadout");
            return;
        }
        if (normalize_faction(field.teams[size_t(client.team)].name) != spec->faction) {
            notify(client.entity, std::format("{} flies for the {}", spec->name, spec->faction));
            return;
        }
        for (size_t i = 0; i < field.vehicles.size(); ++i) {
            if (field.vehicles[i].name == spec->vehicle) cls = int(i);
        }
        if (cls < 0) {
            notify(client.entity, std::format("{} can't fly in this battle", spec->name));
            return;
        }
        name = spec->name;
        cls = derive_class(cls, spec->mods);
    }
    if (cls < 0) return;

    // Its last ship goes, if it's empty; then the pad must be clear.
    const auto mine = std::find_if(vehicles_.begin(), vehicles_.end(),
                                   [&](const Vehicle& v) { return v.id == client.summoned_ship && v.dead_for < 0; });
    if (mine != vehicles_.end() && mine->driver == 0 &&
        std::all_of(mine->gunners.begin(), mine->gunners.end(), [](uint32_t g) { return g == 0; })) {
        mine->dead_for = wreck_time;  // sent away, not blown up
    }
    const auto classes = vehicle_classes();
    const VehicleClass& vehicle = classes[size_t(cls)];
    if (!ship_fits_pad(vehicle, at)) {
        notify(client.entity, std::format("The {} needs a larger pad", vehicle.label));
        return;
    }
    for (const Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || size_t(v.cls) >= classes.size()) continue;
        if (pad_blocked(at, classes[size_t(v.cls)], v.state.position)) {
            notify(client.entity, "That pad is taken");
            return;
        }
    }

    Vehicle v;
    v.id = next_entity_++;
    v.cls = cls;
    v.team = client.team;
    v.owner = client.entity;
    v.pad = int(*pad);
    v.health = vehicle.max_health;
    v.shield = vehicle.max_shield;
    v.state.position = at.position;
    v.state.position.y = world_.ground_at(at.position.x, at.position.z, at.position.y + 2, 3).height + vehicle.landed_height;
    v.state.yaw = float(at.yaw);
    v.state.vehicle = int8_t(cls);
    v.state.grounded = true;
    reset_loadout(v.state, vehicle.loadout, CharacterStats{});
    v.gunners.assign(vehicle.seats.size(), 0);
    v.gunner_combat.assign(vehicle.seats.size(), CombatState{});
    // In at once, its pilot at the controls.
    for (Vehicle& other : vehicles_) {
        if (other.driver == client.entity) other.driver = 0;
        for (uint32_t& g : other.gunners) {
            if (g == client.entity) g = 0;
        }
    }
    v.driver = client.entity;
    v.driver_combat = client.state.combat;
    MoveState state = v.state;
    state.seat = 0;
    client.state = state;
    client.switching_to = -1;
    client.summoned_ship = v.id;
    vehicles_.push_back(v);
    say(std::format("{} summoned {} ({})", client.name, name.empty() ? vehicle.label : name, vehicle.label));
}

} // namespace swbfo::core
