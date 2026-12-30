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
#include <cctype>
#include <cmath>
#include <format>

#include "swbfo/core/city_quests.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

// Seconds a player in a city battle's area has to pick a side.
constexpr double pick_seconds = 10;
// Seconds of fighting that earn a share of a battle's rewards
// (docs/CITY_BATTLES.md, Rewards: proposal); its Faction Points go by where
// the side finished (city_placement_reward, bug report 43).
constexpr double reward_seconds = 120;
// How far past the area's edge someone sent out of it stands (m).
constexpr double edge_margin = 15;
constexpr double wreck_time = 3;  // as server_vehicles.cpp's: a vehicle this long gone is taken away
// The next battle (bug report 24), and the ships' parts (C9): sent every
// snapshot this long after they change, and every this many s after that.
constexpr double next_city_burst = 1;
constexpr double next_city_interval = 5;

bool is_player(const auto& client) { return !client.bot && !client.bot_ticketed && client.character != 0; }

// An admin's side: its number, 1-4, or the start of its name; -1 none.
int city_side_named(const std::string& wanted) {
    if (wanted.size() == 1 && wanted[0] >= '1' && wanted[0] <= '4') return wanted[0] - '1';
    std::string want = wanted;
    for (char& c : want) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (int s = 0; s < city_battle_sides; ++s) {
        std::string name(pvp_side_name(s).substr(4));  // ("the Empire": "Empire")
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (!want.empty() && name.starts_with(want)) return s;
    }
    return -1;
}

}  // namespace

size_t GameServer::player_count() const {
    return size_t(std::count_if(clients_.begin(), clients_.end(),
                                [](const Client& c) { return is_player(c) && !c.transfer; }));
}

size_t GameServer::players_near_city_battle(double margin) const {
    if (!city_battle_) return 0;
    const CityBattleSetup& s = city_battle_->setup();
    // (A player up by the capital ships too: the bots left one there, bug report 33.)
    const double near = std::max(s.area_radius + margin, city_battle_reach());
    return size_t(std::count_if(clients_.begin(), clients_.end(), [&](const Client& c) {
        return is_player(c) && !c.transfer &&
               std::hypot(c.state.position.x - s.center.x, c.state.position.z - s.center.z) <= near;
    }));
}

double GameServer::city_battle_reach() const {
    if (!city_battle_) return 0;
    const CityBattleSetup& s = city_battle_->setup();
    double reach = s.area_radius + city_flight_margin;
    for (const CityShip& ship : city_ships_) {
        const CapitalShip& g = ship.ship;
        for (const double x : {g.box_min.x, g.box_max.x}) {
            for (const double z : {g.box_min.z, g.box_max.z}) {
                const Vec3 corner = g.place({x, g.box_min.y, z});
                reach = std::max(reach, std::hypot(corner.x - s.center.x, corner.z - s.center.z) + city_reach_past_ships);
            }
        }
    }
    return reach;
}

void GameServer::add_city_bot(const std::string& name, int side, std::optional<Vec3> home) {
    city_bots_[name] = side;
    if (!home) return;
    city_bot_homes_[name] = *home;
    // (Its figure in its house goes: villager_entries.)
    ++structures_rev_;
    for (Client& c : clients_) c.structures_sync_tick = 0;
}

void GameServer::clear_city_bots() {
    city_bots_.clear();
    if (city_bot_homes_.empty()) return;
    city_bot_homes_.clear();
    ++structures_rev_;  // (the villagers back in their houses)
    for (Client& c : clients_) c.structures_sync_tick = 0;
}

