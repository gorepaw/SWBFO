// A hub's city battles (docs/CITY_BATTLES.md): every CityBattleInterval
// seconds of the wall clock (1800: at :00 and :30; back to that on
// 2026-12-20, after bug report 63's back-to-back ones), a planet with
// players on it and no battle going starts one in one of its towns, at
// random (not the last one again; picked as the slot before passes, for
// the map). Its posts
// and staging points are the same every battle (its file's BattlePost and
// BattleStaging lines, else plan_city_posts' at turn 0: bug report 41), the
// sides handed round the staging points. They're worked out on a thread of
// their own: finding which of them a walled
// yard shuts off takes routes, seconds of them, which in the hub's loop
// would hold up every planet's ticks. Once they're ready the battle starts
// (its minute's warning then), the town's people leave for it (hidden, and
// the crowd wandering in later too), and they come back when it's over.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <numbers>

#include "swbfo/core/hub.h"

namespace swbfo::core {

namespace {

// The area round a town: 1.5 times its radius, at least 200 m (proposal).
double area_radius_for(const HubTown& town) { return city_area_radius(town.radius); }

// A city battle's bots (C4): this many a side, playing while a player is
// within city_bots_margin m of the area, and for city_bots_linger s after
// the last one goes.
constexpr int city_bots_per_side = 8;
// A player city's villagers fighting for it (Part 7, P3): at most this many
// at once (proposal: a Metropolis may house dozens).
constexpr int city_villagers_fighting = 16;
// And a roster bot of each attacking side (the user, 2026-12-25: "one random
// bot from each attacking faction in by default. so at smallest it is a
// 3v1v1v1", less boring for a solo player happening on one).
constexpr int city_attackers_per_side = 1;
constexpr double city_bots_margin = 300;
constexpr double city_bots_linger = 120;
// Threads working out a battle's ground ahead of its bots (NavWarmup): two
// get a big town's (Theed's) done in 37 to 49 s of its minute's warning.
constexpr int city_warmup_threads = 2;
// Threads working out their routes once they've come (RoutePlanner).
constexpr int city_planner_threads = 2;

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The player cities a battle can be for (Part 7): with a command post, and
// a faction city of another side on the planet to come for it; named
// `want` (any case, or its name's start) if given.
std::vector<size_t> player_city_choices(const std::vector<GameServer::PlayerCityBattleSite>& sites,
                                        const std::string& want) {
    std::vector<size_t> choices;
    for (size_t i = 0; i < sites.size(); ++i) {
        const GameServer::PlayerCityBattleSite& site = sites[i];
        if (site.posts.empty()) continue;
        if (std::none_of(sites.begin(), sites.end(), [&](const auto& o) { return o.side != site.side; })) continue;
        if (!want.empty() && lower(site.name) != want && !lower(site.name).starts_with(want)) continue;
        choices.push_back(i);
    }
    return choices;
}

}  // namespace

Hub::CityBots::~CityBots() {
    stop = true;
    if (thread.joinable()) thread.join();
    if (players) players->disconnect();
}

Hub::CityPlanning::~CityPlanning() {
    if (cancel) *cancel = true;
    if (plan.valid()) plan.wait();
}

void Hub::update_city_battle() {
    std::erase_if(city_warmups_ending_, [](const std::unique_ptr<NavWarmup>& w) { return w->done(); });
    std::erase_if(city_bots_ending_, [](const std::future<void>& gone) {
        return gone.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    });
    if (city_planning_ && city_planning_->plan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        begin_city_battle();
    }
    if (city_run_) {
        const CityBattle* battle = server_.city_battle();
        if (battle == nullptr) {
            restore_city_people();  // (taken down some other way)
        } else if (battle->finished()) {
            server_.end_city_battle();
            restore_city_people();
        } else {
            if (now_ - city_run_->looked >= 1.0) {
                city_run_->looked = now_;
                hide_city_people();  // the crowd wandering in
                if (city_run_->warmup && !city_run_->warmup_told && city_run_->warmup->done()) {
                    city_run_->warmup_told = true;
                    say(std::format("city battle: ground worked out ahead in {:.1f} s ({} routes)",
                                    city_run_->warmup->seconds(), city_run_->warmup->routes_done()));
                }
            }
            update_city_bots();
        }
    }
    // A player city's (Part 7), half way between the towns' slots: a
    // battle still going (a town's too) holds it, and nothing runs where no
    // one is.
    if (config_.city_battle_interval > 0) {
        const int64_t interval = int64_t(config_.city_battle_interval);
        const int64_t player_slot = (server_.wall_time() - interval / 2) / interval;
        if (player_city_slot_ < 0) {
            player_city_slot_ = player_slot;
            plan_next_player_city_battle();
        } else if (player_slot != player_city_slot_) {
            player_city_slot_ = player_slot;
            if (!city_run_ && !city_planning_ && server_.city_battle() == nullptr && server_.player_count() > 0) {
                (void)start_player_city_battle({});
            }
            plan_next_player_city_battle();
        } else if (now_ - player_city_looked_ >= 60) {
            plan_next_player_city_battle();
        }
    }
    if (config_.city_battle_interval <= 0 || config_.towns.empty()) return;
    const int64_t slot = server_.wall_time() / int64_t(config_.city_battle_interval);
    if (city_slot_ < 0 || slot == city_slot_) {
        if (city_slot_ < 0) {
            city_slot_ = slot;  // (none at start-up: the next half hour's is the first)
            plan_next_city_battle();
        }
        return;
    }
    city_slot_ = slot;
    // Nothing runs where no one is, and a battle still going holds the next.
    if (!city_run_ && !city_planning_ && server_.city_battle() == nullptr && server_.player_count() > 0) {
        start_city_battle({});
    }
    plan_next_city_battle();
}

// The next slot's town, unless one's picked that isn't the one being fought
// for (or set up, or last fought for): at random, not that one (a planet
// with one town: that one again); told to the server for the map, with the
// slot's wall time.
void Hub::plan_next_city_battle() {
    if (config_.city_battle_interval <= 0 || config_.towns.empty() || city_slot_ < 0) return;
    const size_t busy = city_planning_                    ? city_planning_->town
                        : city_run_ && city_run_->city == 0 ? city_run_->town
                                                            : last_city_town_;
    if (next_city_town_ >= config_.towns.size() || (next_city_town_ == busy && config_.towns.size() > 1)) {
        std::vector<size_t> choices;
        for (size_t i = 0; i < config_.towns.size(); ++i) {
            if (i != busy || config_.towns.size() == 1) choices.push_back(i);
        }
        next_city_town_ = choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(random_)];
    }
    tell_next_city_battle();
}

