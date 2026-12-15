// PvP flags and city battles in the open world (docs/CITY_BATTLES.md).
//
// A character's flag (pvp.h) is kept as its "pvp_flag" extra and brought up
// to date once a second. Players flagged for different sides may hurt each
// other (pvp_allowed, which every weapon, blast, gadget and companion asks).
// A city battle, started and taken down by the hub, makes everyone in its
// area a fighter on a side: asked to pick for pick_seconds, then put on the
// side with the fewest players. Fighters respawn at their side's posts, and
// each death costs their side a reinforcement.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

// Seconds a player in a city battle's area has to pick a side.
constexpr double pick_seconds = 10;
// Seconds of fighting that earn a share of a battle's rewards, and its
// Faction Points (docs/CITY_BATTLES.md, Rewards: proposal).
constexpr double reward_seconds = 120;
constexpr int64_t reward_fought = 100;
constexpr int64_t reward_won = 400;
// How far past the area's edge someone sent out of it stands (m).
constexpr double edge_margin = 15;
constexpr double wreck_time = 3;  // as server_vehicles.cpp's: a vehicle this long gone is taken away
// The next battle (bug report 24): sent every snapshot this long after it
// changes, and every this many s after that.
constexpr double next_city_burst = 1;
constexpr double next_city_interval = 5;

bool is_player(const auto& client) { return !client.bot && !client.bot_ticketed && client.character != 0; }

}  // namespace

size_t GameServer::player_count() const {
    return size_t(std::count_if(clients_.begin(), clients_.end(),
                                [](const Client& c) { return is_player(c) && !c.transfer; }));
}

size_t GameServer::players_near_city_battle(double margin) const {
    if (!city_battle_) return 0;
    const CityBattleSetup& s = city_battle_->setup();
    return size_t(std::count_if(clients_.begin(), clients_.end(), [&](const Client& c) {
        return is_player(c) && !c.transfer &&
               std::hypot(c.state.position.x - s.center.x, c.state.position.z - s.center.z) <= s.area_radius + margin;
    }));
}

void GameServer::city_bot_joined(Client& joined, Vec3& spawn) {
    const int side = city_bots_.at(joined.name);
    joined.location = config_.planet;  // (here, not sent anywhere)
    joined.pvp = PvpFlag{};
    pvp_battle_flag(joined.pvp, side);
    if (city_battle_) {
        spawn = city_battle_->respawn_point(side, city_battle_->setup().center, joined.entity);
    }
}

const PvpFlag* GameServer::pvp_flag_of(uint32_t entity) const {
    const Client* c = find(entity);
    return c != nullptr ? &c->pvp : nullptr;
}

bool GameServer::faction_pvp_allowed(const Client& a, const Client& b) const {
    return !conquest_ && &a != &b && a.pvp.flagged() && b.pvp.flagged() && a.pvp.side != b.pvp.side;
}

bool GameServer::pvp_allowed(uint32_t shooter, uint32_t victim) const {
    if (conquest_) return false;
    const Client* a = find(shooter);
    const Client* b = find(victim);
    if (a == nullptr || b == nullptr || a == b) return false;
    return faction_pvp_allowed(*a, *b) || bounty_pvp_allowed(shooter, victim);
}

void GameServer::load_pvp_flag(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    client.pvp = decode_pvp_flag(store_->get_extra(client.character, "pvp_flag"));
    // A battle's flag still running (they left mid-battle, or the server
    // stopped): it runs out now. Back in a battle's area, the battle flags
    // them again.
    pvp_battle_over(client.pvp, wall_now());
    pvp_update(client.pvp, wall_now());
    save_pvp_flag(client);
}

void GameServer::save_pvp_flag(const Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    try {
        store_->set_extra(client.character, "pvp_flag", encode_pvp_flag(client.pvp));
    } catch (const std::exception& error) {
        say(std::format("storage error saving {}'s flag: {}", client.name, error.what()));
    }
}

