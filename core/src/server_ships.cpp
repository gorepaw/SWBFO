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
constexpr double summon_pad_reach = 120;       // m: how far a pad too small or taken looks for one beside it

} // namespace

std::vector<ShipSpec> GameServer::build_player_ships(uint32_t entity) const {
    const Client* client = find(entity);
    if (client == nullptr || config_.catalog == nullptr) return {};
    if (config_.professions == nullptr) return resolve_ships(client->ship_loadouts, client->items, *config_.catalog);
    // A part whose Mk is past its pilot's level stays home (one fitted before
    // parts took marks: the tiers became Mk II, V and VII).
    std::vector<ShipLoadout> flown = client->ship_loadouts;
    for (ShipLoadout& lo : flown) {
        std::erase_if(lo.part_ids, [&](const auto& part) {
            for (const ItemInstance& inst : client->items) {
                if (inst.id != part.second) continue;
                const ItemDef* def = config_.catalog->find(inst.def_id);
                return def != nullptr && !can_use_mark(*config_.professions, *def, inst.mark, client->professions);
            }
            return false;
        });
    }
    return resolve_ships(flown, client->items, *config_.catalog);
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
    // A part's Mk needs its Pilot level, as a weapon's needs its own
    // profession's (the ground loadouts' check): refused whole, as they are.
    if (config_.professions != nullptr) {
        for (const auto& [slot, id] : clean.part_ids) {
            for (const ItemInstance& inst : client.items) {
                if (inst.id != id) continue;
                const ItemDef* def = config_.catalog->find(inst.def_id);
                if (def != nullptr && !can_use_mark(*config_.professions, *def, inst.mark, client.professions)) {
                    notify(client.entity, std::format("{} needs Pilot level {}.", item_display_name(*def, inst.mark),
                                                      mark_level(inst.mark)));
                    return;
                }
            }
        }
    }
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
    // (A battle's own classes, or the open world's.)
    const size_t own = (config_.battlefield ? config_.battlefield->vehicles : config_.world_vehicles).size();
    if (match_classes_.empty() || base < 0 || size_t(base) >= own) return base;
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
    if (derived_.empty()) return;
    const size_t own = (config_.battlefield ? config_.battlefield->vehicles : config_.world_vehicles).size();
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
    // (Ships fly only with capital ships to come from, or in the open world
    // from its starports' pads.)
    if (config_.battlefield ? !config_.battlefield->has_fleet() : world_hangar_.pads.empty() || match_classes_.empty()) {
        return;
    }
    const double now = perk_clock();
    const double since = now - ship_classes_changed_at_;
    const double period_ticks = std::max(1.0, ship_classes_interval * std::max(1.0, config_.tick_rate));
    if (since > ship_classes_burst && tick_ % uint32_t(period_ticks) != 0) return;
    snapshot.ship_classes_sent = true;
    const size_t own = (config_.battlefield ? config_.battlefield->vehicles : config_.world_vehicles).size();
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

namespace {

// A ship summoned outside a hangar (hangar_mouth_spot): flying, facing out,
// at its least speed.
void put_outside(MoveState& state, Vec3 spot, double yaw, const VehicleClass& ship) {
    state.position = spot;
    state.yaw = float(yaw);
    state.grounded = false;
    const double speed = std::max(ship.min_speed, 1.0);
    state.velocity = Vec3{-std::sin(yaw) * speed, 0, -std::cos(yaw) * speed};
}

} // namespace

void GameServer::summon_ship(Client& client, int64_t which) {
    if (!conquest_) {
        summon_world_ship(client, which);
        return;
    }
    if (!hangar_) {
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
    // A player: any hangar's pad, an enemy's boarded too (bug report 86); a
    // bot: its side's.
    const auto pad = client.bot ? pad_at(*hangar_, client.state.position, client.team, conquest_->state().posts)
                                : summon_pad_at(*hangar_, client.state.position, client.team, conquest_->state().posts);
    if (!pad) {
        notify(client.entity, field.is_space() ? "Stand on a summon pad in a hangar"
                                               : "Stand on a summon pad in a hangar, or on one your side holds");
        return;
    }
    const ShipPad& at = hangar_->pads[*pad];

    // Which ship: a bot's flat one of a role, or one of the player's.
    int cls = -1;
    std::string name, role;
    if (which >= summon_stock_base && which < summon_stock_base + int64_t(ship_roles.size())) {
        if (!client.bot) return;  // players fly the loaners for a stock ship
        role = std::string(ship_roles[size_t(which - summon_stock_base)]);
        if (const auto stock = stock_ship_class(field, client.team, role)) {
            cls = *stock;
        }
    } else {
        const auto spec = std::find_if(client.ships.begin(), client.ships.end(),
                                       [&](const ShipSpec& s) { return s.slot == int(which); });
        if (spec == client.ships.end()) {
            notify(client.entity, "No ship in that ship loadout");
            return;
        }
        // Any of the player's own, whichever side's chassis it is: it flies
        // for the side they fight on (its insignia over it says which).
        for (size_t i = 0; i < field.vehicles.size(); ++i) {
            if (field.vehicles[i].name == spec->vehicle) cls = int(i);
        }
        if (cls < 0) {
            notify(client.entity, std::format("{} can't fly in this battle", spec->name));
            return;
        }
        name = spec->name;
        role = spec->role;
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
    SpaceSideTelemetry& tally = space_tally_[size_t(client.team)].out;
    const auto taken = [&](const ShipPad& p) {
        return std::any_of(vehicles_.begin(), vehicles_.end(), [&](const Vehicle& v) {
            return v.dead_for < 0 && size_t(v.cls) < classes.size() && pad_blocked(p, classes[size_t(v.cls)], v.state.position);
        });
    };
    // Too small or taken: the nearest pad beside it that's free and the ship
    // fits (its hangar's, or its post's on the ground), the pilot put aboard
    // there. (A side's small pads fit its own fighters, so a pilot flying
    // another side's chassis lands on the large one.)
    size_t chosen = *pad;
    // Too big for any pad (a Galaxies freighter or heavy fighter, docs/SHIPS.md
    // Part 7): just outside the hangar's mouth, flying; on the ground (Orbital
    // Assault's post pads), the post's largest free pad, overhanging it.
    std::optional<Vec3> outside;
    if (oversized_ship(vehicle) && at.post >= 0) {
        std::optional<size_t> largest;
        for (size_t i = 0; i < hangar_->pads.size(); ++i) {
            const ShipPad& p = hangar_->pads[i];
            if (p.post != at.post || taken(p)) continue;
            if (!largest || p.half_width * p.half_length >
                                hangar_->pads[*largest].half_width * hangar_->pads[*largest].half_length) {
                largest = i;
            }
        }
        if (!largest) {
            notify(client.entity, "That pad is taken");
            ++tally.pads_refused;
            return;
        }
        chosen = *largest;
    } else if (oversized_ship(vehicle)) {
        outside = hangar_mouth_spot(world_, at, vehicle);
        if (!outside) {
            notify(client.entity, std::format("The {} can't be summoned in this hangar", vehicle.label));
            ++tally.pads_refused;
            return;
        }
    } else if (!ship_fits_pad(vehicle, at) || taken(at)) {
        std::optional<size_t> best;
        double best_d = summon_pad_reach;
        for (size_t i = 0; i < hangar_->pads.size(); ++i) {
            const ShipPad& p = hangar_->pads[i];
            const bool beside = at.post >= 0 ? p.post == at.post : p.post < 0 && p.team == at.team;
            if (!beside || !ship_fits_pad(vehicle, p) || taken(p)) continue;
            const double d = std::hypot(p.position.x - at.position.x, p.position.z - at.position.z);
            if (d < best_d) {
                best_d = d;
                best = i;
            }
        }
        if (!best) {
            notify(client.entity, ship_fits_pad(vehicle, at) ? std::string("That pad is taken")
                                                              : std::format("The {} needs a larger pad", vehicle.label));
            ++tally.pads_refused;
            return;
        }
        chosen = *best;
    }
    const ShipPad& landing = hangar_->pads[chosen];

    Vehicle v;
    v.id = next_entity_++;
    v.cls = cls;
    v.team = client.team;
    v.owner = client.entity;
    v.pad = int(chosen);  // (outside too: the pad it was called from)
    v.summoned_at = perk_clock();
    v.health = vehicle.max_health;
    v.shield = vehicle.max_shield;
    v.state.position = landing.position;
    v.state.position.y =
        world_.ground_at(landing.position.x, landing.position.z, landing.position.y + 2, 3).height + vehicle.landed_height;
    v.state.yaw = float(landing.yaw);
    v.state.vehicle = int8_t(cls);
    v.state.grounded = true;
    if (!field.is_space()) set_landed(v.state, world_, vehicle);  // (lying as the ground does: bug report 323)
    if (outside) put_outside(v.state, *outside, at.yaw, vehicle);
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
    ++tally.summons[role.empty() ? std::string("other") : role];
    say(std::format("{} summoned {} ({})", client.name, name.empty() ? vehicle.label : name, vehicle.label));
}

void GameServer::set_world_pads(std::vector<ShipPad> pads) {
    if (pads.size() > net::max_world_pads) pads.resize(net::max_world_pads);
    for (ShipPad& pad : pads) pad.team = -1;
    // (A city battle's hangars' pads, after them, stay.)
    std::vector<ShipPad> hangars(world_hangar_.pads.begin() + std::ptrdiff_t(std::min(starport_pads_, world_hangar_.pads.size())),
                                 world_hangar_.pads.end());
    town_pads_ = starport_pads_ = pads.size();
    world_hangar_.pads = std::move(pads);
    world_hangar_.pads.insert(world_hangar_.pads.end(), hangars.begin(), hangars.end());
    refresh_structure_pads();  // (the player cities' after them)
}

void GameServer::refresh_structure_pads() {
    auto& pads = world_hangar_.pads;
    std::vector<ShipPad> hangars(pads.begin() + std::ptrdiff_t(std::min(starport_pads_, pads.size())), pads.end());
    pads.resize(std::min(pads.size(), town_pads_));
    if (config_.structures) {
        for (const PlacedStructure& s : structures_) {
            const StructureType& t = config_.structures->types()[size_t(s.type)];
            if (s.state != StructureState::standing || !is_landing_pad(t)) continue;
            pads.push_back(structure_pad(t, s.placement.position, s.placement.yaw));
        }
    }
    starport_pads_ = pads.size();
    pads.insert(pads.end(), hangars.begin(), hangars.end());
}

// In the open world (docs/CITY_BATTLES.md, Part 3): one of the player's own
// ships, on the starport's landing pad they stand on, flying for no side.
void GameServer::summon_world_ship(Client& client, int64_t which) {
    if (client.spectating) {
        notify(client.entity, "Spectators can't ride or fly in the battle");  // bug report 43
        return;
    }
    if (world_hangar_.pads.empty() || match_classes_.empty()) {
        notify(client.entity, "Ships are summoned on a starport's landing pads");
        return;
    }
    // A bot flies only in a city battle (Part 5): its side's flat ship of a
    // role, from a pad near the battle.
    const bool stock = which >= summon_stock_base && which < summon_stock_base + int64_t(ship_roles.size());
    const bool bot = client.bot || client.bot_ticketed;
    const bool city_pilot = bot && stock && city_battle_ && city_battle_->state().phase == CityPhase::live &&
                            client.battle_side >= 0 && city_battle_->fighting(client.battle_side);
    if (client.life != Life::alive || client.state.vehicle >= 0 || (bot && !city_pilot) || (stock && !bot)) {
        return;
    }
    const double now = perk_clock();
    if (now < client.summon_ready_at) {
        notify(client.entity, std::format("Your next ship is ready in {:.0f} s", std::ceil(client.summon_ready_at - now)));
        return;
    }
    // A starport's pad, anyone's; or a pad in a city battle's capital ship's
    // hangar (Part 6): a player any side's, an enemy's boarded too (bug
    // report 86); a bot pilot its own side's.
    std::optional<size_t> pad;
    if (city_pilot) {
        pad = pad_at(world_hangar_, client.state.position, -1);
        if (!pad) pad = pad_at(world_hangar_, client.state.position, client.battle_side);
    } else {
        pad = summon_pad_at(world_hangar_, client.state.position, -1);
    }
    if (!pad) {
        notify(client.entity, "Stand on one of a starport's landing pads, or a hangar's summon pad");
        return;
    }
    const ShipPad* at_pad = &world_hangar_.pads[*pad];
    if (city_pilot && at_pad->team < 0 && !city_pad_in_reach(city_battle_->state(), at_pad->position)) return;
    std::optional<Vec3> world_outside;  // (an oversized ship's spot outside a hangar)
    int cls = -1;
    std::string name;
    ShipMods mods;
    if (city_pilot) {
        const auto found = world_stock_ship_class(config_.world_vehicles, client.battle_side,
                                                  ship_roles[size_t(which - summon_stock_base)]);
        if (!found) return;
        cls = *found;
        name = config_.world_vehicles[size_t(cls)].label;
    } else {
        const std::vector<ShipSpec> ships = build_player_ships(client.entity);
        const auto spec = std::find_if(ships.begin(), ships.end(), [&](const ShipSpec& s) { return s.slot == int(which); });
        if (spec == ships.end()) {
            notify(client.entity, "No ship in that ship loadout");
            return;
        }
        for (size_t i = 0; i < config_.world_vehicles.size(); ++i) {
            const VehicleClass& c = config_.world_vehicles[i];
            if (c.kind == VehicleKind::flyer && c.name == spec->vehicle) cls = int(i);
        }
        if (cls < 0) {
            notify(client.entity, std::format("{} can't fly here", spec->name));
            return;
        }
        name = spec->name;
        mods = spec->mods;
    }
    {
        const auto classes = vehicle_classes();
        // Its last ship goes, if it's empty; then the pad must be clear.
        const auto mine = std::find_if(vehicles_.begin(), vehicles_.end(),
                                       [&](const Vehicle& v) { return v.id == client.summoned_ship && v.dead_for < 0; });
        if (mine != vehicles_.end() && mine->driver == 0 &&
            std::all_of(mine->gunners.begin(), mine->gunners.end(), [](uint32_t g) { return g == 0; })) {
            mine->dead_for = wreck_time;  // sent away, not blown up
        }
        const auto taken = [&](const ShipPad& p) {
            return std::any_of(vehicles_.begin(), vehicles_.end(), [&](const Vehicle& v) {
                return v.dead_for < 0 && size_t(v.cls) < classes.size() && pad_blocked(p, classes[size_t(v.cls)], v.state.position);
            });
        };
        const VehicleClass& ship = classes[size_t(cls)];
        // Too big for any pad (Part 7): in a capital ship's hangar, just
        // outside its mouth; on a starport's, the large pad, overhanging it.
        if (oversized_ship(ship)) {
            if (at_pad->team >= 0 && at_pad->post < 0) {
                world_outside = hangar_mouth_spot(world_, *at_pad, ship);
                if (!world_outside) {
                    notify(client.entity, std::format("The {} can't be summoned in this hangar", ship.label));
                    return;
                }
            } else {
                std::optional<size_t> largest;
                for (size_t i = 0; i < world_hangar_.pads.size(); ++i) {
                    const ShipPad& p = world_hangar_.pads[i];
                    if (p.team >= 0 || p.post >= 0 || taken(p)) continue;
                    const double d = std::hypot(p.position.x - at_pad->position.x, p.position.z - at_pad->position.z);
                    if (d > summon_pad_reach) continue;
                    if (!largest || p.half_length * p.half_width > world_hangar_.pads[*largest].half_length *
                                                                      world_hangar_.pads[*largest].half_width) {
                        largest = i;
                    }
                }
                if (!largest) {
                    notify(client.entity, "That pad is taken");
                    return;
                }
                pad = largest;
                at_pad = &world_hangar_.pads[*pad];
            }
        } else if (!ship_fits_pad(ship, *at_pad) || taken(*at_pad)) {
            // In a capital ship's hangar, as in space: the nearest pad of
            // that hangar beside it that's free and the ship fits (its small
            // pads are sized for that side's own fighters: a pilot flying
            // another side's chassis is put on its large one).
            std::optional<size_t> best;
            if (at_pad->team >= 0 && at_pad->post < 0) {
                double best_d = summon_pad_reach;
                for (size_t i = 0; i < world_hangar_.pads.size(); ++i) {
                    const ShipPad& p = world_hangar_.pads[i];
                    if (p.team != at_pad->team || p.post >= 0 || !ship_fits_pad(ship, p) || taken(p)) continue;
                    const double d = std::hypot(p.position.x - at_pad->position.x, p.position.z - at_pad->position.z);
                    if (d < best_d) {
                        best_d = d;
                        best = i;
                    }
                }
            }
            if (!best) {
                notify(client.entity, ship_fits_pad(ship, *at_pad) ? std::string("That pad is taken")
                                                                    : std::format("The {} needs a larger pad", ship.label));
                return;
            }
            pad = best;
            at_pad = &world_hangar_.pads[*pad];
        }
    }
    const ShipPad& at = *at_pad;
    if (!city_pilot) cls = derive_class(cls, mods);
    const auto classes = vehicle_classes();
    const VehicleClass& vehicle = classes[size_t(cls)];

    Vehicle v;
    v.id = next_entity_++;
    v.cls = cls;
    v.team = city_pilot ? client.battle_side : client.team;  // (a city battle's flies for its side)
    v.city_ship = city_pilot;
    v.owner = client.entity;
    v.pad = int(*pad);  // (outside too: the pad it was called from)
    v.health = vehicle.max_health;
    v.shield = vehicle.max_shield;
    v.state.position = at.position;
    v.state.position.y = world_.ground_at(at.position.x, at.position.z, at.position.y + 2, 3).height + vehicle.landed_height;
    v.state.yaw = float(at.yaw);
    v.state.vehicle = int8_t(cls);
    v.state.grounded = true;
    set_landed(v.state, world_, vehicle);  // (lying as the ground does: bug report 323)
    if (world_outside) put_outside(v.state, *world_outside, at.yaw, vehicle);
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
    notify(client.entity, std::format("{} summoned", name));
}

// Once a second of a live space battle: each side's pilots (at a flyer's
// controls), its bots among them, and its soldiers alive.
void GameServer::sample_space(double dt) {
    space_sample_wait_ -= dt;
    if (space_sample_wait_ > 0) return;
    space_sample_wait_ += 1.0;
    const auto classes = vehicle_classes();
    std::array<int, 2> pilots{}, bots{}, alive{};
    for (const Client& client : clients_) {
        if (client.team < 0 || client.team > 1 || client.life != Life::alive) continue;
        ++alive[size_t(client.team)];
        const int cls = client.state.vehicle;
        if (cls < 0 || size_t(cls) >= classes.size() || classes[size_t(cls)].kind != VehicleKind::flyer) continue;
        if (!client.bot) space_tally_[size_t(client.team)].out.player_seconds_aloft += 1.0;  // (a gunner too)
        if (client.state.seat != 0) continue;
        ++pilots[size_t(client.team)];
        bots[size_t(client.team)] += client.bot;
    }
    for (size_t side = 0; side < 2; ++side) {
        SpaceTally& t = space_tally_[side];
        ++t.samples;
        t.aloft += pilots[side];
        t.bots_aloft += bots[side];
        t.out.peak_aloft = std::max<uint16_t>(t.out.peak_aloft, uint16_t(pilots[side]));
        if (alive[side] > 0) {
            t.share += double(pilots[side]) / alive[side];
            ++t.share_samples;
        }
    }
}

void GameServer::count_space_system(int side, uint32_t attacker) {
    if (side < 0 || side > 1) return;
    SpaceSideTelemetry& t = space_tally_[size_t(side)].out;
    const Client* by = attacker != 0 ? find(attacker) : nullptr;
    const auto classes = vehicle_classes();
    const int cls = by != nullptr ? by->state.vehicle : -1;
    if (by == nullptr) ++t.systems_other;
    else if (cls < 0) ++t.systems_on_foot;
    else if (size_t(cls) < classes.size() && classes[size_t(cls)].kind == VehicleKind::flyer) ++t.systems_from_ships;
    else ++t.systems_other;  // a turret's gunner
    if (t.first_system < 0) t.first_system = match_live_time_;
}

std::array<SpaceSideTelemetry, 2> GameServer::space_telemetry() const {
    std::array<SpaceSideTelemetry, 2> out;
    for (size_t side = 0; side < 2; ++side) {
        const SpaceTally& t = space_tally_[side];
        out[side] = t.out;
        out[side].average_aloft = t.samples > 0 ? t.aloft / t.samples : 0;
        out[side].average_bots_aloft = t.samples > 0 ? t.bots_aloft / t.samples : 0;
        out[side].share_aloft = t.share_samples > 0 ? t.share / t.share_samples : 0;
    }
    return out;
}

} // namespace swbfo::core