// The next player city slot's city (Part 7): the one picked, while it can
// still be fought for; else at random among those that can, not the last
// one again where there's a choice; 0 if none can.
void Hub::plan_next_player_city_battle() {
    player_city_looked_ = now_;
    const std::vector<GameServer::PlayerCityBattleSite> sites = server_.player_city_battle_sites();
    std::vector<size_t> choices = player_city_choices(sites, {});
    const bool kept = std::any_of(choices.begin(), choices.end(),
                                  [&](size_t i) { return sites[i].city == next_player_city_; });
    if (!kept) {
        if (choices.size() > 1) std::erase_if(choices, [&](size_t i) { return sites[i].city == last_player_city_; });
        next_player_city_ =
            choices.empty() ? 0 : sites[choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(random_)]].city;
    }
    tell_next_city_battle();
}

void Hub::tell_next_city_battle() {
    if (config_.city_battle_interval <= 0) return;
    const int64_t interval = int64_t(config_.city_battle_interval);
    std::string name;
    Vec3 center;
    double area = 0;
    int64_t at = -1;
    if (!config_.towns.empty() && city_slot_ >= 0 && next_city_town_ < config_.towns.size()) {
        const HubTown& town = config_.towns[next_city_town_];
        name = town.name;
        center = Vec3{town.center.x, world_.terrain().height_at(town.center.x, town.center.z), town.center.z};
        area = area_radius_for(town);
        at = (city_slot_ + 1) * interval;
    }
    if (player_city_slot_ >= 0 && next_player_city_ != 0) {
        const int64_t city_at = (player_city_slot_ + 1) * interval + interval / 2;
        for (const GameServer::PlayerCityBattleSite& site : server_.player_city_battle_sites()) {
            if (site.city != next_player_city_ || (at >= 0 && city_at >= at)) continue;
            name = site.name;
            center = Vec3{site.center.x, world_.terrain().height_at(site.center.x, site.center.z), site.center.z};
            area = player_city_area_radius(site.radius);
            at = city_at;
        }
    }
    if (at >= 0) server_.set_next_city_battle(name, center, area, at);
}