void GameServer::tell_pvp_change(const Client& client, PvpChange change) {
    const std::string side(pvp_side_name(client.pvp.side));
    const int minutes = int(pvp_unflag_seconds / 60);
    switch (change) {
    case PvpChange::nothing:
        return;
    case PvpChange::flagged:
        notify(client.entity, std::format("You are flagged for {}: players of the other sides can attack you.", side));
        return;
    case PvpChange::unflag_started:
        notify(client.entity, client.pvp.next_side >= 0
                                  ? std::format("You'll fight for {} in {} minutes.", pvp_side_name(client.pvp.next_side), minutes)
                                  : std::format("Your flag for {} ends in {} minutes.", side, minutes));
        return;
    case PvpChange::unflag_stopped:
        notify(client.entity, std::format("You stay flagged for {}.", side));
        return;
    case PvpChange::later:
        notify(client.entity, client.pvp.prior_side >= 0
                                  ? std::format("You'll be flagged for {} when your battle flag ends.",
                                                pvp_side_name(client.pvp.prior_side))
                                  : std::string("You'll be unflagged when your battle flag ends."));
        return;
    case PvpChange::unflagged:
        notify(client.entity, "You are no longer flagged for PvP.");
        return;
    case PvpChange::returned:
        notify(client.entity, std::format("Your battle flag ended: you're flagged for {} again.", side));
        return;
    }
}

void GameServer::pvp_service(Client& client, const net::ServiceRequest& req) {
    if (req.action == net::ServiceRequest::battle_side) {
        // A city battle's pick: asked for one, or a fighter's side out.
        const int side = int(req.amount);
        if (!city_battle_ || client.pick_deadline < 0 || !city_battle_->fighting(side)) return;
        join_city_battle(client, side);
        return;
    }
    // A faction quartermaster in reach (not a town's or a neutral one's).
    const net::Quartermaster* qm = nullptr;
    for (const net::Quartermaster& q : quartermasters_) {
        const Vec3 d = client.state.position - q.position;
        if (std::hypot(d.x, d.z) > q.radius + 1.5 || !q.town.empty() || pvp_side_of(q.faction) < 0) continue;
        qm = &q;
        break;
    }
    if (qm == nullptr) {
        notify(client.entity, "Stand at a faction quartermaster to change your PvP flag.");
        return;
    }
    const PvpChange change = req.action == net::ServiceRequest::pvp_flag
                                 ? pvp_request_flag(client.pvp, pvp_side_of(qm->faction), wall_now())
                                 : pvp_request_unflag(client.pvp, wall_now());
    if (change == PvpChange::nothing) {
        notify(client.entity, req.action == net::ServiceRequest::pvp_flag
                                  ? std::format("You're flagged for {} already.", pvp_side_name(client.pvp.side))
                                  : std::string(client.pvp.flagged() ? "Your unflag is under way."
                                                                     : "You aren't flagged for PvP."));
        return;
    }
    save_pvp_flag(client);
    tell_pvp_change(client, change);
}

void GameServer::update_pvp(double dt) {
    pvp_tick_wait_ -= dt;
    if (pvp_tick_wait_ > 0) return;
    pvp_tick_wait_ = 1.0;
    const int64_t wall = wall_now();
    for (Client& client : clients_) {
        if (client.character == 0) continue;
        const PvpChange change = pvp_update(client.pvp, wall);
        if (change == PvpChange::nothing) continue;
        save_pvp_flag(client);
        tell_pvp_change(client, change);
    }
}

void GameServer::start_city_battle(CityBattleSetup setup, std::vector<CityShip> ships) {
    if (conquest_) return;
    for (Client& client : clients_) {
        client.battle_side = -1;
        client.pick_deadline = -1;
        client.fought_seconds = 0;
    }
    city_battle_.emplace(std::move(setup));
    // A big town's capital ships (Part 6): solid in the world, and their
    // hangars' pads after the starports'.
    world_hangar_.pads.resize(std::min(world_hangar_.pads.size(), starport_pads_));
    if (!ships.empty()) {
        world_.set_battle_collision(city_ships_collision(ships));
        for (CityShip& ship : ships) {
            world_hangar_.pads.insert(world_hangar_.pads.end(), ship.pads.begin(), ship.pads.end());
            ship.collision.clear();  // (in the world now)
            ship.collision.shrink_to_fit();
        }
    }
    city_ships_ = std::move(ships);
    const CityBattleSetup& s = city_battle_->setup();
    say(std::format("city battle: {} ({} posts), live in {:.0f} s", s.town_name, s.posts.size(), s.warning));
    for (const Client& client : clients_) {
        if (is_player(client)) {
            notify(client.entity, std::format("A battle for {} begins in {:.0f} seconds!", s.town_name, s.warning));
        }
    }
}

