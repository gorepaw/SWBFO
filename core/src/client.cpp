#include "swbfo/core/client.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>
#include <random>
#include <tuple>
#include <utility>

#include "swbfo/core/aim_assist.h"
#include "swbfo/core/net/bytes.h"
#include "swbfo/core/net/pack.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/species.h"

namespace swbfo::core {

namespace {
// Encoded snapshots kept as packing baselines: more than the server keeps,
// so whatever it names is still here.
constexpr size_t max_received_snapshots = 40;
} // namespace

namespace {

constexpr size_t max_pending = 120;  // inputs the server hasn't acknowledged; older ones are dropped

// GameClient::places_version's numbers, shared by every client.
uint64_t next_places_version() {
    static std::atomic<uint64_t> last{0};
    return ++last;
}

double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}

float lerp_angle(float a, float b, double t) {
    double delta = std::remainder(double(b) - a, 2 * std::numbers::pi);
    return float(a + delta * t);
}

MoveState lerp_state(const MoveState& a, const MoveState& b, double t) {
    MoveState out = b;
    out.position = {lerp(a.position.x, b.position.x, t), lerp(a.position.y, b.position.y, t),
                    lerp(a.position.z, b.position.z, t)};
    out.velocity = {lerp(a.velocity.x, b.velocity.x, t), lerp(a.velocity.y, b.velocity.y, t),
                    lerp(a.velocity.z, b.velocity.z, t)};
    out.yaw = lerp_angle(a.yaw, b.yaw, t);
    out.pitch = float(lerp(a.pitch, b.pitch, t));
    return out;
}

} // namespace

GameClient::GameClient(net::Link& link, const World& world, ClientConfig config)
    : link_(link), world_(world), config_(std::move(config)), character_stats_(stats_for(config_.loadout, config_.base_stats)) {
    // Our planet's towns (a match has none, as its server).
    if (!config_.battlefield && config_.town_areas) {
        const auto it = config_.town_areas->find(config_.planet);
        if (it != config_.town_areas->end()) towns_ = &it->second;
    }
}

bool GameClient::vehicles_block(Vec3 at) const {
    if (self_.bot) return false;
    std::optional<GroundCircle> battle;
    if (city_battle_ && city_battle_->phase != CityPhase::ended) {
        battle = GroundCircle{city_battle_->center, double(city_battle_->area_radius)};
    }
    std::vector<GroundCircle> towns;
    if (towns_ != nullptr) towns = *towns_;
    for (const net::CityMark& city : structures_.cities) towns.push_back({city.center, double(city.radius)});
    return vehicles_block_at(at, towns, battle ? &*battle : nullptr);
}

void GameClient::vehicle_blockers(Vec3 at, std::vector<MoveBlocker>& out) const {
    out.clear();
    if (vehicles_.empty() || !vehicles_block(at)) return;
    const auto classes = vehicle_classes();
    for (const net::VehicleState& v : vehicles_) {
        if (!v.alive || v.vehicle >= classes.size()) continue;
        add_vehicle_blockers(classes[v.vehicle], v.position, v.yaw, v.velocity,
                             (v.flags & net::VehicleState::flag_grounded) != 0, at, out);
    }
}

GameClient::~GameClient() {
    if (!city_ships_.empty() && !config_.city_ships) world_.set_battle_collision({});  // (the next client lifts them anew)
}

std::optional<NextCityBattle> GameClient::next_city_battle() const {
    if (!next_city_) return std::nullopt;
    NextCityBattle next = *next_city_;
    const double since = std::chrono::duration<double>(std::chrono::steady_clock::now() - next_city_at_).count();
    next.starts_in = uint32_t(std::max(0.0, double(next.starts_in) - since));
    return next;
}

void GameClient::set_city_ships(const std::vector<CityShipPlacement>& placed) {
    const bool had = !city_ships_.empty();
    city_ship_placements_ = placed;
    city_ships_.clear();
    if (config_.city_ships) {  // (a hub's bot: the server's, its world theirs)
        for (const CityShip& ship : *config_.city_ships) {
            if (std::find(placed.begin(), placed.end(), ship.placement) != placed.end()) city_ships_.push_back(ship);
        }
    } else if (!placed.empty() && config_.find_battlefield) {
        const CityShipSpace space = [&](int side) -> const Battlefield* {
            const std::string id(city_ship_battlefield(side));
            auto it = city_ship_fields_.find(id);
            if (it == city_ship_fields_.end()) {
                std::optional<Battlefield> field = config_.find_battlefield(id);
                if (!field) return nullptr;
                it = city_ship_fields_.emplace(id, std::move(*field)).first;
            }
            return &it->second;
        };
        city_ships_ = lift_city_ships(placed, space);
    }
    if ((had || !city_ships_.empty()) && !config_.city_ships) {
        if (city_fleet_) {
            for (size_t i = 0; i < city_fleet_->health().size(); ++i) world_.set_destroyed(i, false);
        }
        world_.set_battle_collision(city_ships_collision(city_ships_));
    }
    city_fleet_.reset();
    if (!city_ships_.empty()) city_fleet_.emplace(city_ships_, CityBattleSetup{}.tickets);
    world_hangar_.pads.resize(std::min(world_hangar_.pads.size(), starport_pads_));
    for (CityShip& ship : city_ships_) {
        world_hangar_.pads.insert(world_hangar_.pads.end(), ship.pads.begin(), ship.pads.end());
        // (Its collision kept: a ship gone takes its own out, bug report 88.)
    }
    sink_city_ships();
}

void GameClient::refresh_structure_pads() {
    if (config_.battlefield) return;  // (the open world's only)
    auto& pads = world_hangar_.pads;
    std::vector<ShipPad> ships(pads.begin() + std::ptrdiff_t(std::min(starport_pads_, pads.size())), pads.end());
    pads.resize(std::min(pads.size(), town_pads_));
    if (config_.structures) {
        for (const net::StructureEntry& e : structures_.structures) {
            const StructureType* t = config_.structures->find(e.type);
            if (t == nullptr || e.state != uint8_t(StructureState::standing) || !is_landing_pad(*t)) continue;
            pads.push_back(structure_pad(*t, e.position, e.yaw));
        }
    }
    starport_pads_ = pads.size();
    pads.insert(pads.end(), ships.begin(), ships.end());
}

// Bug report 88: a knocked-out side's ship gone, as the server has it (read
// off the battle's state): out of our world, its hangar's pads with it.
void GameClient::sink_city_ships() {
    if (!city_battle_) return;
    bool changed = false;
    for (CityShip& ship : city_ships_) {
        if (ship.gone || !city_ship_sunk(*city_battle_, ship.side)) continue;
        ship.gone = true;
        changed = true;
        auto& pads = world_hangar_.pads;
        pads.erase(std::remove_if(pads.begin() + std::ptrdiff_t(std::min(starport_pads_, pads.size())), pads.end(),
                                  [&](const ShipPad& pad) { return pad.team == ship.side; }),
                   pads.end());
    }
    if (changed && !config_.city_ships) world_.set_battle_collision(city_ships_collision(city_ships_));
}

// The ships' parts as the server has them (C9): what's destroyed gone from
// our world too (so we move as the server has us move; a hub's bot shares
// the server's world, set already), and a lost ship's hangar pads with it.
void GameClient::set_city_fleet(const net::Snapshot& snapshot) {
    if (!city_fleet_ || !city_fleet_->set_wire(snapshot.city_fleet_health, snapshot.city_fleet_shields)) return;
    if (!config_.city_ships) {
        for (size_t i = 0; i < city_fleet_->health().size(); ++i) world_.set_destroyed(i, !city_fleet_->alive(i));
    }
    auto& pads = world_hangar_.pads;
    pads.erase(std::remove_if(pads.begin() + std::ptrdiff_t(std::min(starport_pads_, pads.size())), pads.end(),
                              [&](const ShipPad& pad) { return city_fleet_->lost(pad.team); }),
               pads.end());
}

std::optional<Heightfield::Area> GameClient::take_structure_changes() {
    std::optional<Heightfield::Area> changes;
    changes.swap(structure_changes_);
    return changes;
}

const Loadout& GameClient::loadout() const {
    if (!custom_loadouts_.empty()) {
        return custom_loadouts_[std::min<size_t>(self_.loadout, custom_loadouts_.size() - 1)];
    }
    if (config_.battlefield && self_.team >= 0) {
        const auto& loadouts = config_.battlefield->team(self_.team).loadouts;
        return loadouts[std::min<size_t>(self_.loadout, loadouts.size() - 1)];
    }
    return config_.loadout;
}

void GameClient::queue(int team, uint8_t mode, const std::string& battlefield) {
    wanted_queue_ = std::clamp(team, -1, 3);
    wanted_mode_ = mode;
    wanted_battlefield_ = battlefield;
    queue_attempts_ = 0;
    last_queue_request_ = -1e9;
}

void GameClient::save_loadout(const CharacterLoadout& loadout) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::SaveLoadoutRequest{loadout}));
    }
}

void GameClient::copy_loadout(int from, int to) {
    if (from >= 0 && to >= 0 && from < max_character_loadouts && to < max_character_loadouts && from != to) {
        service(net::ServiceRequest::copy_loadout, {}, to, uint64_t(from));
    }
}