void GameServer::city_bot_joined(Client& joined, Vec3& spawn) {
    const int side = city_bots_.at(joined.name);
    joined.location = config_.planet;  // (here, not sent anywhere)
    joined.pvp = PvpFlag{};
    pvp_battle_flag(joined.pvp, side);
    // A player city's villager (Part 7): out of its own house.
    if (const auto home = city_bot_homes_.find(joined.name); city_battle_ && home != city_bot_homes_.end()) {
        spawn = city_spawn_spot(world_, home->second, 2.0, joined.entity, joined.stats.move.step_up);
        return;
    }
    if (city_battle_) {
        double ring = 0;
        const Vec3 middle = city_battle_->respawn_middle(side, city_battle_->setup().center, ring);
        spawn = city_spawn_spot(world_, middle, ring, joined.entity, joined.stats.move.step_up);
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
    // A capital ship's guns (C9): at the other sides' fighters.
    if (const int side = city_gun_side(shooter); side >= 0) {
        const Client* b = find(victim);
        return city_battle_ && b != nullptr && b->battle_side >= 0 && b->battle_side != side;
    }
    const Client* a = find(shooter);
    const Client* b = find(victim);
    if (a == nullptr || b == nullptr || a == b) return false;
    if (city_kept_apart(*a, *b)) return false;  // (bug report 43: a spectator, or one knocked out and a fighter)
    return faction_pvp_allowed(*a, *b) || bounty_pvp_allowed(shooter, victim);
}

bool GameServer::gadget_may_harm(const Bolt& bolt, uint32_t player) const {
    if (player == 0 || bolt.team == hostile_npc_team) return true;
    if (player == bolt.owner) return false;
    if (conquest_) {
        const Client* p = find(player);
        return p == nullptr || config_.friendly_fire || !allied(bolt.team, p->team);
    }
    if (config_.pvp_enabled) return true;
    return pvp_allowed(bolt.owner, player);  // (its owner gone: false)
}

uint32_t GameServer::companion_owner_of(uint32_t npc_entity) const {
    for (const ActiveCompanion& c : companions_) {
        if (c.entity == npc_entity) return c.owner;
    }
    return 0;
}

int GameServer::city_out_side(const Client& client) const {
    if (!city_battle_ || city_battle_->state().phase != CityPhase::live) return -1;
    // The side they fought for in it (a bot's, a player's character's: kept
    // through a relog, so their flag running out doesn't let them pick
    // again), else the side they're flagged for: out, theirs is out.
    // Sat out (bug report 94): no reinforcement was left for them, so
    // they're out as though their side were.
    if (const auto it = city_sat_out_.find(client.character);
        client.character != 0 && !client.bot && !client.bot_ticketed && it != city_sat_out_.end()) {
        return it->second;
    }
    int side = -1;
    if (client.bot || client.bot_ticketed) {
        if (const auto it = city_bots_.find(client.name); it != city_bots_.end()) side = it->second;
    } else if (const auto it = city_sides_.find(client.character); client.character != 0 && it != city_sides_.end()) {
        side = it->second;
    }
    if (side < 0 && client.pvp.flagged()) side = client.pvp.side;
    return side >= 0 && side < city_battle_sides && !city_battle_->fighting(side) ? side : -1;
}

bool GameServer::city_benched(const Client& client) const {
    return city_battle_ && !is_player(client) && city_bots_.contains(client.name) && city_out_side(client) >= 0;
}

bool GameServer::city_kept_apart(const Client& a, const Client& b) const {
    if (!city_battle_) return false;
    if (a.spectating || b.spectating) return true;
    return (a.city_out >= 0 && b.battle_side >= 0) || (b.city_out >= 0 && a.battle_side >= 0);
}

void GameServer::set_city_spectating(Client& client, bool on) {
    if (client.spectating == on) return;
    client.spectating = on;
    if (!city_battle_) return;
    const std::string& town = city_battle_->setup().town_name;
    if (on) {
        // On foot: nothing they ride or fly may stand in the fight (it would
        // be seen and hit). Set down on the ground under them.
        if (client.state.vehicle >= 0) {
            leave_vehicle(client);
            Vec3 at = world_.clamp(client.state.position);
            const double terrain = world_.terrain().height_at(at.x, at.z);
            at.y = world_.support_at(at.x, at.z, std::max(terrain, at.y) + 1.0, client.stats.move.step_up).height;
            if (at.y < -1e8) at.y = terrain;
            client.state.position = at;
            client.state.velocity = {};
            ++client.spawn_count;
        }
        if (is_player(client)) {
            notify(client.entity,
                   std::format("Spectating the battle for {}: your side is out, so no one fighting can see you, "
                               "and you can't hurt anyone or be hurt. You can't ride or fly here.",
                               town));
        }
    } else if (is_player(client) && city_battle_->state().phase == CityPhase::live) {
        notify(client.entity, std::format("No longer spectating: you've left the battle for {}.", town));
    }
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
        client.city_out = -1;
        client.spectating = false;
    }
    city_sides_.clear();
    city_sat_out_.clear();
    city_captures_.clear();
    // Its capital ships' hangars' loaners (bug report 208): vehicle spawns
    // after the posts', each its side's (update_city_vehicles).
    for (const CityShip& ship : ships) {
        setup.vehicle_spawns.insert(setup.vehicle_spawns.end(), ship.loaners.begin(), ship.loaners.end());
    }
    city_battle_.emplace(std::move(setup));
    // A big town's capital ships (Part 6): solid in the world, and their
    // hangars' pads after the starports'.
    world_hangar_.pads.resize(std::min(world_hangar_.pads.size(), starport_pads_));
    if (!ships.empty()) {
        // (Every part standing: the world's state for them, as each client's.)
        for (size_t i = 0; i < World::max_destructibles; ++i) world_.set_destroyed(i, false);
        world_.set_battle_collision(city_ships_collision(ships));
        for (CityShip& ship : ships) {
            world_hangar_.pads.insert(world_hangar_.pads.end(), ship.pads.begin(), ship.pads.end());
            // (Its collision kept: a ship gone takes its own out, bug report 88.)
        }
    }
    city_ships_ = std::move(ships);
    city_doors_.clear();  // (all shut)
    city_fleet_.reset();
    city_fleet_changed_at_ = -1e9;
    if (!city_ships_.empty()) {
        city_fleet_.emplace(city_ships_, city_battle_->setup().tickets);
        city_fleet_->wire(city_fleet_health_, city_fleet_shields_);
        city_fleet_changed_at_ = perk_clock();
    }
    // Their guns (step 2), those whose class is here.
    city_guns_.clear();
    {
        const auto classes = vehicle_classes();
        for (const CityShip& ship : city_ships_) {
            for (const CityTurret& t : ship.turrets) {
                const auto it = std::find_if(classes.begin(), classes.end(), [&](const VehicleClass& c) { return c.name == t.cls; });
                if (it == classes.end()) continue;
                city_guns_.push_back({ship.side, t.name, int(it - classes.begin()), t.position, t.yaw});
            }
        }
    }
    const CityBattleSetup& s = city_battle_->setup();
    say(std::format("city battle: {} ({} posts), live in {:.0f} s", s.town_name, s.posts.size(), s.warning));
    for (const Client& client : clients_) {
        if (is_player(client)) {
            notify(client.entity, std::format("A battle for {} begins in {:.0f} seconds!", s.town_name, s.warning));
        }
    }
    close_town_services();
}