void GameServer::end_city_battle() {
    if (!city_battle_) return;
    const int64_t wall = wall_now();
    for (Client& client : clients_) {
        client.battle_side = -1;
        client.pick_deadline = -1;
        client.fought_seconds = 0;
        if (client.pvp.kind == PvpFlagKind::battle && client.pvp.battle_ends_at == 0) {
            pvp_battle_over(client.pvp, wall);
            save_pvp_flag(client);
            if (is_player(client)) {
                notify(client.entity, std::format("Your battle flag ends in {} minutes.", pvp_battle_flag_seconds / 60));
            }
        }
    }
    say(std::format("city battle: {} over", city_battle_->setup().town_name));
    clear_city_vehicles();
    land_city_ship_riders();
    if (!city_ships_.empty()) world_.set_battle_collision({});
    city_ships_.clear();
    world_hangar_.pads.resize(std::min(world_hangar_.pads.size(), starport_pads_));
    city_battle_.reset();
    city_bots_.clear();
}

void GameServer::set_next_city_battle(const std::string& town, Vec3 center, double area_radius, int64_t starts_at) {
    NextCityBattle next;
    next.town = town;
    next.center = center;
    next.area_radius = float(area_radius);
    if (next == next_city_ && starts_at == next_city_at_ && next_city_changed_at_ > -1e8) return;
    next_city_ = std::move(next);
    next_city_at_ = starts_at;
    next_city_changed_at_ = perk_clock();
}

void GameServer::put_next_city_battle(net::Snapshot& snapshot) {
    if (config_.battlefield || next_city_changed_at_ < -1e8) return;
    const double since = perk_clock() - next_city_changed_at_;
    const double period_ticks = std::max(1.0, next_city_interval * std::max(1.0, config_.tick_rate));
    if (since > next_city_burst && tick_ % uint32_t(period_ticks) != 0) return;
    snapshot.next_city_sent = true;
    snapshot.next_city = next_city_;
    snapshot.next_city.starts_in = uint32_t(std::clamp<int64_t>(next_city_at_ - wall_now(), 0, 86400));
}

void GameServer::land_city_ship_riders() {
    if (city_ships_.empty()) return;
    const auto aboard = [&](Vec3 p) {
        return std::any_of(city_ships_.begin(), city_ships_.end(), [&](const CityShip& s) { return s.ship.contains(p); });
    };
    // Ships left in a hangar, empty: put away.
    for (Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || v.driver != 0 || !aboard(v.state.position)) continue;
        if (std::any_of(v.gunners.begin(), v.gunners.end(), [](uint32_t g) { return g != 0; })) continue;
        v.dead_for = wreck_time;
    }
    // Anyone on foot aboard: on the ground under them.
    for (Client& c : clients_) {
        if (c.life != Life::alive || c.state.vehicle >= 0 || !aboard(c.state.position)) continue;
        Vec3 at = world_.clamp(c.state.position);
        const double terrain = world_.terrain().height_at(at.x, at.z);
        at.y = world_.support_at(at.x, at.z, terrain + 1.0, c.stats.move.step_up).height;
        if (at.y < -1e8) at.y = terrain;
        c.state.position = at;
        c.state.velocity = {};
        ++c.spawn_count;
    }
}

void GameServer::join_city_battle(Client& client, int side) {
    if (!city_battle_ || !city_battle_->fighting(side)) return;
    const PvpChange change = pvp_battle_flag(client.pvp, side);
    save_pvp_flag(client);
    client.battle_side = side;
    client.pick_deadline = -1;
    if (is_player(client)) {
        notify(client.entity, std::format("You fight for {} in the battle for {}.", pvp_side_name(side),
                                          city_battle_->setup().town_name));
    }
    (void)change;
}

void GameServer::leave_city_battle(Client& client) {
    client.battle_side = -1;
    client.pick_deadline = -1;
}

void GameServer::city_battle_departed(const Client& client) {
    if (client.pvp.kind != PvpFlagKind::battle || store_ == nullptr || client.character == 0) return;
    PvpFlag flag = client.pvp;
    pvp_battle_over(flag, wall_now());
    try {
        store_->set_extra(client.character, "pvp_flag", encode_pvp_flag(flag));
    } catch (const std::exception& error) {
        say(std::format("storage error saving {}'s flag: {}", client.name, error.what()));
    }
}