std::string Hub::start_city_battle(const std::string& wanted) {
    if (city_run_ || server_.city_battle() != nullptr) {
        return std::format("A battle is on already, for {}.",
                           server_.city_battle() ? server_.city_battle()->setup().town_name : "a town");
    }
    if (city_planning_) {
        return std::format("A battle for {} is being set up.", config_.towns[city_planning_->town].name);
    }
    if (config_.towns.empty()) return "This planet has no towns.";
    size_t index = 0;
    const std::string want = lower(wanted);
    if (!want.empty()) {
        const auto it = std::find_if(config_.towns.begin(), config_.towns.end(), [&](const HubTown& t) {
            return lower(t.name) == want || lower(t.id) == want || lower(t.name).starts_with(want);
        });
        if (it == config_.towns.end()) return std::format("No town here is called {}.", wanted);
        index = size_t(it - config_.towns.begin());
    } else if (next_city_town_ < config_.towns.size()) {
        index = next_city_town_;  // (the one on the map)
        next_city_town_ = SIZE_MAX;
    } else {
        std::vector<size_t> choices;
        for (size_t i = 0; i < config_.towns.size(); ++i) {
            if (i != last_city_town_ || config_.towns.size() == 1) choices.push_back(i);
        }
        index = choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(random_)];
    }
    const HubTown town = config_.towns[index];
    const Vec3 center{town.center.x, world_.terrain().height_at(town.center.x, town.center.z), town.center.z};
    const double area = area_radius_for(town);
    // The same posts and staging points every battle (bug report 41: random
    // ones made tuning a town's fights impossible): its file's, else as
    // planned at turn 0. Only the sides go round the staging points.
    const int quarters = std::uniform_int_distribution<int>(0, city_battle_sides - 1)(random_);
    // The battle area's ground, where its posts must be reached (and, C4,
    // where its bots will find their way): a grid of its own, built lazily.
    // Out to the starport pads its pilots walk to (Part 5), and a margin.
    Battlefield ground;
    ground.name = town.name + " battle";
    const double reach = area + city_pad_reach + 60;
    ground.min_x = center.x - reach, ground.max_x = center.x + reach;
    ground.min_z = center.z - reach, ground.max_z = center.z + reach;
    auto grid = std::make_shared<NavGrid>(world_, ground);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    const World* world = &world_;
    // A big town's capital ships (Part 6): from the hub's space battlefields.
    std::array<const Battlefield*, city_battle_sides> spaces{};
    if (town.radius >= city_ship_town) {
        for (int side = 0; side < city_battle_sides; ++side) {
            for (const HubBattlefield& bf : config_.battlefields) {
                if (bf.id == city_ship_battlefield(side)) spaces[size_t(side)] = &bf.field;
            }
        }
    }
    city_planning_.emplace();
    city_planning_->town = index;
    city_planning_->ground = grid;
    city_planning_->cancel = cancel;
    city_planning_->plan = std::async(std::launch::async, [world, grid, cancel, town, center, quarters, area, spaces] {
        const auto reachable = [&](Vec3 from, Vec3 to) {
            if (*cancel) return false;
            const std::vector<Vec3> path = grid->find_path(from, to, city_post_route_most);
            return !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 4;
        };
        CityBattlePlan plan;
        plan.posts = plan_city_posts(*world, town.name, center, town.radius, 0, reachable, town.battle_posts,
                                     town.battle_staging);
        turn_city_staging(plan.posts, quarters);
        if (!plan.posts.posts.empty() && std::any_of(spaces.begin(), spaces.end(), [](auto* s) { return s != nullptr; })) {
            const CityShipSpace space = [&](int side) { return spaces[size_t(side)]; };
            const auto placed = plan_city_ships(*world, center, area, plan.posts.staging, space);
            plan.ships = lift_city_ships(placed, space, &plan.ship_error);
        }
        return plan;
    });
    say(std::format("city battle: setting up {}", town.name));
    return std::format("A battle for {} begins soon.", town.name);
}

