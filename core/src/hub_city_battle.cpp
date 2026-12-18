// A hub's city battles (docs/CITY_BATTLES.md): with CityBattleInterval set,
// a planet always has one on (bug report 63): as one ends the next is set
// up at once, players on or not, in one of its towns at random (not the
// last one again, unless it has only the one; picked ahead, for the map). Its posts
// and staging points are the same every battle (its file's BattlePost and
// BattleStaging lines, else plan_city_posts' at turn 0: bug report 41), the
// sides handed round the staging points. They're worked out on a thread of
// their own: finding which of them a walled
// yard shuts off takes routes, seconds of them, which in the hub's loop
// would hold up every planet's ticks. Once they're ready the battle starts
// (its warning then), the town's people leave for it (hidden, and
// the crowd wandering in later too), and they come back when it's over.
// (Its warning: city_battle_warning, under a minute.)

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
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
constexpr double city_bots_margin = 300;
constexpr double city_bots_linger = 120;

// Bug report 63: back to back, a battle's announced this long before it's
// live (its posts set up meanwhile), not CityBattleSetup's minute.
constexpr double city_battle_warning = 30;
// A town whose posts couldn't be worked out: the next is tried this long after.
constexpr double city_battle_retry = 60;

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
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
            }
            update_city_bots();
        }
    }
    if (config_.city_battle_interval <= 0 || config_.towns.empty()) return;
    // Bug report 63: always one on. None going (at start-up, or the last
    // just over): the next, at once (once its posts are worked out).
    if (!city_run_ && !city_planning_ && server_.city_battle() == nullptr && now_ >= city_retry_at_) {
        start_city_battle({});
    }
}

// The next battle's town, unless one's picked that isn't the one being
// fought for (or set up, or last fought for): at random, not that one (a
// planet with one town: that one again); told to the server for the map,
// starting as soon as the one on ends.
void Hub::plan_next_city_battle() {
    if (config_.city_battle_interval <= 0 || config_.towns.empty()) return;
    const size_t busy = city_planning_ ? city_planning_->town : city_run_ ? city_run_->town : last_city_town_;
    if (next_city_town_ >= config_.towns.size() || (next_city_town_ == busy && config_.towns.size() > 1)) {
        std::vector<size_t> choices;
        for (size_t i = 0; i < config_.towns.size(); ++i) {
            if (i != busy || config_.towns.size() == 1) choices.push_back(i);
        }
        next_city_town_ = choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(random_)];
    }
    const HubTown& town = config_.towns[next_city_town_];
    const Vec3 center{town.center.x, world_.terrain().height_at(town.center.x, town.center.z), town.center.z};
    server_.set_next_city_battle(town.name, center, area_radius_for(town), server_.wall_time());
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
        last_city_town_ = index;  // (the next tried elsewhere, a minute on)
        city_retry_at_ = now_ + city_battle_retry;
        return;
    }
    CityBattleSetup setup;
    setup.town_id = town.id;
    setup.town_name = town.name;
    setup.center = Vec3{town.center.x, world_.terrain().height_at(town.center.x, town.center.z), town.center.z};
    setup.area_radius = area_radius_for(town);
    setup.warning = city_battle_warning;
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
    last_city_town_ = index;
    plan_next_city_battle();  // (an admin's, in the next one's town: another for that)
    hide_city_people();
    say(std::format("city battle: {} with {} posts, {} capital ships, {} people gone", town.name, posts, ship_count,
                    city_run_->hidden.size()));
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
    if (wanted && !city_run_->bots) {
        start_city_bots();
    } else if (!wanted && city_run_->bots) {
        stop_city_bots();
    }
    CityBots* bots = city_run_->bots.get();
    if (bots == nullptr) return;
    if (!bots->thread.joinable()) {
        bots->players->update(now_);  // in the hub's loop (links that don't stand alone: tests)
    } else if (bots->stop && !bots->error.empty()) {  // (its thread has returned)
        say(std::format("city battle: bots stopped: {}", bots->error));
        stop_city_bots();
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
    for (int side = 0; side < city_battle_sides; ++side) {
        // None for a side that's out, nor more than the reinforcements it
        // has left past its fighters there (bug report 48: each one in the
        // field stands for one).
        const CityBattleState& now = battle->state();
        const int room = now.phase == CityPhase::live
                             ? int(std::ceil(double(now.tickets[size_t(side)]))) - int(now.fighters[size_t(side)])
                             : city_bots_per_side;
        const int wanted = std::clamp(room, 0, city_bots_per_side);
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
    // Their ground: the battle's area (and a little round it), and out past
    // its capital ships' hulls (C9: pilots walk their own hangars' decks,
    // boarders the others' ships). Kilometres across: their searches are
    // capped (city_route_budget).
    Battlefield ground;
    ground.name = setup.town_name + " battle";
    double reach = setup.area_radius + 60;
    for (const CityShip& ship : server_.city_ships()) {
        for (const double x : {ship.ship.box_min.x, ship.ship.box_max.x}) {
            for (const double z : {ship.ship.box_min.z, ship.ship.box_max.z}) {
                const Vec3 p = ship.ship.place({x, 0, z});
                reach = std::max(reach, std::max(std::abs(p.x - setup.center.x), std::abs(p.z - setup.center.z)) + 50);
            }
        }
    }
    ground.min_x = setup.center.x - reach, ground.max_x = setup.center.x + reach;
    ground.min_z = setup.center.z - reach, ground.max_z = setup.center.z + reach;
    bots->players->navigate_on(ground);
    // In the hub's own loop (links that don't stand alone: tests), its clock
    // is theirs: a slow pass caught them up by the real seconds it took, and
    // a test runs far faster than that, so they all timed out.
    if (!network_.independent_links()) bots->players->set_simulated_clock(true);
    if (network_.independent_links()) {
        // On a thread of their own, routes worked out apart, as a battle's.
        bots->players->plan_routes_apart(1);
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
    say(std::format("city battle: {} bots in {}", configs.size(), setup.town_name));
}

void Hub::stop_city_bots() {
    if (!city_run_ || !city_run_->bots) return;
    city_run_->bots.reset();  // (they leave)
    say("city battle: bots gone, no players near");
}

void Hub::restore_city_people() {
    if (!city_run_) return;
    city_run_->bots.reset();
    city_bot_profiles_.clear();
    for (const uint32_t entity : city_run_->hidden) server_.set_npc_hidden(entity, false);
    say(std::format("city battle: {} people back in {}", city_run_->hidden.size(),
                    config_.towns[std::min(city_run_->town, config_.towns.size() - 1)].name));
    city_run_.reset();
}

}  // namespace swbfo::core