void GameClient::switch_loadout(int slot) {
    if (status_ == Status::connected && slot >= 0 && slot < max_character_loadouts) {
        link_.send(config_.server, net::encode(net::SwitchLoadoutRequest{uint8_t(slot)}));
        if (!config_.battlefield && !player_status_.city_fighter && slot != int(player_status_.active_loadout)) {
            // (The server's rule: never in a battle, a city battle's fighter
            // neither (bug report 209: it says so), never the same one.)
            switch_asked_ = true;
            switch_seen_ = false;
            switch_asked_at_ = sequence_;
        }
    }
}

void GameClient::buy_item(const std::string& def_id, bool use_faction_points) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::ShopBuyRequest{def_id, use_faction_points}));
    }
}

void GameClient::destroy_item(uint64_t item_id) {
    if (status_ == Status::connected && item_id != 0) {
        link_.send(config_.server, net::encode(net::DestroyItemRequest{item_id}));
    }
}

void GameClient::take_loot(uint32_t corpse_entity, int slot) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::LootTakeRequest{corpse_entity, int8_t(std::clamp(slot, -1, 127))}));
    }
}

double GameClient::group_age() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - group_at_).count();
}

void GameClient::group_request(net::GroupRequest::Action action, uint32_t roll, net::GroupRequest::Choice choice) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::GroupRequest{action, roll, choice}));
    }
}

void GameClient::sell_item(uint64_t item_id) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::VendorSellRequest{item_id, false}));
    }
}

void GameClient::sell_all_junk() {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::VendorSellRequest{0, true}));
    }
}

void GameClient::send_chat(const std::string& text, uint32_t target) {
    if (status_ == Status::connected && !text.empty()) {
        // (Room past the line for a command and a name: "/whisper Name ".)
        link_.send(config_.server, net::encode(net::ChatSend{text.substr(0, chat_max_length + 48), target}));
    }
}

void GameClient::send_target_request(net::TargetRequest::Action action, uint32_t vehicle) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::TargetRequest{action, vehicle}));
    }
}

bool GameClient::send_bug_report(const std::string& text, const std::string& context, std::vector<uint8_t> shot) {
    if (status_ != Status::connected || text.empty()) {
        return false;
    }
    // A screenshot too big to keep goes without it.
    if (shot.size() > max_bug_shot) shot.clear();
    bug_shot_ = {};
    if (!shot.empty()) {
        // Its token: any number but 0, a new one each report (its parts and
        // acknowledgements carry it).
        static std::mt19937 tokens{std::random_device{}()};
        do {
            bug_shot_.token = uint32_t(tokens());
        } while (bug_shot_.token == 0);
        bug_shot_.bytes = std::move(shot);
    }
    // At most 2048 bytes, cut before a character rather than inside one.
    const auto cut = [](const std::string& value) {
        size_t n = std::min<size_t>(value.size(), 2048);
        while (n > 0 && n < value.size() && (uint8_t(value[n]) & 0xC0) == 0x80) {
            --n;
        }
        return value.substr(0, n);
    };
    link_.send(config_.server, net::encode(net::BugReportSend{cut(text), cut(context), bug_shot_.token,
                                                              uint32_t(bug_shot_.bytes.size())}));
    return true;
}

bool GameClient::send_site_shot(std::vector<uint8_t> shot, const std::string& context) {
    if (status_ != Status::connected || shot.empty() || shot.size() > max_site_shot) {
        return false;
    }
    bug_shot_ = {};
    static std::mt19937 tokens{std::random_device{}()};
    do {
        bug_shot_.token = uint32_t(tokens());
    } while (bug_shot_.token == 0);
    bug_shot_.bytes = std::move(shot);
    size_t n = std::min<size_t>(context.size(), 2048);  // (cut before a character, not inside one)
    while (n > 0 && n < context.size() && (uint8_t(context[n]) & 0xC0) == 0x80) {
        --n;
    }
    link_.send(config_.server, net::encode(net::SiteShotSend{bug_shot_.token, uint32_t(bug_shot_.bytes.size()),
                                                             context.substr(0, n)}));
    return true;
}

bool GameClient::send_player_report(const std::string& target, int reason, const std::string& text) {
    if (status_ != Status::connected || target.empty()) {
        return false;
    }
    // Cut before a character rather than inside one: the name to 32 bytes, the details to
    // max_report_chars characters (and the wire's 2048 bytes).
    const auto cut = [](const std::string& value, size_t chars, size_t bytes) {
        size_t n = 0;
        size_t counted = 0;
        while (n < value.size() && counted < chars) {
            size_t length = 1;
            const uint8_t c = uint8_t(value[n]);
            if (c >= 0xF0) length = 4;
            else if (c >= 0xE0) length = 3;
            else if (c >= 0xC0) length = 2;
            if (n + length > value.size() || n + length > bytes) break;
            n += length;
            ++counted;
        }
        return value.substr(0, n);
    };
    link_.send(config_.server, net::encode(net::PlayerReportSend{
                                   cut(target, 32, 32),
                                   uint8_t(std::clamp(reason, 0, int(net::report_reason_count) - 1)),
                                   cut(text, net::max_report_chars, 2048)}));
    return true;
}

// The screenshot's next part: from what the server has, up to a blob's worth.
void GameClient::send_bug_shot_part(double now) {
    if (bug_shot_.started_at < 0) bug_shot_.started_at = now;
    const size_t from = std::min<size_t>(bug_shot_.acked, bug_shot_.bytes.size());
    const size_t count = std::min(bug_shot_.bytes.size() - from, net::max_blob);
    net::BugShotPart part;
    part.token = bug_shot_.token;
    part.offset = uint32_t(from);
    part.data.assign(bug_shot_.bytes.begin() + std::ptrdiff_t(from), bug_shot_.bytes.begin() + std::ptrdiff_t(from + count));
    link_.send(config_.server, net::encode(part));
    bug_shot_.sent_at = now;
}

std::vector<ChatLine> GameClient::take_chat() {
    return std::exchange(chat_, {});
}

uint16_t GameClient::place_structure(uint64_t item_id, Vec3 at, int quarter, bool check_only) {
    net::StructurePlaceRequest request;
    request.item_id = item_id;
    request.position = at;
    request.yaw = float(structure_yaw(quarter));
    request.check_only = check_only;
    return send_placement(std::move(request));
}

uint16_t GameClient::send_placement(net::StructurePlaceRequest request) {
    if (status_ != Status::connected) return 0;
    if (++place_serial_ == 0) ++place_serial_;
    request.serial = place_serial_;
    link_.send(config_.server, net::encode(request));
    return place_serial_;
}

std::optional<net::StructurePlaceReply> GameClient::take_place_reply() { return std::exchange(place_reply_, {}); }

uint16_t GameClient::send_hub_edit(net::HubEditRequest request) {
    if (status_ != Status::connected) return 0;
    if (++hub_edit_serial_ == 0) ++hub_edit_serial_;
    request.serial = hub_edit_serial_;
    link_.send(config_.server, net::encode(request));
    return hub_edit_serial_;
}

std::optional<net::HubEditReply> GameClient::take_hub_edit_reply() { return std::exchange(hub_edit_reply_, {}); }

bool GameClient::structure_request(uint64_t structure, uint8_t action, const std::string& text, int64_t amount,
                                   const std::string& note) {
    if (status_ != Status::connected) return false;
    link_.send(config_.server, net::encode(net::StructureRequest{structure, action, text, amount, note}));
    return true;
}

std::optional<net::StructureReply> GameClient::take_structure_reply() { return std::exchange(structure_reply_, {}); }

uint16_t GameClient::decor_edit(net::DecorEdit edit) {
    if (status_ != Status::connected) return 0;
    if (++decor_serial_ == 0) ++decor_serial_;
    edit.serial = decor_serial_;
    link_.send(config_.server, net::encode(edit));
    return decor_serial_;
}

std::optional<net::DecorReply> GameClient::take_decor_reply() { return std::exchange(decor_reply_, {}); }

uint16_t GameClient::container_request(uint64_t structure, uint64_t piece, uint8_t action, uint64_t item) {
    if (status_ != Status::connected) return 0;
    if (++container_serial_ == 0) ++container_serial_;
    link_.send(config_.server,
               net::encode(net::ContainerRequest{container_serial_, structure, piece, action, item}));
    return container_serial_;
}

std::optional<net::ContainerSync> GameClient::take_container_sync() { return std::exchange(container_sync_, {}); }

uint16_t GameClient::vendor_request(net::VendorRequest request) {
    if (status_ != Status::connected) return 0;
    if (++vendor_serial_ == 0) ++vendor_serial_;
    request.serial = vendor_serial_;
    link_.send(config_.server, net::encode(request));
    return vendor_serial_;
}

std::optional<net::VendorSync> GameClient::take_vendor_sync() { return std::exchange(vendor_sync_, {}); }

uint16_t GameClient::city_quest_request(net::CityQuestRequest request) {
    if (status_ != Status::connected) return 0;
    if (++city_quest_serial_ == 0) ++city_quest_serial_;
    request.serial = city_quest_serial_;
    link_.send(config_.server, net::encode(request));
    return city_quest_serial_;
}

std::optional<net::CityQuestSync> GameClient::take_city_quest_sync() { return std::exchange(city_quest_sync_, {}); }