void Hub::begin_city_battle() {
    CityPlanning& planning = *city_planning_;
    CityPostPlan plan;
    std::vector<CityShip> ships;
    try {
        CityBattlePlan planned = planning.plan.get();
        plan = std::move(planned.posts);
        ships = std::move(planned.ships);
        if (!planned.ship_error.empty()) say(std::format("city battle: a ship left out: {}", planned.ship_error));
    } catch (const std::exception& error) {
        say(std::format("city battle: planning failed: {}", error.what()));
    }
    const size_t index = planning.town;
    std::shared_ptr<NavGrid> grid = planning.ground;
    city_planning_.reset();
    const HubTown& town = config_.towns[index];
    if (plan.posts.empty()) {
        say(std::format("city battle: no open ground for posts in {}", town.name));
        last_city_town_ = index;  // (the next slot's elsewhere)
        return;
    }
    CityBattleSetup setup;
    setup.town_id = town.id;
    setup.town_name = town.name;
    setup.center = Vec3{town.center.x, world_.terrain().height_at(town.center.x, town.center.z), town.center.z};
    setup.area_radius = area_radius_for(town);
    setup.warning = config_.city_battle_warning;
    setup.posts = std::move(plan.posts);
    setup.staging = plan.staging;
    setup.vehicle_spawns = std::move(plan.vehicle_spawns);
    for (const CityShip& ship : ships) setup.ships.push_back(ship.placement);
    const size_t posts = setup.posts.size();
    const size_t ship_count = ships.size();
    server_.start_city_battle(std::move(setup), std::move(ships));
    if (ship_count > 0 && server_.city_battle() != nullptr) {
        // Its bots' grid anew, now the ships are in the world (tiles built
        // while planning have none), out past their hulls: pilots walk
        // their hangars' decks (Part 6).
        const CityBattleSetup& s = server_.city_battle()->setup();
        double reach = s.area_radius + city_pad_reach + 60;
        for (const CityShip& ship : server_.city_ships()) {
            for (const double x : {ship.ship.box_min.x, ship.ship.box_max.x}) {
                for (const double z : {ship.ship.box_min.z, ship.ship.box_max.z}) {
                    const Vec3 p = ship.ship.place({x, 0, z});
                    reach = std::max(reach, std::max(std::abs(p.x - s.center.x), std::abs(p.z - s.center.z)) + 50);
                }
            }
        }
        Battlefield ground;
        ground.name = town.name + " battle";
        ground.min_x = s.center.x - reach, ground.max_x = s.center.x + reach;
        ground.min_z = s.center.z - reach, ground.max_z = s.center.z + reach;
        grid = std::make_shared<NavGrid>(world_, ground);
    }
    city_run_ = CityRun{index, {}, -1e9, std::move(grid)};
    if (const CityBattle* battle = server_.city_battle()) {
        // Its bots' ground (as start_city_bots has it), worked out in the
        // minute's warning: the routes from each staging point to each
        // post, the first they'll want. Cold, a town's first far route took
        // 7 to 20 s on the planner's one thread, and the bots stood waiting.
        const CityBattleSetup& s = battle->setup();
        Battlefield ground = city_battle_ground(s.center, s.area_radius, server_.city_ships());
        ground.name = s.town_name + " battle";
        std::vector<std::pair<Vec3, Vec3>> routes;
        for (const Vec3& from : s.staging) {
            for (const CommandPost& post : s.posts) routes.push_back({from, post.position});
        }
        city_run_->warmup =
            std::make_unique<NavWarmup>(world_, ground, city_navigation_settings(), std::move(routes), city_warmup_threads);
    }
    last_city_town_ = index;
    plan_next_city_battle();  // (an admin's, in the next slot's town: another for that)
    hide_city_people();
    say(std::format("city battle: {} with {} posts, {} capital ships, {} people gone", town.name, posts, ship_count,
                    city_run_->hidden.size()));
}