// The town's services close as its battle's announced (docs/CITY_BATTLES.md,
// The area): its people leave (the hub hides them) and its terminals are put
// away, and every request to them is refused from now to the end. Whoever
// stands at one is told which (their screen closes on their client), and a
// Sabacc match under way in the area is called off, its stakes handed back:
// nothing is lost, and nothing's left half done.
void GameServer::close_town_services() {
    if (!city_battle_) return;
    // (Past the place's own reach: a screen stays open as its user steps about.)
    constexpr double margin = 4.0;
    for (Client& client : clients_) {
        if (!is_player(client) || client.transfer || client.life != Life::alive || !war_zone(client.state.position)) {
            continue;
        }
        const Vec3 at = client.state.position;
        std::string closed;
        bool person = false;
        double nearest = 1e300;
        const auto consider = [&](const std::string& name, Vec3 where, double radius, bool is_person) {
            const double d = std::hypot(at.x - where.x, at.z - where.z);
            if (name.empty() || d > radius + margin || d >= nearest) return;
            nearest = d;
            closed = name;
            person = is_person;
        };
        for (const net::Vendor& v : vendors_) consider(v.name, v.position, v.radius, false);
        for (const net::MissionTerminal& t : mission_terminals_) consider(t.name, t.position, t.radius, false);
        for (const net::Workbench& w : workbenches_) consider(w.name, w.position, w.radius, false);
        for (const net::Recruiter& r : recruiters_) consider(r.name, r.position, r.radius, false);
        for (const net::Quartermaster& q : quartermasters_) consider(q.name, q.position, q.radius, false);
        // (A shop's keeper stands at it: the shop's name is the one said.)
        for (const net::QuestNpc& n : quest_npcs_) consider(n.name, n.position, 3.0, true);
        if (closed.empty()) continue;
        notify(client.entity, person ? std::format("The city is under attack: {} is away until the battle ends.", closed)
                                     : std::format("The city is under attack: {} is closed until the battle ends.", closed));
    }
    call_off_war_zone_sabacc();
}

void GameServer::end_city_battle() {
    if (!city_battle_) return;
    const int64_t wall = wall_now();
    for (Client& client : clients_) {
        client.battle_side = -1;
        client.pick_deadline = -1;
        client.fought_seconds = 0;
        client.city_out = -1;
        client.spectating = false;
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
    if (city_fleet_) {
        for (size_t i = 0; i < city_fleet_->health().size(); ++i) world_.set_destroyed(i, false);
    }
    city_fleet_.reset();
    city_ships_.clear();
    city_doors_.clear();
    world_hangar_.pads.resize(std::min(world_hangar_.pads.size(), starport_pads_));
    city_battle_.reset();
    clear_city_bots();
    city_sides_.clear();
    city_sat_out_.clear();
    city_captures_.clear();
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

void GameServer::put_city_fleet(net::Snapshot& snapshot) {
    if (config_.battlefield || !city_fleet_) return;
    std::vector<uint8_t> health, shields;
    city_fleet_->wire(health, shields);
    if (health != city_fleet_health_ || shields != city_fleet_shields_) {
        city_fleet_health_ = std::move(health);
        city_fleet_shields_ = std::move(shields);
        city_fleet_changed_at_ = perk_clock();
    }
    const double since = perk_clock() - city_fleet_changed_at_;
    const double period_ticks = std::max(1.0, next_city_interval * std::max(1.0, config_.tick_rate));
    if (since > next_city_burst && tick_ % uint32_t(period_ticks) != 0) return;
    snapshot.city_fleet_sent = true;
    snapshot.city_fleet_health = city_fleet_health_;
    snapshot.city_fleet_shields = city_fleet_shields_;
}

const Battlefield* GameServer::destructible_field() const {
    if (conquest_) return &conquest_->battlefield();
    if (city_fleet_) return &city_fleet_->field();
    return nullptr;
}

bool GameServer::destructible_standing(size_t index) const {
    if (conquest_) return conquest_->destructible_alive(index);
    return city_fleet_ && city_fleet_->alive(index);
}

void GameServer::damage_city_part(size_t index, double amount, uint32_t attacker, std::vector<Blast>& blasts,
                                  double shield_factor) {
    if (!city_fleet_ || !city_battle_ || !city_fleet_->alive(index) || amount <= 0) return;
    const Battlefield& field = city_fleet_->field();
    const bool linked = amount >= 1e11;  // (a link's: its shield's controller, what goes with it)
    const int side = city_fleet_->side_of(index);
    if (!linked) {
        // Only while the battle's live, and only a fighter of another side.
        if (city_battle_->state().phase != CityPhase::live) return;
        const Client* src = find(attacker);
        if (src == nullptr || src->battle_side < 0 || src->battle_side == side) return;
    }
    if (city_fleet_->shielded(index)) {
        // Its shield takes it (the weapon's ShieldScale of it), as Orbital
        // Assault's; what an emptied one doesn't take reaches the part.
        if (linked || shield_factor <= 0) return;
        const double into_shield = amount * shield_factor;
        destructibles::ShieldHit hit = city_fleet_->hit_shield(index, into_shield);
        if (attacker != 0 && hit.through < into_shield) {
            events_.push_back({net::CombatEvent::shielded, attacker, uint32_t(index), float(into_shield - hit.through)});
        }
        hit.through /= shield_factor;
        if (hit.broken >= 0) {
            say(std::format("city battle: {}'s shield is down", field.destructibles[size_t(hit.broken)].name));
            damage_city_part(size_t(hit.broken), 1e12, attacker, blasts);
        }
        if (hit.through <= 0) return;
        amount = hit.through;
    }
    if (field.destructibles[index].invulnerable()) return;  // a hull: only its shield takes hits
    if (attacker != 0 && !linked) events_.push_back({net::CombatEvent::hit, attacker, 0, float(amount)});
    if (!city_fleet_->damage(index, amount)) return;
    const Destructible& d = field.destructibles[index];
    world_.set_destroyed(index, true);
    say(std::format("city battle: {} destroyed ({}'s ship)", d.name, pvp_side_name(side)));
    Blast blast;
    blast.bolt.owner = attacker;
    blast.bolt.team = -1;
    blast.bolt.weapon = net::object_explosion_weapon;
    blast.at = d.center;
    blast.normal = {0, 1, 0};
    blast.destructible = int(index);
    blast.credit = credit_;
    blasts.push_back(blast);
    // Its systems cost their side reinforcements; the last of them loses the
    // ship, and with it its hangar.
    if (const std::optional<CityFleet::Loss> loss = city_fleet_->destroyed(index)) {
        if (loss->ship) {
            const std::string text = std::format("The capital ship of {} is lost: no more spawning in its hangar.",
                                                 pvp_side_name(loss->side));
            say("city battle: " + text);
            const CityBattleSetup& s = city_battle_->setup();
            for (const Client& c : clients_) {
                if (is_player(c) && (c.battle_side >= 0 || s.in_area(c.state.position))) notify(c.entity, text);
            }
            auto& pads = world_hangar_.pads;
            pads.erase(std::remove_if(pads.begin() + std::ptrdiff_t(std::min(starport_pads_, pads.size())), pads.end(),
                                      [&](const ShipPad& pad) { return pad.team == loss->side; }),
                       pads.end());
        }
        city_battle_events(city_battle_->lose(loss->side, loss->tickets));
        if (!city_battle_) return;
    }
    for (const DestroyLink& link : field.destroy_links) {
        if (link.source != int(index)) continue;
        for (const int target : link.targets) {
            if (target >= 0 && size_t(target) != index) damage_city_part(size_t(target), 1e12, attacker, blasts);
        }
    }
}

void GameServer::city_part_hit(size_t index, double amount, uint32_t attacker) {
    std::vector<Blast> blasts;
    damage_city_part(index, amount, attacker, blasts);
    for (size_t i = 0; i < blasts.size(); ++i) explode(blasts[i], blasts);
}

std::string GameServer::sink_city_ship(const std::string& wanted, uint32_t admin) {
    if (!city_battle_ || !city_fleet_) return "There's no battle with capital ships on.";
    const int side = city_side_named(wanted);
    if (side < 0 || !city_ship_of(city_ships_, side)) return "No such side's ship here: 1-4 or a side's name.";
    if (city_fleet_->lost(side)) return std::format("The capital ship of {} is lost already.", pvp_side_name(side));
    std::vector<Blast> blasts;
    const Battlefield& field = city_fleet_->field();
    for (const ShieldLink& link : field.shield_links) {
        if (link.controller >= 0 && city_fleet_->side_of(size_t(link.controller)) == side) {
            damage_city_part(size_t(link.controller), 1e12, admin, blasts);
        }
    }
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team == side && sys.destructible >= 0) damage_city_part(size_t(sys.destructible), 1e12, admin, blasts);
    }
    for (size_t i = 0; i < blasts.size(); ++i) explode(blasts[i], blasts);
    return std::format("The capital ship of {} is down.", pvp_side_name(side));
}