void GameClient::request_decor(double now) {
    // Structures gone: their decor forgotten.
    for (auto it = decor_.begin(); it != decor_.end();) {
        const bool standing = std::any_of(structures_.structures.begin(), structures_.structures.end(),
                                          [&](const net::StructureEntry& e) { return e.id == it->first; });
        if (standing) {
            ++it;
        } else {
            it = decor_.erase(it);
            ++decor_version_;
        }
    }
    const Vec3 me = spawned_ ? current_.position : self_.state.position;
    for (const net::StructureEntry& e : structures_.structures) {
        if (e.decor_rev == 0) continue;  // nothing ever placed
        const auto have = decor_.find(e.id);
        if (have != decor_.end() && have->second.rev == e.decor_rev) continue;
        if (std::hypot(e.position.x - me.x, e.position.z - me.z) > decor_range) continue;
        double& asked = decor_asked_[e.id];
        if (asked > 0 && now - asked < 1.5) continue;
        asked = now;
        link_.send(config_.server, net::encode(net::DecorRequest{e.id}));
    }
}

const ResourceDef* GameClient::resource(std::string_view id) const {
    const auto it = resources_.find(id);
    return it == resources_.end() ? nullptr : &it->second;
}

void GameClient::request_resources(double now) {
    net::ResourceRequest request;
    request.active_rev = resources_rev_;
    const auto want = [&](const std::string& id) {
        if (id.empty() || resources_.contains(id) || request.ids.size() >= net::max_resource_ids) return;
        if (std::find(request.ids.begin(), request.ids.end(), id) != request.ids.end()) return;
        const auto asked = resource_asked_.find(id);
        if (asked != resource_asked_.end() && now - asked->second < 30.0) return;  // (unknown to the server too)
        request.ids.push_back(id);
    };
    for (const MaterialStack& m : crafting_.materials) want(m.resource_id);
    for (const RecipePreset& p : crafting_.presets) {
        for (const std::string& id : p.resource_ids) want(id);
    }
    const double every = request.ids.empty() && resources_rev_ != 0 ? 10.0 : 1.5;
    if (now - resources_asked_ < every) return;
    resources_asked_ = now;
    for (const std::string& id : request.ids) resource_asked_[id] = now;
    link_.send(config_.server, net::encode(request));
}

double GameClient::structures_age() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - structures_at_).count();
}

void GameClient::use_item(uint64_t item_id) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::UseItemRequest{item_id}));
    }
}

void GameClient::talk_to(uint32_t npc_entity) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::talk, npc_entity, ""}));
    }
}

double GameClient::quests_age() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - quests_at_).count();
}

void GameClient::use_quest_object(const std::string& quest_id, int index) {
    if (status_ == Status::connected && index >= 0 && !quest_id.empty() && quest_id.size() <= 255) {
        link_.send(config_.server,
                   net::encode(net::QuestRequest{net::QuestRequest::use, uint32_t(index), quest_id}));
    }
}

void GameClient::apply_quest_item(const std::string& quest_id, uint32_t entity) {
    if (status_ == Status::connected && entity != 0 && !quest_id.empty() && quest_id.size() <= 255) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::apply, entity, quest_id}));
    }
}

void GameClient::choose_reward(const std::string& quest_id, int index) {
    if (status_ == Status::connected && index >= 0 && !quest_id.empty() && quest_id.size() <= 255) {
        link_.send(config_.server,
                   net::encode(net::QuestRequest{net::QuestRequest::choose, uint32_t(index), quest_id}));
    }
}

void GameClient::skip_quest_step(const std::string& quest_id) {
    if (status_ == Status::connected && !quest_id.empty() && quest_id.size() <= 255) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::skip, 0, quest_id}));
    }
}

void GameClient::report_screen_opened(const std::string& screen) {
    if (status_ == Status::connected && !screen.empty() && screen.size() <= 64) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::open, 0, screen}));
    }
}

std::vector<net::QuestComm> GameClient::take_comms() {
    return std::exchange(new_comms_, {});
}

void GameClient::use_mission_terminal(int index) {
    if (status_ == Status::connected && index >= 0) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::terminal, uint32_t(index), ""}));
    }
}

void GameClient::use_city_mission_terminal(uint64_t structure, uint64_t piece) {
    if (status_ == Status::connected && structure != 0 && piece != 0) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::terminal, net::QuestRequest::city_terminal,
                                                                 std::format("{} {}", structure, piece)}));
    }
}

void GameClient::accept_quest(const std::string& id) {
    if (status_ == Status::connected && !id.empty() && id.size() <= 255) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::accept, 0, id}));
    }
}

void GameClient::abandon_quest(const std::string& id) {
    if (status_ == Status::connected && !id.empty() && id.size() <= 255) {
        link_.send(config_.server, net::encode(net::QuestRequest{net::QuestRequest::abandon, 0, id}));
    }
}

void GameClient::gather_extract(ResourceCategory category, const std::string& resource_id) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(net::GatherRequest{net::GatherRequest::extract_terrain,
                                                                  uint8_t(category), 0, resource_id}));
    }
}

void GameClient::specialist_request(const net::SpecialistRequest& request) {
    if (status_ == Status::connected) {
        link_.send(config_.server, net::encode(request));
    }
}

void GameClient::service(uint8_t action, const std::string& id, int64_t amount, uint64_t item_id) {
    if (status_ == Status::connected) {
        net::ServiceRequest request;
        request.action = action;
        request.id = id;
        request.amount = amount;
        request.item_id = item_id;
        link_.send(config_.server, net::encode(request));
    }
}

void GameClient::arcade_step(uint32_t game, uint16_t step) {
    if (game != 0 && game == arcade_progress_.game && !arcade_progress_.over) arcade_steps_.push_back(step);
}

void GameClient::send_arcade_steps(double now) {
    if (arcade_steps_.empty() || (arcade_sent_ >= 0 && now - arcade_sent_ < 0.2)) return;
    arcade_sent_ = now;
    net::ArcadeInput input;
    input.game = arcade_progress_.game;
    input.first = arcade_progress_.steps;
    const size_t count = std::min(arcade_steps_.size(), net::max_arcade_input);
    input.steps.assign(arcade_steps_.begin(), arcade_steps_.begin() + ptrdiff_t(count));
    link_.send(config_.server, net::encode(input));
}

void GameClient::harvest_corpse(uint32_t corpse_entity) {
    if (status_ == Status::connected && corpse_entity != 0) {
        link_.send(config_.server, net::encode(net::GatherRequest{net::GatherRequest::harvest_corpse, 0, corpse_entity}));
    }
}

void GameClient::salvage_item(uint64_t item_id) {
    if (status_ == Status::connected && item_id != 0) {
        link_.send(config_.server, net::encode(net::GatherRequest{net::GatherRequest::salvage_item, 0, item_id}));
    }
}

void GameClient::salvage_junk(std::vector<uint64_t> item_ids) {
    if (status_ != Status::connected || item_ids.empty()) return;
    if (item_ids.size() > net::max_salvage_batch) item_ids.resize(net::max_salvage_batch);
    net::GatherRequest request{net::GatherRequest::salvage_junk};
    request.item_ids = std::move(item_ids);
    link_.send(config_.server, net::encode(request));
}

void GameClient::craft_item(const std::string& schematic_id, std::vector<std::string> resource_ids,
                            std::vector<uint64_t> enhancement_item_ids, int exp_quality_pct, int batch_count,
                            int mark) {
    if (status_ == Status::connected && !schematic_id.empty()) {
        net::CraftRequest req;
        req.action = net::CraftRequest::craft;
        req.schematic_id = schematic_id;
        req.resource_ids = std::move(resource_ids);
        req.enhancement_item_ids = std::move(enhancement_item_ids);
        req.exp_quality_pct = uint8_t(std::clamp(exp_quality_pct, 0, 100));
        req.batch_count = uint8_t(std::clamp(batch_count, 1, 10));
        req.mark = mark < 0 ? net::CraftRequest::top_mark : uint8_t(std::clamp(mark, 0, max_mark));
        link_.send(config_.server, net::encode(req));
    }
}

void GameClient::dye_item(uint64_t item_id, const std::string& dye) {
    if (status_ == Status::connected && item_id != 0) {
        net::CraftRequest req;
        req.action = net::CraftRequest::dye;
        req.item_id = item_id;
        req.dye_values = dye;
        link_.send(config_.server, net::encode(req));
    }
}

void GameClient::fit_augment(uint64_t item_id, uint64_t augment_id, int socket) {
    if (status_ == Status::connected && item_id != 0 && augment_id != 0) {
        net::CraftRequest req;
        req.action = net::CraftRequest::fit_augment;
        req.item_id = item_id;
        req.enhancement_item_ids = {augment_id};
        req.batch_count = uint8_t(std::clamp(socket, 0, 2));
        link_.send(config_.server, net::encode(req));
    }
}

void GameClient::save_recipe_preset(const std::string& name, const std::string& schematic_id,
                                    std::vector<std::string> resource_ids, std::vector<std::string> enhancement_defs,
                                    int exp_quality_pct, int mark) {
    if (status_ == Status::connected && !name.empty() && !schematic_id.empty()) {
        net::CraftRequest req;
        req.action = net::CraftRequest::save_preset;
        req.preset_name = name;
        req.schematic_id = schematic_id;
        req.resource_ids = std::move(resource_ids);
        req.enhancement_defs = std::move(enhancement_defs);
        req.exp_quality_pct = uint8_t(std::clamp(exp_quality_pct, 0, 100));
        req.mark = mark < 0 ? net::CraftRequest::top_mark : uint8_t(std::min(mark, 254));
        link_.send(config_.server, net::encode(req));
    }
}