std::string Hub::start_player_city_battle(const std::string& wanted) {
    if (city_run_ || server_.city_battle() != nullptr) {
        return std::format("A battle is on already, for {}.",
                           server_.city_battle() ? server_.city_battle()->setup().town_name : "a town");
    }
    if (city_planning_) {
        return std::format("A battle for {} is being set up.", config_.towns[city_planning_->town].name);
    }
    const std::vector<GameServer::PlayerCityBattleSite> sites = server_.player_city_battle_sites();
    // One with a command post, and a faction city of another side on the planet to come for it.
    const std::string want = lower(wanted);
    std::vector<size_t> choices = player_city_choices(sites, want);
    // (The slot's: the one on the map, if it still can be.)
    if (want.empty()) {
        const auto planned =
            std::find_if(choices.begin(), choices.end(), [&](size_t i) { return sites[i].city == next_player_city_; });
        if (planned != choices.end()) choices = {*planned};
    }
    if (choices.empty()) {
        return want.empty() ? std::string("No player city here has a command post and a rival faction city of another side.")
                            : std::format("No player city here called {} has a command post and a rival faction city "
                                          "of another side.",
                                          wanted);
    }
    if (choices.size() > 1) {
        std::erase_if(choices, [&](size_t i) { return sites[i].city == last_player_city_; });
    }
    const GameServer::PlayerCityBattleSite& site =
        sites[choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(random_)]];
    CityBattleSetup setup;
    setup.town_name = site.name;
    setup.city = site.city;
    setup.defender = site.side;  // (all four sides take part: each attacker has its bot)
    setup.center = Vec3{site.center.x, world_.terrain().height_at(site.center.x, site.center.z), site.center.z};
    setup.area_radius = player_city_area_radius(site.radius);
    setup.warning = config_.city_battle_warning;
    setup.tickets = player_city_tickets;
    setup.defender_tickets = player_city_tickets * (1 + site.stronghold);  // (a Stronghold's more)
    setup.uncontested_after = player_city_uncontested_after;
    // Its posts, where its command posts stand, named from the city and the
    // compass (a second one the same way: numbered).
    std::map<std::string, int> named;
    for (const auto& [at, yaw] : site.posts) {
        (void)yaw;
        CommandPost post;
        post.name = std::format("cp{}", setup.posts.size() + 1);
        post.label = std::format("{} {}", site.name, compass_name(at.x - site.center.x, at.z - site.center.z));
        if (const int n = ++named[post.label]; n > 1) post.label += std::format(" {}", n);
        post.position = at;
        post.radius = 8;
        post.spawn_radius = 5;
        post.low = at.y - 4;
        post.high = at.y + 6;
        setup.posts.push_back(std::move(post));
    }
    // Staging: the defenders' at the city's middle (its hall); the rest at
    // the compass points inside the area's edge.
    for (int side = 0; side < city_battle_sides; ++side) {
        Vec3 at = setup.center;
        if (side != site.side) {
            const double a = side * std::numbers::pi / 2, out = setup.area_radius - 15;
            at.x += std::cos(a) * out;
            at.z += std::sin(a) * out;
            at.y = world_.terrain().height_at(at.x, at.z);
        }
        setup.staging[size_t(side)] = at;
    }
    const size_t posts = setup.posts.size();
    server_.start_city_battle(std::move(setup));
    const CityBattle* battle = server_.city_battle();
    if (battle == nullptr) return "The battle couldn't start.";
    const CityBattleSetup& s = battle->setup();
    // Its fighters' ground (city_battle_ground), worked out in the minute's
    // warning, as a town's: the routes from each staging point to each post.
    Battlefield ground = city_battle_ground(s.center, s.area_radius, server_.city_ships());
    ground.name = s.town_name + " battle";
    auto grid = std::make_shared<NavGrid>(world_, ground);
    city_run_ = CityRun{0, {}, -1e9, std::move(grid)};
    city_run_->city = s.city;
    city_run_->city_name = s.town_name;
    std::vector<std::pair<Vec3, Vec3>> routes;
    for (const Vec3& from : s.staging) {
        for (const CommandPost& post : s.posts) routes.push_back({from, post.position});
    }
    city_run_->warmup =
        std::make_unique<NavWarmup>(world_, ground, city_navigation_settings(), std::move(routes), city_warmup_threads);
    last_player_city_ = s.city;
    hide_city_people();
    say(std::format("city battle: player city {} with {} posts", s.town_name, posts));
    return std::format("A battle for {} begins soon.", s.town_name);
}

void Hub::hide_city_people() {
    const CityBattle* battle = server_.city_battle();
    if (!city_run_ || battle == nullptr) return;
    const CityBattleSetup& setup = battle->setup();
    for (const uint32_t entity : people_entities_) {
        if (city_run_->hidden.contains(entity)) continue;
        const MoveState* state = server_.state_of(entity);
        if (state == nullptr || !setup.in_area(state->position)) continue;
        server_.set_npc_hidden(entity, true);
        city_run_->hidden.insert(entity);
    }
}