std::string GameServer::knock_out_city_side(const std::string& wanted) {
    if (!city_battle_) return "There's no city battle on.";
    if (city_battle_->state().phase != CityPhase::live) return "The battle isn't live.";
    const int side = city_side_named(wanted);
    if (side < 0) return "No such side: 1-4 or a side's name.";
    if (!city_battle_->fighting(side)) return std::format("{} is out already.", pvp_side_name(side));
    const std::string name(pvp_side_name(side));
    city_battle_events(city_battle_->lose(side, 1e9));
    return std::format("{} is out of reinforcements.", name);
}

std::string GameServer::cancel_city_battle() {
    if (!city_battle_) return "There's no city battle on.";
    if (city_battle_->state().phase == CityPhase::ended) return "That battle is over already.";
    const std::string town = city_battle_->setup().town_name;
    say(std::format("city battle: {} called off by an admin", town));
    for (const Client& c : clients_) {
        if (is_player(c)) notify(c.entity, std::format("The battle for {} has been called off.", town));
    }
    std::vector<CityBattleEvent> events;
    city_battle_->abandon(events);
    city_battle_events(events);
    return std::format("The battle for {} is called off.", town);
}

bool GameServer::aboard_city_ship(Vec3 p) const {
    return std::any_of(city_ships_.begin(), city_ships_.end(), [&](const CityShip& s) { return !s.gone && s.ship.contains(p); });
}