void GameClient::delete_recipe_preset(const std::string& name) {
    if (status_ == Status::connected && !name.empty()) {
        net::CraftRequest req;
        req.action = net::CraftRequest::delete_preset;
        req.preset_name = name;
        link_.send(config_.server, net::encode(req));
    }
}

void GameClient::request_spawn(int loadout, int post) {
    spawn_request_ = net::SpawnRequest{uint8_t(std::clamp(loadout, 0, 255)), uint8_t(std::clamp(post, 0, 255))};
    last_spawn_request_ = -1e9;  // send at once
}

void GameClient::redeploy(int loadout, int post) {
    if (status_ != Status::connected || self_.life != Life::alive) return;
    link_.send(config_.server, net::encode(net::SpawnRequest{uint8_t(std::clamp(loadout, 0, 255)),
                                                             uint8_t(std::clamp(post, 0, 255))}));
}

std::span<const VehicleClass> GameClient::vehicle_classes() const {
    if (!match_classes_.empty()) return match_classes_;  // with its ships' derived ones
    if (!config_.battlefield) {
        return config_.world_vehicles;
    }
    return config_.battlefield->vehicles;
}

void GameClient::save_ship_loadout(const ShipLoadout& loadout) {
    service(net::ServiceRequest::save_ship_loadout, encode_ship_loadouts(std::span(&loadout, 1)), 0, 0);
}

void GameClient::summon_ship(int64_t which) { service(net::ServiceRequest::summon_ship, {}, which, 0); }

const HangarPlan* GameClient::hangar_plan() {
    if (!config_.battlefield) return world_hangar_.pads.empty() ? nullptr : &world_hangar_;
    if (!config_.battlefield->has_fleet()) return nullptr;
    if (!hangar_) hangar_ = plan_hangars(*config_.battlefield, world_);
    return &*hangar_;
}

void GameClient::set_input(const Controls& c) {
    next_input_.forward = quantize_axis(c.forward);
    next_input_.right = quantize_axis(c.right);
    next_input_.yaw = float(std::remainder(c.yaw, 2 * std::numbers::pi));
    next_input_.pitch = float(std::clamp(c.pitch, -1.5, 1.5));
    next_input_.buttons = uint8_t((c.sprint ? MoveInput::sprint : 0) | (c.jump ? MoveInput::jump : 0) |
                                  (c.fire ? MoveInput::fire : 0) | (c.reload ? MoveInput::reload : 0) |
                                  (c.secondary ? MoveInput::secondary : 0) |
                                  (c.crouch ? MoveInput::crouch : 0) | (c.use ? MoveInput::use : 0) |
                                  (c.block ? MoveInput::block : 0));
    next_input_.weapon = uint8_t(std::clamp(c.weapon, 0, hand_slots - 1));
    next_input_.aiming = c.aim;
    next_input_.stowed = c.stowed;
    next_input_.scanner = uint8_t(std::clamp(c.scanner, 0, int(scanner_modes)));
    if (seat_) {
        // There for the server's next tick, aimed at the world as shown now.
        MoveInput input = next_input_;
        input.view_tick = render_tick_;
        std::lock_guard lock(seat_->mutex);
        seat_->input = input;
        ++seat_->input_serial;
    }
}

void GameClient::sit(std::shared_ptr<BotSeat> seat) {
    seat_ = std::move(seat);
    pending_.clear();
    correction_ = {};
}

std::vector<net::BoltState> GameClient::bolts(double now) const {
    std::vector<net::BoltState> out = bolts_;
    const double elapsed = std::max(0.0, now - bolts_time_);
    for (net::BoltState& bolt : out) {
        bolt.position += bolt.velocity * elapsed;
    }
    return out;
}

std::vector<Shot> GameClient::take_shots() {
    return std::exchange(shots_, {});
}

std::vector<net::CombatEvent> GameClient::take_events() {
    return std::exchange(events_, {});
}

std::vector<net::Explosion> GameClient::take_explosions() {
    return std::exchange(explosions_, {});
}

std::vector<net::Impact> GameClient::take_impacts() {
    return std::exchange(impacts_, {});
}

void GameClient::update(double now) {
    if (!started_) {
        started_ = true;
        last_heard_ = now;
    } else if (const double gap = now - last_listened_; gap > unheard_gap) {
        // Not updated a while (the thread updating it held up: a world
        // loading, the ground round a starport streaming in): it wasn't
        // listening then, so that time isn't the server's silence. Only the
        // time it was updated through counts toward the timeout; else, the
        // server quiet a moment of that time too, it gave up the moment it
        // was back, before what it sent or was sent next could arrive. A
        // server gone meanwhile still times out, config_.timeout s of
        // listening on.
        last_heard_ += gap - unheard_gap;
    }
    last_listened_ = now;
    receive(now);  // also lets a delayed link deliver a Goodbye after disconnect()
    if (seat_ && status_ == Status::connected) {
        // The snapshots the server left in the seat since.
        std::deque<std::shared_ptr<const net::Snapshot>> shown;
        {
            std::lock_guard lock(seat_->mutex);
            shown.swap(seat_->snapshots);
        }
        for (const auto& shot : shown) {
            last_heard_ = now;
            take_snapshot(*shot, now);
        }
    }
    if (status_ == Status::timed_out || status_ == Status::disconnected || status_ == Status::refused ||
        status_ == Status::transferring) {
        return;
    }
    if (now - last_heard_ > config_.timeout) {
        status_ = Status::timed_out;
        return;
    }
    // A bug report's screenshot going up: the next part when the last is
    // acknowledged (the ack sends it), again when its acknowledgement is lost.
    if (status_ == Status::connected && bug_shot_.token != 0 && !bug_shot_.done && !bug_shot_.failed) {
        if (bug_shot_.started_at >= 0 && now - bug_shot_.started_at > bug_shot_give_up) {
            bug_shot_.failed = true;
        } else if (bug_shot_.sent_at < 0 || now - bug_shot_.sent_at >= bug_shot_resend) {
            send_bug_shot_part(now);
        }
    }
    if (status_ == Status::connecting && now - last_hello_ >= config_.hello_interval) {
        link_.send(config_.server, net::encode(net::Hello{config_.name, config_.ticket, int8_t(config_.team),
                                                          config_.join_token, config_.species, config_.gender,
                                                          config_.appearance, config_.gm, config_.fresh}));
        last_hello_ = now;
    }
    // (In the open world one dead asks too: a city battle's bot pilot asks to come
    // back by its pad, docs/CITY_BATTLES.md, Part 5.)
    const bool asks = self_.life == Life::waiting || (self_.life == Life::dead && !match_);
    if (status_ == Status::connected && spawn_request_ && asks &&
        now - last_spawn_request_ >= config_.spawn_request_interval) {
        link_.send(config_.server, net::encode(*spawn_request_));
        last_spawn_request_ = now;
    }
    if (status_ == Status::connected && wanted_queue_ != -2 && now - last_queue_request_ >= 0.5) {
        const bool done = wanted_queue_ < 0 ? player_status_.queue == net::PlayerStatus::none
                                            : player_status_.queue == net::PlayerStatus::queued &&
                                                  player_status_.team == wanted_queue_;
        if (done || queue_attempts_ >= 6) {
            wanted_queue_ = -2;  // done, or the hub won't have it (it said why)
        } else {
            link_.send(config_.server,
                       net::encode(net::QueueRequest{int8_t(wanted_queue_), wanted_mode_, wanted_battlefield_}));
            last_queue_request_ = now;
            ++queue_attempts_;
        }
    }
    if (status_ == Status::connected) {
        request_decor(now);
        request_resources(now);
        send_arcade_steps(now);
    }
    if (spawned_ && !seat_) {  // (seated: the server moves it, with the controls in the seat)
        const double dt = 1 / tick_rate_;
        if (now - next_tick_time_ > 0.25) {
            next_tick_time_ = now;  // stalled: skip ahead instead of sending a burst
        }
        while (now >= next_tick_time_) {
            tick(now);
            next_tick_time_ += dt;
        }
    }
    advance_clocks(now);
}

void GameClient::disconnect() {
    if (status_ == Status::connected || status_ == Status::transferring) {
        // Best effort: if every copy is lost, the server times the client out.
        for (int i = 0; i < 3; ++i) {
            link_.send(config_.server, net::encode(net::Goodbye{}));
        }
    }
    status_ = Status::disconnected;
}

void GameClient::receive(double now) {
    while (auto datagram = link_.receive()) {
        if (datagram->from != config_.server) {
            continue;
        }
        try {
            handle(*datagram, now);
        } catch (const net::PacketError&) {
            // Malformed or another version: ignore it.
        }
    }
}