bool GameServer::city_battle_death(Client& victim) {
    if (!city_battle_ || victim.battle_side < 0) return false;
    city_battle_events(city_battle_->killed(victim.battle_side));
    return true;
}

std::optional<Vec3> GameServer::city_battle_respawn(Client& client, Vec3 fell_at) {
    if (!city_battle_) return std::nullopt;
    const CityBattleSetup& s = city_battle_->setup();
    if (client.battle_side >= 0 && city_battle_->fighting(client.battle_side)) {
        // Its side's hangar, asked for (Part 6), where its ship hangs.
        if (client.wants_spawn && client.wants_spawn->post == city_hangar_spawn) {
            if (const auto i = city_ship_of(city_ships_, client.battle_side)) {
                const CommandPost& hangar = city_ships_[*i].hangar;
                if (hangar.spawn_points.empty()) return hangar.position;
                const Vec3 p = hangar.spawn_points[(client.entity + client.spawn_count) % hangar.spawn_points.size()];
                return hangar.spawn_heights ? p : Vec3{p.x, hangar.position.y, p.z};
            }
        }
        // A bot pilot asks for the post nearest its pad (Part 5; a request's
        // post past the posts: its staging point).
        Vec3 near = fell_at;
        if ((client.bot || client.bot_ticketed) && client.wants_spawn && client.wants_spawn->post != city_hangar_spawn) {
            const auto& posts = city_battle_->state().posts;
            const size_t post = client.wants_spawn->post;
            near = post < posts.size() ? posts[post].position : city_battle_->state().staging[size_t(client.battle_side)];
        }
        return city_battle_->respawn_point(client.battle_side, near, client.entity);
    }
    // Anyone else who'd come back inside the area (fell there, or cloned
    // in the town): at its edge, the way they fell.
    std::string facility;
    const std::optional<Vec3> bay = clone_bay(client, fell_at, facility);
    if (!s.in_area(fell_at) && !(bay && s.in_area(*bay))) return std::nullopt;
    Vec3 out = fell_at - s.center;
    out.y = 0;
    const double len = std::hypot(out.x, out.z);
    out = len > 1e-3 ? out * (1 / len) : Vec3{1, 0, 0};
    return s.center + out * (s.area_radius + edge_margin);
}

void GameServer::city_battle_events(const std::vector<CityBattleEvent>& events) {
    if (!city_battle_) return;
    const CityBattleSetup& s = city_battle_->setup();
    const CityBattleState& state = city_battle_->state();
    const auto tell_fighters = [&](const std::string& text) {
        for (const Client& c : clients_) {
            if (is_player(c) && (c.battle_side >= 0 || s.in_area(c.state.position))) notify(c.entity, text);
        }
    };
    for (const CityBattleEvent& e : events) {
        if (on_city_battle_event) on_city_battle_event(e);
        const std::string post = e.post >= 0 && size_t(e.post) < state.posts.size() ? state.posts[size_t(e.post)].name : "";
        switch (e.kind) {
        case CityBattleEvent::went_live:
            say(std::format("city battle: {} live", s.town_name));
            for (const Client& c : clients_) {
                if (is_player(c)) notify(c.entity, std::format("The battle for {} has begun!", s.town_name));
            }
            break;
        case CityBattleEvent::captured:
            tell_fighters(std::format("{} took {}", pvp_side_name(e.side), post));
            break;
        case CityBattleEvent::neutralized:
            tell_fighters(std::format("{} neutralized {}", pvp_side_name(e.side), post));
            break;
        case CityBattleEvent::side_out: {
            tell_fighters(std::format("{} is out of reinforcements!", pvp_side_name(e.side)));
            // Its fighters fight no more: the living sent out of the area
            // (walking back in, they pick a side still fighting); the dead
            // come back outside it (city_battle_respawn).
            for (Client& c : clients_) {
                if (c.battle_side != e.side) continue;
                c.battle_side = -1;
                if (c.life == Life::alive && s.in_area(c.state.position)) {
                    if (const auto edge = city_battle_respawn(c, c.state.position)) {
                        Vec3 at = world_.clamp(*edge);
                        const double terrain = world_.terrain().height_at(at.x, at.z);
                        at.y = world_.support_at(at.x, at.z, terrain + 1.0, c.stats.move.step_up).height;
                        if (at.y < -1e8) at.y = terrain;
                        c.state.position = at;
                        c.state.velocity = {};
                        ++c.spawn_count;
                    }
                }
            }
            break;
        }
        case CityBattleEvent::ended: {
            say(std::format("city battle: {} won by {}", s.town_name, pvp_side_name(e.side)));
            for (Client& c : clients_) {
                if (!is_player(c)) continue;
                const int side = c.pvp.kind == PvpFlagKind::battle ? c.pvp.side : c.battle_side;
                const bool fought = c.fought_seconds >= reward_seconds && side >= 0;
                if (fought) {
                    const bool won = side == e.side;
                    earn_faction_standing(c, std::string(pvp_side_key(side)), won ? reward_won : reward_fought);
                    notify(c.entity, std::format("{} won the battle for {}. You earned {} Faction Points.",
                                                 e.side >= 0 ? pvp_side_name(e.side) : "No one", s.town_name,
                                                 won ? reward_won : reward_fought));
                } else {
                    notify(c.entity, e.side >= 0
                                         ? std::format("{} won the battle for {}.", pvp_side_name(e.side), s.town_name)
                                         : std::format("The fighting in {} has died down.", s.town_name));
                }
            }
            break;
        }
        }
    }
}