void Hub::update_city_bots() {
    const CityBattle* battle = server_.city_battle();
    if (!city_run_ || battle == nullptr) return;
    const bool live = battle->state().phase == CityPhase::live;
    if (live && server_.players_near_city_battle(city_bots_margin) > 0) city_run_->players_near_at = now_;
    const bool wanted = live && now_ - city_run_->players_near_at < city_bots_linger;
    // (A player city's: its villagers, start_city_bots.)
    if (wanted && !city_run_->bots) {
        start_city_bots();
    } else if (!wanted && city_run_->bots) {
        // (Bug report 332: "no players near" was said as a battle ended too.)
        stop_city_bots(live ? "no players near" : "the battle over");
    }
    CityBots* bots = city_run_->bots.get();
    if (bots == nullptr) return;
    if (!bots->thread.joinable()) {
        bots->players->update(now_);  // in the hub's loop (links that don't stand alone: tests)
    } else if (bots->stop && !bots->error.empty()) {  // (its thread has returned)
        say(std::format("city battle: bots stopped: {}", bots->error));
        stop_city_bots("their thread stopped");
    }
}

void Hub::start_city_bots() {
    const CityBattle* battle = server_.city_battle();
    if (!city_run_ || battle == nullptr) return;
    const CityBattleSetup& setup = battle->setup();
    if (server_.bot_ticket == 0) {
        while (server_.bot_ticket == 0) server_.bot_ticket = random_();
    }
    ClientConfig base;
    base.server = network_.local(port_);
    base.ticket = server_.bot_ticket;
    // The world's vehicle classes, a player's client's (a post's vehicles, Part 5).
    const auto world_classes = server_.world_vehicle_classes();
    base.world_vehicles.assign(world_classes.begin(), world_classes.end());
    // The battle's capital ships (Part 6), the server's (its world is theirs).
    base.city_ships = std::make_shared<const std::vector<CityShip>>(server_.city_ships().begin(), server_.city_ships().end());
    // Eight a side from its roster, each at random (draft_order); names not
    // taken twice.
    std::vector<ClientConfig> configs;
    city_bot_profiles_.clear();
    server_.clear_city_bots();
    // A player city's (Part 7): its villagers, for its side, each out of its
    // own house; no side's roster bots.
    if (setup.city != 0 && setup.defender >= 0 && setup.defender < city_battle_sides) {
        const CityBattleState& now = battle->state();
        const int room = now.phase == CityPhase::live
                             ? int(std::ceil(double(now.tickets[size_t(setup.defender)]))) -
                                   int(now.fighters[size_t(setup.defender)])
                             : city_villagers_fighting;
        const int wanted = std::clamp(room, 0, city_villagers_fighting);
        for (const GameServer::CityDefender& villager : server_.city_defenders(setup.city)) {
            if (int(configs.size()) >= wanted) break;
            if (villager.bot == nullptr || city_bot_profiles_.contains(villager.name)) continue;
            ClientConfig config = base;
            config.name = villager.name;
            city_bot_profiles_[config.name] = {
                PlayerProfile{villager.bot->species, villager.bot->gender, villager.bot->appearance},
                build_bot_loadouts(*villager.bot, server_.catalog())};
            config.loadout_weights = bot_loadout_weights(*villager.bot);
            server_.add_city_bot(config.name, setup.defender, villager.home);
            configs.push_back(std::move(config));
        }
    }
    const int per_side = setup.city != 0 ? city_attackers_per_side : city_bots_per_side;
    for (int side = 0; side < city_battle_sides; ++side) {
        if (setup.city != 0 && side == setup.defender) continue;  // (its villagers, above)
        // None for a side that's out, nor more than the reinforcements it
        // has left past its fighters there (bug report 48: each one in the
        // field stands for one).
        const CityBattleState& now = battle->state();
        const int room = now.phase == CityPhase::live
                             ? int(std::ceil(double(now.tickets[size_t(side)]))) - int(now.fighters[size_t(side)])
                             : per_side;
        const int wanted = std::clamp(room, 0, per_side);
        const std::vector<const BotProfileEntry*> pool =
            draft_order(roster_for_faction(bot_roster_, pvp_side_key(side)), random_);
        int drafted = 0;
        for (size_t k = 0; drafted < wanted; ++k) {
            ClientConfig config = base;
            if (pool.empty()) {
                config.name = std::format("{} {}", pvp_side_name(side), drafted + 1);
            } else {
                const BotProfileEntry& entry = *pool[k % pool.size()];
                config.name = k < pool.size() ? entry.name : std::format("{} #{}", entry.name, k / pool.size() + 1);
                if (city_bot_profiles_.contains(config.name)) continue;
                city_bot_profiles_[config.name] = {PlayerProfile{entry.species, entry.gender, entry.appearance},
                                                   build_bot_loadouts(entry, server_.catalog())};
                config.loadout_weights = bot_loadout_weights(entry);
            }
            server_.add_city_bot(config.name, side);
            configs.push_back(std::move(config));
            ++drafted;
        }
    }
    auto bots = std::make_unique<CityBots>();
    bots->players = std::make_unique<BotPlayers>(configs, world_, base, [this] { return network_.open_client(); },
                                                 config_.bot_skill);
    // Their ground (city_battle_ground), deep water dear on it.
    Battlefield ground = city_battle_ground(setup.center, setup.area_radius, server_.city_ships());
    ground.name = setup.town_name + " battle";
    bots->players->navigate_on(ground, city_navigation_settings(),
                               city_run_->warmup ? city_run_->warmup->store() : nullptr);
    // In the hub's own loop (links that don't stand alone: tests), its clock
    // is theirs: a slow pass caught them up by the real seconds it took, and
    // a test runs far faster than that, so they all timed out.
    if (!network_.independent_links()) bots->players->set_simulated_clock(true);
    if (network_.independent_links()) {
        // On a thread of their own, routes worked out apart, as a battle's,
        // on two threads: all 32 asking at once as it goes live, Theed's
        // warmed routes were all worked out in 5.5 s (10.4 s on one).
        bots->players->plan_routes_apart(city_planner_threads);
        CityBots* shared = bots.get();
        bots->thread = std::thread([shared, began = now_] {
            using clock = std::chrono::steady_clock;
            const auto start = clock::now();
            while (!shared->stop) {
                {
                    std::lock_guard lock(shared->mutex);
                    try {
                        shared->players->update(began + std::chrono::duration<double>(clock::now() - start).count());
                    } catch (const std::exception& error) {
                        shared->error = error.what();
                        shared->stop = true;
                        return;
                    }
                }
                std::this_thread::sleep_for(std::chrono::microseconds(8333));
            }
        });
    }
    city_run_->bots = std::move(bots);
    say(std::format("city battle: {} bots in {}{}", configs.size(), setup.town_name,
                    setup.city != 0 ? " (its villagers and an attacker a side)" : ""));
}