void GameClient::handle(const net::Datagram& datagram, double now) {
    net::Message message = net::decode(datagram.data);
    if (const auto* packed = std::get_if<net::PackedSnapshot>(&message)) {
        // Unpack against the baseline it names (docs/BACKEND.md); one no longer
        // held is skipped: the next snapshot comes packed against a newer one.
        std::span<const uint8_t> baseline;
        if (packed->baseline != 0) {
            const auto held = std::find_if(received_snapshots_.begin(), received_snapshots_.end(),
                                           [&](const auto& r) { return r.first == packed->baseline; });
            if (held == received_snapshots_.end()) {
                return;
            }
            baseline = held->second;
        }
        std::vector<uint8_t> bytes = net::inflate_with(packed->data, baseline);
        net::Message unpacked = net::decode(bytes);
        const auto* inner = std::get_if<net::Snapshot>(&unpacked);
        if (inner == nullptr || inner->server_tick != packed->tick) {
            throw net::PacketError("a packed snapshot that isn't the one it says");
        }
        if (received_snapshots_.empty() || packed->tick > received_snapshots_.back().first) {
            received_snapshots_.emplace_back(packed->tick, std::move(bytes));
            while (received_snapshots_.size() > max_received_snapshots) {
                received_snapshots_.pop_front();
            }
            snapshot_ack_ = packed->tick;
        }
        message = std::move(unpacked);
    }
    last_heard_ = now;
    if (const auto* welcome = std::get_if<net::Welcome>(&message)) {
        if (status_ == Status::connecting) {
            status_ = Status::connected;
            config_.fresh = false;  // made now: the next server (a battle, a planet) resumes it
            // (Another server: another planet's resources, whatever its revision.)
            resources_rev_ = 0;
            resources_asked_ = -1e9;
            entity_ = welcome->entity_id;
            character_ = welcome->character_id;
            tick_rate_ = welcome->tick_rate;
            recruiters_ = welcome->recruiters;
            quartermasters_ = welcome->quartermasters;
            town_vendors_ = vendors_ = welcome->vendors;
            quest_npcs_ = welcome->quest_npcs;
            mission_terminals_ = welcome->mission_terminals;
            places_version_ = next_places_version();
            workbenches_ = welcome->workbenches;
            factions_ = welcome->factions;
            battles_ = welcome->battles;
            looks_ = welcome->looks;
            last_comm_ = 0;  // a new server counts its comms from 1
            // The open world's landing pads (docs/CITY_BATTLES.md, Part 3),
            // and its ships' derived classes anew (another planet's server).
            world_hangar_.pads.clear();
            for (const net::Welcome::Pad& p : welcome->pads) {
                ShipPad pad;
                pad.position = p.position;
                pad.yaw = p.yaw;
                pad.half_width = p.half_width;
                pad.half_length = p.half_length;
                pad.radius = std::hypot(pad.half_width, pad.half_length);
                world_hangar_.pads.push_back(pad);
            }
            town_pads_ = starport_pads_ = world_hangar_.pads.size();
            refresh_structure_pads();  // (the player cities', from the structures we have)
            city_ship_placements_.clear();  // (lifted anew from the next snapshot: their pads go after these)
            next_city_.reset();  // (another planet's, maybe)
            if (!config_.battlefield) {
                match_classes_.clear();
                ship_classes_.clear();
            }
        }
        return;
    }
    if (const auto* sync = std::get_if<net::ChatSync>(&message)) {
        // (Each line once: a server's history again after a transfer, or a
        // sync sent again, adds nothing.)
        for (const ChatLine& line : sync->lines) {
            if (line.id > chat_seen_) {
                chat_.push_back(line);
                chat_seen_ = line.id;
            }
        }
        if (!sync->lines.empty()) {
            link_.send(config_.server, net::encode(net::ChatAck{sync->lines.back().id}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::InventorySync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= inventory_rev_) {
                inventory_rev_ = sync->revision;
                items_ = sync->items;
                char_loadouts_ = sync->loadouts;
                ship_loadouts_ = sync->ship_loadouts;
                custom_loadouts_ = sync->resolved_loadouts;
                // What their guns fire isn't sent: worked out again, so a gun
                // with no rounds left is predicted refusing (bug report 227).
                for (Loadout& lo : custom_loadouts_) restore_ammo_classes(lo);
                bank_credits_ = sync->bank_credits;
                bank_items_ = sync->bank_items;
                reputation_ = sync->reputation;
                slot_spin_ = sync->slot_spin;
                roulette_spin_ = sync->roulette_spin;
                beacon_planet_ = sync->beacon_planet;
                beacon_starport_ = sync->beacon_starport;
                beacon_here_ = sync->beacon_here;
                if (spawned_) {
                    const Species sp = Species(std::min<size_t>(self_.species, species_count - 1));
                    character_stats_ = stats_for(loadout(), sp, config_.base_stats);
                }
            }
            link_.send(config_.server, net::encode(net::InventoryAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::SabaccSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= sabacc_.revision) sabacc_ = *sync;
            link_.send(config_.server, net::encode(net::SabaccAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::ArcadeSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision > arcade_.revision) {
                arcade_ = *sync;
                if (arcade_.game != arcade_progress_.game) {  // a new play
                    arcade_progress_ = {.game = arcade_.game};
                    arcade_steps_.clear();
                }
            }
            link_.send(config_.server, net::encode(net::ArcadeAck{sync->revision}));
        }
        return;
    }
    if (const auto* progress = std::get_if<net::ArcadeProgress>(&message)) {
        if (progress->game == arcade_progress_.game && progress->steps >= arcade_progress_.steps) {
            const size_t played = std::min<size_t>(progress->steps - arcade_progress_.steps, arcade_steps_.size());
            arcade_steps_.erase(arcade_steps_.begin(), arcade_steps_.begin() + ptrdiff_t(played));
            arcade_progress_ = *progress;
            if (arcade_progress_.over) arcade_steps_.clear();
        }
        return;
    }
    if (const auto* ack = std::get_if<net::BugShotAck>(&message)) {
        if (ack->token != 0 && ack->token == bug_shot_.token && !bug_shot_.done && !bug_shot_.failed) {
            if (ack->refused) {
                bug_shot_.failed = true;
            } else if (ack->done) {
                bug_shot_.acked = uint32_t(bug_shot_.bytes.size());
                bug_shot_.done = true;
            } else if (ack->received > bug_shot_.acked && ack->received <= bug_shot_.bytes.size()) {
                bug_shot_.acked = ack->received;
                send_bug_shot_part(now);
            }
        }
        return;
    }
    if (const auto* sync = std::get_if<net::GroupSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= group_.revision) {
                group_ = *sync;
                group_at_ = std::chrono::steady_clock::now();
            }
            link_.send(config_.server, net::encode(net::GroupAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::SocialSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= social_.revision) social_ = *sync;
            link_.send(config_.server, net::encode(net::SocialAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::CareerSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= career_.revision) career_ = *sync;
            link_.send(config_.server, net::encode(net::CareerAck{sync->revision}));
        }
        return;
    }
    if (const auto* reply = std::get_if<net::StructurePlaceReply>(&message)) {
        // Only the newest request's answer counts (a ghost asks as it moves).
        if (reply->serial == place_serial_) place_reply_ = *reply;
        return;
    }
    if (const auto* reply = std::get_if<net::HubEditReply>(&message)) {
        if (reply->serial == hub_edit_serial_) hub_edit_reply_ = *reply;
        return;
    }
    if (const auto* moved = std::get_if<net::HubPlaceMoved>(&message)) {
        // The placement editor's (docs/HUB_EDITOR.md): our copy of the
        // Welcome's place, or a quest person's.
        const auto set = [&](auto& list) {
            if (moved->index < list.size()) list[moved->index].position = moved->position;
        };
        switch (HubPlaceKind(moved->kind)) {
        case HubPlaceKind::person:
            for (net::QuestNpc& q : quest_npcs_) {
                if (q.entity == moved->entity) q.position = moved->position;
            }
            break;
        case HubPlaceKind::vendor:
            if (moved->index < town_vendors_.size()) {
                set(town_vendors_);
                set(vendors_);
            }
            break;
        case HubPlaceKind::mission_terminal: set(mission_terminals_); break;
        case HubPlaceKind::workbench: set(workbenches_); break;
        case HubPlaceKind::quartermaster: set(quartermasters_); break;
        case HubPlaceKind::recruiter: set(recruiters_); break;
        default: break;
        }
        places_version_ = next_places_version();
        return;
    }
    if (auto* reply = std::get_if<net::StructureReply>(&message)) {
        // (The resources its installations name: perhaps another planet's.)
        bool learned = false;
        for (const ResourceDef& def : reply->resources) {
            auto [it, added] = resources_.try_emplace(def.id, def);
            if (!added && !(it->second == def)) {
                it->second = def;
                added = true;
            }
            if (added) {
                ResourceRegistry::shared().add(def);
                learned = true;
            }
        }
        if (learned) ++resources_version_;
        structure_reply_ = std::move(*reply);
        return;
    }
    if (auto* reply = std::get_if<net::ResourceReply>(&message)) {
        bool changed = false;
        const auto keep = [&](const ResourceDef& def) {
            auto [it, added] = resources_.try_emplace(def.id, def);
            if (!added && !(it->second == def)) {
                it->second = def;
                added = true;
            }
            if (added) {
                ResourceRegistry::shared().add(def);
                changed = true;
            }
        };
        for (const ResourceDef& def : reply->infos) keep(def);
        if (reply->has_active) {
            for (const ResourceDef& def : reply->active) keep(def);
            if (!(planet_resources_ == reply->active)) {
                planet_resources_ = std::move(reply->active);
                changed = true;
            }
            resources_rev_ = reply->active_rev;
        }
        if (changed) ++resources_version_;
        return;
    }
    if (auto* sync = std::get_if<net::DecorSync>(&message)) {
        auto& have = decor_[sync->structure];
        if (!(have == *sync)) {
            have = std::move(*sync);
            ++decor_version_;
        }
        return;
    }
    if (const auto* reply = std::get_if<net::DecorReply>(&message)) {
        if (reply->serial == decor_serial_) decor_reply_ = *reply;
        return;
    }
    if (auto* sync = std::get_if<net::ContainerSync>(&message)) {
        if (sync->serial == container_serial_) container_sync_ = std::move(*sync);
        return;
    }
    if (auto* sync = std::get_if<net::VendorSync>(&message)) {
        if (sync->serial == vendor_serial_) vendor_sync_ = std::move(*sync);
        return;
    }
    if (auto* sync = std::get_if<net::CityQuestSync>(&message)) {
        if (sync->serial == city_quest_serial_) city_quest_sync_ = std::move(*sync);
        return;
    }
    if (const auto* sync = std::get_if<net::StructureSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision > structures_.revision) {
                // Their walls and ground again only when one came, went or
                // moved (not when one's finished or its doors change).
                const auto ground_of = [](const net::StructureSync& s) {
                    std::vector<std::tuple<uint64_t, std::string, double, double, double, float>> out;
                    for (const net::StructureEntry& e : s.structures) {
                        out.emplace_back(e.id, e.type, e.position.x, e.position.y, e.position.z, e.yaw);
                    }
                    return out;
                };
                const bool moved = structures_.revision == 0 || ground_of(*sync) != ground_of(structures_);
                // One moved (docs/HOUSING.md, Placement overhaul): its decor's
                // drawn again where it stands now (kept in its own space).
                if (moved) ++decor_version_;
                structures_ = *sync;
                structures_at_ = std::chrono::steady_clock::now();
                refresh_structure_pads();  // (a landing pad put up, finished or gone)
                // Cities' civic services (H8b) after the towns'.
                vendors_ = town_vendors_;
                vendors_.insert(vendors_.end(), structures_.services.begin(), structures_.services.end());
                places_version_ = next_places_version();
                locked_structures_.clear();
                for (const net::StructureEntry& e : structures_.structures) {
                    if (e.locked) locked_structures_.push_back(e.id);
                }
                // A dungeon's gates (docs/DUNGEONS.md, E4): those shut to us,
                // and their doorways in the world when they're new.
                for (size_t i = 0; i < structures_.gates.size(); ++i) {
                    if (structures_.gates[i].shut) locked_structures_.push_back(gate_id(i));
                }
                const auto doorway_of = [](const net::GateInfo& g) {
                    return std::tuple(g.from.x, g.from.y, g.from.z, g.to.x, g.to.y, g.to.z, g.height, g.outside.x, g.outside.z);
                };
                bool new_gates = structures_.gates.size() != applied_gates_.size();
                for (size_t i = 0; !new_gates && i < structures_.gates.size(); ++i) {
                    new_gates = doorway_of(structures_.gates[i]) != doorway_of(applied_gates_[i]);
                }
                if (new_gates) {
                    std::vector<StructureCollision> doorways;
                    for (size_t i = 0; i < structures_.gates.size(); ++i) {
                        const net::GateInfo& g = structures_.gates[i];
                        doorways.push_back(gate_doorway(g.from, g.to, g.height, g.outside, gate_id(i)));
                    }
                    world_.set_gates(std::move(doorways));
                    applied_gates_ = structures_.gates;
                }
                if (config_.structures && moved) {
                    std::vector<PlacedStructure> placed;
                    placed.reserve(structures_.structures.size());
                    for (const net::StructureEntry& e : structures_.structures) {
                        const int type = config_.structures->index_of(e.type);
                        if (type < 0) continue;  // a type this build doesn't know
                        placed.push_back({e.id, type, {e.position, double(e.yaw)}});
                    }
                    const Heightfield::Area changed = apply_structures(world_, *config_.structures, placed);
                    if (!changed.empty) {
                        if (structure_changes_) {
                            structure_changes_->min_x = std::min(structure_changes_->min_x, changed.min_x);
                            structure_changes_->min_z = std::min(structure_changes_->min_z, changed.min_z);
                            structure_changes_->max_x = std::max(structure_changes_->max_x, changed.max_x);
                            structure_changes_->max_z = std::max(structure_changes_->max_z, changed.max_z);
                        } else {
                            structure_changes_ = changed;
                        }
                    }
                }
            }
            link_.send(config_.server, net::encode(net::StructureAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::ProfessionSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= professions_.revision) {
                professions_ = *sync;
            }
            link_.send(config_.server, net::encode(net::ProfessionAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::SpecialistSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= specialist_.revision) {
                specialist_ = *sync;
            }
            link_.send(config_.server, net::encode(net::SpecialistAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::CraftingSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= crafting_.revision) {
                crafting_ = *sync;
            }
            link_.send(config_.server, net::encode(net::CraftingAck{sync->revision}));
        }
        return;
    }
    if (const auto* sync = std::get_if<net::QuestSync>(&message)) {
        if (status_ == Status::connected) {
            if (sync->revision >= quests_.revision) {
                quests_ = *sync;
                quests_at_ = std::chrono::steady_clock::now();
                for (const net::QuestComm& comm : sync->comms) {
                    if (comm.id > last_comm_) {
                        last_comm_ = comm.id;
                        new_comms_.push_back(comm);
                    }
                }
            }
            link_.send(config_.server, net::encode(net::QuestAck{sync->revision}));
        }
        return;
    }
    if (const auto* refused = std::get_if<net::Refused>(&message)) {
        if (status_ == Status::connecting) {
            status_ = Status::refused;
            refusal_ = refused->reason;
        }
        return;
    }
    if (const auto* transfer = std::get_if<net::Transfer>(&message)) {
        if (status_ == Status::connected) {
            status_ = Status::transferring;
            transfer_ = *transfer;
        }
        return;
    }
    if (const auto* snapshot = std::get_if<net::Snapshot>(&message)) {
        take_snapshot(*snapshot, now);
    }
}

void GameClient::take_snapshot(const net::Snapshot& shot, double now) {
    const net::Snapshot* snapshot = &shot;
    if (status_ != Status::connected || snapshot->server_tick <= latest_tick_) {
        return;  // snapshots can arrive late or out of order: only the newest counts
    }
    ++stats_.snapshots;
    if (latest_tick_ == 0) {
        render_tick_ = snapshot->server_tick - config_.interpolation_delay * tick_rate_;
    }
    latest_tick_ = snapshot->server_tick;
    latest_tick_time_ = now;
    // The ships' derived classes (docs/SHIPS.md), derived here as the
    // server did, from its list when it's sent and has changed.
    if (snapshot->ship_classes_sent && (snapshot->ship_classes != ship_classes_ || match_classes_.empty())) {
        ship_classes_ = snapshot->ship_classes;
        // (A battle's own classes, or the open world's.)
        const std::vector<VehicleClass>& own = config_.battlefield ? config_.battlefield->vehicles : config_.world_vehicles;
        match_classes_.reserve(128);
        match_classes_.assign(own.begin(), own.end());
        for (const net::Snapshot::ShipClass& c : ship_classes_) {
            if (c.base >= own.size() || c.index < own.size() || c.index > 127) continue;
            while (match_classes_.size() <= c.index) match_classes_.push_back(own[c.base]);  // (a gap: unused)
            match_classes_[c.index] = derive_ship_class(own[c.base], unpack_ship_mods(c.mods));
        }
    }

    bolts_.clear();
    for (const net::BoltState& bolt : snapshot->bolts) {
        // Own bolts were drawn when fired; own missiles and grenades come from
        // here, and own bolts a lightsaber sent back (drawn from then on).
        if (bolt.owner != entity_ || bolt.kind != Projectile::bolt || (bolt.weapon & net::trap_shot_flag) != 0 ||
            bolt.deflected) {
            bolts_.push_back(bolt);
        }
    }
    bolts_time_ = now;
    events_.insert(events_.end(), snapshot->events.begin(), snapshot->events.end());
    for (const net::CombatEvent& event : snapshot->events) {
        if (event.kind != net::CombatEvent::kill || event.victim != entity_ || entity_ == 0) continue;
        // (Its killer in a vehicle: at its controls or one of its guns, in
        // this snapshot, the one built the tick it died.)
        const uint32_t killer = event.attacker != entity_ ? event.attacker : 0;
        bool by_vehicle = false;
        for (const net::VehicleState& v : snapshot->vehicles) {
            by_vehicle |= killer != 0 && (v.driver == killer ||
                                          std::find(v.gunners.begin(), v.gunners.end(), killer) != v.gunners.end());
        }
        for (const net::EntityState& e : snapshot->entities) {
            by_vehicle |= killer != 0 && e.id == killer && e.state.vehicle >= 0;
        }
        last_death_ = {killer, by_vehicle, last_death_.count + 1};
    }
    explosions_.insert(explosions_.end(), snapshot->explosions.begin(), snapshot->explosions.end());
    impacts_.insert(impacts_.end(), snapshot->impacts.begin(), snapshot->impacts.end());
    pickups_ = snapshot->pickups;
    targets_ = snapshot->targets;
    vehicles_ = snapshot->vehicles;
    corpses_ = snapshot->corpses;
    field_ = snapshot->field;
    match_ = snapshot->match;
    city_battle_ = snapshot->city_battle;
    if (snapshot->next_city_sent) {
        next_city_ = snapshot->next_city.town.empty() ? std::nullopt : std::optional(snapshot->next_city);
        next_city_at_ = std::chrono::steady_clock::now();
    }
    if (static const std::vector<CityShipPlacement> none; (city_battle_ ? city_battle_->ships : none) != city_ship_placements_) {
        set_city_ships(city_battle_ ? city_battle_->ships : none);
    }
    if (snapshot->city_fleet_sent) set_city_fleet(*snapshot);
    sink_city_ships();
    if (match_) {
        // What's been destroyed, gone from our world too (so we move as the
        // server has us move).
        for (size_t i = 0; i < match_->destructibles.size(); ++i) {
            world_.set_destroyed(i, match_->destructibles[i] <= 0.0f);
        }
    }
    player_status_ = snapshot->you;

    std::map<uint32_t, std::deque<Sample>> seen;
    std::map<uint32_t, net::EntityState> cache;
    for (net::EntityState entity : snapshot->entities) {
        const bool known = fill_static(entity);
        if (const auto it = static_cache_.find(entity.id); it != static_cache_.end()) {
            cache[entity.id] = std::move(it->second);
        }
        if (entity.id == entity_) {
            if (!known) {
                // Our own strings haven't come yet: keep what we had.
                entity.name = self_.name;
                entity.appearance = self_.appearance;
                entity.weapon_model = self_.weapon_model;
                entity.anim_set = self_.anim_set;
                entity.combo = self_.combo;
                entity.saber = self_.saber;
                entity.worn = self_.worn;
            }
            reconcile(snapshot->last_input, entity, now);
            continue;
        }
        if (!known) {
            continue;  // not drawable until its strings arrive (a tick or two)
        }
        // Characters missing from the snapshot have left.
        auto& samples = seen[entity.id];
        if (auto it = history_.find(entity.id); it != history_.end()) {
            samples = std::move(it->second);
        }
        samples.push_back({snapshot->server_tick, std::move(entity)});
        while (samples.size() > 2 && samples[1].tick + 1 < render_tick_) {
            samples.pop_front();
        }
    }
    history_ = std::move(seen);
    // Entities out of this snapshot are forgotten; the server sends their
    // strings again when they're back.
    static_cache_ = std::move(cache);
}

bool GameClient::fill_static(net::EntityState& entity) {
    if (entity.has_static) {
        net::EntityState& cached = static_cache_[entity.id];
        cached.static_key = entity.static_key;
        cached.name = entity.name;
        cached.appearance = entity.appearance;
        cached.weapon_model = entity.weapon_model;
        cached.anim_set = entity.anim_set;
        cached.combo = entity.combo;
        cached.saber = entity.saber;
        cached.worn = entity.worn;
        return true;
    }
    const auto it = static_cache_.find(entity.id);
    if (it == static_cache_.end()) {
        return false;
    }
    // A changed key with no strings (they were lost): keep the old ones
    // until the new ones come.
    entity.name = it->second.name;
    entity.appearance = it->second.appearance;
    entity.weapon_model = it->second.weapon_model;
    entity.anim_set = it->second.anim_set;
    entity.combo = it->second.combo;
    entity.saber = it->second.saber;
    entity.worn = it->second.worn;
    entity.has_static = true;
    return true;
}

void GameClient::reconcile(uint32_t last_input, const net::EntityState& server, double now) {
    const MoveState& server_state = server.state;
    const uint8_t spawn_count = self_.spawn_count;
    const bool new_loadout =
        !spawned_ || server.team != self_.team || server.loadout != self_.loadout || server.species != self_.species;
    self_ = server;  // also picks the loadout the replay below predicts with
    if (new_loadout) {
        const Species sp = Species(std::min<size_t>(self_.species, species_count - 1));
        character_stats_ = stats_for(loadout(), sp, config_.base_stats);
    }
    if (!spawned_) {
        spawned_ = true;
        current_ = previous_ = server_state;
        next_tick_time_ = now;
        return;
    }
    if (seat_) {
        // Nothing predicted: where the server has it.
        if (server.spawn_count != spawn_count) {
            spawn_request_.reset();
        }
        pending_.clear();
        correction_ = {};
        previous_ = current_ = server_state;
        return;
    }
    // Drop acknowledged inputs, checking the prediction for the newest one.
    while (!pending_.empty() && pending_.front().input.sequence <= last_input) {
        const Pending& acked = pending_.front();
        if (acked.input.sequence == last_input) {
            const double error = (acked.result.position - server_state.position).length();
            // A respawn moves the character on purpose: not a misprediction.
            if (!(acked.result == server_state) && server.spawn_count == spawn_count) {
                ++stats_.corrections;
                stats_.max_correction = std::max(stats_.max_correction, error);
            }
            const double sample = now - acked.sent;
            stats_.rtt = stats_.rtt == 0 ? sample : lerp(stats_.rtt, sample, 0.1);
        }
        pending_.pop_front();
    }
    // Replay what the server hasn't simulated yet on top of its state.
    const double dt = 1 / tick_rate_;
    MoveState state = server_state;
    const Battlefield* field = config_.battlefield ? &*config_.battlefield : nullptr;
    const BodySize body = body_size(self_);  // (its walls as the server's: fit_move)
    std::vector<MoveBlocker> blockers;  // (vehicles, as the server's: vehicle_blockers)
    for (Pending& p : pending_) {
        if (self_.life != Life::waiting) {
            character_stats_.move.locked_structures = locked_structures_;
            if (state.vehicle < 0) vehicle_blockers(state.position, blockers);
            else blockers.clear();
            character_stats_.move.blockers = blockers;
            simulate_character(state, p.input, alive(), world_, loadout(), character_stats_, dt,
                               vehicle_classes(), field, &body);  // shots were drawn already
            character_stats_.move.locked_structures = {};
            character_stats_.move.blockers = {};
        }
        p.result = state;
    }
    if (server.spawn_count != spawn_count) {
        // Respawned: appear at the spawn point at once.
        spawn_request_.reset();
        correction_ = {};
        previous_ = current_ = state;
        return;
    }
    // Any jump this causes is eased in rather than shown at once.
    correction_ += current_.position - state.position;
    current_ = state;
}

void GameClient::tick(double now) {
    MoveInput input = next_input_;
    input.sequence = ++sequence_;
    input.view_tick = render_tick_;
    if (switch_asked_) {
        if (player_status_.switching_loadout >= 0) {
            switch_seen_ = true;
        } else if (switch_seen_ || input.sequence - switch_asked_at_ > uint32_t(tick_rate_ * 1.5)) {
            switch_asked_ = false;  // done, cut short by a hit, or never begun
        }
    }
    if (switch_asked_) {
        input = held_still(input);
    }
    // A channel (salvaging, harvesting, a task's: held_channel): held there, as the server holds us.
    if (self_.life == Life::alive && held_channel(specialist_.channel)) {
        input = held_still(input);
    }
    previous_ = current_;
    if (self_.life != Life::waiting) {
        const Battlefield* field = config_.battlefield ? &*config_.battlefield : nullptr;
        character_stats_.move.locked_structures = locked_structures_;
        // Landed ships and ground vehicles solid to us on foot (outside
        // towns), as the server has them.
        std::vector<MoveBlocker> blockers;
        if (current_.vehicle < 0) vehicle_blockers(current_.position, blockers);
        character_stats_.move.blockers = blockers;
        // (Our shots from our own body's eyes, as the server fires them: body_size.)
        const BodySize body = body_size(self_);
        auto shot = simulate_character(current_, input, alive(), world_, loadout(), character_stats_, 1 / tick_rate_,
                                       vehicle_classes(), field, &body);
        character_stats_.move.locked_structures = {};
        character_stats_.move.blockers = {};
        // A starfighter's aim assist: the craft the guns hold, sent to the
        // server with the input (it checks it), and our shot drawn bent.
        input.assist = assist_ = held_by_guns(input);
        if (shot) {
            shot->assist = assist_;
            assist(*shot);
            shots_.push_back(*shot);
        }
    } else {
        assist_ = 0;
    }
    pending_.push_back({input, current_, now});
    while (pending_.size() > max_pending) {
        pending_.pop_front();
    }
    ++stats_.ticks;

    net::InputBatch batch;
    const size_t first = pending_.size() > net::max_batched_inputs ? pending_.size() - net::max_batched_inputs : 0;
    for (size_t i = first; i < pending_.size(); ++i) {
        batch.inputs.push_back(pending_[i].input);
    }
    batch.snapshot_ack = snapshot_ack_;
    link_.send(config_.server, net::encode(batch));
}

void GameClient::advance_clocks(double now) {
    const double elapsed = last_update_ < 0 ? 0 : now - last_update_;
    last_update_ = now;
    correction_ = correction_ * std::exp(-config_.smoothing * elapsed);
    if (latest_tick_ == 0) {
        return;
    }
    // The remote clock runs at the tick rate and is steered toward
    // `interpolation_delay` behind the newest snapshot. Between snapshots the
    // target runs on, but never past the newest: when the server falls behind
    // (a hitch) the clock would overshoot, then be pulled back, and everyone
    // shown would run ahead and snap back along their path.
    const double before = render_tick_;
    render_tick_ += elapsed * tick_rate_;
    const double delay = config_.interpolation_delay * tick_rate_;
    const double target = latest_tick_ + std::min((now - latest_tick_time_) * tick_rate_, delay) - delay;
    const double error = target - render_tick_;
    const double next = std::abs(error) > 10 ? target : render_tick_ + error * std::min(1.0, 2 * elapsed);
    // Ahead of it, the clock waits rather than going back (unless it's far
    // out, a second or more: then it jumps).
    render_tick_ = error < -tick_rate_ ? target : std::max(before, next);
}

MoveState GameClient::presented() const {
    const double dt = 1 / tick_rate_;
    const double t = std::clamp(1 - (next_tick_time_ - last_update_) / dt, 0.0, 1.0);
    MoveState state = lerp_state(previous_, current_, t);
    state.position += correction_;
    return state;
}

std::optional<Vec3> GameClient::drawn_position(uint32_t entity) const {
    // As remotes() has it: between the samples around the render time.
    const auto found = history_.find(entity);
    if (found == history_.end() || found->second.empty()) return std::nullopt;
    const std::deque<Sample>& samples = found->second;
    if (render_tick_ <= samples.front().tick) return samples.front().entity.state.position;
    for (size_t i = 0; i + 1 < samples.size(); ++i) {
        const Sample& a = samples[i];
        const Sample& b = samples[i + 1];
        if (render_tick_ >= a.tick && render_tick_ <= b.tick) {
            if (a.entity.spawn_count != b.entity.spawn_count) return a.entity.state.position;
            const double t = (render_tick_ - a.tick) / double(b.tick - a.tick);
            return a.entity.state.position + (b.entity.state.position - a.entity.state.position) * t;
        }
    }
    return samples.back().entity.state.position;
}

uint32_t GameClient::held_by_guns(const MoveInput& input) const {
    // Wherever a starfighter flies (a space battle, a ground battle's or a
    // city battle's skies: the owner, 2026-12-29), at a craft in the air only.
    const Battlefield* field = config_.battlefield ? &*config_.battlefield : nullptr;
    if (!aim_assist_ || !alive() || current_.seat != 0) return 0;
    const auto classes = vehicle_classes();
    if (current_.vehicle < 0 || size_t(current_.vehicle) >= classes.size()) return 0;
    const VehicleClass& ship = classes[size_t(current_.vehicle)];
    const WeaponDef* guns = weapon_in_slot(ship.loadout, 0);
    if (ship.kind != VehicleKind::flyer || guns == nullptr || guns->projectile != Projectile::bolt ||
        guns->auto_aim_size <= 0 || guns->bolt_speed <= 0) {
        return 0;
    }
    const auto [yaw, pitch] = vehicle_aim(current_, input, ship);
    // Enemy ships where they're drawn: a flown one where its pilot is shown
    // (the server rewinds to that), an empty one where it was last sent.
    std::vector<AssistTarget> targets;
    for (const net::VehicleState& v : vehicles_) {
        if (!v.alive || v.vehicle >= classes.size() || v.driver == entity_ ||
            !airborne_craft(classes[v.vehicle], (v.flags & net::VehicleState::flag_grounded) != 0)) {
            continue;
        }
        if (field != nullptr) {
            // A battle's: an enemy side's, held by a side.
            if (field->allied(self_.team, v.team) || (v.team < 0 && v.driver == 0)) continue;
        } else {
            // The open world's (a city battle's): flown by a pilot flagged
            // for another side than ours (as the server's pvp_allowed).
            if (v.driver == 0 || player_status_.pvp_side < 0) continue;
            const auto drawn = history_.find(v.driver);
            if (drawn == history_.end() || drawn->second.empty()) continue;
            const int8_t side = drawn->second.back().entity.pvp_side;
            if (side < 0 || side == player_status_.pvp_side) continue;
        }
        const VehicleClass& cls = classes[v.vehicle];
        const Vec3 at = v.driver != 0 ? drawn_position(v.driver).value_or(v.position) : v.position;
        targets.push_back({v.id, at + vehicle_middle(cls), v.velocity, vehicle_radius(cls)});
    }
    return pick_assist(vehicle_muzzle(current_, ship), aim_direction(yaw, pitch), targets, guns->auto_aim_size,
                       guns->bolt_speed, guns->bolt_speed * guns->bolt_life, player_status_.target);
}

void GameClient::assist(Shot& shot) const {
    if (shot.assist == 0 || shot.directions.empty()) return;
    const auto classes = vehicle_classes();
    if (current_.vehicle < 0 || size_t(current_.vehicle) >= classes.size()) return;
    const WeaponDef* weapon = weapon_in_slot(classes[size_t(current_.vehicle)].loadout, int(shot.weapon));
    if (weapon == nullptr || weapon->projectile != Projectile::bolt || weapon->auto_aim_size <= 0) return;
    for (const net::VehicleState& v : vehicles_) {
        if (v.id != shot.assist || v.vehicle >= classes.size()) continue;
        const VehicleClass& cls = classes[v.vehicle];
        const Vec3 at = v.driver != 0 ? drawn_position(v.driver).value_or(v.position) : v.position;
        if (const auto way = lead_direction(shot.origin, at + vehicle_middle(cls), v.velocity, weapon->bolt_speed,
                                            weapon->bolt_gravity * character_stats_.move.gravity)) {
            for (Vec3& d : shot.directions) d = *way;
        }
        return;
    }
}

std::vector<GameClient::Remote> GameClient::remotes() const {
    std::vector<Remote> out;
    for (const auto& [id, samples] : history_) {
        if (samples.empty()) {
            continue;
        }
        // Between the two samples around the render time; held at the ends.
        // Across a respawn, jump rather than glide.
        const Sample* shown = &samples.back();
        MoveState state = shown->entity.state;
        if (render_tick_ <= samples.front().tick) {
            shown = &samples.front();
            state = shown->entity.state;
        }
        for (size_t i = 0; i + 1 < samples.size(); ++i) {
            const Sample& a = samples[i];
            const Sample& b = samples[i + 1];
            if (render_tick_ >= a.tick && render_tick_ <= b.tick) {
                shown = &a;
                state = a.entity.spawn_count == b.entity.spawn_count
                            ? lerp_state(a.entity.state, b.entity.state,
                                         (render_tick_ - a.tick) / double(b.tick - a.tick))
                            : a.entity.state;
                break;
            }
        }
        Remote remote = shown->entity;
        remote.id = id;
        remote.state = state;
        out.push_back(remote);
    }
    return out;
}

ClientSession::ClientSession(net::Link& link, const World& world, ClientConfig config, BattlefieldFinder battlefields,
                             WorldFinder worlds, PlanetFinder planets, std::string home_planet)
    : link_(link), world_(world), config_(std::move(config)), battlefields_(std::move(battlefields)),
      worlds_(std::move(worlds)), planets_(std::move(planets)), home_planet_(std::move(home_planet)) {
    if (!config_.find_battlefield) config_.find_battlefield = battlefields_;  // (a city battle's ships' space maps)
    if (config_.planet.empty()) config_.planet = home_planet_;  // (its towns: ClientConfig::town_areas)
    client_ = std::make_unique<GameClient>(link_, world_, config_);
}

void ClientSession::update(double now) {
    if (client_->status() == GameClient::Status::transferring) {
        const net::Transfer transfer = *client_->transfer();
        client_->disconnect();
        ClientConfig next = config_;
        next.server = {transfer.address != 0 ? transfer.address : client_->config().server.address, transfer.port};
        next.ticket = transfer.ticket;
        next.battlefield.reset();
        error_.clear();
        if (!transfer.battlefield.empty()) {
            next.battlefield = battlefields_ ? battlefields_(transfer.battlefield) : std::nullopt;
            if (!next.battlefield) {
                error_ = "no battlefield file named " + transfer.battlefield;
            }
        }
        std::shared_ptr<const World> world;
        if (error_.empty() && next.battlefield && worlds_) {
            try {
                world = worlds_(*next.battlefield);
            } catch (const std::exception& e) {
                error_ = "can't load the world of " + transfer.battlefield + ": " + e.what();
            }
        }
        // Another planet's hub (Stage 13): its world, loaded once.
        std::string planet;
        if (error_.empty() && !next.battlefield && !transfer.planet.empty() && transfer.planet != home_planet_) {
            planet = transfer.planet;
            auto& cached = planet_worlds_[planet];
            if (!cached && planets_) {
                try {
                    cached = planets_(planet);
                } catch (const std::exception& e) {
                    error_ = "can't load the planet " + planet + ": " + e.what();
                }
            }
            if (error_.empty() && !cached) {
                error_ = "no planet named " + planet;
            }
            world = cached;
        }
        if (error_.empty()) {
            if (!next.battlefield) {
                planet_ = planet;  // a battle leaves it: its hub sends us back to its planet
                next.planet = planet.empty() ? home_planet_ : planet;  // (its towns)
            }
            client_ = std::make_unique<GameClient>(link_, world ? *world : world_, next);
            battle_world_ = std::move(world);  // after: the old client referred to the old one
            ++generation_;
            // It says hello on the next update: whoever draws the world can
            // load it first (seconds, maybe) without the new server timing
            // us out.
            return;
        }
    }
    client_->update(now);
}

} // namespace swbfo::core