void GameServer::update_city_battle(double dt) {
    if (!city_battle_) return;
    const CityBattleSetup& s = city_battle_->setup();
    const bool live = city_battle_->state().phase == CityPhase::live;
    std::vector<CityBattle::Unit> units;
    std::array<uint16_t, city_battle_sides> fighters{};
    std::array<int, city_battle_sides> players{};
    for (const Client& c : clients_) {
        if (c.battle_side >= 0 && c.battle_side < city_battle_sides) {
            ++fighters[size_t(c.battle_side)];
            if (is_player(c)) ++players[size_t(c.battle_side)];
        }
    }
    for (Client& c : clients_) {
        if (c.transfer || (c.character == 0 && !c.bot && !c.bot_ticketed)) continue;
        // (Aboard a capital ship, Part 6: in the fight too, its hangar outside the area.)
        const bool inside = s.in_area(c.state.position) ||
                            std::any_of(city_ships_.begin(), city_ships_.end(),
                                        [&](const CityShip& ship) { return ship.ship.contains(c.state.position); });
        if (!live || !inside) {
            // Out of the area (or no fighting yet): no fighter, no pick.
            if (c.battle_side >= 0 && !inside && c.life == Life::alive) leave_city_battle(c);
            c.pick_deadline = -1;
            continue;
        }
        if (c.battle_side >= 0) {
            if (c.life == Life::alive) {
                c.fought_seconds += dt;
                units.push_back({c.battle_side, c.state.position});
            }
            continue;
        }
        if (c.life != Life::alive) continue;
        // In the area with no side: their flag's, if that side still
        // fights; else asked, and after pick_seconds the side with the
        // fewest players (then fewest fighters).
        int side = c.pvp.flagged() && city_battle_->fighting(c.pvp.side) ? c.pvp.side : -1;
        if (side < 0 && city_bots_.contains(c.name)) continue;  // (a bot whose side is out: never another)
        if (side < 0) {
            if (c.pick_deadline < 0) {
                c.pick_deadline = now_ + pick_seconds;
                if (is_player(c)) {
                    notify(c.entity, std::format("You've entered the battle for {}: pick a side!", s.town_name));
                }
                continue;
            }
            if (now_ < c.pick_deadline) continue;
            for (int k = 0; k < city_battle_sides; ++k) {
                if (!city_battle_->fighting(k)) continue;
                if (side < 0 || players[size_t(k)] < players[size_t(side)] ||
                    (players[size_t(k)] == players[size_t(side)] && fighters[size_t(k)] < fighters[size_t(side)])) {
                    side = k;
                }
            }
            if (side < 0) continue;
        }
        join_city_battle(c, side);
        ++fighters[size_t(side)];
        if (is_player(c)) ++players[size_t(side)];
        units.push_back({side, c.state.position});
    }
    city_battle_->set_fighters(fighters);
    city_battle_events(city_battle_->step(dt, units));
}

}  // namespace swbfo::core