void Hub::stop_city_bots(std::string_view why) {
    if (!city_run_ || !city_run_->bots) return;
    let_city_bots_go(std::move(city_run_->bots));  // (they leave)
    say(std::format("city battle: bots gone, {}", why));
}

void Hub::let_city_bots_go(std::unique_ptr<CityBots> bots) {
    if (!bots) return;
    if (!bots->thread.joinable()) return;  // (in the hub's loop: taken down here, as `bots` goes)
    // Their thread stops after the pass it's in; the rest goes with them.
    bots->stop = true;
    city_bots_ending_.push_back(std::async(std::launch::async, [gone = std::move(bots)]() mutable { gone.reset(); }));
}

void Hub::restore_city_people() {
    if (!city_run_) return;
    let_city_bots_go(std::move(city_run_->bots));
    city_bot_profiles_.clear();
    for (const uint32_t entity : city_run_->hidden) server_.set_npc_hidden(entity, false);
    if (city_run_->warmup && !city_run_->warmup->done()) {
        city_run_->warmup->stop();
        city_warmups_ending_.push_back(std::move(city_run_->warmup));
    }
    say(std::format("city battle: {} people back in {}", city_run_->hidden.size(),
                    city_run_->city != 0 ? city_run_->city_name
                                         : config_.towns[std::min(city_run_->town, config_.towns.size() - 1)].name));
    city_run_.reset();
}

}  // namespace swbfo::core
