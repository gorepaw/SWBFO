// A hub's city battles (docs/CITY_BATTLES.md): every CityBattleInterval
// seconds of the wall clock (at :00 and :30), a planet with players on it
// and no battle going starts one in one of its towns, at random (not the
// last one again). Its posts (its file's, BattlePost, or plan_city_posts')
// are worked out on a thread of their own: finding which of them a walled
// yard shuts off takes routes, seconds of them, which in the hub's loop
// would hold up every planet's ticks. Once they're ready the battle starts
// (its minute's warning then), the town's people leave for it (hidden, and
// the crowd wandering in later too), and they come back when it's over.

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
double area_radius_for(const HubTown& town) { return std::max(200.0, 1.5 * town.radius); }

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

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
        } else if (now_ - city_run_->looked >= 1.0) {
            city_run_->looked = now_;
            hide_city_people();  // the crowd wandering in
        }
    }
    if (config_.city_battle_interval <= 0 || config_.towns.empty()) return;
    const int64_t slot = server_.wall_time() / int64_t(config_.city_battle_interval);
    if (city_slot_ < 0 || slot == city_slot_) {
        city_slot_ = slot;  // (none at start-up: the next half hour's is the first)
        return;
    }
    city_slot_ = slot;
    // Nothing runs where no one is, and a battle still going holds the next.
    if (city_run_ || city_planning_ || server_.player_count() == 0) return;
    start_city_battle({});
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
    const double turn = std::uniform_real_distribution<double>(0, 2 * std::numbers::pi)(random_);
    // The battle area's ground, where its posts must be reached (and, C4,
    // where its bots will find their way): a grid of its own, built lazily.
    Battlefield ground;
    ground.name = town.name + " battle";
    const double reach = area + 60;
    ground.min_x = center.x - reach, ground.max_x = center.x + reach;
    ground.min_z = center.z - reach, ground.max_z = center.z + reach;
    auto grid = std::make_shared<NavGrid>(world_, ground);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    const World* world = &world_;
    city_planning_.emplace();
    city_planning_->town = index;
    city_planning_->ground = grid;
    city_planning_->cancel = cancel;
    city_planning_->plan = std::async(std::launch::async, [world, grid, cancel, town, center, turn] {
        const auto reachable = [&](Vec3 from, Vec3 to) {
            if (*cancel) return false;
            const std::vector<Vec3> path = grid->find_path(from, to, city_post_route_most);
            return !path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 4;
        };
        CityPostPlan plan = plan_city_posts(*world, town.name, center, town.radius, turn, reachable);
        if (!town.battle_posts.empty()) {
            plan.posts = town.battle_posts;  // placed by hand
            for (CommandPost& post : plan.posts) {
                post.position.y = world->terrain().height_at(post.position.x, post.position.z);
                post.low = post.position.y - 4;
                post.high = post.position.y + 6;
            }
        }
        return plan;
    });
    say(std::format("city battle: setting up {}", town.name));
    return std::format("A battle for {} begins soon.", town.name);
}

void Hub::begin_city_battle() {
    CityPlanning& planning = *city_planning_;
    CityPostPlan plan;
    try {
        plan = planning.plan.get();
    } catch (const std::exception& error) {
        say(std::format("city battle: planning failed: {}", error.what()));
    }
    const size_t index = planning.town;
    std::shared_ptr<NavGrid> grid = planning.ground;
    city_planning_.reset();
    const HubTown& town = config_.towns[index];
    if (plan.posts.empty()) {
        say(std::format("city battle: no open ground for posts in {}", town.name));
        return;
    }
    CityBattleSetup setup;
    setup.town_id = town.id;
    setup.town_name = town.name;
    setup.center = Vec3{town.center.x, world_.terrain().height_at(town.center.x, town.center.z), town.center.z};
    setup.area_radius = area_radius_for(town);
    setup.posts = std::move(plan.posts);
    setup.staging = plan.staging;
    const size_t posts = setup.posts.size();
    server_.start_city_battle(std::move(setup));
    city_run_ = CityRun{index, {}, -1e9, std::move(grid)};
    last_city_town_ = index;
    hide_city_people();
    say(std::format("city battle: {} with {} posts, {} people gone", town.name, posts, city_run_->hidden.size()));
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

void Hub::restore_city_people() {
    if (!city_run_) return;
    for (const uint32_t entity : city_run_->hidden) server_.set_npc_hidden(entity, false);
    say(std::format("city battle: {} people back in {}", city_run_->hidden.size(),
                    config_.towns[std::min(city_run_->town, config_.towns.size() - 1)].name));
    city_run_.reset();
}

}  // namespace swbfo::core