// Bug report 88: a side knocked out, its capital ship blows up and goes for
// the rest of the battle (its parts all destroyed at once: their explosions
// and wrecks on every client, which then take the ship away). Its collision,
// guns (update_city_guns: a lost ship's go), systems, hangar pads and droids
// go with it. Everyone of another side still fighting who's aboard dies with
// it, as any death in the battle (their side pays a reinforcement; the
// spawn screen), and every vehicle aboard is destroyed, its crew with it.
// Anyone else aboard (no side, a spectator) is set down on the ground under
// it: no one is left on a ship that's gone. Its own side's fighters were
// sent out of the battle just before (city_battle_events).
void GameServer::sink_out_city_ship(int side) {
    const auto index = city_ship_of(city_ships_, side);
    if (!index || city_ships_[*index].gone) return;
    CityShip& ship = city_ships_[*index];
    std::vector<Blast> blasts;
    for (Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || !ship.ship.contains(v.state.position)) continue;
        // (Its own guns go with it as a lost ship's do: update_city_guns.)
        if (v.city_gun >= 0 && v.team == side) continue;
        damage_vehicle(v, 1e12, 0, blasts, false);
    }
    for (Client& c : clients_) {
        if (c.life != Life::alive || !ship.ship.contains(c.state.position)) continue;
        if (c.battle_side >= 0 && c.battle_side != side && !c.spectating) {
            kill(c, 0);
            continue;
        }
        if (c.state.vehicle >= 0) leave_vehicle(c);
        Vec3 at = world_.clamp(c.state.position);
        const double terrain = world_.terrain().height_at(at.x, at.z);
        at.y = world_.support_at(at.x, at.z, terrain + 1.0, c.stats.move.step_up).height;
        if (at.y < -1e8) at.y = terrain;
        c.state.position = at;
        c.state.velocity = {};
        ++c.spawn_count;
    }
    for (size_t i = 0; i < blasts.size(); ++i) explode(blasts[i], blasts);
    // What lay on its decks goes with it: pickups the fallen dropped, mines.
    std::erase_if(pickups_, [&](const Pickup& p) { return ship.ship.contains(p.position); });
    std::erase_if(mines_, [&](const Bolt& m) { return ship.ship.contains(m.position); });
    ship.gone = true;
    if (city_fleet_) {
        city_fleet_->sink(side);
        for (size_t i = 0; i < ship.parts.size(); ++i) world_.set_destroyed(ship.first + i, true);
        city_fleet_changed_at_ = perk_clock();
    }
    auto& pads = world_hangar_.pads;
    pads.erase(std::remove_if(pads.begin() + std::ptrdiff_t(std::min(starport_pads_, pads.size())), pads.end(),
                              [&](const ShipPad& pad) { return pad.team == side; }),
               pads.end());
    world_.set_battle_collision(city_ships_collision(city_ships_));
    say(std::format("city battle: the capital ship of {} blew up", pvp_side_name(side)));
}

void GameServer::land_city_ship_riders() {
    if (city_ships_.empty()) return;
    const auto aboard = [&](Vec3 p) { return aboard_city_ship(p); };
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
    // (Their side for the rest of it: back after leaving, or a relog, they
    // fight for it again, and with it out they can't join another.)
    const bool again = client.character != 0 && city_sides_.contains(client.character);
    if (is_player(client)) city_sides_[client.character] = side;
    if (is_player(client) && !again) {
        notify(client.entity, std::format("You fight for {} in the battle for {}.", pvp_side_name(side),
                                          city_battle_->setup().town_name));
        // Into the battle as into a queued one (bug report 48): the spawn
        // screen, a post and a loadout picked there (live; joined while it
        // forms, when it goes live).
        if (city_battle_->state().phase == CityPhase::live && client.life == Life::alive) return_to_waiting(client);
    }
    (void)change;
}

bool GameServer::city_spawn_screen(const Client& client) const {
    return city_battle_ && is_player(client) && client.battle_side >= 0 && city_battle_->fighting(client.battle_side) &&
           city_battle_->state().phase == CityPhase::live;
}

bool GameServer::spawn_city_fighter(Client& client) {
    if (!client.wants_spawn || !city_spawn_screen(client)) return false;
    const CityBattleState& st = city_battle_->state();
    const size_t post = client.wants_spawn->post;
    const bool can = post == st.posts.size() || post == city_hangar_spawn ||
                     (post < st.posts.size() && city_battle_->can_spawn(client.battle_side, post));
    if (!can) return false;  // (a post lost meanwhile: they pick again)
    respawn(client);  // (with the loadout they picked: take_spawn_loadout)
    return true;
}

// Bug report 94: they waited on "Spawning..." with nothing said but a notice
// that had gone by (hold_for_reinforcements). A side whose reinforcements
// are all in the field never has one to spare again but for a fighter who
// leaves without dying (each death costs one and frees one), so they're out
// now, as the side's fighters will be once it's knocked out: no side, no
// rejoining (city_out_side), and back in the area (at its staging point) a
// spectator.
void GameServer::sit_out_city_battle(Client& client) {
    if (!city_battle_ || client.battle_side < 0 || client.character == 0) return;
    const int side = client.battle_side;
    city_sat_out_[client.character] = side;
    client.battle_side = -1;
    client.city_out = side;
    client.pick_deadline = -1;
    client.wants_spawn.reset();
    client.held_for_reinforcements = false;
    notify(client.entity,
           std::format("Out of the battle for {}: {} has no reinforcements left to send in (every one it has is "
                       "already in the field), so you can't spawn. You'll watch the rest of it as a spectator.",
                       city_battle_->setup().town_name, pvp_side_name(side)));
    say(std::format("city battle: {} sat out, {} out of reinforcements for them", client.name, pvp_side_name(side)));
}

void GameServer::take_spawn_loadout(Client& client) {
    // A city battle's fighter's: the loadout picked on the spawn screen (a
    // player's), or asked for with its spawn (a bot's, bug report 65: before,
    // its first, every life), and its stats with it (a player's pick kept
    // the last loadout's: its health, shield and speed).
    if (conquest_ || !client.wants_spawn || client.battle_side < 0) return;
    const size_t slot = client.wants_spawn->loadout;
    if (slot >= client.custom_loadouts.size() || slot == client.loadout) return;
    client.loadout = slot;
    client.switching_to = -1;
    client.switch_remaining = 0;
    client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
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
    // Round a post or a staging point, on ground to stand on there (not in
    // the water beside it, nor down a bank or up on a roof).
    const uint32_t salt = client.entity + client.spawn_count;
    const auto round_post = [&](int side, Vec3 near) {
        double ring = 0;
        const Vec3 middle = city_battle_->respawn_middle(side, near, ring);
        return city_spawn_spot(world_, middle, ring, salt, client.stats.move.step_up);
    };
    const auto staged = [&](int side) {
        return city_spawn_spot(world_, city_battle_->state().staging[size_t(side)], 4.0, salt, client.stats.move.step_up);
    };
    if (client.battle_side >= 0 && city_battle_->fighting(client.battle_side)) {
        // Its side's hangar, asked for (Part 6), where its ship hangs.
        if (client.wants_spawn && client.wants_spawn->post == city_hangar_spawn) {
            if (const auto i = city_hangar_of(city_ships_, city_fleet(), client.battle_side)) {
                const CommandPost& hangar = city_ships_[*i].hangar;
                if (hangar.spawn_points.empty()) return hangar.position;
                const Vec3 p = hangar.spawn_points[(client.entity + client.spawn_count) % hangar.spawn_points.size()];
                return hangar.spawn_heights ? p : Vec3{p.x, hangar.position.y, p.z};
            }
        }
        // A player's pick on the spawn screen (bug report 48, as a queued
        // battle's): a post their side holds, else (the index past the
        // posts) their side's staging point.
        if (is_player(client) && client.wants_spawn && client.wants_spawn->post != city_hangar_spawn) {
            const CityBattleState& st = city_battle_->state();
            const size_t post = client.wants_spawn->post;
            if (post < st.posts.size() && city_battle_->can_spawn(client.battle_side, post)) {
                return round_post(client.battle_side, st.posts[post].position);
            }
            if (post == st.posts.size()) return staged(client.battle_side);
        }
        // A bot pilot asks for the post nearest its pad (Part 5; a request's
        // post past the posts: its staging point).
        Vec3 near = fell_at;
        if ((client.bot || client.bot_ticketed) && client.wants_spawn && client.wants_spawn->post != city_hangar_spawn &&
            client.wants_spawn->post != city_fell_spawn) {
            const auto& posts = city_battle_->state().posts;
            const size_t post = client.wants_spawn->post;
            near = post < posts.size() ? posts[post].position : city_battle_->state().staging[size_t(client.battle_side)];
        }
        return round_post(client.battle_side, near);
    }
    // Sat out (bug report 94): back at their side's staging point, inside,
    // where they watch as a spectator.
    if (const auto it = city_sat_out_.find(client.character); client.character != 0 && it != city_sat_out_.end() &&
                                                              city_battle_->state().phase == CityPhase::live) {
        return staged(it->second);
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
        // A post taken or neutralized: a capture for each of its side's
        // players who did it, standing in it on foot, as a match counts
        // them (GameServer::run_match); each earns battle_capture_points at
        // the end (admin requests 381 and 382). Bots earn nothing.
        if ((e.kind == CityBattleEvent::captured || e.kind == CityBattleEvent::neutralized) && e.side >= 0 &&
            e.post >= 0 && size_t(e.post) < s.posts.size()) {
            const CommandPost& at = s.posts[size_t(e.post)];
            for (const Client& c : clients_) {
                if (is_player(c) && c.battle_side == e.side && c.life == Life::alive && c.state.vehicle < 0 &&
                    at.contains(c.state.position)) {
                    uint16_t& n = city_captures_[c.character];
                    if (n < 0xFFFF) ++n;
                }
            }
        }
        switch (e.kind) {
        case CityBattleEvent::went_live:
            say(std::format("city battle: {} live", s.town_name));
            for (Client& c : clients_) {
                if (!is_player(c)) continue;
                notify(c.entity, std::format("The battle for {} has begun!", s.town_name));
                // Its fighters deploy from the spawn screen (bug report 48).
                if (c.battle_side >= 0 && c.life == Life::alive) return_to_waiting(c);
            }
            break;
        case CityBattleEvent::captured:
            tell_fighters(std::format("{} took {}", pvp_side_name(e.side), post));
            break;
        case CityBattleEvent::neutralized:
            tell_fighters(std::format("{} neutralized {}", pvp_side_name(e.side), post));
            break;
        case CityBattleEvent::side_out: {
            const std::string side_name(pvp_side_name(e.side));
            // (Its own players are told below, in the middle of the screen.)
            for (const Client& c : clients_) {
                if (is_player(c) && c.battle_side != e.side && (c.battle_side >= 0 || s.in_area(c.state.position))) {
                    notify(c.entity, std::format("{} is out of reinforcements!", side_name));
                }
            }
            // Its fighters fight no more (bug report 43), and can't rejoin
            // (city_sides_, city_out_side): the living sent out of the area,
            // the dead come back outside it (city_battle_respawn). Back in,
            // they're spectators.
            for (Client& c : clients_) {
                if (c.battle_side != e.side) continue;
                c.battle_side = -1;
                c.city_out = e.side;
                if (!is_player(c) && city_bots_.contains(c.name)) {
                    // Its bots leave the field (bug report 48: they came back
                    // at the area's edge, again and again, with no
                    // reinforcements spent), unseen and never back while it
                    // runs (city_benched); they go with the rest after.
                    if (c.state.vehicle >= 0) leave_vehicle(c);
                    c.life = Life::dead;
                    c.health = 0;
                    c.state.velocity = {};
                    continue;
                }
                bool moved = false;
                // (Aboard a capital ship too, wherever it hangs: bug report 88.)
                if (c.life == Life::alive && (s.in_area(c.state.position) || aboard_city_ship(c.state.position))) {
                    if (const auto edge = city_battle_respawn(c, c.state.position)) {
                        if (c.state.vehicle >= 0) leave_vehicle(c);
                        Vec3 at = world_.clamp(*edge);
                        const double terrain = world_.terrain().height_at(at.x, at.z);
                        at.y = world_.support_at(at.x, at.z, terrain + 1.0, c.stats.move.step_up).height;
                        if (at.y < -1e8) at.y = terrain;
                        c.state.position = at;
                        c.state.velocity = {};
                        ++c.spawn_count;
                        moved = true;
                    }
                }
                if (!is_player(c) || state.phase != CityPhase::live) continue;
                notify(c.entity,
                       moved ? std::format("Out of the battle for {}: {} has no reinforcements left, so you were "
                                           "moved outside its area. You can't rejoin this battle; back inside, "
                                           "you can only watch as a spectator.",
                                           s.town_name, side_name)
                             : std::format("Out of the battle for {}: {} has no reinforcements left. You can't "
                                           "rejoin this battle; inside its area, you can only watch as a spectator.",
                                           s.town_name, side_name));
            }
            // Its capital ship blows up and goes (bug report 88).
            sink_out_city_ship(e.side);
            if (!city_battle_) return;
            break;
        }
        case CityBattleEvent::ended: {
            say(std::format("city battle: {} won by {}", s.town_name, pvp_side_name(e.side)));
            // Bug report 127: the winner holds the planet (a town's battle;
            // a player city's is for rewards only, Part 7).
            if (e.side >= 0 && s.city == 0) hold_planet(e.side);
            static constexpr std::array<const char*, 5> places{"", "1st", "2nd", "3rd", "4th"};
            for (Client& c : clients_) {
                if (!is_player(c)) continue;
                // The side they fought for (kept for the battle: a knocked
                // out side's players' flags may be a quartermaster's).
                int side = c.pvp.kind == PvpFlagKind::battle ? c.pvp.side : c.battle_side;
                if (const auto it = city_sides_.find(c.character); c.character != 0 && it != city_sides_.end()) {
                    side = it->second;
                }
                const bool fought = c.fought_seconds >= reward_seconds && side >= 0;
                if (fought) {
                    // By where their side finished (bug reports 43, 225): 500, 300, 200, 100.
                    const int place = city_battle_->placement(side);
                    // With a queued battle's 25 more for each post they took
                    // or neutralized themselves (admin requests 381 and 382;
                    // the reputation stays the place's).
                    const uint16_t captures = city_captures(c.character);
                    const int64_t capture_points = int64_t(captures) * battle_capture_points;
                    const int64_t points = city_placement_reward(place) + capture_points;
                    const std::string capture_note =
                        captures > 0 ? std::format(" (+{} FP for {} capture{})", capture_points, captures,
                                                   captures == 1 ? "" : "s")
                                     : std::string();
                    // And a set amount of reputation with it (bug report 127).
                    const std::string key(pvp_side_key(side));
                    const int64_t rep = city_reputation_reward(place);
                    const RepTier was = reputation_tier(c.reputation[key]);
                    earn_faction_standing(c, key, points, rep);
                    const RepTier now = reputation_tier(c.reputation[key]);
                    std::string earned =
                        now != was ? std::format("{} Faction Points{} and {} reputation with {} (now {})", points,
                                                 capture_note, rep, pvp_side_name(side), reputation_tier_name(now))
                                   : std::format("{} Faction Points{} and {} reputation with {}", points, capture_note,
                                                 rep, pvp_side_name(side));
                    // As much with the town fought over (the user, 2026-12-24),
                    // or the player city (Part 7).
                    if (s.city != 0) {
                        const std::string city_key = city_reputation_key(s.city);
                        const RepTier city_was = reputation_tier(c.reputation[city_key]);
                        earn_reputation(c, city_key, s.town_name, rep, true);
                        const RepTier city_now = reputation_tier(c.reputation[city_key]);
                        earned += city_now != city_was
                                      ? std::format(", and {} with {} (now {})", rep, s.town_name,
                                                    reputation_tier_name(city_now))
                                      : std::format(", and {} with {}", rep, s.town_name);
                    } else if (const auto town = std::find_if(towns_.begin(), towns_.end(),
                                                              [&](const TownArea& t) { return t.id == s.town_id; });
                               town != towns_.end()) {
                        const std::string town_key = town_reputation_key(town->id);
                        const RepTier town_was = reputation_tier(c.reputation[town_key]);
                        earn_town_reputation(c, *town, rep, true);
                        const RepTier town_now = reputation_tier(c.reputation[town_key]);
                        earned += town_now != town_was
                                      ? std::format(", and {} with {} (now {})", rep, town->name,
                                                    reputation_tier_name(town_now))
                                      : std::format(", and {} with {}", rep, town->name);
                    }
                    if (city_battle_->uncontested()) {
                        notify(c.entity, std::format("No one came for {}: {} kept it. You earned {}.", s.town_name,
                                                     pvp_side_name(e.side), earned));
                        continue;
                    }
                    notify(c.entity, place == 1
                                         ? std::format("{} won the battle for {}. You earned {} for 1st place.",
                                                       pvp_side_name(e.side), s.town_name, earned)
                                     : place > 1
                                         ? std::format("{} won the battle for {}; {} finished {}. You earned {}.",
                                                       pvp_side_name(e.side), s.town_name, pvp_side_name(side),
                                                       places[size_t(place)], earned)
                                         : std::format("{} won the battle for {}. You earned {}.",
                                                       e.side >= 0 ? pvp_side_name(e.side) : "No one", s.town_name,
                                                       earned));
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
    const double reach = city_battle_reach();
    for (const Client& c : clients_) {
        if (c.battle_side >= 0 && c.battle_side < city_battle_sides) {
            ++fighters[size_t(c.battle_side)];
            if (is_player(c)) ++players[size_t(c.battle_side)];
        }
    }
    for (Client& c : clients_) {
        if (c.transfer || (c.character == 0 && !c.bot && !c.bot_ticketed)) continue;
        // (Aboard a capital ship, Part 6: in the fight too, its hangar outside the area.)
        const bool inside = s.in_area(c.state.position) || aboard_city_ship(c.state.position);
        // Knocked out (bug report 43): no side, no pick; in the area, a spectator.
        c.city_out = c.battle_side >= 0 ? -1 : city_out_side(c);
        set_city_spectating(c, c.city_out >= 0 && inside);
        if (c.city_out >= 0) {
            c.pick_deadline = -1;
            continue;
        }
        // A fighter stays in it out to its reach, at any height (city_battle_reach):
        // a pilot shot down past the area came back at their cloning bay
        // (bug report 29), and one up by the capital ships left it (33).
        const bool in_reach = c.battle_side >= 0 &&
                              std::hypot(c.state.position.x - s.center.x, c.state.position.z - s.center.z) <= reach;
        if (!live || !(inside || in_reach)) {
            // Out of the area (or no fighting yet): no fighter, no pick.
            if (c.battle_side >= 0 && !inside && !in_reach && c.life == Life::alive) leave_city_battle(c);
            c.pick_deadline = -1;
            continue;
        }
        if (c.battle_side >= 0 && !inside) {
            if (c.life == Life::alive) c.fought_seconds += dt;  // (no post's unit out there)
            continue;
        }
        if (c.battle_side >= 0) {
            if (c.life == Life::alive) {
                c.fought_seconds += dt;
                units.push_back({c.battle_side, c.state.position, c.state.vehicle < 0, is_player(c)});
            }
            continue;
        }
        if (c.life != Life::alive) continue;
        // In the area with no side: their flag's, if that side still
        // fights; else asked, and after pick_seconds the side they have the
        // most reputation with (bug report 29), then the one with the
        // fewest players, then fewest fighters.
        int side = c.pvp.flagged() && city_battle_->fighting(c.pvp.side) ? c.pvp.side : -1;
        // Back in it (left the area, or relogged): the side they fought for.
        if (const auto it = city_sides_.find(c.character); is_player(c) && it != city_sides_.end()) side = it->second;
        if (side < 0 && city_bots_.contains(c.name)) continue;  // (a bot whose side is out: never another)
        // Flagged for a side that's out: they sit the rest of it out, never
        // on another side (bug report 33: a Rebel came back as the Empire's).
        if (side < 0 && c.pvp.flagged()) {
            c.pick_deadline = -1;
            continue;
        }
        if (side < 0) {
            if (c.pick_deadline < 0) {
                c.pick_deadline = now_ + pick_seconds;
                if (is_player(c)) {
                    notify(c.entity, std::format("You've entered the battle for {}: pick a side!", s.town_name));
                }
                continue;
            }
            if (now_ < c.pick_deadline) continue;
            const auto standing = [&](int k) {
                const auto it = c.reputation.find(std::string(pvp_side_key(k)));
                return it == c.reputation.end() ? int64_t(0) : it->second;
            };
            for (int k = 0; k < city_battle_sides; ++k) {
                if (!city_battle_->fighting(k)) continue;
                if (side < 0) {
                    side = k;
                    continue;
                }
                const int64_t a = standing(k), b = standing(side);
                if (a != b) {
                    if (a > b) side = k;
                } else if (players[size_t(k)] < players[size_t(side)] ||
                           (players[size_t(k)] == players[size_t(side)] && fighters[size_t(k)] < fighters[size_t(side)])) {
                    side = k;
                }
            }
            if (side < 0) continue;
        }
        join_city_battle(c, side);
        ++fighters[size_t(side)];
        if (is_player(c)) ++players[size_t(side)];
        if (c.life == Life::alive) units.push_back({side, c.state.position, c.state.vehicle < 0, is_player(c)});  // (a player: on the spawn screen now)
    }
    city_battle_->set_fighters(fighters);
    if (city_fleet_ && live) city_fleet_->mend(dt);  // (shields growing back)
    city_battle_events(city_battle_->step(dt, units));
    if (city_battle_) resupply_at_city_droids(dt);
    if (city_battle_ && !city_ships_.empty()) {
        // Their doors open for whoever walks up to them (bug report 96: they
        // stayed shut), any side's, as in a match; not for a spectator.
        std::vector<Vec3> people;
        for (const Client& c : clients_) {
            if (c.life == Life::alive && !c.spectating && !c.transfer) people.push_back(c.state.position);
        }
        move_city_doors(city_ships_, city_doors_, dt, people);
    }
}

// Bug report 87: the health and ammo droids aboard a city battle's capital
// ships work as in a queued battle (GameServer::update's match loop): every
// `delay` seconds (each droid its own), whoever stands within its reach, any
// side's (Battlefront's droids serve everyone), gets its health and a step
// of their ammunition (droid_ammo_step of the full load) back. A spectator
// gets nothing. (They can't be shot down here: a match's droid health isn't
// kept for the open world.)
void GameServer::resupply_at_city_droids(double dt) {
    for (const CityShip& ship : city_ships_) {
        if (ship.gone) continue;
        for (const PowerupStation& station : ship.powerups) {
            if (station.delay <= 0) continue;
            const double prev = (tick_ > 0 ? tick_ - 1 : 0) * dt / station.delay;
            const double now = tick_ * dt / station.delay;
            if (std::floor(now) == std::floor(prev)) continue;
            for (Client& c : clients_) {
                if (c.life != Life::alive || c.spectating || !station.reaches(c.state.position)) continue;
                heal(c, station.health);
                resupply_at_droid(c, std::min(station.ammo, droid_ammo_step));
            }
        }
    }
}

}  // namespace swbfo::core
