#include "swbfo_net.h"
#include "swbfo_store.h"

#include <exception>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <string>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include "swbfo/core/awards.h"
#include "swbfo/core/bot_roster.h"
#include "swbfo/core/melee_combo.h"
#include "swbfo/core/npc_special.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest_looks.h"
#include "swbfo/core/roulette.h"
#include "swbfo/core/sabacc.h"
#include "swbfo/core/slots.h"
#include "swbfo/core/species.h"
#include "swbfo/core/specialist.h"

namespace swbfo::godot_bindings {

namespace {

std::string to_std(const godot::String& text) {
    return text.utf8().get_data();
}

godot::Vector3 to_godot(core::Vec3 v) {
    return {v.x, v.y, v.z};
}

godot::Dictionary to_dictionary(const core::MoveState& state) {
    godot::Dictionary out;
    out["position"] = to_godot(state.position);
    out["velocity"] = to_godot(state.velocity);
    out["yaw"] = double(state.yaw);
    out["pitch"] = double(state.pitch);
    out["grounded"] = state.grounded;
    out["energy"] = state.energy;
    out["force"] = state.force;  // the Force pool (docs/JEDI.md, J4)
    out["sprinting"] = state.sprinting;
    out["crouched"] = state.crouched;
    out["roll"] = double(state.roll);          // seconds of rolling left (0: not rolling)
    out["roll_yaw"] = double(state.roll_yaw);  // the way it rolls
    out["slide"] = double(state.slide);        // seconds of sliding left (a perk's; others': 1 while sliding)
    out["blocking"] = state.blocking;
    out["stowed"] = state.stowed;              // its weapon put away
    out["jetting"] = state.jetting;            // its jetpack burning (its flame and engine)
    out["scanner"] = int64_t(state.scanner);   // the resource scanner in hand: 0 away, else 1 + its mode
    out["stagger"] = double(state.stagger);
    out["vehicle"] = int64_t(state.vehicle);    // the vehicle class it rides in; -1 on foot
    out["seat"] = int64_t(state.seat);          // 0 driving; 1.. a gunner's seat
    const core::CombatState& c = state.combat;
    out["weapon"] = int64_t(c.weapon);
    out["rounds"] = int64_t(c.weapons[c.weapon].rounds);
    out["reserve"] = int64_t(c.weapons[c.weapon].reserve);
    const core::WeaponState& grenades = c.weapons[core::secondary_slot];
    out["grenades"] = int64_t(grenades.rounds + std::max<int>(0, grenades.reserve));
    out["heat"] = double(c.weapons[c.weapon].heat);
    out["overheated"] = c.weapons[c.weapon].overheated;
    out["reloading"] = c.reload > 0;
    out["reload"] = c.reload;  // seconds of it left
    // Every slot's (a vehicle's two weapons both on the HUD at once), with
    // its own refire left (each of a vehicle's weapons has its own timer: the
    // held one's in the combat state, the other's in its slot).
    godot::Array slots;
    for (size_t i = 0; i < c.weapons.size(); ++i) {
        const core::WeaponState& w = c.weapons[i];
        godot::Dictionary slot;
        slot["rounds"] = int64_t(w.rounds);
        slot["reserve"] = int64_t(w.reserve);
        slot["heat"] = double(w.heat);
        slot["cooldown"] = i == c.weapon ? c.cooldown : double(w.cooldown);
        slots.push_back(slot);
    }
    out["slots"] = slots;
    return out;
}

const char* life_name(core::Life life) {
    switch (life) {
    case core::Life::waiting:
        return "waiting";
    case core::Life::alive:
        return "alive";
    case core::Life::dead:
        return "dead";
    }
    return "";
}

// What snapshots say about an entity, besides its state.
void describe(godot::Dictionary& out, const core::net::EntityState& entity) {
    out["health"] = double(entity.health);
    out["max_health"] = double(entity.max_health);
    out["shield"] = double(entity.shield);
    out["max_shield"] = double(entity.max_shield);
    out["alive"] = entity.alive();
    out["life"] = life_name(entity.life);
    out["team"] = int64_t(entity.team);
    out["loadout"] = int64_t(entity.loadout);
    out["kills"] = int64_t(entity.kills);
    out["deaths"] = int64_t(entity.deaths);
    out["captures"] = int64_t(entity.captures);
    out["look"] = int64_t(entity.look);  // 0: a player; else get_looks()[look - 1]
    out["pose"] = int64_t(entity.pose);  // 0 on their feet, 1 sitting, 2 attacking
    out["actor_kind"] = int64_t(entity.actor_kind);  // 0 player/bot, 1 citizen, 2 creature, 3 bandit
    out["passive"] = entity.passive;
    out["quiet"] = entity.quiet;
    out["gm"] = entity.gm;  // a Game Master character (docs/GM.md)
    out["elite"] = entity.elite;  // a miniboss (make_minibosses): its name in gold
    out["bot"] = entity.bot;  // a bot (a hub's or a match's), not a real player (actor_kind 0): no name tag
    out["pvp_side"] = int64_t(entity.pvp_side);  // the open world's PvP flag (docs/CITY_BATTLES.md): 0..3, -1 none
    out["colors"] = int64_t(entity.colors);  // 0: the look's own colors; else a seed to vary them by
    out["scale"] = double(entity.scale) / 100.0;  // its drawn size (a Tactical Strain companion's smaller)
    out["species"] = godot::String::utf8(core::species_def(core::Species(entity.species)).id.c_str());
    out["gender"] = godot::String::utf8(entity.gender == 1 ? "female" : "male");
    out["level"] = int64_t(entity.level);  // an open-world foe's combat level; 0: none
    out["name"] = godot::String::utf8(entity.name.c_str());
    out["appearance"] = godot::String::utf8(entity.appearance.c_str());
    out["worn"] = godot::String::utf8(entity.worn.c_str());
}

godot::Color to_color(const std::array<double, 4>& c) {
    return godot::Color(float(c[0]), float(c[1]), float(c[2]), float(c[3]));
}

// A city battle's spectator (bug report 56): drawn as a ghost, its shots
// faint and quiet.
bool ghost_of(const core::GameClient& client, uint32_t entity) {
    const std::vector<uint32_t>& ghosts = client.field().spectators;
    return entity != 0 && std::find(ghosts.begin(), ghosts.end(), entity) != ghosts.end();
}

void add_bolt_look(godot::Dictionary& entry, const core::WeaponDef& w) {
    entry["color"] = to_color(w.bolt_color);
    entry["length"] = w.bolt_length;
    entry["width"] = w.bolt_width;
    entry["texture"] = godot::String::utf8(w.bolt_texture.c_str());
    entry["glow_length"] = w.glow_length;
    entry["blur_length"] = w.blur_length;
    entry["light_color"] = to_color(w.light_color);
    entry["light_radius"] = w.light_radius;
    entry["model"] = godot::String::utf8(w.ordnance_model.c_str());
    entry["trail_effect"] = godot::String::utf8(w.trail_effect.c_str());
    entry["muzzle_flash"] = godot::String::utf8(w.muzzle_flash.c_str());
    entry["flash_color"] = to_color(w.flash_color);
    entry["flash_length"] = w.flash_length;
    entry["flash_light_color"] = to_color(w.flash_light_color);
    entry["flash_light_radius"] = w.flash_light_radius;
    entry["flash_light_duration"] = w.flash_light_duration;
    entry["fire_sound"] = godot::String::utf8(w.fire_sound.c_str());
    // A beam (bug report 168): drawn from its gun to what it hits, for
    // beam_time seconds, as far as beam_reach.
    entry["beam_time"] = w.beam_time;
    entry["beam_reach"] = w.bolt_speed * w.bolt_life;
    entry["ordnance_sound"] = godot::String::utf8(w.ordnance_sound.c_str());
    entry["bounce_sound"] = godot::String::utf8(w.bounce_sound.c_str());
    // What fired it, for how its soldier moves (a throw, a placing, a shot)
    // and what's in hand meanwhile.
    entry["archetype"] = godot::String::utf8(w.archetype.c_str());
    entry["held_model"] = godot::String::utf8(w.model.c_str());
}

godot::Error load_battlefield_file(std::optional<core::Battlefield>& battlefield, const godot::String& path) {
    try {
        battlefield = core::load_battlefield(to_std(path));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_battlefield: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error load_loadout_file(core::Loadout& loadout, const godot::String& path) {
    try {
        loadout = core::load_loadout(to_std(path));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_loadout: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

// Loads a building for SwbfoClient/SwbfoServer.add_building.
godot::Error load_building(std::vector<std::pair<core::BuildingCollision, core::Placement>>& buildings,
                           const godot::String& path, const godot::Vector3& position, double yaw_degrees) {
    try {
        buildings.emplace_back(core::load_building_collision(to_std(path)),
                               core::placement_from_galaxies(position.x, position.y, position.z, yaw_degrees));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("add_building: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

// The world on a bake: its terrain, the map collision next to it (a
// Battlefront map's props), and placed buildings.
std::unique_ptr<core::World> make_world(const core::Heightfield& ground, const std::string& bake,
                                        const std::vector<std::pair<core::BuildingCollision, core::Placement>>& buildings) {
    auto world = std::make_unique<core::World>(ground);
    world->add_map_collision_of(bake);
    for (const auto& [collision, placement] : buildings) {
        world->add_building(collision, placement);
    }
    return world;
}

double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

} // namespace

double SwbfoClient::now() const {
    return seconds_since(start_time_);
}

const std::optional<core::Battlefield>& SwbfoClient::battlefield() const {
    return client() ? client()->config().battlefield : battlefield_;
}

const core::Loadout& SwbfoClient::loadout() const {
    return client() ? client()->loadout() : loadout_;
}

const core::Loadout& SwbfoClient::loadout_of(int team, int index) const {
    if (battlefield() && team >= 0 && (team < 2 || (team == core::natives_team && battlefield()->natives))) {
        const auto& loadouts = battlefield()->team(team).loadouts;
        return loadouts[std::min<size_t>(size_t(index), loadouts.size() - 1)];
    }
    return loadout_;
}

godot::Error SwbfoClient::set_battlefield(const godot::String& path) {
    ++step_;
    ++remotes_epoch_;
    bolt_looks_.clear();
    return load_battlefield_file(battlefield_, path);
}

godot::Array vehicle_class_dicts(std::span<const core::VehicleClass> classes);

godot::Error SwbfoClient::set_world_vehicles(const godot::String& dir) {
    try {
        world_vehicles_ = core::load_vehicle_classes(to_std(dir));
        // Then the ships flown from the starports' pads, as the server has
        // them (docs/CITY_BATTLES.md, Part 3): game/imported_assets/vehicles.
        for (core::VehicleClass& ship : core::load_world_ships(core::world_ships_dir(to_std(dir)))) {
            world_vehicles_.push_back(std::move(ship));
        }
        // And the ground vehicles a city battle's posts give (Part 4).
        for (core::VehicleClass& ground : core::load_world_ground_vehicles(core::world_ships_dir(to_std(dir)))) {
            world_vehicles_.push_back(std::move(ground));
        }
        // And the guns aboard a big town's capital ships (Part 6).
        for (core::VehicleClass& turret : core::load_world_turrets(core::world_ships_dir(to_std(dir)))) {
            world_vehicles_.push_back(std::move(turret));
        }
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_world_vehicles: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoClient::set_town_areas(const godot::String& galaxy, const godot::String& hub) {
    try {
        auto areas = std::make_shared<std::map<std::string, std::vector<core::GroundCircle>>>();
        if (!galaxy.is_empty()) *areas = core::load_galaxy_town_areas(to_std(galaxy));
        // (Under the key "": our planet at start, whatever its bake; start() files it.)
        if (!hub.is_empty()) (*areas)[""] = core::load_hub_town_areas(to_std(hub));
        town_areas_ = std::move(areas);
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_town_areas: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Array SwbfoClient::get_vehicle_classes() const {
    return vehicle_class_dicts(client() ? client()->vehicle_classes()
                                        : std::span<const core::VehicleClass>(world_vehicles_));
}

godot::PackedStringArray SwbfoClient::get_vehicle_labels() const {
    godot::PackedStringArray out;
    for (const core::VehicleClass& v :
         client() ? client()->vehicle_classes() : std::span<const core::VehicleClass>(world_vehicles_)) {
        out.push_back(godot::String::utf8(v.label.c_str()));
    }
    return out;
}

void SwbfoClient::set_bot(bool enabled) {
    if (!enabled) {
        bot_.reset();
    } else if (!bot_) {
        bot_ = std::make_unique<core::Bot>(uint64_t(start_time_.time_since_epoch().count()));
        bot_->set_navigation(navigation_);
    }
}

void SwbfoClient::request_spawn(int64_t loadout, int64_t post) {
    if (client()) {
        client()->request_spawn(int(loadout), int(post));
    }
}

void SwbfoClient::set_battlefield_dir(const godot::String& path) {
    battlefield_dir_ = to_std(path);
}

void SwbfoClient::set_join_token(const godot::String& token) {
    join_token_ = to_std(token);
}

void SwbfoClient::set_character_look(const godot::String& species, const godot::String& gender,
                                     const godot::String& appearance) {
    species_ = to_std(species);
    gender_ = to_std(gender);
    appearance_ = to_std(appearance);
}

void SwbfoClient::set_game_master(bool gm) {
    gm_ = gm;
}

void SwbfoClient::set_fresh_character(bool fresh) {
    fresh_ = fresh;
}

int64_t SwbfoClient::get_generation() const {
    return session_ ? session_->generation() : 0;
}

godot::String SwbfoClient::get_session_error() const {
    return session_ ? godot::String::utf8(session_->error().c_str()) : godot::String();
}

godot::Array SwbfoClient::get_recruiters() const {
    godot::Array out;
    if (client()) {
        for (const core::net::Recruiter& r : client()->recruiters()) {
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(r.name.c_str());
            entry["position"] = to_godot(r.position);
            entry["radius"] = r.radius;
            // Stage 11: which battles it queues for.
            entry["kind"] = r.kind == core::net::Recruiter::space  ? "space"
                            : r.kind == core::net::Recruiter::both ? "both"
                                                                    : "ground";
            out.push_back(entry);
        }
    }
    return out;
}

godot::PackedStringArray SwbfoClient::get_factions() const {
    godot::PackedStringArray out;
    if (client()) {
        for (const std::string& name : client()->factions()) {
            out.push_back(godot::String::utf8(name.c_str()));
        }
    }
    return out;
}

void SwbfoClient::queue(int64_t team, const godot::String& mode, const godot::String& battlefield) {
    if (client()) {
        // Stage 11: the game mode by id ("conquest", "ctf", "1flag", "deathmatch"),
        // or "any".
        uint8_t wanted = 0;
        const std::string id = mode.utf8().get_data();
        if (id == "any") {
            wanted = core::net::QueueRequest::any_mode;
        } else if (const auto parsed = core::parse_game_mode(id)) {
            wanted = uint8_t(*parsed);
        }
        client()->queue(int(team), wanted, battlefield.utf8().get_data());
    }
}

// An admin's client: the hub's battlefields its terminals can pick from
// ([{id, name, era (0 Galactic Civil War, 1 Clone Wars), space, modes: [mode
// ids]}]); anyone else's: none.
godot::Array SwbfoClient::get_battle_choices() const {
    godot::Array out;
    if (client()) {
        for (const core::net::BattleChoice& b : client()->battles()) {
            godot::Dictionary entry;
            entry["id"] = godot::String::utf8(b.id.c_str());
            entry["name"] = godot::String::utf8(b.name.c_str());
            entry["era"] = int64_t(b.sides);
            entry["space"] = b.space;
            godot::PackedStringArray modes;
            for (const uint8_t m : b.modes) {
                modes.push_back(godot::String::utf8(std::string(core::game_mode_id(core::GameMode(m))).c_str()));
            }
            entry["modes"] = modes;
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_game_modes() const {
    godot::Array out;
    for (size_t i = 0; i < core::game_mode_count; ++i) {
        if (!core::known_game_mode(uint8_t(i))) continue;  // (5, XL's, retired)
        godot::Dictionary entry;
        entry["id"] = godot::String::utf8(std::string(core::game_mode_id(core::GameMode(i))).c_str());
        entry["name"] = godot::String::utf8(std::string(core::game_mode_name(core::GameMode(i))).c_str());
        out.push_back(entry);
    }
    return out;
}

// Admin report 258: the own-state getters, each built once a step.
godot::Dictionary SwbfoClient::from_cache(OwnCache& cache, godot::Dictionary (SwbfoClient::*build)() const) const {
    if (!getter_cache_ || !client()) {
        return (this->*build)();
    }
    if (cache.step != step_ || cache.session != session_.get()) {
        cache.value = (this->*build)();
        cache.value.make_read_only();  // (shared by every caller this step: duplicate() to change one)
        cache.step = step_;
        cache.session = session_.get();
    }
    return cache.value;
}

godot::Dictionary SwbfoClient::get_presented() const {
    return from_cache(presented_cache_, &SwbfoClient::build_presented);
}

godot::Dictionary SwbfoClient::get_player_status() const {
    return from_cache(status_cache_, &SwbfoClient::build_player_status);
}

godot::Dictionary SwbfoClient::get_field() const {
    return from_cache(field_cache_, &SwbfoClient::build_field);
}

godot::Dictionary SwbfoClient::get_match() const {
    return from_cache(match_cache_, &SwbfoClient::build_match);
}

void SwbfoClient::set_getter_cache(bool on) {
    getter_cache_ = on;
    ++step_;
}

godot::Dictionary SwbfoClient::build_player_status() const {
    godot::Dictionary out;
    if (client()) {
        const core::net::PlayerStatus& status = client()->player_status();
        out["queue"] = status.queue == core::net::PlayerStatus::queued ? "queued" : "none";
        out["team"] = int64_t(status.team);
        out["in_queue"] = int64_t(status.in_queue);
        out["starts_in"] = double(status.starts_in);
        out["battlefield"] = godot::String::utf8(status.battlefield.c_str());
        out["notice_id"] = int64_t(status.notice_id);
        out["notice"] = godot::String::utf8(status.notice.c_str());
        out["credits"] = int64_t(status.credits);
        out["faction_points"] = int64_t(status.faction_points);
        out["experience"] = int64_t(status.experience);
        out["active_loadout"] = int64_t(status.active_loadout);
        out["switching_loadout"] = int64_t(status.switching_loadout);
        out["switch_progress"] = double(status.switch_progress);
        out["extract_progress"] = double(status.extract_progress);
        // The ground the last extraction worked out: its site and how far off the next must be (m; 0: none yet).
        out["extract_site_x"] = double(status.extract_site_x);
        out["extract_site_z"] = double(status.extract_site_z);
        out["extract_spacing"] = double(status.extract_spacing);
        out["forage_spacing"] = double(status.forage_spacing);
        out["combat_level"] = int64_t(status.combat_level);
        // Against NPCs: damage dealt times this, taken divided by it (combat_level_bonus).
        out["npc_bonus"] = swbfo::core::combat_level_bonus(int(status.combat_level));
        out["inventory_rev"] = int64_t(status.inventory_rev);
        out["tactical_next"] = int64_t(status.tactical_next);
        out["target"] = int64_t(status.target);
        out["missile_target"] = int64_t(status.missile_target);
        out["missile_lock"] = double(status.missile_lock);
        out["incoming_missile"] = double(status.incoming_missile);  // m; -1: none
        out["admin"] = status.admin;  // an admin account's character (docs/GM.md)
        out["gm"] = status.gm;        // a Game Master character
        // PvP (docs/CITY_BATTLES.md): the side flagged for (0 Rebellion, 1
        // Empire, 2 Republic, 3 Separatists; -1 none), how (0 none, 1 a
        // quartermaster's, 2 a battle's), seconds to a pending unflag and to
        // a battle flag's end (0: none), and seconds left to pick a side in
        // a city battle (-1: not asked).
        out["pvp_side"] = int64_t(status.pvp_side);
        out["pvp_kind"] = int64_t(status.pvp_kind);
        out["unflag_in"] = int64_t(status.unflag_in);
        out["battle_flag_in"] = int64_t(status.battle_flag_in);
        out["pick_in"] = double(status.pick_in);
        // A live city battle's fighter (bug report 209): loadouts change
        // only on the spawn screen, the open world's switch refused.
        out["city_fighter"] = status.city_fighter;
        // Watching a city battle (bug report 56): its side out, or no
        // reinforcement left for them (bug report 94).
        out["spectating"] = ghost_of(*client(), uint32_t(client()->entity_id()));
        out["assist_target"] = int64_t(client()->assist_target());  // the ship the guns' aim assist holds
    }
    return out;
}

godot::Array SwbfoClient::get_quartermasters() const {
    godot::Array out;
    if (client()) {
        for (const core::net::Quartermaster& q : client()->quartermasters()) {
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(q.name.c_str());
            entry["faction"] = godot::String::utf8(q.faction.c_str());
            entry["town"] = godot::String::utf8(q.town.c_str());  // a city quartermaster's (else empty)
            entry["town_name"] = godot::String::utf8(q.town_name.c_str());
            entry["position"] = to_godot(q.position);
            entry["radius"] = q.radius;
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_vendors() const {
    godot::Array out;
    if (client()) {
        // The Force's trainer (docs/JEDI.md) is no trainer to one the Force
        // isn't open to (no pool yet): no star, no Train, no profession shown;
        // the user's rule, 2026-12-16. (He stands there all the same.)
        const bool force_open = client()->character_stats().move.max_force > 0;
        PlacesList& kept = vendors_list_;
        if (kept.client == client() && kept.version == client()->places_version() && kept.flag == force_open) {
            return kept.list.duplicate();
        }
        for (const core::net::Vendor& v : client()->vendors()) {
            if (v.kind == "trainer" && v.detail == "force" && !force_open) continue;
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(v.name.c_str());
            entry["kind"] = godot::String::utf8(v.kind.c_str());
            entry["position"] = to_godot(v.position);
            entry["radius"] = v.radius;
            entry["detail"] = godot::String::utf8(v.detail.c_str());
            out.push_back(entry);
        }
        kept = {client(), client()->places_version(), force_open, out.duplicate()};
    }
    return out;
}

const std::vector<core::GameClient::Remote>* SwbfoClient::owners_once(
    std::optional<std::vector<core::GameClient::Remote>>& made) const {
    if (!shot_owners_once_ || !client()) return nullptr;
    if (!made) made = client()->remotes();
    return &*made;
}

const core::Loadout& SwbfoClient::weapons_of(uint32_t entity,
                                             const std::vector<core::GameClient::Remote>* remotes) const {
    const auto classes = client() ? client()->vehicle_classes() : std::span<const core::VehicleClass>{};
    // Riding: the seat's guns (the driver's are the vehicle's own).
    const auto ridden = [&](const core::MoveState& state) -> const core::Loadout* {
        if (state.vehicle < 0 || size_t(state.vehicle) >= classes.size()) return nullptr;
        const core::VehicleClass& vehicle = classes[size_t(state.vehicle)];
        const core::VehicleSeat* seat = core::vehicle_seat(vehicle, state.seat);
        return seat ? &seat->loadout : &vehicle.loadout;
    };
    if (client() && entity == uint32_t(client()->entity_id())) {
        const core::Loadout* riding = ridden(client()->predicted());
        return riding ? *riding : loadout();
    }
    if (client()) {
        std::vector<core::GameClient::Remote> made;
        if (remotes == nullptr) {
            made = client()->remotes();
            remotes = &made;
        }
        for (const auto& remote : *remotes) {
            if (remote.id == entity) {
                if (const core::Loadout* riding = ridden(remote.state)) {
                    return *riding;
                }
                return loadout_of(remote.team, remote.loadout);
            }
        }
    }
    return loadout_of(-1, 0);
}

godot::Array SwbfoClient::get_vehicles() const {
    godot::Array out;
    if (client()) {
        for (const core::net::VehicleState& v : client()->vehicles()) {
            godot::Dictionary entry;
            entry["id"] = int64_t(v.id);
            entry["vehicle"] = int64_t(v.vehicle);
            entry["position"] = to_godot(v.position);
            entry["velocity"] = to_godot(v.velocity);
            entry["yaw"] = double(v.yaw);
            entry["pitch"] = double(v.pitch);
            entry["health"] = double(v.health);
            entry["max_health"] = double(v.max_health);
            entry["driver"] = int64_t(v.driver);
            entry["team"] = int64_t(v.team);
            entry["alive"] = v.alive;
            entry["bank"] = double(v.bank);
            entry["grounded"] = (v.flags & core::net::VehicleState::flag_grounded) != 0;
            entry["mobile_spawn"] = (v.flags & core::net::VehicleState::flag_mobile_spawn) != 0;
            godot::Array gunners;
            for (const uint32_t g : v.gunners) {
                gunners.push_back(int64_t(g));
            }
            entry["gunners"] = gunners;
            entry["owner"] = int64_t(v.owner);  // whose it is: in the world, or a ship summoned in a match (0: anyone's)
            entry["shield"] = double(v.shield);  // a ship's shield (docs/SHIPS.md; max 0: none)
            entry["max_shield"] = double(v.max_shield);
            entry["towing"] = int64_t(v.towing);  // Stage 11: the walker its tow cable holds (0: none)
            entry["tow_wraps"] = double(v.tow_wraps);
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_targets() const {
    godot::Array out;
    if (client()) {
        for (const core::net::TargetState& t : client()->targets()) {
            godot::Dictionary entry;
            entry["id"] = int64_t(t.id);
            entry["name"] = godot::String::utf8(t.name.c_str());
            entry["position"] = to_godot(t.position);
            entry["health"] = double(t.health);
            entry["max_health"] = double(t.max_health);
            entry["alive"] = t.alive;
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_corpses() const {
    godot::Array out;
    if (client()) {
        for (const core::net::CorpseLootState& c : client()->corpses()) {
            godot::Dictionary entry;
            entry["entity_id"] = int64_t(c.entity_id);
            entry["name"] = godot::String::utf8(c.name.c_str());
            entry["position"] = to_godot(c.position);
            // What it leaves besides loot: 0 nothing (a humanoid), 1 hide/meat/bone (Foraging), 2 a droid's salvage (Salvaging).
            entry["remains"] = int64_t(c.remains);
            godot::Array items;
            for (const core::net::LootItemEntry& it : c.items) {
                godot::Dictionary idict;
                idict["slot"] = int64_t(it.slot);
                idict["def_id"] = godot::String::utf8(it.def_id.c_str());
                idict["grade"] = int64_t(it.grade);
                idict["mark"] = int64_t(it.mark);
                idict["sockets"] = int64_t(it.sockets);  // (docs/AUGMENTS.md)
                items.push_back(idict);
            }
            entry["items"] = items;
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_inventory() const {
    godot::Array out;
    if (client()) {
        for (const core::ItemInstance& inst : client()->items()) {
            godot::Dictionary entry;
            entry["id"] = int64_t(inst.id);
            entry["owner_id"] = int64_t(inst.owner_id);
            entry["def_id"] = godot::String::utf8(inst.def_id.c_str());
            entry["grade"] = int64_t(inst.grade);
            entry["mark"] = int64_t(inst.mark);
            entry["quantity"] = int64_t(inst.quantity);
            entry["custom_name"] = godot::String::utf8(inst.custom_name.c_str());
            entry["color_json"] = godot::String::utf8(inst.color_json.c_str());
            out.push_back(entry);
        }
    }
    return out;
}

godot::Dictionary SwbfoClient::get_reputation() const {
    godot::Dictionary out;
    if (client()) {
        for (const std::string_view pf : core::playable_factions) {
            out[godot::String::utf8(pf.data(), int(pf.size()))] = int64_t(0);
        }
        for (const auto& [faction, rep] : client()->reputation()) {
            out[godot::String::utf8(faction.c_str())] = int64_t(rep);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_character_loadouts() const {
    godot::Array out;
    if (client()) {
        for (const core::CharacterLoadout& lo : client()->char_loadouts()) {
            godot::Dictionary entry;
            entry["slot_index"] = int64_t(lo.slot_index);
            entry["name"] = godot::String::utf8(lo.name.c_str());
            entry["primary_id"] = int64_t(lo.primary_id);
            entry["sidearm_id"] = int64_t(lo.sidearm_id);
            entry["secondary_id"] = int64_t(lo.secondary_id);
            godot::Dictionary gear, app;
            for (const auto& [k, v] : lo.gear_ids) {
                gear[godot::String::utf8(k.c_str())] = int64_t(v);
            }
            for (const auto& [k, v] : lo.appearance_ids) {
                app[godot::String::utf8(k.c_str())] = int64_t(v);
            }
            entry["gear_ids"] = gear;
            entry["appearance_ids"] = app;
            godot::Array hidden;  // its hidden Cosmetic Override slots (bug report 318)
            for (const std::string& slot : lo.appearance_hidden) hidden.push_back(godot::String::utf8(slot.c_str()));
            entry["appearance_hidden"] = hidden;
            entry["companion"] = godot::String::utf8(lo.companion.c_str());
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_ship_loadouts() const {
    godot::Array out;
    if (client()) {
        for (const core::ShipLoadout& lo : client()->ship_loadouts()) out.push_back(ship_loadout_to_dict(lo));
    }
    return out;
}

void SwbfoClient::save_ship_loadout(const godot::Dictionary& loadout) {
    if (client()) client()->save_ship_loadout(ship_loadout_from_dict(loadout));
}

void SwbfoClient::summon_ship(int64_t slot) {
    if (client()) client()->summon_ship(slot);
}

godot::Array SwbfoClient::get_hangar_pads() {
    godot::Array out;
    if (!client()) return out;
    if (const core::HangarPlan* plan = client()->hangar_plan()) {
        for (const core::ShipPad& pad : plan->pads) {
            godot::Dictionary entry;
            entry["position"] = to_godot(pad.position);
            entry["yaw"] = pad.yaw;
            entry["half_width"] = pad.half_width;
            entry["half_length"] = pad.half_length;
            entry["team"] = int64_t(pad.team);
            entry["post"] = int64_t(pad.post);  // a ground pad's (Orbital Assault): its holder's; else -1
            out.push_back(entry);
        }
    }
    return out;
}

// A space battle's summoned ships: derived class index -> the battlefield
// class it's built on (its model, seats and camera are that one's).
godot::Dictionary SwbfoClient::get_ship_classes() const {
    godot::Dictionary out;
    if (client()) {
        for (const core::net::Snapshot::ShipClass& c : client()->ship_classes()) {
            out[int64_t(c.index)] = int64_t(c.base);
        }
    }
    return out;
}

// What each summoned ship shows of its parts (core::ship_looks; a Galaxies
// ship's engine, booster and gun pieces, docs/SHIPS.md Part 7): derived
// class index -> {engine, booster, cannon, high_cannon, ordnance}.
godot::Dictionary SwbfoClient::get_ship_class_looks() const {
    godot::Dictionary out;
    if (client()) {
        for (const core::net::Snapshot::ShipClass& c : client()->ship_classes()) {
            const core::ShipLooks l = core::ship_looks(core::unpack_ship_mods(c.mods));
            godot::Dictionary d;
            d["engine"] = int64_t(l.engine);
            d["booster"] = int64_t(l.booster);
            d["cannon"] = int64_t(l.cannon);
            d["high_cannon"] = l.high_cannon;
            d["ordnance"] = l.ordnance;
            out[int64_t(c.index)] = d;
        }
    }
    return out;
}

int64_t SwbfoClient::get_pad_here() {
    if (!client()) return -1;
    const core::HangarPlan* plan = client()->hangar_plan();
    if (plan == nullptr) return -1;
    // Any hangar's pad, whichever side's, an enemy's boarded too (bug report
    // 86), and the open world's by its starports: anyone's; an Orbital
    // Assault ground pad: its post holder's (docs/CITY_BATTLES.md, Part 3).
    const core::Vec3 feet = client()->predicted().position;
    const auto pad = client()->match() ? core::summon_pad_at(*plan, feet, client()->self().team, client()->match()->posts)
                                       : core::summon_pad_at(*plan, feet, -1);
    return pad ? int64_t(*pad) : -1;
}

godot::Array SwbfoClient::get_custom_loadouts() const {
    godot::Array out;
    if (client()) {
        for (const core::Loadout& lo : client()->custom_loadouts()) {
            godot::Array weapons;
            for (int slot = 0; slot < core::hand_slots; ++slot) {
                if (const core::WeaponDef* w = core::weapon_in_slot(lo, slot)) {
                    weapons.push_back(godot::String::utf8(w->name.c_str()));
                }
            }
            const core::WeaponDef* sec = core::weapon_in_slot(lo, core::secondary_slot);
            const auto sp = core::Species(std::min<size_t>(client()->self().species, core::species_count - 1));
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(lo.name.c_str());
            entry["max_health"] = core::stats_for(lo, sp).max_health;
            entry["weapons"] = weapons;
            entry["secondary"] = sec ? godot::String::utf8(sec->name.c_str()) : godot::String();
            out.push_back(entry);
        }
    }
    return out;
}

void SwbfoClient::save_loadout(int64_t slot_index, const godot::Dictionary& loadout) {
    if (!client()) return;
    core::CharacterLoadout lo;
    lo.slot_index = int(slot_index);
    lo.name = loadout.has("name") ? to_std(loadout["name"]) : ("Loadout " + std::to_string(slot_index + 1));
    lo.primary_id = loadout.has("primary_id") ? uint64_t(int64_t(loadout["primary_id"])) : 0;
    lo.sidearm_id = loadout.has("sidearm_id") ? uint64_t(int64_t(loadout["sidearm_id"])) : 0;
    lo.secondary_id = loadout.has("secondary_id") ? uint64_t(int64_t(loadout["secondary_id"])) : 0;
    if (loadout.has("gear_ids")) {
        godot::Dictionary gear = loadout["gear_ids"];
        godot::Array keys = gear.keys();
        for (int i = 0; i < keys.size(); ++i) {
            lo.gear_ids[to_std(keys[i])] = uint64_t(int64_t(gear[keys[i]]));
        }
    }
    if (loadout.has("appearance_ids")) {
        godot::Dictionary app = loadout["appearance_ids"];
        godot::Array keys = app.keys();
        for (int i = 0; i < keys.size(); ++i) {
            lo.appearance_ids[to_std(keys[i])] = uint64_t(int64_t(app[keys[i]]));
        }
    }
    if (loadout.has("appearance_hidden")) {
        godot::Array hidden = loadout["appearance_hidden"];
        for (int i = 0; i < hidden.size(); ++i) lo.appearance_hidden.insert(to_std(hidden[i]));
    }
    if (loadout.has("companion")) {
        lo.companion = to_std(loadout["companion"]);
    }
    client()->save_loadout(lo);
}

// Loadout `from_slot`'s every slot into loadout `to_slot` (it keeps its
// name): the server copies it and syncs.
void SwbfoClient::copy_loadout(int64_t from_slot, int64_t to_slot) {
    if (client()) client()->copy_loadout(int(from_slot), int(to_slot));
}

void SwbfoClient::switch_loadout(int64_t slot_index) {
    if (client()) {
        client()->switch_loadout(int(slot_index));
    }
}

void SwbfoClient::buy_item(const godot::String& def_id, bool use_faction_points) {
    if (client()) {
        client()->buy_item(to_std(def_id), use_faction_points);
    }
}

void SwbfoClient::destroy_item(int64_t item_id) {
    if (client()) {
        client()->destroy_item(uint64_t(item_id));
    }
}

void SwbfoClient::take_loot(int64_t corpse_entity, int64_t slot) {
    if (client()) {
        client()->take_loot(uint32_t(corpse_entity), int(slot));
    }
}

void SwbfoClient::sell_item(int64_t item_id) {
    if (client()) {
        client()->sell_item(uint64_t(item_id));
    }
}

void SwbfoClient::sell_all_junk() {
    if (client()) {
        client()->sell_all_junk();
    }
}

void SwbfoClient::use_item(int64_t item_id) {
    if (client()) {
        client()->use_item(uint64_t(item_id));
    }
}

godot::Dictionary SwbfoClient::get_group() const {
    godot::Dictionary out;
    if (!client()) return out;
    const core::net::GroupSync& g = client()->group();
    const double age = client()->group_age();
    out["leader"] = godot::String::utf8(g.leader.c_str());
    godot::Array members;
    for (const core::net::GroupMember& m : g.members) {
        godot::Dictionary entry;
        entry["name"] = godot::String::utf8(m.name.c_str());
        entry["where"] = godot::String::utf8(m.where.c_str());
        entry["entity"] = int64_t(m.entity);
        entry["leader"] = m.name == g.leader;
        members.push_back(entry);
    }
    out["members"] = members;
    out["invite_from"] = godot::String::utf8(g.invite_from.c_str());
    out["trip_from"] = godot::String::utf8(g.trip_from.c_str());
    out["trip"] = godot::String::utf8(g.trip.c_str());
    godot::Array rolls;
    for (const core::net::LootRollState& r : g.rolls) {
        static constexpr const char* choices[] = {"", "need", "greed", "pass"};
        godot::Dictionary entry;
        entry["id"] = int64_t(r.id);
        entry["def_id"] = godot::String::utf8(r.item.def_id.c_str());
        entry["grade"] = int64_t(r.item.grade);
        entry["mark"] = int64_t(r.item.mark);
        entry["sockets"] = int64_t(r.item.sockets);  // (docs/AUGMENTS.md)
        entry["seconds_left"] = std::max(0.0, double(r.seconds_left) - age);
        entry["choice"] = choices[std::min<size_t>(r.choice, 3)];
        entry["from"] = godot::String::utf8(r.from.c_str());
        rolls.push_back(entry);
    }
    out["rolls"] = rolls;
    return out;
}

godot::Dictionary SwbfoClient::get_social() const {
    godot::Dictionary out;
    godot::Array friends;
    godot::Array ignores;
    if (client()) {
        const core::net::SocialSync& s = client()->social();
        for (const core::net::FriendState& f : s.friends) {
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(f.name.c_str());
            entry["where"] = godot::String::utf8(f.where.c_str());
            entry["online"] = !f.where.empty();
            entry["mutual"] = f.mutual;
            entry["shown"] = f.shown;
            if (f.shown) entry["position"] = godot::Vector3(f.x, 0.0, f.z);
            friends.push_back(entry);
        }
        for (const std::string& name : s.ignores) ignores.push_back(godot::String::utf8(name.c_str()));
    }
    out["friends"] = friends;
    out["ignores"] = ignores;
    return out;
}

void SwbfoClient::group_answer(bool accept) {
    if (client()) {
        client()->group_request(accept ? core::net::GroupRequest::accept : core::net::GroupRequest::decline);
    }
}

void SwbfoClient::trip_answer(bool accept) {
    if (client()) {
        client()->group_request(accept ? core::net::GroupRequest::trip_accept : core::net::GroupRequest::trip_decline);
    }
}

void SwbfoClient::group_leave() {
    if (client()) client()->group_request(core::net::GroupRequest::leave);
}

void SwbfoClient::loot_roll(int64_t roll_id, const godot::String& choice) {
    if (!client()) return;
    const core::net::GroupRequest::Choice c = choice == "need"    ? core::net::GroupRequest::need
                                              : choice == "greed" ? core::net::GroupRequest::greed
                                                                  : core::net::GroupRequest::pass;
    client()->group_request(core::net::GroupRequest::roll, uint32_t(std::max<int64_t>(0, roll_id)), c);
}

void SwbfoClient::send_chat(const godot::String& text, int64_t target) {
    if (client()) {
        client()->send_chat(text.utf8().get_data(), uint32_t(std::max<int64_t>(0, target)));
    }
}

void SwbfoClient::set_aim_assist(bool on) {
    if (client()) client()->set_aim_assist(on);
}

void SwbfoClient::send_target_request(const godot::String& action, int64_t vehicle) {
    if (!client()) return;
    using core::net::TargetRequest;
    const TargetRequest::Action a = action == "clear" ? TargetRequest::clear
                                    : action == "lock" ? TargetRequest::lock
                                                       : TargetRequest::next;
    client()->send_target_request(a, uint32_t(std::clamp<int64_t>(vehicle, 0, UINT32_MAX)));
}

bool SwbfoClient::send_bug_report(const godot::String& text, const godot::String& context,
                                  const godot::PackedByteArray& shot) {
    std::vector<uint8_t> bytes(size_t(shot.size()));
    if (!bytes.empty()) std::memcpy(bytes.data(), shot.ptr(), bytes.size());
    return client() && client()->send_bug_report(text.utf8().get_data(), context.utf8().get_data(), std::move(bytes));
}

bool SwbfoClient::send_site_shot(const godot::PackedByteArray& shot, const godot::String& context) {
    std::vector<uint8_t> bytes(size_t(shot.size()));
    if (!bytes.empty()) std::memcpy(bytes.data(), shot.ptr(), bytes.size());
    return client() && client()->send_site_shot(std::move(bytes), context.utf8().get_data());
}

bool SwbfoClient::send_player_report(const godot::String& target, int64_t reason, const godot::String& text) {
    return client() && client()->send_player_report(target.utf8().get_data(), int(std::clamp<int64_t>(reason, 0, 99)),
                                                    text.utf8().get_data());
}

// A bug report's screenshot going up (bug report 40): "size" bytes, "acked"
// of them so far, and "done" or "failed"; empty with none.
godot::Dictionary SwbfoClient::get_bug_shot_upload() const {
    godot::Dictionary out;
    if (!client()) return out;
    const auto upload = client()->bug_shot_upload();
    if (upload.token == 0) return out;
    out["size"] = int64_t(upload.size);
    out["acked"] = int64_t(upload.acked);
    out["done"] = upload.done;
    out["failed"] = upload.failed;
    return out;
}

godot::Array SwbfoClient::take_chat() {
    godot::Array out;
    if (client()) {
        for (const core::ChatLine& line : client()->take_chat()) {
            godot::Dictionary entry;
            entry["id"] = int64_t(line.id);
            entry["from"] = godot::String::utf8(line.from.c_str());
            entry["text"] = godot::String::utf8(line.text.c_str());
            static constexpr const char* kinds[] = {"global", "say", "yell", "emote", "whisper_in", "whisper_out",
                                                    "notice", "group"};
            entry["kind"] = kinds[std::min<size_t>(size_t(line.kind), std::size(kinds) - 1)];
            entry["entity"] = int64_t(line.entity);
            out.push_back(entry);
        }
    }
    return out;
}

namespace {

// `age`: seconds since the journal came (its clocks have run on since).
godot::Dictionary quest_dictionary(const core::net::QuestInfo& q, double age = 0) {
    godot::Dictionary out;
    out["id"] = godot::String::utf8(q.id.c_str());
    out["title"] = godot::String::utf8(q.title.c_str());
    out["giver"] = godot::String::utf8(q.giver.c_str());
    out["summary"] = godot::String::utf8(q.summary.c_str());
    godot::Array steps;
    for (const std::string& step : q.steps) {
        steps.push_back(godot::String::utf8(step.c_str()));
    }
    out["steps"] = steps;
    out["step"] = int64_t(q.step);
    out["count"] = int64_t(q.count);
    out["needed"] = int64_t(q.needed);
    if (q.has_waypoint) {
        out["waypoint"] = to_godot(q.waypoint);
    }
    out["credits"] = int64_t(q.credits);
    out["experience"] = int64_t(q.experience);
    out["faction_points"] = int64_t(q.faction_points);
    godot::Array items;
    for (const std::string& item : q.items) {
        items.push_back(godot::String::utf8(item.c_str()));
    }
    out["items"] = items;
    out["mission"] = q.mission;
    out["line"] = godot::String::utf8(q.line.c_str());  // "legacy", "starter" or "": the questline's emblem
    out["level"] = int64_t(q.level);
    out["step_npc"] = godot::String::utf8(q.step_npc.c_str());
    godot::PackedStringArray targets;
    for (const std::string& name : q.targets) targets.push_back(godot::String::utf8(name.c_str()));
    out["targets"] = targets;
    out["area_radius"] = double(q.area_radius);
    godot::Array objects;
    for (const core::net::QuestObject& o : q.objects) {
        godot::Dictionary object;
        object["index"] = int64_t(o.index);
        object["name"] = godot::String::utf8(o.name.c_str());
        object["look"] = godot::String::utf8(o.look.c_str());
        object["position"] = to_godot(o.position);
        object["has_height"] = o.has_height;
        object["reach"] = double(o.reach);
        objects.push_back(object);
    }
    out["objects"] = objects;
    godot::PackedStringArray choices;
    for (const std::string& item : q.choices) choices.push_back(godot::String::utf8(item.c_str()));
    out["choices"] = choices;
    out["choosing"] = q.choosing;
    out["can_skip"] = q.can_skip;
    out["skip_to"] = godot::String::utf8(q.skip_to.c_str());
    if (q.time_left > 0) {
        out["time_left"] = std::max(0.0, double(q.time_left) - age);
    }
    out["time_limit"] = double(q.time_limit);
    godot::Array course;
    for (const core::Vec3& point : q.course) course.push_back(to_godot(point));
    out["course"] = course;
    out["apply_item"] = godot::String::utf8(q.apply_item.c_str());
    if (!q.bounty_target.empty()) out["bounty_target"] = godot::String::utf8(q.bounty_target.c_str());
    godot::PackedStringArray standing;
    for (const std::string& line : q.standing) standing.push_back(godot::String::utf8(line.c_str()));
    out["standing"] = standing;
    return out;
}

} // namespace

godot::Array SwbfoClient::get_quest_npcs() const {
    godot::Array out;
    if (client()) {
        PlacesList& kept = quest_npcs_list_;
        if (kept.client == client() && kept.version == client()->places_version()) {
            return kept.list.duplicate();
        }
        for (const core::net::QuestNpc& n : client()->quest_npcs()) {
            godot::Dictionary entry;
            entry["entity"] = int64_t(n.entity);
            entry["name"] = godot::String::utf8(n.name.c_str());
            entry["position"] = to_godot(n.position);
            entry["giver"] = n.giver;
            out.push_back(entry);
        }
        kept = {client(), client()->places_version(), false, out.duplicate()};
    }
    return out;
}

godot::Array SwbfoClient::get_gate_panels() const {
    godot::Array out;
    if (!client()) return out;
    const auto& gates = client()->structures().gates;
    for (size_t i = 0; i < gates.size(); ++i) {
        const core::net::GateInfo& g = gates[i];
        if (!g.has_panel) continue;
        godot::Dictionary panel;
        panel["quest_id"] = godot::String::utf8(std::format("gate:{}", i).c_str());
        panel["index"] = int64_t(0);
        // (A forge is a panel alone: its name as it is.)
        panel["name"] = godot::String::utf8((g.from == g.to ? g.name : g.name + " Panel").c_str());
        panel["look"] = godot::String::utf8(g.panel_look.c_str());
        const bool has_height = !std::isnan(g.panel.y);
        panel["position"] = to_godot(core::Vec3{g.panel.x, has_height ? g.panel.y : 0.0, g.panel.z});
        panel["has_height"] = has_height;
        panel["reach"] = 4.0;
        panel["shut"] = g.shut;
        panel["keypad"] = g.keypad;  // (D2: the client asks for its number)
        out.push_back(panel);
    }
    return out;
}

godot::Array SwbfoClient::get_mission_terminals() const {
    godot::Array out;
    if (client()) {
        PlacesList& kept = terminals_list_;
        if (kept.client == client() && kept.version == client()->places_version()) {
            return kept.list.duplicate();
        }
        const auto& terminals = client()->mission_terminals();
        for (size_t i = 0; i < terminals.size(); ++i) {
            godot::Dictionary entry;
            entry["index"] = int64_t(i);
            entry["name"] = godot::String::utf8(terminals[i].name.c_str());
            entry["kind"] = godot::String::utf8(terminals[i].kind.c_str());
            entry["position"] = to_godot(terminals[i].position);
            entry["radius"] = terminals[i].radius;
            out.push_back(entry);
        }
        kept = {client(), client()->places_version(), false, out.duplicate()};
    }
    return out;
}

godot::Error SwbfoClient::set_structures(const godot::String& structures_ini, const godot::String& export_dir) {
    try {
        structures_ = core::shared_structure_book(to_std(structures_ini), to_std(export_dir));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_structures: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Array SwbfoClient::get_cities() const {
    godot::Array out;
    if (!client()) return out;
    for (const core::net::CityMark& c : client()->structures().cities) {
        godot::Dictionary d;
        d["name"] = godot::String::utf8(c.name.c_str());
        d["position"] = godot::Vector3(c.center.x, c.center.y, c.center.z);
        d["radius"] = double(c.radius);
        d["rank"] = int64_t(c.rank);
        d["registered"] = c.registered;
        d["settlement"] = c.settlement;  // H11: no hall yet
        out.append(d);
    }
    return out;
}

godot::Array SwbfoClient::get_villagers() const {
    godot::Array out;
    if (!client()) return out;
    const std::vector<core::net::VillagerEntry>& villagers = client()->structures().villagers;
    if (villagers.empty()) return out;
    // The roster built into the game, as the server has it.
    static const std::vector<core::BotProfileEntry> roster = core::build_stock_bot_roster();
    for (const core::net::VillagerEntry& v : villagers) {
        const auto bot = std::find_if(roster.begin(), roster.end(),
                                      [&](const core::BotProfileEntry& b) { return b.name == v.name; });
        if (bot == roster.end()) continue;  // (a roster newer than ours)
        godot::Dictionary d;
        d["structure"] = int64_t(v.structure);
        d["name"] = godot::String::utf8(v.name.c_str());
        d["position"] = godot::Vector3(v.position.x, v.position.y, v.position.z);
        d["yaw"] = double(v.yaw);
        d["faction"] = godot::String::utf8(bot->faction.c_str());
        d["species"] = godot::String::utf8(core::species_def(bot->species).id.c_str());
        d["gender"] = godot::String::utf8(bot->gender == core::Gender::female ? "female" : "male");
        d["appearance"] = godot::String::utf8(bot->appearance.c_str());
        d["worn"] = godot::String::utf8(v.worn.c_str());
        out.append(d);
    }
    return out;
}

godot::Array SwbfoClient::get_structures() const {
    godot::Array out;
    if (!client()) return out;
    for (const core::net::StructureEntry& e : client()->structures().structures) {
        godot::Dictionary d;
        d["id"] = int64_t(e.id);
        d["type"] = godot::String::utf8(e.type.c_str());
        d["position"] = godot::Vector3(e.position.x, e.position.y, e.position.z);
        d["yaw"] = double(e.yaw);
        const core::StructureType* type = structures_ ? structures_->find(e.type) : nullptr;
        d["clear_radius"] = type != nullptr ? type->clear_radius : 0.0;
        d["type_name"] = godot::String::utf8(type != nullptr ? type->name.c_str() : e.type.c_str());
        d["owner"] = godot::String::utf8(e.owner.c_str());
        d["name"] = godot::String::utf8(e.name.c_str());
        d["state"] = godot::String::utf8(
            std::string(core::structure_state_name(core::StructureState(std::min<int>(e.state, 2)))).c_str());
        // Building: seconds still to go, counted down since it came.
        d["ready_in"] = std::max(0.0, double(e.ready_in) - client()->structures_age());
        d["condition"] = int64_t(e.condition);
        d["locked"] = e.locked;
        // Its doorways from outside: each one's middle at its sill, in game
        // space (where its terminal answers).
        godot::Array doors;
        if (type != nullptr) {
            const core::Placement placement{e.position, double(e.yaw)};
            for (const std::vector<core::Vec3>& door : type->doors) {
                if (door.empty()) continue;
                core::Vec3 middle;
                double sill = door[0].y;
                for (const core::Vec3& v : door) {
                    middle = middle + v;
                    sill = std::min(sill, v.y);
                }
                middle = middle * (1.0 / double(door.size()));
                middle.y = sill;
                const core::Vec3 w = core::place_point(placement, middle);
                doors.append(godot::Vector3(w.x, w.y, w.z));
            }
        }
        d["doors"] = doors;
        out.append(d);
    }
    return out;
}

godot::Dictionary SwbfoClient::get_structure_type(const godot::String& type_id) const {
    godot::Dictionary d;
    const core::StructureType* t = structures_ ? structures_->find(to_std(type_id)) : nullptr;
    if (t == nullptr) return d;
    d["id"] = godot::String::utf8(t->id.c_str());
    d["name"] = godot::String::utf8(t->name.c_str());
    d["kind"] = godot::String::utf8(std::string(core::structure_kind_name(t->kind)).c_str());
    d["lots"] = int64_t(t->lots);
    d["build_seconds"] = t->build_seconds;
    d["exported"] = t->exported;
    d["model"] = godot::String::utf8(t->model.c_str());  // a Battlefront II model's name ("" a Galaxies export)
    d["function"] = godot::String::utf8(t->function.c_str());
    // Ground alone (a city's landing pad): nothing to draw but the pad's
    // marks, which come with the world's pads (get_hangar_pads).
    d["ground_only"] = t->template_name.empty() && t->model.empty();
    // Its ground in its own space (facing +Z), and its height.
    d["min_x"] = t->min_x;
    d["min_z"] = t->min_z;
    d["max_x"] = t->max_x;
    d["max_z"] = t->max_z;
    d["top"] = t->top;
    // A city ship's (docs/CITY_BATTLES.md Part 8): how high its origin floats
    // over the ground (0: it stands on it), its lowest point, and where
    // you're set down aboard (its own space), if anywhere.
    d["float_height"] = core::float_height(*t);
    d["bottom"] = t->bottom;
    if (const auto spot = core::city_ship_board_spot(*t)) d["board"] = godot::Vector3(spot->x, spot->y, spot->z);
    return d;
}

int64_t SwbfoClient::place_structure(int64_t item_id, const godot::Vector3& at, int64_t quarter, bool check_only) {
    if (!client()) return 0;
    return client()->place_structure(uint64_t(item_id), {at.x, at.y, at.z}, int(quarter), check_only);
}

int64_t SwbfoClient::request_placement(const godot::Dictionary& request) {
    if (!client()) return 0;
    core::net::StructurePlaceRequest r;
    r.item_id = uint64_t(int64_t(request.get("item_id", 0)));
    r.move = uint64_t(int64_t(request.get("move", 0)));
    r.type = to_std(godot::String(request.get("type", "")));
    r.owner = to_std(godot::String(request.get("owner", "")));
    const godot::Vector3 at = request.get("at", godot::Vector3());
    r.position = {at.x, at.y, at.z};
    r.yaw = float(double(request.get("yaw", 0.0)));
    r.check_only = bool(request.get("check_only", true));
    return client()->send_placement(std::move(r));
}

int64_t SwbfoClient::request_hub_edit(const godot::Dictionary& request) {
    if (!client()) return 0;
    core::net::HubEditRequest r;
    r.action = godot::String(request.get("action", "list")) == "move" ? core::net::HubEditRequest::move
                                                                       : core::net::HubEditRequest::list;
    r.kind = uint8_t(std::clamp<int64_t>(int64_t(request.get("kind", 0)), 0, 255));
    r.index = uint32_t(std::clamp<int64_t>(int64_t(request.get("index", 0)), 0, int64_t(UINT32_MAX)));
    const godot::Vector3 at = request.get("at", godot::Vector3());
    r.position = {at.x, at.y, at.z};
    r.yaw = float(double(request.get("yaw", 0.0)));
    return client()->send_hub_edit(std::move(r));
}

godot::Dictionary SwbfoClient::take_hub_edit_reply() {
    godot::Dictionary d;
    if (!client()) return d;
    if (const auto reply = client()->take_hub_edit_reply()) {
        d["serial"] = int64_t(reply->serial);
        d["ok"] = reply->ok;
        d["message"] = godot::String::utf8(reply->message.c_str());
        godot::Array entries;
        for (const core::net::HubEditEntry& e : reply->entries) {
            godot::Dictionary entry;
            const auto kind = core::HubPlaceKind(e.kind);
            entry["kind"] = godot::String::utf8(std::string(core::hub_place_kind_name(kind)).c_str());
            entry["kind_id"] = int64_t(e.kind);
            entry["index"] = int64_t(e.index);
            entry["name"] = godot::String::utf8(e.name.c_str());
            entry["position"] = to_godot(e.position);
            entry["yaw"] = double(e.yaw);
            entry["has_yaw"] = e.has_yaw;
            entry["file"] = godot::String::utf8(e.file.c_str());
            entry["line"] = int64_t(e.line);
            entries.append(entry);
        }
        d["entries"] = entries;
    }
    return d;
}

godot::Array SwbfoClient::get_structure_types() const {
    godot::Array out;
    if (!structures_) return out;
    for (const core::StructureType& t : structures_->types()) out.append(get_structure_type(godot::String::utf8(t.id.c_str())));
    return out;
}

godot::Dictionary SwbfoClient::take_place_reply() {
    godot::Dictionary d;
    if (!client()) return d;
    if (const auto reply = client()->take_place_reply()) {
        d["serial"] = int64_t(reply->serial);
        d["ok"] = reply->ok;
        d["placed"] = reply->placed;
        d["reason"] = godot::String::utf8(reply->reason.c_str());
        if (reply->has_blocker) {
            d["blocker"] = godot::Vector3(reply->blocker.x, reply->blocker.y, reply->blocker.z);
            d["blocker_radius"] = double(reply->blocker_radius);
        }
    }
    return d;
}

bool SwbfoClient::structure_request(int64_t structure, int64_t action, const godot::String& text, int64_t amount,
                                    const godot::String& note) {
    if (!client()) return false;
    return client()->structure_request(uint64_t(structure), uint8_t(std::clamp<int64_t>(action, 0, 255)), to_std(text),
                                       amount, to_std(note));
}

godot::Dictionary SwbfoClient::take_structure_reply() {
    godot::Dictionary d;
    if (!client()) return d;
    const auto reply = client()->take_structure_reply();
    if (!reply) return d;
    const auto names = [](const std::vector<std::string>& list) {
        godot::PackedStringArray out;
        for (const std::string& n : list) out.append(godot::String::utf8(n.c_str()));
        return out;
    };
    d["serial"] = int64_t(reply->serial);
    d["ok"] = reply->ok;
    d["message"] = godot::String::utf8(reply->message.c_str());
    d["lots_used"] = int64_t(reply->lots_used);
    d["lots"] = int64_t(core::character_lots);
    godot::Array structures;
    for (const core::net::StructureDetail& s : reply->structures) {
        godot::Dictionary e;
        e["id"] = int64_t(s.id);
        e["type"] = godot::String::utf8(s.type.c_str());
        const core::StructureType* type = structures_ ? structures_->find(s.type) : nullptr;
        e["type_name"] = godot::String::utf8(type != nullptr ? type->name.c_str() : s.type.c_str());
        e["kind"] = godot::String::utf8(
            type != nullptr ? std::string(core::structure_kind_name(type->kind)).c_str() : "");
        e["building"] = type != nullptr && type->building;
        e["lots"] = int64_t(type != nullptr ? type->lots : 0);
        e["name"] = godot::String::utf8(s.name.c_str());
        e["owner"] = godot::String::utf8(s.owner.c_str());
        e["planet"] = godot::String::utf8(s.planet.c_str());
        e["position"] = godot::Vector3(s.position.x, s.position.y, s.position.z);
        e["state"] = godot::String::utf8(
            std::string(core::structure_state_name(core::StructureState(std::min<int>(s.state, 2)))).c_str());
        e["condition"] = int64_t(s.condition);
        e["is_public"] = s.is_public;
        e["residence"] = s.residence;
        e["can_manage"] = s.can_manage;
        e["is_owner"] = s.is_owner;
        e["pool"] = double(s.pool);
        e["maintenance"] = double(s.maintenance);
        e["repair"] = int64_t(s.repair);
        e["admins"] = names(s.admins);
        e["entry"] = names(s.entry);
        e["bans"] = names(s.bans);
        // H5: an installation's.
        e["installation"] = type != nullptr && (type->kind == core::StructureKind::harvester ||
                                                 type->kind == core::StructureKind::generator ||
                                                 type->kind == core::StructureKind::factory);
        e["factory"] = type != nullptr && type->kind == core::StructureKind::factory;
        e["station"] = godot::String::utf8(type != nullptr ? type->station.c_str() : "");
        e["category"] = godot::String::utf8(type != nullptr ? type->category.c_str() : "");
        e["can_collect"] = s.can_collect;
        e["can_move"] = s.can_move;  // (docs/HOUSING.md, Placement overhaul)
        // H11: its villager (and their side), whether its owner may declare a
        // settlement here or give it to a villager, and their Senate appeal:
        // its words, the ruling's cost (-1: none to pay), and seconds until
        // their account may appeal again.
        e["villager"] = godot::String::utf8(s.villager.c_str());
        e["villager_faction"] = godot::String::utf8(s.villager_faction.c_str());
        e["may_settle"] = s.may_settle;
        e["may_house_villager"] = s.may_house_villager;
        e["appeal"] = godot::String::utf8(s.appeal.c_str());
        e["appeal_cost"] = s.appeal_cost;
        e["appeal_wait"] = int64_t(s.appeal_wait);
        e["gm"] = s.gm;
        e["resource"] = godot::String::utf8(s.resource.c_str());
        e["status"] = godot::String::utf8(s.status.c_str());
        e["running"] = s.running;
        e["concentration"] = double(s.concentration);
        e["rate"] = double(s.rate);
        e["power"] = double(s.power);
        e["power_draw"] = double(s.power_draw);
        e["powered"] = double(s.powered);
        e["hopper_capacity"] = double(s.hopper_capacity);
        e["spawn_ends_in"] = int64_t(s.spawn_ends_in);
        godot::Array hopper;
        for (const auto& h : s.hopper) {
            godot::Dictionary row;
            row["resource"] = godot::String::utf8(h.resource.c_str());
            row["amount"] = double(h.amount);
            hopper.append(row);
        }
        e["hopper"] = hopper;
        e["hoppers"] = names(s.hoppers);
        e["vendors"] = names(s.vendors);
        e["grid_supply"] = double(s.grid_supply);
        e["grid_demand"] = double(s.grid_demand);
        godot::Array choices;
        for (size_t i = 0; i < s.choices.size() && i < s.choice_concentration.size(); ++i) {
            godot::Dictionary row;
            row["resource"] = godot::String::utf8(s.choices[i].c_str());
            row["concentration"] = double(s.choice_concentration[i]);
            choices.append(row);
        }
        e["choices"] = choices;
        // H7: a factory's (its input hopper is "hopper", its crafts an hour "rate").
        e["factory_preset"] = godot::String::utf8(s.factory_preset.c_str());
        e["factory_schematic"] = godot::String::utf8(s.factory_schematic.c_str());
        e["factory_item"] = godot::String::utf8(s.factory_item.c_str());
        e["factory_mark"] = int64_t(s.factory_mark);
        e["factory_count"] = int64_t(s.factory_count);
        e["factory_made"] = int64_t(s.factory_made);
        e["factory_supplied"] = int64_t(s.factory_supplied);
        e["factory_progress"] = double(s.factory_progress);
        godot::PackedFloat32Array odds;
        for (const float o : s.factory_odds) odds.push_back(o);
        e["factory_odds"] = odds;
        godot::Array materials;
        for (const auto& h : s.factory_materials) {
            godot::Dictionary row;
            row["resource"] = godot::String::utf8(h.resource.c_str());
            row["amount"] = double(h.amount);
            materials.append(row);
        }
        e["factory_materials"] = materials;
        godot::Array modules;
        for (const auto& m : s.factory_modules) {
            godot::Dictionary row;
            row["item"] = godot::String::utf8(m.item.c_str());
            row["per_craft"] = int64_t(m.per_craft);
            row["held"] = int64_t(m.held);
            modules.append(row);
        }
        e["factory_modules"] = modules;
        godot::Array output;
        for (const auto& o : s.output) {
            godot::Dictionary row;
            row["item"] = godot::String::utf8(o.item.c_str());
            row["grade"] = godot::String::utf8(
                std::string(core::item_grade_name(core::clamp_grade(o.grade))).c_str());
            row["mark"] = int64_t(o.mark);
            row["quantity"] = int64_t(o.quantity);
            row["count"] = int64_t(o.count);
            output.append(row);
        }
        e["output"] = output;
        e["output_capacity"] = int64_t(s.output_capacity);
        // H8: the city it stands in, and a city hall's city.
        e["city"] = godot::String::utf8(s.city.c_str());
        e["civic_note"] = godot::String::utf8(s.civic_note.c_str());  // H8b: a civic building's job, or why not
        e["is_city_hall"] = s.is_city_hall;
        if (s.is_city_hall) {
            const auto& h = s.city_hall;
            godot::Dictionary c;
            c["id"] = int64_t(h.id);
            c["name"] = godot::String::utf8(h.name.c_str());
            c["mayor"] = godot::String::utf8(h.mayor.c_str());
            c["is_mayor"] = h.is_mayor;
            c["rank"] = int64_t(h.rank);  // 0: founding
            c["rank_name"] = godot::String::utf8(h.rank_name.c_str());
            c["citizens"] = int64_t(h.citizens);
            c["next_citizens"] = int64_t(h.next_citizens);
            c["radius"] = double(h.radius);
            c["deadline_in"] = int64_t(h.deadline_in);
            c["update_in"] = int64_t(h.update_in);
            c["citizen_names"] = names(h.citizen_names);
            // H11: a settlement (no hall yet), its side ("sanctuary": any;
            // "": a hall's city, no villagers) and its villagers.
            c["settlement"] = h.settlement;
            c["faction"] = godot::String::utf8(h.faction.c_str());
            c["villagers"] = names(h.villagers);
            // H8b: its civic buildings ({name, problem: "" if supported}), and
            // seconds until the unsupported are packed up (0: none warned of).
            godot::Array civic;
            for (const auto& b : h.civic) {
                godot::Dictionary cb;
                cb["name"] = godot::String::utf8(b.name.c_str());
                cb["problem"] = godot::String::utf8(b.problem.c_str());
                civic.append(cb);
            }
            c["civic"] = civic;
            c["warning_in"] = int64_t(h.warning_in);
            // H8c: its treasury, taxes, registration and weekly upkeep.
            c["treasury"] = h.treasury;
            c["income_tax"] = int64_t(h.income_tax);
            c["property_tax"] = int64_t(h.property_tax);
            c["sales_tax"] = int64_t(h.sales_tax);
            c["travel_fee"] = int64_t(h.travel_fee);
            c["registered"] = h.registered;
            c["weekly_upkeep"] = h.weekly_upkeep;
            // H8d: its election ({name, votes}, the mayor first), its militia and bans.
            godot::Array ballot;
            for (const auto& b : h.ballot) {
                godot::Dictionary cb;
                cb["name"] = godot::String::utf8(b.name.c_str());
                cb["votes"] = int64_t(b.votes);
                ballot.append(cb);
            }
            c["ballot"] = ballot;
            c["term_in"] = int64_t(h.term_in);
            c["my_vote"] = godot::String::utf8(h.my_vote.c_str());
            c["is_citizen"] = h.is_citizen;
            c["standing"] = h.standing;
            c["may_stand"] = h.may_stand;
            c["is_militia"] = h.is_militia;
            c["militia"] = names(h.militia);
            c["bans"] = names(h.bans);
            // H8e: its zoning and permit list.
            c["zoned"] = h.zoned;
            c["may_build"] = h.may_build;
            c["permits"] = names(h.permits);
            // H12: its mayor's perks and the asker's standing (RepTier values).
            c["perk_sales"] = int64_t(h.perk_sales);
            c["perk_travel"] = int64_t(h.perk_travel);
            c["perk_build"] = int64_t(h.perk_build);
            c["my_standing"] = int64_t(h.my_standing);
            // H8f: its specialization and what there is.
            c["specialization"] = godot::String::utf8(h.specialization.c_str());
            c["specialize_in"] = int64_t(h.specialize_in);
            c["specialization_rank"] = int64_t(h.specialization_rank);
            godot::Array specs;
            for (const auto& s : h.specializations) {
                godot::Dictionary cs;
                cs["id"] = godot::String::utf8(s.id.c_str());
                cs["name"] = godot::String::utf8(s.name.c_str());
                cs["effect"] = godot::String::utf8(s.effect.c_str());
                cs["upkeep"] = s.upkeep;
                cs["known"] = s.known;
                specs.append(cs);
            }
            c["specializations"] = specs;
            // After H9: its ledger (its mayor's and militia's).
            godot::Array ledger;
            for (const auto& l : h.ledger) {
                godot::Dictionary cl;
                cl["days_ago"] = int64_t(l.days_ago);
                cl["kind"] = godot::String::utf8(l.kind.c_str());
                cl["who"] = godot::String::utf8(l.who.c_str());
                cl["amount"] = l.amount;
                ledger.append(cl);
            }
            c["ledger"] = ledger;
            e["city_hall"] = c;
        }
        structures.append(e);
    }
    d["structures"] = structures;
    d["at_network"] = reply->at_network;
    // The resources named, as get_known_resources has them.
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    godot::Dictionary resources;
    for (const core::ResourceDef& r : reply->resources) {
        resources[godot::String::utf8(r.id.c_str())] = resource_to_dict(r, now);
    }
    d["resources"] = resources;
    return d;
}

namespace {

int64_t unix_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

} // namespace

godot::Array SwbfoClient::get_planet_resources() const {
    godot::Array out;
    if (!client()) return out;
    const int64_t now = unix_seconds();
    for (const core::ResourceDef& r : client()->planet_resources()) out.push_back(resource_to_dict(r, now));
    return out;
}

godot::Array SwbfoClient::get_known_resources() const {
    godot::Array out;
    if (!client()) return out;
    const int64_t now = unix_seconds();
    for (const auto& [id, r] : client()->known_resources()) out.push_back(resource_to_dict(r, now));
    return out;
}

int64_t SwbfoClient::get_resources_version() const { return client() ? int64_t(client()->resources_version()) : 0; }

godot::Dictionary SwbfoClient::scan_terrain(const godot::String& category, double x, double z, double radius,
                                            int64_t grid_n, const godot::String& resource_id) const {
    const auto cat = core::resource_category_from_name(to_std(category));
    if (!client() || !cat) return {};
    // Pinned: that one only (a generator's too: read to find its spot, never
    // taken by hand). Else what a hand extraction takes (GameServer::
    // resource_here): never a generator's (solar, wind, geothermal), else the
    // scanner read one and [E] gave another.
    const std::string pinned = to_std(resource_id);
    std::vector<const core::ResourceDef*> candidates;
    for (const core::ResourceDef& r : client()->planet_resources()) {
        if (pinned.empty() ? !r.generator : r.id == pinned) candidates.push_back(&r);
    }
    return scan_to_dict(core::scan_resources(candidates, *cat, x, z, radius, int(grid_n)));
}

godot::PackedByteArray SwbfoClient::no_extract_grid(double min_x, double min_z, double step, int64_t n) const {
    godot::PackedByteArray out;
    if (!world() || n <= 0 || n > 256) return out;
    const std::vector<uint8_t> near =
        world()->near_structure_grid(min_x, min_z, step, int(n), core::extract_structure_clearance);
    out.resize(int64_t(near.size()));
    std::copy(near.begin(), near.end(), out.ptrw());
    return out;
}

int64_t SwbfoClient::get_structure_revision() const {
    return client() ? int64_t(client()->structures().revision) : 0;
}

godot::Array SwbfoClient::get_decor() const {
    godot::Array out;
    if (!client()) return out;
    for (const auto& [id, sync] : client()->decor()) {
        const auto& standing = client()->structures().structures;
        const auto it = std::find_if(standing.begin(), standing.end(),
                                     [&](const core::net::StructureEntry& e) { return e.id == id; });
        if (it == standing.end()) continue;
        const core::Placement placement{it->position, double(it->yaw)};
        godot::Dictionary d;
        d["structure"] = int64_t(id);
        d["position"] = godot::Vector3(placement.position.x, placement.position.y, placement.position.z);
        d["yaw"] = placement.yaw;
        godot::Array pieces;
        for (const core::net::DecorPiece& p : sync.pieces) {
            godot::Dictionary e;
            e["id"] = int64_t(p.id);
            e["def_id"] = godot::String::utf8(p.def_id.c_str());
            e["grade"] = int64_t(p.grade);
            e["quality"] = int64_t(p.quality);
            e["name"] = godot::String::utf8(p.name.c_str());
            e["cell"] = int64_t(p.cell);
            e["local"] = godot::Vector3(p.position.x, p.position.y, p.position.z);
            const core::Vec3 w = core::place_point(placement, p.position);
            e["position"] = godot::Vector3(w.x, w.y, w.z);
            e["yaw"] = double(p.yaw);
            e["pitch"] = double(p.pitch);
            e["roll"] = double(p.roll);
            pieces.append(e);
        }
        d["pieces"] = pieces;
        // Its Quality Score (docs/HOUSING.md, Quality), its average in tenths.
        const core::QualityScore score{int64_t(sync.quality_total), int(sync.quality_pieces)};
        d["quality_total"] = score.total;
        d["quality_pieces"] = int64_t(score.pieces);
        d["quality_average"] = double(score.average_tenths()) / 10.0;
        out.append(d);
    }
    return out;
}

int64_t SwbfoClient::get_decor_revision() const { return client() ? int64_t(client()->decor_version()) : 0; }

godot::Dictionary SwbfoClient::decor_point(int64_t structure, const godot::Vector3& at) const {
    godot::Dictionary d;
    if (!client() || !structures_) return d;
    for (const core::net::StructureEntry& e : client()->structures().structures) {
        if (e.id != uint64_t(structure)) continue;
        const core::StructureType* type = structures_->find(e.type);
        if (type == nullptr) return d;
        const core::Vec3 local =
            core::structure_local({e.position, double(e.yaw)}, {at.x, at.y, at.z});
        d["local"] = godot::Vector3(local.x, local.y, local.z);
        const int cell = core::decor_cell(*type, local);
        d["cell"] = int64_t(cell);
        if (cell >= 0) d["floor"] = core::decor_floor(*type, local).value_or(local.y);
        return d;
    }
    return d;
}

int64_t SwbfoClient::decor_edit(int64_t structure, int64_t action, int64_t id, const godot::Vector3& local, double yaw,
                                double pitch, double roll) {
    if (!client()) return 0;
    core::net::DecorEdit edit;
    edit.structure = uint64_t(structure);
    edit.action = uint8_t(std::clamp<int64_t>(action, 0, 255));
    edit.id = uint64_t(id);
    edit.position = {local.x, local.y, local.z};
    edit.yaw = float(yaw);
    edit.pitch = float(pitch);
    edit.roll = float(roll);
    return client()->decor_edit(edit);
}

godot::Dictionary SwbfoClient::take_decor_reply() {
    godot::Dictionary d;
    if (!client()) return d;
    if (const auto reply = client()->take_decor_reply()) {
        d["serial"] = int64_t(reply->serial);
        d["ok"] = reply->ok;
        d["piece"] = int64_t(reply->piece);
        d["message"] = godot::String::utf8(reply->message.c_str());
    }
    return d;
}

int64_t SwbfoClient::container_request(int64_t structure, int64_t piece, int64_t action, int64_t item) {
    if (!client()) return 0;
    return client()->container_request(uint64_t(structure), uint64_t(piece), uint8_t(std::clamp<int64_t>(action, 0, 255)),
                                       uint64_t(item));
}

godot::Dictionary SwbfoClient::take_container_sync() {
    godot::Dictionary d;
    if (!client()) return d;
    const auto sync = client()->take_container_sync();
    if (!sync) return d;
    d["serial"] = int64_t(sync->serial);
    d["structure"] = int64_t(sync->structure);
    d["piece"] = int64_t(sync->piece);
    d["ok"] = sync->ok;
    d["message"] = godot::String::utf8(sync->message.c_str());
    d["capacity"] = int64_t(sync->capacity);
    godot::Array items;
    for (const core::ItemInstance& inst : sync->items) {
        godot::Dictionary e;
        e["id"] = int64_t(inst.id);
        e["def_id"] = godot::String::utf8(inst.def_id.c_str());
        e["grade"] = int64_t(inst.grade);
        e["mark"] = int64_t(inst.mark);
        e["quantity"] = int64_t(inst.quantity);
        e["custom_name"] = godot::String::utf8(inst.custom_name.c_str());
        items.append(e);
    }
    d["items"] = items;
    return d;
}

int64_t SwbfoClient::vendor_request(int64_t structure, int64_t piece, int64_t action, int64_t item, int64_t amount,
                                    const godot::String& text, int64_t tier) {
    if (!client()) return 0;
    core::net::VendorRequest r;
    r.structure = uint64_t(structure);
    r.piece = uint64_t(piece);
    r.action = uint8_t(std::clamp<int64_t>(action, 0, 255));
    r.item = uint64_t(item);
    r.amount = amount;
    r.text = text.utf8().get_data();
    r.tier = uint8_t(std::clamp<int64_t>(tier, 0, 6));
    return client()->vendor_request(std::move(r));
}

godot::Dictionary SwbfoClient::take_vendor_sync() {
    godot::Dictionary d;
    if (!client()) return d;
    const auto sync = client()->take_vendor_sync();
    if (!sync) return d;
    d["serial"] = int64_t(sync->serial);
    d["structure"] = int64_t(sync->structure);
    d["piece"] = int64_t(sync->piece);
    d["ok"] = sync->ok;
    d["message"] = godot::String::utf8(sync->message.c_str());
    d["name"] = godot::String::utf8(sync->name.c_str());
    d["owner"] = godot::String::utf8(sync->owner.c_str());
    d["mine"] = sync->mine;
    d["selling"] = sync->selling;
    d["sales_tax"] = int64_t(sync->sales_tax);
    d["pool"] = int64_t(sync->pool);
    d["upkeep"] = double(sync->upkeep);
    d["capacity"] = int64_t(sync->capacity);
    d["look"] = godot::String::utf8(sync->look.c_str());
    d["quartermaster"] = sync->quartermaster;  // (H12: its owner the city's mayor)
    d["city"] = godot::String::utf8(sync->city.c_str());
    d["my_standing"] = int64_t(sync->my_standing);
    godot::Array stock;
    for (const core::net::VendorSync::Stock& s : sync->stock) {
        godot::Dictionary e;
        e["id"] = int64_t(s.item.id);
        e["def_id"] = godot::String::utf8(s.item.def_id.c_str());
        e["grade"] = int64_t(s.item.grade);
        e["mark"] = int64_t(s.item.mark);
        e["quantity"] = int64_t(s.item.quantity);
        e["custom_name"] = godot::String::utf8(s.item.custom_name.c_str());
        e["color_json"] = godot::String::utf8(s.item.color_json.c_str());
        e["price"] = int64_t(s.price);
        e["tier"] = int64_t(s.tier);
        stock.append(e);
    }
    d["stock"] = stock;
    return d;
}

int64_t SwbfoClient::city_quest_request(const godot::Dictionary& request) {
    if (!client()) return 0;
    core::net::CityQuestRequest r;
    r.structure = uint64_t(int64_t(request.get("structure", 0)));
    r.piece = uint64_t(int64_t(request.get("piece", 0)));
    r.action = uint8_t(std::clamp<int64_t>(int64_t(request.get("action", 0)), 0, 255));
    r.quest = uint64_t(int64_t(request.get("quest", 0)));
    r.title = godot::String(request.get("title", "")).utf8().get_data();
    r.text = godot::String(request.get("text", "")).utf8().get_data();
    const godot::Array steps = request.get("steps", godot::Array());
    for (int64_t i = 0; i < steps.size() && i < 8; ++i) {
        const godot::Dictionary s = steps[i];
        core::net::CityQuestStepWire w;
        w.kind = uint8_t(std::clamp<int64_t>(int64_t(s.get("kind", 0)), 0, 255));
        w.target = godot::String(s.get("target", "")).utf8().get_data();
        w.label = godot::String(s.get("label", "")).utf8().get_data();
        w.count = uint16_t(std::clamp<int64_t>(int64_t(s.get("count", 1)), 1, 65535));
        if (s.has("where")) {
            const godot::Vector3 at = s["where"];
            w.has_where = true;
            w.where = {double(at.x), double(at.y), double(at.z)};
        }
        w.radius = float(double(s.get("radius", 0.0)));
        r.steps.push_back(std::move(w));
    }
    r.credits = std::max<int64_t>(0, int64_t(request.get("credits", 0)));
    r.times = uint8_t(std::clamp<int64_t>(int64_t(request.get("times", 1)), 0, 255));
    r.tier = uint8_t(std::clamp<int64_t>(int64_t(request.get("tier", 2)), 0, 255));
    const godot::Array items = request.get("items", godot::Array());
    for (int64_t i = 0; i < items.size() && i < 32; ++i) r.items.push_back(uint64_t(int64_t(items[i])));
    return client()->city_quest_request(std::move(r));
}

godot::Dictionary SwbfoClient::take_city_quest_sync() {
    godot::Dictionary d;
    if (!client()) return d;
    const auto sync = client()->take_city_quest_sync();
    if (!sync) return d;
    const auto str = [](const std::string& s) { return godot::String::utf8(s.c_str()); };
    const auto steps_of = [&](const std::vector<core::net::CityQuestStepWire>& steps) {
        godot::Array out;
        for (const core::net::CityQuestStepWire& w : steps) {
            godot::Dictionary e;
            e["kind"] = int64_t(w.kind);
            e["target"] = str(w.target);
            e["label"] = str(w.label);
            e["count"] = int64_t(w.count);
            if (w.has_where) e["where"] = godot::Vector3(w.where.x, w.where.y, w.where.z);
            e["radius"] = double(w.radius);
            out.append(e);
        }
        return out;
    };
    d["serial"] = int64_t(sync->serial);
    d["structure"] = int64_t(sync->structure);
    d["piece"] = int64_t(sync->piece);
    d["ok"] = sync->ok;
    d["message"] = str(sync->message);
    d["city"] = str(sync->city);
    d["standing"] = int64_t(sync->standing);
    d["citizen"] = sync->citizen;
    d["mine_posted"] = int64_t(sync->mine_posted);
    d["mine_limit"] = int64_t(sync->mine_limit);
    d["city_posted"] = int64_t(sync->city_posted);
    d["city_limit"] = int64_t(sync->city_limit);
    d["xp_left"] = int64_t(sync->xp_left);
    godot::Array quests;
    for (const core::net::CityQuestSync::Entry& q : sync->quests) {
        godot::Dictionary e;
        e["id"] = int64_t(q.id);
        e["title"] = str(q.title);
        e["text"] = str(q.text);
        e["author"] = str(q.author);
        e["credits"] = int64_t(q.credits);
        godot::Array items;
        for (const core::ItemInstance& inst : q.items) {
            godot::Dictionary i;
            i["id"] = int64_t(inst.id);
            i["def_id"] = str(inst.def_id);
            i["grade"] = int64_t(inst.grade);
            i["mark"] = int64_t(inst.mark);
            i["quantity"] = int64_t(inst.quantity);
            i["custom_name"] = str(inst.custom_name);
            items.append(i);
        }
        e["items"] = items;
        e["times"] = int64_t(q.times);
        e["open"] = int64_t(q.open);
        e["tier"] = int64_t(q.tier);
        e["expires"] = int64_t(q.expires);
        e["mine"] = q.mine;
        e["taken"] = q.taken;
        e["done"] = q.done;
        e["steps"] = steps_of(q.steps);
        quests.append(e);
    }
    d["quests"] = quests;
    godot::Array creatures;
    for (const core::net::CityQuestSync::Choice& c : sync->creatures) {
        godot::Dictionary e;
        e["id"] = str(c.id);
        e["name"] = str(c.name);
        e["level"] = int64_t(c.level);
        creatures.append(e);
    }
    d["creatures"] = creatures;
    godot::Array villagers;
    for (const core::net::CityQuestSync::Choice& c : sync->villagers) {
        godot::Dictionary e;
        e["name"] = str(c.name);
        e["where"] = godot::Vector3(c.where.x, c.where.y, c.where.z);
        villagers.append(e);
    }
    d["villagers"] = villagers;
    return d;
}

godot::Array SwbfoClient::get_terrain_patches() const {
    godot::Array out;
    for (const core::TerrainPatch& p : ground_.patches()) {
        godot::Dictionary d;
        d["x"] = p.x;
        d["z"] = p.z;
        d["yaw"] = p.yaw;
        d["min_x"] = p.min_x;
        d["min_z"] = p.min_z;
        d["max_x"] = p.max_x;
        d["max_z"] = p.max_z;
        d["feather"] = p.feather;
        d["feather_kind"] = p.feather_kind;
        d["height"] = p.height;
        out.append(d);
    }
    return out;
}

godot::Dictionary SwbfoClient::get_career() const {
    const core::Career career = client() ? client()->career().career : core::Career{};
    godot::Dictionary stats;
    for (const auto& [key, value] : career) stats[godot::String::utf8(key.c_str())] = value;
    godot::Array medals;
    for (const core::MedalDef& def : core::medal_defs()) {
        const std::string id(def.id);
        const auto it = career.find("medal." + id);
        const int64_t times = it != career.end() ? it->second : 0;
        const core::MedalLevel level = core::medal_level(times);
        godot::Dictionary m;
        m["id"] = godot::String::utf8(id.c_str());
        m["name"] = godot::String::utf8(std::string(def.name).c_str());
        m["award"] = godot::String::utf8(std::string(def.award).c_str());
        m["how"] = godot::String::utf8(std::string(def.how).c_str());
        m["need"] = int64_t(def.need);
        m["weapon"] = def.weapon;
        m["times"] = times;
        m["level"] = godot::String::utf8(std::string(core::medal_level_name(level)).c_str());
        m["next"] = size_t(level) < core::medal_level_needs.size() ? core::medal_level_needs[size_t(level)] : int64_t(0);
        medals.push_back(m);
    }
    godot::Dictionary out;
    out["stats"] = stats;
    out["medals"] = medals;
    return out;
}

godot::Array SwbfoClient::get_professions() const {
    godot::Array out;
    if (client()) {
        for (const core::ProfessionProgress& p : client()->professions().professions) {
            godot::Dictionary entry;
            entry["id"] = godot::String::utf8(p.id.c_str());
            entry["xp"] = p.xp;
            entry["trained"] = int64_t(p.trained);
            entry["paid"] = int64_t(p.paid);
            godot::Array perks, paid_perks;
            for (const std::string& id : p.perks) perks.push_back(godot::String::utf8(id.c_str()));
            for (const std::string& id : p.paid_perks) paid_perks.push_back(godot::String::utf8(id.c_str()));
            entry["perks"] = perks;
            entry["paid_perks"] = paid_perks;
            out.push_back(entry);
        }
    }
    return out;
}

godot::Dictionary SwbfoClient::get_bank() const {
    godot::Dictionary out;
    godot::Array items;
    if (client()) {
        out["credits"] = int64_t(client()->bank_credits());
        for (const core::ItemInstance& item : client()->bank_items()) {
            godot::Dictionary d;
            d["id"] = int64_t(item.id);
            d["def_id"] = godot::String::utf8(item.def_id.c_str());
            d["grade"] = int64_t(item.grade);
            d["mark"] = int64_t(item.mark);
            d["custom_name"] = godot::String::utf8(item.custom_name.c_str());
            items.push_back(d);
        }
    } else {
        out["credits"] = int64_t(0);
    }
    out["items"] = items;
    return out;
}

void SwbfoClient::service(int64_t action, const godot::String& id, int64_t amount, int64_t item_id) {
    if (client()) client()->service(uint8_t(action), std::string(id.utf8().get_data()), amount, uint64_t(item_id));
}

godot::Dictionary SwbfoClient::get_slot_spin() const {
    const core::net::SlotSpin spin = client() ? client()->slot_spin() : core::net::SlotSpin{};
    godot::Dictionary out;
    out["serial"] = int64_t(spin.serial);
    godot::Array reels;
    for (const uint8_t symbol : spin.reels) reels.push_back(int64_t(symbol));
    out["reels"] = reels;
    out["bet"] = spin.bet;
    out["payout"] = spin.payout;
    // The character's record at the Lugjacks, every visit (bug report 196).
    out["lifetime_pulls"] = spin.lifetime_pulls;
    out["lifetime_staked"] = spin.lifetime_staked;
    out["lifetime_paid"] = spin.lifetime_paid;
    return out;
}

godot::Dictionary SwbfoClient::get_slot_machine() const {
    godot::Dictionary out;
    godot::Array bets, weights, pays;
    for (const int64_t bet : core::slot_bets) bets.push_back(bet);
    for (const int weight : core::slot_reel_weights) weights.push_back(int64_t(weight));
    for (const core::SlotPayRow& row : core::slot_pay_table()) {
        godot::Dictionary d;
        d["name"] = godot::String::utf8(row.name);
        d["multiplier"] = int64_t(row.multiplier);
        godot::Array shows;
        for (const int8_t symbol : row.shows) shows.push_back(int64_t(symbol));
        d["shows"] = shows;
        pays.push_back(d);
    }
    out["bets"] = bets;
    out["weights"] = weights;
    out["pays"] = pays;
    out["interval"] = core::slot_spin_interval;
    out["rtp"] = core::slot_return_to_player();
    return out;
}

namespace {

godot::Dictionary sabacc_card_dict(const core::net::SabaccCardState& c) {
    static const char* kinds[] = {"table", "plus", "minus", "flip", "flip_2_4", "flip_3_6", "flip_5_7",
                                  "double", "tiebreaker", "variable"};
    const core::SabaccCard card{core::SabaccCardType(std::min<int>(c.type, 9)), c.value};
    godot::Dictionary d;
    d["type"] = int64_t(c.type);
    d["kind"] = godot::String(kinds[std::min<int>(c.type, 9)]);
    d["value"] = int64_t(c.value);
    d["counted"] = int64_t(c.counted);
    d["from_hand"] = c.from_hand;
    d["grade"] = int64_t(c.grade);  // 0 plain, 1 silver, 2 gold, 3 rainbow
    d["label"] = godot::String::utf8(core::sabacc_card_label(card).c_str());
    d["choices"] = int64_t(core::sabacc_card_choices(card));
    godot::Array emblems;  // (its emblems' item ids: docs/SABACC.md, Emblems)
    for (const std::string& e : c.emblems) emblems.push_back(godot::String::utf8(e.c_str()));
    d["emblems"] = emblems;
    return d;
}

} // namespace

godot::Dictionary SwbfoClient::get_sabacc() const {
    const core::net::SabaccSync s = client() ? client()->sabacc() : core::net::SabaccSync{};
    godot::Dictionary out;
    out["table"] = godot::String::utf8(s.table.c_str());
    godot::PackedStringArray deck;
    for (const std::string& id : s.deck) deck.push_back(godot::String::utf8(id.c_str()));
    out["deck"] = deck;
    godot::Array seekers;
    for (const core::net::SabaccSeeker& sk : s.seekers) {
        godot::Dictionary d;
        d["entity"] = int64_t(sk.entity);
        d["name"] = godot::String::utf8(sk.name.c_str());
        d["stake"] = sk.stake;
        seekers.push_back(d);
    }
    out["seekers"] = seekers;
    out["seeking"] = s.seeking;
    out["note"] = godot::String::utf8(s.note.c_str());
    out["game"] = int64_t(s.game);
    out["house"] = s.house;
    out["practice"] = s.practice;
    out["stake"] = s.stake;
    out["opponent"] = godot::String::utf8(s.opponent.c_str());
    out["you"] = int64_t(s.you);
    out["turn"] = int64_t(s.turn);
    out["phase"] = int64_t(s.phase);
    out["set_number"] = int64_t(s.set_number);
    out["sets_to_win"] = int64_t(s.sets_to_win);
    out["set_end"] = int64_t(s.set_end);
    out["set_winner"] = int64_t(s.set_winner);
    out["winner"] = int64_t(s.winner);
    out["played"] = s.played;
    godot::Array boards, totals, standing, tiebreaker, sets;
    for (size_t p = 0; p < 2; ++p) {
        godot::Array board;
        int total = 0;
        for (const core::net::SabaccCardState& c : s.boards[p]) {
            board.push_back(sabacc_card_dict(c));
            total += c.counted;
        }
        boards.push_back(board);
        totals.push_back(int64_t(total));
        standing.push_back(s.standing[p]);
        tiebreaker.push_back(s.tiebreaker[p]);
        sets.push_back(int64_t(s.sets[p]));
    }
    out["boards"] = boards;
    out["totals"] = totals;
    out["standing"] = standing;
    out["tiebreaker"] = tiebreaker;
    out["sets"] = sets;
    godot::Array hand;
    for (const core::net::SabaccCardState& c : s.hand) hand.push_back(sabacc_card_dict(c));
    out["hand"] = hand;
    out["their_hand"] = int64_t(s.their_hand);
    out["turn_left"] = s.turn_left;
    out["payout"] = s.payout;
    out["next_draw"] = int64_t(s.next_draw);
    godot::Array stakes;
    for (const int64_t stake : core::sabacc_stakes) stakes.push_back(stake);
    out["stakes"] = stakes;
    return out;
}

godot::Dictionary SwbfoClient::get_arcade() const {
    const core::net::ArcadeSync s = client() ? client()->arcade() : core::net::ArcadeSync{};
    const auto lines = [](const std::vector<core::net::ArcadeSync::Line>& from) {
        godot::Array out;
        for (const core::net::ArcadeSync::Line& l : from) {
            out.push_back(godot::Array::make(godot::String::utf8(l.name.c_str()), l.score));
        }
        return out;
    };
    godot::Dictionary out;
    out["revision"] = int64_t(s.revision);
    out["game"] = int64_t(s.game);
    out["seed"] = int64_t(s.seed);
    out["cabinet"] = godot::String::utf8(s.cabinet.c_str());
    out["over"] = s.over;
    out["score"] = s.score;
    out["here_place"] = int64_t(s.here_place);
    out["galaxy_place"] = int64_t(s.galaxy_place);
    out["here"] = godot::String::utf8(s.here.c_str());
    out["here_scores"] = lines(s.here_scores);
    out["galaxy_scores"] = lines(s.galaxy_scores);
    out["best"] = s.best;
    out["note"] = godot::String::utf8(s.note.c_str());
    out["cost"] = core::arcade_play_cost;
    return out;
}

void SwbfoClient::arcade_steps(int64_t game, const godot::PackedInt32Array& steps) {
    if (!client()) return;
    for (const int32_t step : steps) client()->arcade_step(uint32_t(game), uint16_t(step));
}

godot::Dictionary SwbfoClient::get_roulette_spin() const {
    const core::net::RouletteSpin spin = client() ? client()->roulette_spin() : core::net::RouletteSpin{};
    godot::Dictionary out;
    out["serial"] = int64_t(spin.serial);
    out["pocket"] = int64_t(spin.pocket);
    out["spot"] = godot::String::utf8(spin.spot.c_str());
    out["stake"] = spin.stake;
    out["payout"] = spin.payout;
    // The character's record at the wheels, every visit.
    out["lifetime_spins"] = spin.lifetime_spins;
    out["lifetime_staked"] = spin.lifetime_staked;
    out["lifetime_paid"] = spin.lifetime_paid;
    return out;
}

godot::Dictionary SwbfoClient::get_beacon() const {
    godot::Dictionary out;
    const core::GameClient* c = client();
    out["planet"] = godot::String::utf8(c ? c->beacon_planet().c_str() : "");
    out["starport"] = godot::String::utf8(c ? c->beacon_starport().c_str() : "");
    out["here"] = godot::String::utf8(c ? c->beacon_here().c_str() : "");
    return out;
}

godot::Dictionary SwbfoClient::get_roulette_wheel() const {
    godot::Dictionary out;
    godot::Array stakes, wheel, blue;
    for (const int64_t stake : core::roulette_stakes) stakes.push_back(stake);
    for (const int pocket : core::roulette_wheel) wheel.push_back(int64_t(pocket));
    for (int n = 0; n < core::roulette_pockets; ++n) blue.push_back(core::roulette_blue(n));
    // What each kind of bet returns on a stake of 10: when it wins, and on
    // the zero (the Jubilee). (The screen's table says it in words.)
    godot::Dictionary pays;
    for (const char* spot : {"n1", "blue", "d1"}) {  // (1 wins each)
        godot::Dictionary p;
        p["win"] = core::roulette_return(spot, 1, 10);
        p["zero"] = core::roulette_return(spot, 0, 10);
        p["rtp"] = core::roulette_return_to_player(spot);
        pays[godot::String(spot)] = p;
    }
    out["stakes"] = stakes;
    out["wheel"] = wheel;
    out["blue"] = blue;
    out["interval"] = core::roulette_spin_interval;
    out["pays"] = pays;
    return out;
}

// Stage 12 ---------------------------------------------------------------

namespace {

godot::Dictionary companion_dictionary(const core::CompanionRecord& r, const core::SpecialistBook* book) {
    godot::Dictionary d;
    d["id"] = int64_t(r.id);
    d["template"] = godot::String::utf8(r.template_id.c_str());
    d["name"] = godot::String::utf8(r.name.c_str());
    d["origin"] = godot::String::utf8(r.origin.c_str());
    // docs/COMPANIONS.md: its Mk and progress, grade, lean, sockets and perks.
    d["mark"] = int64_t(std::max(0, r.mark));
    d["mark_xp"] = r.mark_xp;
    d["mark_cost"] = int64_t(core::companion_mark_cost(r.mark));  // (toward the next; 0 at Mk X)
    d["grade"] = int64_t(r.grade);
    d["grade_name"] = godot::String::utf8(std::string(core::item_grade_name(r.grade)).c_str());
    d["lean"] = godot::String::utf8(std::string(core::companion_lean_name(r.lean)).c_str());
    d["sockets"] = int64_t(r.sockets);
    godot::PackedStringArray augments;
    for (const std::string& a : r.augments) augments.push_back(godot::String::utf8(a.c_str()));
    d["augments"] = augments;
    godot::PackedInt32Array perks;
    for (const uint8_t p : r.perks) perks.push_back(p);
    d["perks"] = perks;
    d["behaviors_off"] = int64_t(r.behaviors_off);
    // What it fields with, before its owner's perks (Pack Leader and the rest).
    if (const core::CompanionTemplate* tpl = book ? book->companion(r.template_id) : nullptr) {
        const core::CompanionStats st = core::companion_stats(*book, *tpl, r);
        d["max_health"] = st.max_health;
        d["hit_damage"] = st.damage;
        d["attack_cooldown"] = st.attack_cooldown;
        d["run_speed"] = st.speed;
        d["mitigation"] = st.mitigation;
    }
    d["health"] = r.health;
    d["damage"] = r.damage;
    d["speed"] = r.speed;
    d["colors"] = int64_t(r.colors);
    godot::PackedStringArray modules;
    for (const std::string& m : r.modules) modules.push_back(godot::String::utf8(m.c_str()));
    d["modules"] = modules;
    d["mount"] = r.mount;
    d["tactical_strain"] = r.tactical;
    return d;
}

godot::Dictionary listing_dictionary(const core::BazaarListing& l) {
    godot::Dictionary d;
    d["id"] = int64_t(l.id);
    d["seller"] = godot::String::utf8(l.seller_name.c_str());
    d["shop"] = godot::String::utf8(l.shop.c_str());
    d["def_id"] = godot::String::utf8(l.item.def_id.c_str());
    d["grade"] = int64_t(l.item.grade);
    d["mark"] = int64_t(l.item.mark);
    d["quantity"] = int64_t(l.item.quantity);
    d["custom_name"] = godot::String::utf8(l.item.custom_name.c_str());
    d["color_json"] = godot::String::utf8(l.item.color_json.c_str());
    d["price"] = int64_t(l.price);
    d["listed_at"] = int64_t(l.listed_at);
    // A vendor's stock (H9): bought at the vendor, found by its place.
    d["vendor"] = int64_t(l.vendor);
    d["place"] = godot::String::utf8(l.place.c_str());
    d["position"] = godot::Vector3(l.position.x, l.position.y, l.position.z);
    d["other_planet"] = l.other_planet;
    return d;
}

} // namespace

void SwbfoClient::specialist(int64_t action, const godot::String& id, int64_t target, const godot::Vector3& position,
                           int64_t amount, int64_t item_id, const godot::String& text) {
    if (!client()) return;
    core::net::SpecialistRequest r;
    r.action = uint8_t(std::clamp<int64_t>(action, 0, 255));
    r.id = to_std(id);
    r.target = uint32_t(std::max<int64_t>(0, target));
    r.position = {position.x, position.y, position.z};
    r.amount = amount;
    r.item_id = uint64_t(std::max<int64_t>(0, item_id));
    r.text = to_std(text);
    client()->specialist_request(r);
}

godot::Dictionary SwbfoClient::get_specialist() const {
    godot::Dictionary out;
    if (!client()) return out;
    const core::net::SpecialistSync& s = client()->specialist();
    out["revision"] = int64_t(s.revision);
    godot::Array abilities;
    for (const core::net::AbilityStatus& a : s.abilities) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(a.id.c_str());
        d["cooldown"] = double(a.cooldown);
        abilities.push_back(d);
    }
    out["abilities"] = abilities;
    godot::Array effects;
    for (const core::net::EffectStatus& e : s.effects) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(e.id.c_str());
        d["name"] = godot::String::utf8(e.name.c_str());
        d["remaining"] = double(e.remaining);
        d["duration"] = double(e.duration);
        d["flags"] = int64_t(e.flags);
        // What it does (bug report 127): its stats by name, its heal and damage a second.
        godot::Array mods;
        for (const core::StatModifier& m : e.modifiers) {
            godot::Dictionary md;
            md["stat"] = godot::String::utf8(std::string(core::stat_name(m.stat)).c_str());
            md["add"] = m.add;
            md["multiply"] = m.multiply;
            mods.push_back(md);
        }
        d["modifiers"] = mods;
        d["heal_per_second"] = double(e.heal_per_second);
        d["damage_per_second"] = double(e.damage_per_second);
        d["damage_type"] = godot::String::utf8(std::string(core::damage_type_name(core::DamageType(
            std::min<int>(e.damage_type, int(core::damage_type_count) - 1)))).c_str());
        effects.push_back(d);
    }
    out["effects"] = effects;
    godot::Array companions;
    for (const core::CompanionRecord& r : s.companions) companions.push_back(companion_dictionary(r, companion_book_.get()));
    out["companions"] = companions;
    out["active_companion"] = int64_t(s.active_companion);
    out["companion_entity"] = int64_t(s.companion_entity);
    out["second_companion"] = int64_t(s.second_companion);  // a second fielded at once (The Pack)
    out["second_entity"] = int64_t(s.second_entity);
    out["companion_cooldown"] = double(s.companion_cooldown);
    out["companion_mode"] = int64_t(s.companion_mode);
    out["companion_slot"] = int64_t(s.companion_slot);
    godot::Array samples;
    for (const core::DnaSample& d : s.samples) {
        godot::Dictionary e;
        e["id"] = int64_t(d.id);
        e["template"] = godot::String::utf8(d.template_id.c_str());
        e["quality"] = d.quality;
        samples.push_back(e);
    }
    out["samples"] = samples;
    godot::Array bazaar, mine, prices;
    for (const core::BazaarListing& l : s.bazaar) bazaar.push_back(listing_dictionary(l));
    for (const core::BazaarListing& l : s.my_listings) mine.push_back(listing_dictionary(l));
    for (const auto& [def, p] : s.prices) {
        godot::Dictionary d;
        d["def_id"] = godot::String::utf8(def.c_str());
        d["count"] = int64_t(p.count);
        d["low"] = int64_t(p.low);
        d["high"] = int64_t(p.high);
        d["average"] = int64_t(p.average);
        d["last"] = int64_t(p.last);
        prices.push_back(d);
    }
    out["bazaar"] = bazaar;
    out["my_listings"] = mine;
    out["prices"] = prices;
    out["performing"] = s.performing;
    out["bounty_flag"] = s.bounty_flag;
    out["inspiration_choice"] = godot::String::utf8(s.inspiration_choice.c_str());
    out["channel"] = godot::String::utf8(s.channel.c_str());
    godot::Array jobs;  // a Smuggler's: slices others asked of them
    for (const core::SliceJob& j : s.slice_jobs) {
        godot::Dictionary d;
        d["id"] = int64_t(j.id);
        d["owner_name"] = godot::String::utf8(j.owner_name.c_str());
        d["item_name"] = godot::String::utf8(j.item_name.c_str());
        d["slice"] = godot::String::utf8(j.slice.c_str());
        d["fee"] = int64_t(j.fee);
        d["expires_in"] = j.expires;
        jobs.push_back(d);
    }
    out["slice_jobs"] = jobs;
    out["channel_remaining"] = double(s.channel_remaining);
    godot::Array planets;  // who holds each planet, and its buff (bug report 127)
    for (const core::net::PlanetControlStatus& p : s.planet_control) {
        godot::Dictionary d;
        d["planet"] = godot::String::utf8(p.planet.c_str());
        d["side"] = int64_t(p.side);
        d["buff"] = godot::String::utf8(p.buff.c_str());
        d["detail"] = godot::String::utf8(p.detail.c_str());
        planets.push_back(d);
    }
    out["planet_control"] = planets;
    return out;
}

godot::Dictionary SwbfoClient::build_field() const {
    godot::Dictionary out;
    if (!client()) return out;
    const core::net::FieldState& f = client()->field();
    godot::Array marks;
    for (const core::net::FieldMark& m : f.marks) {
        godot::Dictionary d;
        d["entity"] = int64_t(m.entity);
        d["remaining"] = double(m.remaining);
        d["kind"] = int64_t(m.kind);  // 0 marked, 1 tracked, 2 bounty
        marks.push_back(d);
    }
    out["marks"] = marks;
    godot::PackedInt64Array cloaked;
    for (const uint32_t e : f.cloaked) cloaked.push_back(int64_t(e));
    // entity -> {style: "dance" | "music", radius, instrument (item id), choice (a dance's id or a song's)}
    godot::Dictionary performers;
    for (const core::net::FieldPerformer& p : f.performers) {
        godot::Dictionary d;
        d["style"] = p.style == core::net::FieldPerformer::music ? "music" : "dance";
        d["radius"] = double(p.radius);
        d["instrument"] = godot::String::utf8(p.instrument.c_str());
        d["choice"] = godot::String::utf8(p.choice.c_str());
        performers[int64_t(p.entity)] = d;
    }
    out["cloaked"] = cloaked;
    out["performers"] = performers;
    godot::Dictionary companions;  // companion entity -> owner entity
    for (const auto& [entity, owner] : f.companions) companions[int64_t(entity)] = int64_t(owner);
    out["companions"] = companions;
    godot::PackedInt64Array hostile_companions;  // whose owner may fight us (red chevrons)
    for (const uint32_t entity : f.hostile_companions) hostile_companions.push_back(int64_t(entity));
    out["hostile_companions"] = hostile_companions;
    // Creatures and outlaws near us that our quests want (objective chevrons;
    // the server's own count of them: admin report 370).
    godot::PackedInt64Array quest_prey;
    for (const uint32_t entity : f.quest_prey) quest_prey.push_back(int64_t(entity));
    out["quest_prey"] = quest_prey;
    godot::Array deployables;
    for (const core::net::FieldDeployable& d : f.deployables) {
        godot::Dictionary e;
        e["id"] = int64_t(d.id);
        e["kind"] = godot::String::utf8(std::string(core::deploy_kind_name(core::DeployKind(d.kind))).c_str());
        e["owner"] = int64_t(d.owner);
        e["friendly"] = d.friendly;
        e["position"] = to_godot(d.position);
        e["radius"] = double(d.radius);
        e["remaining"] = double(d.remaining);
        deployables.push_back(e);
    }
    out["deployables"] = deployables;
    godot::Array hazards;
    for (const core::net::FieldHazard& h : f.hazards) {
        godot::Dictionary e;
        e["id"] = int64_t(h.id);
        e["kind"] = godot::String::utf8(h.kind.c_str());
        e["position"] = to_godot(h.position);
        e["radius"] = double(h.radius);
        e["remaining"] = double(h.remaining);
        hazards.push_back(e);
    }
    out["hazards"] = hazards;
    godot::Dictionary flair;  // entity -> flags (1 holo flair, 2 inspired)
    for (const auto& [entity, flags] : f.flair) flair[int64_t(entity)] = int64_t(flags);
    out["flair"] = flair;
    // entity -> {action, target, position, serial, ongoing} (net::FieldAction)
    godot::Dictionary actions;
    for (const core::net::FieldAction& a : f.actions) {
        godot::Dictionary e;
        e["action"] = godot::String::utf8(a.action.c_str());
        e["target"] = int64_t(a.target);
        e["position"] = to_godot(a.position);
        e["serial"] = int64_t(a.serial);
        e["ongoing"] = a.ongoing;
        actions[int64_t(a.entity)] = e;
    }
    out["actions"] = actions;
    return out;
}

godot::Dictionary SwbfoClient::get_specialist_book(const godot::String& path) {
    godot::Dictionary out;
    core::SpecialistBook book;
    try {
        book.load(to_std(path));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("get_specialist_book: ", error.what());
        return out;
    }
    godot::Dictionary abilities;
    for (const core::AbilityDef& a : book.abilities()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(a.id.c_str());
        d["name"] = godot::String::utf8(a.name.c_str());
        d["description"] = godot::String::utf8(a.description.c_str());
        d["profession"] = godot::String::utf8(a.profession.c_str());
        d["level"] = int64_t(a.level);
        d["effect"] = godot::String::utf8(std::string(core::ability_effect_name(a.effect)).c_str());
        d["target"] = godot::String::utf8(std::string(core::ability_target_name(a.target)).c_str());
        d["deploy"] = godot::String::utf8(std::string(core::deploy_kind_name(a.deploy)).c_str());
        d["cooldown"] = a.cooldown;
        d["range"] = a.range;
        d["radius"] = a.radius;
        d["duration"] = a.duration;
        d["channel"] = a.channel;
        d["channel_name"] = godot::String::utf8(a.channel_name.c_str());  // its progress bar's ("Scouting")
        d["force"] = a.force;  // the Force it spends (docs/JEDI.md, J5)
        d["force_rate"] = a.force_rate;
        d["hold"] = a.hold;
        d["where"] = a.match_only ? "match" : a.world_only ? "world" : "both";
        abilities[d["id"]] = d;
    }
    out["abilities"] = abilities;
    godot::Dictionary companions;
    for (const core::CompanionTemplate& c : book.companions()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(c.id.c_str());
        d["name"] = godot::String::utf8(c.name.c_str());
        d["kind"] = godot::String::utf8(std::string(core::companion_kind_name(c.kind)).c_str());
        d["role"] = godot::String::utf8(std::string(core::companion_role_name(c.role)).c_str());
        d["look"] = godot::String::utf8(c.look.c_str());
        d["tier"] = int64_t(c.tier);
        d["level"] = int64_t(c.level);
        d["build_level"] = int64_t(c.build_level);
        d["health"] = c.health;
        d["damage"] = c.damage;
        d["mountable"] = c.mountable;
        d["tactical"] = c.tactical();
        d["radius"] = c.radius;
        d["height"] = c.height;
        companions[d["id"]] = d;
    }
    out["companions"] = companions;
    godot::Array modules;
    for (const core::DroidModule& m : book.modules()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(m.id.c_str());
        d["name"] = godot::String::utf8(m.name.c_str());
        d["description"] = godot::String::utf8(m.description.c_str());
        d["bay"] = godot::String::utf8(m.bay.c_str());
        d["level"] = int64_t(m.level);
        d["role"] = godot::String::utf8(m.role ? std::string(core::companion_role_name(*m.role)).c_str() : "");
        modules.push_back(d);
    }
    out["modules"] = modules;
    // Companion augments (docs/COMPANIONS.md, 4): what each fits and does.
    godot::Array augments;
    for (const core::CompanionAugment& a : book.augments()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(a.id.c_str());
        d["name"] = godot::String::utf8(a.name.c_str());
        d["description"] = godot::String::utf8(a.description.c_str());
        d["fits"] = godot::String::utf8(std::string(core::companion_kind_name(a.fits)).c_str());
        d["profession"] = godot::String::utf8(a.profession.c_str());
        d["level"] = int64_t(a.level);
        augments.push_back(d);
    }
    out["augments"] = augments;
    // Companion perks (docs/COMPANIONS.md, 3): three at each Mk, I to X.
    godot::Array companion_perks;
    for (const core::CompanionPerk& p : book.companion_perks()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(p.id.c_str());
        d["name"] = godot::String::utf8(p.name.c_str());
        d["description"] = godot::String::utf8(p.description.c_str());
        d["support"] = godot::String::utf8(p.support.c_str());
        d["mark"] = int64_t(p.mark);
        d["column"] = int64_t(p.column);
        d["behavior"] = godot::String::utf8(
            p.behavior == core::CompanionBehavior::none ? "" : std::string(core::companion_behavior_name(p.behavior)).c_str());
        companion_perks.push_back(d);
    }
    out["companion_perks"] = companion_perks;
    godot::Array slices;
    for (const core::SliceDef& s : book.slices()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(s.id.c_str());
        d["name"] = godot::String::utf8(s.name.c_str());
        d["description"] = godot::String::utf8(s.description.c_str());
        d["applies"] = godot::String::utf8(s.applies.c_str());
        d["level"] = int64_t(s.level);
        slices.push_back(d);
    }
    out["slices"] = slices;
    godot::Array inspirations;
    for (const core::InspirationDef& i : book.inspirations()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(i.id.c_str());
        d["name"] = godot::String::utf8(i.name.c_str());
        d["description"] = godot::String::utf8(i.description.c_str());
        d["kind"] = godot::String::utf8(i.kind.c_str());
        d["level"] = int64_t(i.level);
        inspirations.push_back(d);
    }
    out["inspirations"] = inspirations;
    companion_book_ = std::make_shared<const core::SpecialistBook>(std::move(book));
    return out;
}

godot::Array SwbfoClient::get_workbenches() const {
    godot::Array out;
    if (client()) {
        const auto& wbs = client()->workbenches();
        for (size_t i = 0; i < wbs.size(); ++i) {
            godot::Dictionary entry;
            entry["index"] = int64_t(i);
            entry["name"] = godot::String::utf8(wbs[i].name.c_str());
            entry["kind"] = godot::String::utf8(wbs[i].kind.c_str());
            entry["position"] = to_godot(wbs[i].position);
            entry["radius"] = wbs[i].radius;
            out.push_back(entry);
        }
    }
    return out;
}

int64_t SwbfoClient::get_materials_revision() const {
    return client() ? int64_t(client()->crafting().revision) : 0;
}

godot::Array SwbfoClient::get_materials() const {
    godot::Array out;
    if (client()) {
        for (const core::MaterialStack& m : client()->crafting().materials) {
            godot::Dictionary entry;
            entry["resource_id"] = godot::String::utf8(m.resource_id.c_str());
            entry["amount"] = m.amount;
            out.push_back(entry);
        }
    }
    return out;
}

godot::PackedStringArray SwbfoClient::get_blueprints() const {
    godot::PackedStringArray out;
    if (client()) {
        for (const std::string& id : client()->crafting().blueprints) out.push_back(godot::String::utf8(id.c_str()));
    }
    return out;
}

godot::Array SwbfoClient::get_presets() const {
    godot::Array out;
    if (client()) {
        for (const core::RecipePreset& p : client()->crafting().presets) {
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(p.name.c_str());
            entry["schematic_id"] = godot::String::utf8(p.schematic_id.c_str());
            godot::PackedStringArray rids, edefs;
            for (const std::string& s : p.resource_ids) rids.push_back(godot::String::utf8(s.c_str()));
            for (const std::string& s : p.enhancement_defs) edefs.push_back(godot::String::utf8(s.c_str()));
            entry["resource_ids"] = rids;
            entry["enhancement_defs"] = edefs;
            entry["exp_quality_pct"] = int64_t(p.exp_quality_pct);
            entry["mark"] = p.mark == core::preset_top_mark ? int64_t(-1) : int64_t(p.mark);  // (-1: the highest)
            out.push_back(entry);
        }
    }
    return out;
}

void SwbfoClient::gather_extract(const godot::String& category_name, const godot::String& resource_id) {
    if (client()) {
        const auto cat = core::resource_category_from_name(to_std(category_name));
        if (cat) client()->gather_extract(*cat, to_std(resource_id));
    }
}

void SwbfoClient::harvest_corpse(int64_t corpse_entity) {
    if (client() && corpse_entity > 0) {
        client()->harvest_corpse(uint32_t(corpse_entity));
    }
}

void SwbfoClient::salvage_item(int64_t item_id) {
    if (client() && item_id > 0) {
        client()->salvage_item(uint64_t(item_id));
    }
}

void SwbfoClient::salvage_junk(const godot::PackedInt64Array& item_ids) {
    if (client() == nullptr) return;
    std::vector<uint64_t> ids;
    for (int64_t i = 0; i < item_ids.size(); ++i) {
        if (item_ids[i] > 0) ids.push_back(uint64_t(item_ids[i]));
    }
    client()->salvage_junk(std::move(ids));
}

void SwbfoClient::craft_item(const godot::String& schematic_id, const godot::PackedStringArray& resource_ids,
                           const godot::PackedInt64Array& enhancement_ids, int64_t exp_quality_pct,
                           int64_t batch_count, int64_t mark) {
    if (!client()) return;
    std::vector<std::string> rids;
    rids.reserve(size_t(resource_ids.size()));
    for (int i = 0; i < resource_ids.size(); ++i) rids.push_back(to_std(resource_ids[i]));
    std::vector<uint64_t> eids;
    eids.reserve(size_t(enhancement_ids.size()));
    for (int i = 0; i < enhancement_ids.size(); ++i) eids.push_back(uint64_t(enhancement_ids[i]));
    client()->craft_item(to_std(schematic_id), std::move(rids), std::move(eids), int(exp_quality_pct), int(batch_count),
                         int(mark));
}

void SwbfoClient::dye_item(int64_t item_id, const godot::String& dye) {
    if (client()) client()->dye_item(uint64_t(item_id), to_std(dye));
}

void SwbfoClient::fit_augment(int64_t item_id, int64_t augment_id, int64_t socket) {
    if (client()) client()->fit_augment(uint64_t(item_id), uint64_t(augment_id), int(socket));
}

void SwbfoClient::save_recipe_preset(const godot::String& name, const godot::String& schematic_id,
                                   const godot::PackedStringArray& resource_ids,
                                   const godot::PackedStringArray& enhancement_defs, int64_t exp_quality_pct,
                                   int64_t mark) {
    if (!client()) return;
    std::vector<std::string> rids, edefs;
    for (int i = 0; i < resource_ids.size(); ++i) rids.push_back(to_std(resource_ids[i]));
    for (int i = 0; i < enhancement_defs.size(); ++i) edefs.push_back(to_std(enhancement_defs[i]));
    client()->save_recipe_preset(to_std(name), to_std(schematic_id), std::move(rids), std::move(edefs),
                                 int(exp_quality_pct), int(mark));
}

void SwbfoClient::delete_recipe_preset(const godot::String& name) {
    if (client()) client()->delete_recipe_preset(to_std(name));
}


godot::Dictionary SwbfoClient::get_quests() const {
    godot::Dictionary out;
    if (!client()) {
        return out;
    }
    const core::net::QuestSync& sync = client()->quests();
    // As last built, while nothing the server said of them has changed (every
    // quest, done ones and collections too, built anew every frame was half
    // a millisecond of a town's). Not with one against the clock: its time
    // left is worked out at each call.
    const auto timed = [](const core::net::QuestInfo& q) { return q.time_left > 0; };
    const bool keeps = std::none_of(sync.active.begin(), sync.active.end(), timed) &&
                       std::none_of(sync.collection_objects.begin(), sync.collection_objects.end(), timed);
    if (keeps && quests_kept_ && *quests_kept_ == sync) {
        return quests_value_.duplicate();
    }
    out["revision"] = int64_t(sync.revision);
    godot::Array active, completed, offers;
    const double age = client()->quests_age();
    for (const core::net::QuestInfo& q : sync.active) active.push_back(quest_dictionary(q, age));
    for (const std::string& title : sync.completed) completed.push_back(godot::String::utf8(title.c_str()));
    for (const core::net::QuestInfo& q : sync.offers) offers.push_back(quest_dictionary(q));
    out["active"] = active;
    out["completed"] = completed;
    out["offers"] = offers;
    out["offer_source"] = godot::String::utf8(sync.offer_source.c_str());
    out["offer_serial"] = int64_t(sync.offer_serial);
    out["offer_note"] = godot::String::utf8(sync.offer_note.c_str());
    godot::PackedStringArray ready;
    for (const std::string& giver : sync.ready_givers) ready.push_back(godot::String::utf8(giver.c_str()));
    out["ready_givers"] = ready;
    godot::PackedStringArray waiting;
    for (const std::string& giver : sync.waiting_givers) waiting.push_back(godot::String::utf8(giver.c_str()));
    out["waiting_givers"] = waiting;
    godot::PackedStringArray easy;
    for (const std::string& giver : sync.easy_givers) easy.push_back(godot::String::utf8(giver.c_str()));
    out["easy_givers"] = easy;  // waiting ones whose open work is all too easy
    // Each completed quest's questline (as "completed"), and each giver's
    // (ready or waiting): their emblem and marker color.
    godot::PackedStringArray completed_lines;
    for (const std::string& line : sync.completed_lines) completed_lines.push_back(godot::String::utf8(line.c_str()));
    out["completed_lines"] = completed_lines;
    godot::Dictionary giver_lines;
    for (size_t i = 0; i < sync.ready_givers.size() && i < sync.ready_lines.size(); ++i) {
        giver_lines[godot::String::utf8(sync.ready_givers[i].c_str())] = godot::String::utf8(sync.ready_lines[i].c_str());
    }
    for (size_t i = 0; i < sync.waiting_givers.size() && i < sync.waiting_lines.size(); ++i) {
        giver_lines[godot::String::utf8(sync.waiting_givers[i].c_str())] =
            godot::String::utf8(sync.waiting_lines[i].c_str());
    }
    out["giver_lines"] = giver_lines;
    // Collections (docs/THEMEPARKS.md, T6): each a quest dictionary (giver:
    // its category; steps: its slots) with "counts", "needs", "open", "done"
    // and "badge"; their slots on a use step here, as quests whose objects
    // stand in the world ("collection_objects"); and the badges earned.
    godot::Array collections, collection_objects;
    for (const core::net::CollectionInfo& c : sync.collections) {
        godot::Dictionary d = quest_dictionary(c.quest);
        godot::PackedInt32Array counts, needs;
        for (const uint16_t n : c.counts) counts.push_back(n);
        for (const uint16_t n : c.needs) needs.push_back(n);
        d["counts"] = counts;
        d["needs"] = needs;
        d["open"] = c.open;
        d["done"] = c.done;
        d["badge"] = godot::String::utf8(c.badge.c_str());
        collections.push_back(d);
    }
    for (const core::net::QuestInfo& q : sync.collection_objects) collection_objects.push_back(quest_dictionary(q, age));
    out["collections"] = collections;
    out["collection_objects"] = collection_objects;
    godot::PackedStringArray badges;
    for (const std::string& badge : sync.badges) badges.push_back(godot::String::utf8(badge.c_str()));
    out["badges"] = badges;
    quests_kept_.reset();
    if (keeps) {
        quests_kept_ = sync;
        quests_value_ = out.duplicate();
    }
    return out;
}

void SwbfoClient::talk_to(int64_t npc_entity) {
    if (client()) {
        client()->talk_to(uint32_t(npc_entity));
    }
}

void SwbfoClient::use_quest_object(const godot::String& quest_id, int64_t index) {
    if (client()) {
        client()->use_quest_object(to_std(quest_id), int(index));
    }
}

void SwbfoClient::apply_quest_item(const godot::String& quest_id, int64_t entity) {
    if (client()) {
        client()->apply_quest_item(to_std(quest_id), uint32_t(entity));
    }
}

void SwbfoClient::choose_reward(const godot::String& quest_id, int64_t index) {
    if (client()) {
        client()->choose_reward(to_std(quest_id), int(index));
    }
}

// A screen the player opened, for quests' "open" steps (Getting Started).
void SwbfoClient::report_screen_opened(const godot::String& screen) {
    if (client()) client()->report_screen_opened(to_std(screen));
}

void SwbfoClient::skip_quest_step(const godot::String& quest_id) {
    if (client()) {
        client()->skip_quest_step(to_std(quest_id));
    }
}

godot::Array SwbfoClient::take_comms() {
    godot::Array out;
    if (client()) {
        for (const core::net::QuestComm& comm : client()->take_comms()) {
            godot::Dictionary entry;
            entry["quest_id"] = godot::String::utf8(comm.quest_id.c_str());
            entry["from"] = godot::String::utf8(comm.from.c_str());
            entry["text"] = godot::String::utf8(comm.text.c_str());
            out.push_back(entry);
        }
    }
    return out;
}

void SwbfoClient::use_mission_terminal(int64_t index) {
    if (client()) {
        client()->use_mission_terminal(int(index));
    }
}

void SwbfoClient::use_city_mission_terminal(int64_t structure, int64_t piece) {
    if (client()) client()->use_city_mission_terminal(uint64_t(structure), uint64_t(piece));
}

void SwbfoClient::accept_quest(const godot::String& id) {
    if (client()) {
        client()->accept_quest(to_std(id));
    }
}

void SwbfoClient::abandon_quest(const godot::String& id) {
    if (client()) {
        client()->abandon_quest(to_std(id));
    }
}

// Vehicle classes (a battlefield's, or the world's) as the client shows them.
godot::Array vehicle_class_dicts(std::span<const core::VehicleClass> classes) {
    godot::Array vehicles;
    for (const core::VehicleClass& v : classes) {
        godot::Dictionary entry;
        entry["name"] = godot::String::utf8(v.name.c_str());
        entry["label"] = godot::String::utf8(v.label.c_str());
        entry["kind"] = v.kind == core::VehicleKind::walker   ? "walker"
                        : v.kind == core::VehicleKind::turret ? "turret"
                        : v.kind == core::VehicleKind::flyer  ? "flyer"
                                                              : "hover";
        entry["model"] = godot::String::utf8(v.model.generic_string().c_str());  // absolute or game-relative path
        entry["max_health"] = v.max_health;
        entry["altitude"] = v.altitude;
        entry["follow_ground"] = v.follow_ground;  // drawn tilted with the ground (vehicles.gd)
        entry["eye"] = to_godot(v.eye);
        // Its guns' reach round its heading (radians; core vehicle_aim), for the reticle.
        entry["yaw_min"] = v.yaw_min;
        entry["yaw_max"] = v.yaw_max;
        entry["pitch_min"] = v.pitch_min;
        entry["pitch_max"] = v.pitch_max;
        godot::Array seats;
        for (const core::VehicleSeat& seat : v.seats) {
            godot::Dictionary s;
            s["name"] = godot::String::utf8(seat.name.c_str());
            s["eye"] = to_godot(seat.eye);
            s["turret_node"] = godot::String::utf8(seat.turret_node.c_str());
            s["pitch_node"] = godot::String::utf8(seat.pitch_node.c_str());
            seats.push_back(s);
        }
        entry["seats"] = seats;
        entry["track_center"] = to_godot(v.track_center);
        entry["track_offset"] = to_godot(v.track_offset);
        entry["bounds_min"] = to_godot(v.bounds_min);
        entry["bounds_max"] = to_godot(v.bounds_max);
        if (v.has_landed_box) {
            // A flyer's box landed, as it's drawn then (admin report 375).
            entry["landed_bounds_min"] = to_godot(v.landed_min);
            entry["landed_bounds_max"] = to_godot(v.landed_max);
        }
        entry["explosion_effect"] = godot::String::utf8(v.explosion_effect.c_str());
        entry["explosion_radius"] = v.explosion_outer;
        // Its end (vehicles.gd draws it as it's seen to go).
        entry["death_sound"] = godot::String::utf8(v.death_sound.c_str());
        entry["explosion_sound"] = godot::String::utf8(v.explosion_sound.c_str());
        if (v.explosion_offset) entry["explosion_offset"] = to_godot(*v.explosion_offset);
        entry["final_explosion_effect"] = godot::String::utf8(v.final_explosion_effect.c_str());
        entry["final_explosion_sound"] = godot::String::utf8(v.final_explosion_sound.c_str());
        entry["final_explosion_offset"] = to_godot(v.final_explosion_offset);
        entry["destroyed_model"] = godot::String::utf8(v.destroyed_model.generic_string().c_str());
        godot::Array chunks;
        for (const core::VehicleClass::Chunk& c : v.chunks) {
            godot::Dictionary e;
            e["model"] = godot::String::utf8(c.model.generic_string().c_str());
            e["speed"] = c.speed;
            e["up_factor"] = c.up_factor;
            e["omega"] = to_godot(c.omega);
            e["trail"] = godot::String::utf8(c.trail.c_str());
            e["terrain_effect"] = godot::String::utf8(c.terrain_effect.c_str());
            e["smoke"] = godot::String::utf8(c.smoke.c_str());
            e["smoke_at"] = to_godot(c.smoke_at);
            e["debris"] = c.debris;
            chunks.push_back(e);
        }
        entry["chunks"] = chunks;
        // Its explosion's shake of the view near it (admin report 358): how
        // much, how long (s), how far (m); 0: none.
        entry["explosion_shake"] = v.explosion_shake;
        entry["explosion_shake_length"] = v.explosion_shake_length;
        entry["explosion_shake_radius"] = v.explosion_shake_radius;
        entry["swg_explosion"] = godot::String::utf8(v.swg_explosion.c_str());
        entry["swg_damage_effect"] = godot::String::utf8(v.swg_damage_effect.c_str());
        entry["engine_sound"] = godot::String::utf8(v.engine_sound.c_str());
        entry["stride_speed"] = v.stride_speed;
        // Its top speed ahead (not boosting): its engine's sound goes by it.
        entry["top_speed"] = v.kind == core::VehicleKind::flyer ? v.max_speed : v.forward_speed;
        entry["min_speed"] = v.min_speed;      // a flyer's least
        entry["boost_speed"] = v.boost_speed;  // and boosting
        entry["rider_seat"] = to_godot(v.rider_seat);
        entry["wake_effect"] = godot::String::utf8(v.wake_effect.c_str());
        entry["step_sound"] = godot::String::utf8(v.step_sound.c_str());
        entry["stomp_effect"] = godot::String::utf8(v.stomp_effect.c_str());
        entry["rider_pose"] = godot::String::utf8(v.rider_pose.c_str());
        godot::Array damage_effects;
        for (const core::VehicleClass::DamageEffect& d : v.damage_effects) {
            godot::Dictionary e;
            e["effect"] = godot::String::utf8(d.effect.c_str());
            e["start"] = d.start;
            e["stop"] = d.stop;
            e["at"] = to_godot(d.at);
            damage_effects.push_back(e);
        }
        entry["damage_effects"] = damage_effects;
        // Its wheels and treads, whose textures scroll as it goes (vehicles.gd).
        godot::Array wheels;
        for (const core::VehicleClass::Wheel& w : v.wheels) {
            godot::Dictionary e;
            e["node"] = godot::String::utf8(w.node.c_str());
            godot::PackedStringArray materials;
            for (const std::string& m : w.materials) materials.push_back(godot::String::utf8(m.c_str()));
            e["materials"] = materials;
            e["veloc_to_u"] = w.veloc_to_u;
            e["veloc_to_v"] = w.veloc_to_v;
            e["omega_to_u"] = w.omega_to_u;
            e["omega_to_v"] = w.omega_to_v;
            wheels.push_back(e);
        }
        entry["wheels"] = wheels;
        entry["map_texture"] = godot::String::utf8(v.map_texture.c_str());
        entry["health_texture"] = godot::String::utf8(v.health_texture.c_str());
        entry["is_transport"] = v.is_transport;
        entry["contrail_effect"] = godot::String::utf8(v.contrail_effect.c_str());
        godot::Array thrusts;
        for (const core::VehicleClass::Thrust& t : v.thrusts) {
            godot::Dictionary e;
            e["effect"] = godot::String::utf8(t.effect.c_str());
            e["at"] = to_godot(t.at);
            e["min_scale"] = t.min_scale;
            e["max_scale"] = t.max_scale;
            thrusts.push_back(e);
        }
        entry["thrusts"] = thrusts;
        // Its contrails and boost sounds (Battlefront's ContrailEffect and
        // BoostSound, bug report 218: vehicles.gd).
        godot::Array contrails;
        for (const core::VehicleClass::Contrail& c : v.contrails) {
            godot::Dictionary e;
            e["effect"] = godot::String::utf8(c.effect.c_str());
            e["at"] = to_godot(c.at);
            e["min_speed"] = c.min_speed;
            e["min_scale"] = c.min_scale;
            e["max_scale"] = c.max_scale;
            contrails.push_back(e);
        }
        entry["contrails"] = contrails;
        godot::Array boost_sounds;
        for (const core::VehicleClass::BoostSound& b : v.boost_sounds) {
            godot::Dictionary e;
            e["sound"] = godot::String::utf8(b.sound.c_str());
            e["at"] = b.at;
            e["up"] = b.up;
            boost_sounds.push_back(e);
        }
        entry["boost_sounds"] = boost_sounds;
        // Its guns, each seat's (0: the driver's), with the sound each fires
        // with (bug report 217: tests/vehicle_sounds_test.gd).
        godot::Array guns;
        // Each with its weapon slot and the model's hardpoints its shots
        // leave by turns (bug report 265: vehicles.gd muzzle_point; none:
        // the client finds its hp_fire points itself).
        const auto add_guns = [&guns](const core::Loadout& loadout, int seat,
                                      const std::array<std::vector<std::string>, core::hand_slots>& fire_points) {
            for (size_t slot = 0; slot < loadout.weapons.size(); ++slot) {
                const auto& w = loadout.weapons[slot];
                if (!w) continue;
                godot::Dictionary e;
                e["seat"] = int64_t(seat);
                e["slot"] = int64_t(slot);
                e["name"] = godot::String::utf8(w->name.c_str());
                e["fire_sound"] = godot::String::utf8(w->fire_sound.c_str());
                godot::PackedStringArray points;
                if (slot < fire_points.size()) {
                    for (const std::string& p : fire_points[slot]) points.push_back(godot::String::utf8(p.c_str()));
                }
                e["fire_points"] = points;
                guns.push_back(e);
            }
        };
        add_guns(v.loadout, 0, v.fire_points);
        for (size_t s = 0; s < v.seats.size(); ++s) {
            add_guns(v.seats[s].loadout, int(s + 1), v.seats[s].fire_points);
        }
        entry["guns"] = guns;
        godot::Array spawn_points;
        for (const core::Vec3& p : v.spawn_points) {
            spawn_points.push_back(to_godot(p));
        }
        entry["spawn_points"] = spawn_points;
        vehicles.push_back(entry);
    }
    return vehicles;
}

godot::Dictionary SwbfoClient::get_battlefield() const {
    godot::Dictionary out;
    if (!battlefield()) {
        return out;
    }
    const core::Battlefield& field = *battlefield();
    out["name"] = godot::String::utf8(field.name.c_str());
    out["min_x"] = field.min_x;
    out["min_z"] = field.min_z;
    out["max_x"] = field.max_x;
    out["max_z"] = field.max_z;
    godot::Array minimap;
    for (const double edge : field.minimap) {
        minimap.push_back(edge);
    }
    out["minimap"] = minimap;  // game x, z under the image's left, top, right, bottom edges; zeros if unset
    godot::Array boundaries;
    for (const auto& polygon : field.boundaries) {
        godot::PackedVector2Array points;
        for (const core::Vec3& p : polygon) {
            points.push_back(godot::Vector2(real_t(p.x), real_t(p.z)));
        }
        boundaries.push_back(points);
    }
    out["boundaries"] = boundaries;
    godot::Array teams;
    for (const core::Team& team : field.teams) {
        godot::Array loadouts;
        for (const core::Loadout& loadout : team.loadouts) {
            godot::Array weapons;
            for (int slot = 0; slot < core::hand_slots; ++slot) {
                if (const core::WeaponDef* weapon = core::weapon_in_slot(loadout, slot)) {
                    weapons.push_back(godot::String::utf8(weapon->name.c_str()));
                }
            }
            const core::WeaponDef* secondary = core::weapon_in_slot(loadout, core::secondary_slot);
            godot::Dictionary entry;
            entry["name"] = godot::String::utf8(loadout.name.c_str());
            entry["max_health"] = core::stats_for(loadout).max_health;
            entry["weapons"] = weapons;
            entry["secondary"] = secondary ? godot::String::utf8(secondary->name.c_str()) : godot::String();
            loadouts.push_back(entry);
        }
        godot::Dictionary entry;
        entry["name"] = godot::String::utf8(team.name.c_str());
        entry["loadouts"] = loadouts;
        teams.push_back(entry);
    }
    out["teams"] = teams;
    godot::Array posts;
    for (const core::CommandPost& post : field.posts) {
        godot::Dictionary entry;
        entry["name"] = godot::String::utf8(post.name.c_str());
        entry["label"] = godot::String::utf8(post.shown_name().c_str());  // what players see it called
        core::Vec3 position = post.position;
        if (world() && !post.aboard) {  // (a hangar aboard a capital ship: up there)
            position.y = world()->terrain().height_at(position.x, position.z);
        }
        entry["position"] = to_godot(position);
        entry["radius"] = post.radius;
        entry["capturable"] = post.capturable;
        entry["aboard"] = post.aboard;  // Orbital Assault's hangars
        if (post.console) {  // where its console (Battlefront's post object) stands
            entry["console"] = to_godot(*post.console);
        }
        posts.push_back(entry);
    }
    out["posts"] = posts;
    // Its vehicles' classes: what they look like and how they're seen.
    const godot::Array vehicles = vehicle_class_dicts(field.vehicles);
    out["vehicles"] = vehicles;
    godot::Array powerups;
    for (const core::PowerupStation& station : field.powerups) {
        godot::Dictionary entry;
        entry["position"] = to_godot(station.position);
        entry["radius"] = station.radius;
        entry["health"] = station.health;
        entry["ammo"] = station.ammo;
        entry["max_health"] = station.max_health;
        powerups.push_back(entry);
    }
    out["powerups"] = powerups;
    out["is_space"] = field.is_space();
    out["has_fleet"] = field.has_fleet();  // capital ships' hangars: a space battle's, or Orbital Assault's
    // Orbital Assault's capital ships (docs/ORBITAL_ASSAULT.md): each cut
    // from a space map (source: its bake prefix) by a box there, turned
    // `yaw` round `anchor` and moved to `at`; what its destructibles and
    // doors became (by their index there: here, or -1).
    godot::Array capital_ships;
    for (const core::CapitalShip& ship : field.capital_ships) {
        godot::Dictionary entry;
        entry["team"] = int64_t(ship.team);
        entry["source"] = godot::String::utf8(ship.source.generic_string().c_str());
        entry["box_min"] = to_godot(ship.box_min);
        entry["box_max"] = to_godot(ship.box_max);
        entry["anchor"] = to_godot(ship.anchor);
        entry["at"] = to_godot(ship.at);
        entry["yaw"] = ship.yaw;
        godot::PackedInt32Array destructibles, doors;
        for (const int i : ship.destructibles) destructibles.push_back(i);
        for (const int i : ship.doors) doors.push_back(i);
        entry["destructibles"] = destructibles;
        entry["doors"] = doors;
        capital_ships.push_back(entry);
    }
    out["capital_ships"] = capital_ships;
    // Stage 11: its game mode, and a flag mode's flags and capture regions.
    out["mode"] = godot::String::utf8(std::string(core::game_mode_id(field.mode)).c_str());
    out["mode_name"] = godot::String::utf8(std::string(core::game_mode_name(field.mode)).c_str());
    godot::Array flags;
    for (const core::Flag& flag : field.flags) {
        godot::Dictionary entry;
        entry["owner"] = int64_t(flag.owner);
        entry["home"] = to_godot(flag.home);
        flags.push_back(entry);
    }
    out["flags"] = flags;
    godot::Array captures;
    for (const core::FlagCapture& capture : field.flag_captures) {
        godot::Dictionary entry;
        entry["team"] = int64_t(capture.team);
        entry["position"] = to_godot(capture.where.center);
        entry["radius"] = std::max(capture.where.size.x, capture.where.size.z);
        captures.push_back(entry);
    }
    out["flag_captures"] = captures;
    out["time_limit"] = field.time_limit;
    out["min_fly_y"] = field.min_fly_y;
    out["max_fly_y"] = field.max_fly_y;
    out["score_limit"] = int64_t(field.score_limit);
    godot::Array space_systems;
    for (const core::SpaceSystem& sys : field.space_systems) {
        godot::Dictionary entry;
        entry["destructible"] = int64_t(sys.destructible);
        entry["owner_team"] = int64_t(sys.owner_team);
        entry["kind"] = godot::String::utf8(sys.kind.c_str());
        entry["points"] = int64_t(sys.points);
        entry["tickets"] = sys.tickets;  // Orbital Assault: what destroying it costs its side
        entry["label"] = godot::String::utf8(sys.label.c_str());
        core::Vec3 pos, half;
        double max_hp = 0;
        if (sys.destructible >= 0 && size_t(sys.destructible) < field.destructibles.size()) {
            pos = field.destructibles[size_t(sys.destructible)].center;
            half = field.destructibles[size_t(sys.destructible)].half_size;
            max_hp = field.destructibles[size_t(sys.destructible)].max_health;
        }
        entry["position"] = to_godot(pos);
        entry["half_size"] = to_godot(half);  // its bounds (a frigate's are hundreds of meters)
        entry["max_health"] = max_hp;
        int shield_ctrl = -1, shield_link = -1;
        double max_shield = 0;
        for (size_t l = 0; l < field.shield_links.size() && shield_ctrl < 0; ++l) {
            const core::ShieldLink& sl = field.shield_links[l];
            if (std::find(sl.targets.begin(), sl.targets.end(), sys.destructible) != sl.targets.end()) {
                shield_ctrl = sl.controller;
                shield_link = int(l);
                max_shield = sl.max_shield;
            }
        }
        entry["shield_controller"] = int64_t(shield_ctrl);
        entry["shield_link"] = int64_t(shield_link);  // an index into the match's "shields"
        entry["max_shield"] = max_shield;
        space_systems.push_back(entry);
    }
    out["space_systems"] = space_systems;
    // The rest that can be destroyed (Kashyyyk's barricades and gate panel,
    // Kamino's computers, ...): where they are, how big, how much health, and
    // which sides want them destroyed (bug report 25: their health shown).
    godot::Array destructible_parts;
    for (size_t i = 0; i < field.destructibles.size(); ++i) {
        const core::Destructible& d = field.destructibles[i];
        if (d.invulnerable() || std::any_of(field.space_systems.begin(), field.space_systems.end(), [&](const auto& s) {
                return s.destructible == int(i);
            })) {
            continue;
        }
        godot::Dictionary entry;
        entry["destructible"] = int64_t(i);
        entry["name"] = godot::String::utf8(d.name.c_str());
        entry["position"] = to_godot(d.center);
        entry["half_size"] = to_godot(d.half_size);
        entry["max_health"] = d.max_health;
        godot::PackedInt32Array attackers;
        for (const int a : d.attackers) attackers.push_back(a);
        entry["attackers"] = attackers;
        destructible_parts.push_back(entry);
    }
    out["destructible_parts"] = destructible_parts;
    godot::Array turret_chairs;
    for (const core::TurretChair& chair : field.turret_chairs) {
        godot::Dictionary entry;
        entry["name"] = godot::String::utf8(chair.name.c_str());
        entry["position"] = to_godot(chair.position);
        entry["yaw"] = chair.yaw;
        entry["team"] = int64_t(chair.team);
        turret_chairs.push_back(entry);
    }
    out["turret_chairs"] = turret_chairs;
    godot::Array landing_regions;
    for (const core::DeathRegion& r : field.landing_regions) {
        godot::Dictionary entry;
        entry["shape"] = r.shape == core::DeathRegion::Shape::sphere     ? "sphere"
                         : r.shape == core::DeathRegion::Shape::cylinder ? "cylinder"
                                                                         : "box";
        entry["center"] = to_godot(r.center);
        entry["size"] = to_godot(r.size);
        landing_regions.push_back(entry);
    }
    out["landing_regions"] = landing_regions;
    if (field.natives) {
        // Its natives (team 2): name, model ("<character>" or
        // "species:<id>"), how many, and whose friends they are.
        godot::Dictionary natives;
        natives["name"] = godot::String::utf8(field.natives->team.name.c_str());
        natives["look"] = godot::String::utf8(field.natives->look.c_str());
        natives["count"] = field.natives->count;
        godot::Array friends;
        for (const int team : field.natives->friends) {
            friends.push_back(team);
        }
        natives["friends"] = friends;
        out["natives"] = natives;
    }
    return out;
}

bool SwbfoClient::is_allied(int a, int b) const {
    return battlefield() ? battlefield()->allied(a, b) : a >= 0 && a == b;
}

// The open world's city battle on this planet (docs/CITY_BATTLES.md), empty
// if none: its town, center, area_radius, phase ("forming", "live",
// "ended"), time_left, elapsed, tickets and fighters (4 each, side order),
// staging (4 points), winner, and posts (name, position, radius, owner,
// holder, charge, contested).
godot::PackedFloat32Array SwbfoClient::move_city_doors(double delta, const godot::PackedVector3Array& people) {
    godot::PackedFloat32Array out;
    if (!client() || client()->city_ships().empty()) {
        city_doors_.clear();
        return out;
    }
    std::vector<core::Vec3> feet;
    feet.reserve(size_t(people.size()));
    for (const godot::Vector3& p : people) feet.push_back({p.x, p.y, p.z});
    core::move_city_doors(client()->city_ships(), city_doors_, delta, feet);
    for (const float open : city_doors_) out.push_back(open);
    return out;
}

godot::Dictionary SwbfoClient::get_city_battle() const {
    godot::Dictionary out;
    if (!client() || !client()->city_battle()) return out;
    const core::CityBattleState& b = *client()->city_battle();
    out["town"] = godot::String::utf8(b.town.c_str());
    out["center"] = to_godot(b.center);
    out["area_radius"] = double(b.area_radius);
    out["phase"] = b.phase == core::CityPhase::forming ? "forming" : b.phase == core::CityPhase::live ? "live" : "ended";
    out["time_left"] = double(b.time_left);
    out["elapsed"] = double(b.elapsed);
    godot::Array tickets, fighters, staging;
    for (int s = 0; s < core::city_battle_sides; ++s) {
        tickets.push_back(double(b.tickets[size_t(s)]));
        fighters.push_back(int64_t(b.fighters[size_t(s)]));
        staging.push_back(to_godot(b.staging[size_t(s)]));
    }
    out["tickets"] = tickets;
    out["fighters"] = fighters;
    out["staging"] = staging;
    out["winner"] = int64_t(b.winner);
    godot::Array posts;
    for (const core::CityPostState& p : b.posts) {
        godot::Dictionary entry;
        entry["name"] = godot::String::utf8(p.name.c_str());
        entry["position"] = to_godot(p.position);
        entry["radius"] = double(p.radius);
        entry["owner"] = int64_t(p.owner);
        entry["holder"] = int64_t(p.holder);
        entry["charge"] = double(p.charge);
        entry["contested"] = p.contested;
        posts.push_back(entry);
    }
    out["posts"] = posts;
    // A big town's capital ships (docs/CITY_BATTLES.md, Part 6), lifted here
    // as on the server: drawn as Orbital Assault's are (capital_ships.gd's
    // keys; "team" is the side), each side's hangar, where it spawns, and
    // whether the ship's lost (C9: its systems all destroyed, its hangar
    // gone). Their parts' "destructibles" health (by the battle's numbers,
    // as the ships' "destructibles" map them; <= 0: destroyed), and their
    // "systems" (destructible, side, label, position, half_size, max_health,
    // shield, tickets).
    const core::CityFleet* fleet = client()->city_fleet();
    godot::Array ships;
    for (const core::CityShip& s : client()->city_ships()) {
        godot::Dictionary entry;
        entry["team"] = int64_t(s.side);
        entry["side"] = int64_t(s.side);
        entry["source"] = godot::String::utf8(s.ship.source.generic_string().c_str());
        entry["box_min"] = to_godot(s.ship.box_min);
        entry["box_max"] = to_godot(s.ship.box_max);
        entry["anchor"] = to_godot(s.ship.anchor);
        entry["at"] = to_godot(s.ship.at);
        entry["yaw"] = s.ship.yaw;
        godot::PackedInt32Array destructibles, doors;
        for (const int i : s.ship.destructibles) destructibles.push_back(i);
        for (const int i : s.ship.doors) doors.push_back(i);
        entry["destructibles"] = destructibles;
        entry["doors"] = doors;
        entry["hangar"] = to_godot(s.hangar.position);
        entry["lost"] = fleet != nullptr && fleet->lost(s.side);
        // Blown up with its side knocked out (bug report 88): gone for the
        // rest of the battle.
        entry["gone"] = s.gone;
        // Its state on the HUD (bug report 79): its shield left (0..1; 0 with
        // its generator destroyed, -1 for none), its hull (its scored
        // systems' health together, 0..1: at 0 the ship's lost) and its
        // scored systems standing of all.
        double shield_left = 0, shield_full = 0, hull_left = 0, hull_full = 0;
        int64_t standing = 0, scored = 0;
        if (fleet != nullptr) {
            const core::Battlefield& field = fleet->field();
            const std::span<const double> pools = fleet->shields();
            for (size_t l = 0; l < field.shield_links.size() && l < pools.size(); ++l) {
                const core::ShieldLink& link = field.shield_links[l];
                if (link.controller < 0 || fleet->side_of(size_t(link.controller)) != s.side) continue;
                shield_full += link.max_shield;
                if (fleet->alive(size_t(link.controller))) shield_left += std::max(0.0, pools[l]);
            }
            const std::span<const float> health = fleet->health();
            for (const core::SpaceSystem& sys : field.space_systems) {
                if (sys.owner_team != s.side || sys.tickets <= 0 || sys.destructible < 0 ||
                    size_t(sys.destructible) >= health.size()) {
                    continue;
                }
                const double most = field.destructibles[size_t(sys.destructible)].max_health;
                ++scored;
                if (fleet->alive(size_t(sys.destructible))) ++standing;
                hull_full += most;
                hull_left += std::clamp(double(health[size_t(sys.destructible)]), 0.0, most);
            }
        }
        entry["shield"] = shield_full > 0 ? shield_left / shield_full : -1.0;
        entry["hull"] = hull_full > 0 ? hull_left / hull_full : -1.0;
        entry["systems_up"] = standing;
        entry["systems_total"] = scored;
        ships.push_back(entry);
    }
    out["ships"] = ships;
    godot::PackedFloat32Array health;
    godot::Array systems;
    if (fleet != nullptr) {
        for (const float h : fleet->health()) health.push_back(h);
        const core::Battlefield& field = fleet->field();
        for (const core::SpaceSystem& sys : field.space_systems) {
            if (sys.destructible < 0 || size_t(sys.destructible) >= field.destructibles.size()) continue;
            const core::Destructible& d = field.destructibles[size_t(sys.destructible)];
            godot::Dictionary entry;
            entry["destructible"] = int64_t(sys.destructible);
            entry["side"] = int64_t(sys.owner_team);
            entry["label"] = godot::String::utf8(sys.label.c_str());
            entry["position"] = to_godot(d.center);
            entry["half_size"] = to_godot(d.half_size);
            entry["max_health"] = d.max_health;
            // The shield over it, left (0..1), while its generator stands
            // and it has any; -1 for none (bug report 79: on its hologram).
            double over = -1;
            const std::span<const double> pools = fleet->shields();
            for (size_t l = 0; l < field.shield_links.size() && l < pools.size(); ++l) {
                const core::ShieldLink& link = field.shield_links[l];
                if (std::find(link.targets.begin(), link.targets.end(), sys.destructible) == link.targets.end()) continue;
                if (link.controller >= 0 && fleet->alive(size_t(link.controller)) && pools[l] > 0 && link.max_shield > 0) {
                    over = std::clamp(pools[l] / link.max_shield, 0.0, 1.0);
                }
                break;
            }
            entry["shield"] = over;
            entry["tickets"] = sys.tickets;  // what destroying it costs its side
            systems.push_back(entry);
        }
    }
    out["destructibles"] = health;
    out["systems"] = systems;
    return out;
}

// The next city battle on this planet (bug report 24), empty if none's
// coming: its town, center, area_radius and starts_in (seconds to its slot;
// a battle still on holds it).
godot::Dictionary SwbfoClient::get_next_city_battle() const {
    godot::Dictionary out;
    const auto next = client() ? client()->next_city_battle() : std::nullopt;
    if (!next) return out;
    out["town"] = godot::String::utf8(next->town.c_str());
    out["center"] = to_godot(next->center);
    out["area_radius"] = double(next->area_radius);
    out["starts_in"] = double(next->starts_in);
    return out;
}

godot::Dictionary SwbfoClient::build_match() const {
    godot::Dictionary out;
    if (!client() || !client()->match()) {
        return out;
    }
    const core::MatchState& match = *client()->match();
    out["phase"] = match.phase == core::Phase::warmup ? "warmup" : match.phase == core::Phase::live ? "live" : "ended";
    out["time_left"] = match.time_left;
    godot::Array tickets;
    tickets.push_back(match.tickets[0]);
    tickets.push_back(match.tickets[1]);
    out["tickets"] = tickets;
    godot::Array scores;
    scores.push_back(int64_t(match.scores[0]));
    scores.push_back(int64_t(match.scores[1]));
    out["scores"] = scores;
    out["score_limit"] = int64_t(match.score_limit);
    out["mode"] = godot::String::utf8(std::string(core::game_mode_id(match.mode)).c_str());
    godot::Array flag_states;
    for (const core::FlagState& flag : match.flags) {
        godot::Dictionary entry;
        entry["position"] = to_godot(flag.position);
        entry["carrier"] = int64_t(flag.carrier);
        entry["home"] = flag.home;
        entry["dropped_for"] = double(flag.dropped_for);
        flag_states.push_back(entry);
    }
    out["flags"] = flag_states;
    out["dominant"] = int64_t(match.dominant);
    out["victory_left"] = match.victory_left;
    out["winner"] = int64_t(match.winner);
    godot::Array posts;
    for (const core::PostState& post : match.posts) {
        godot::Dictionary entry;
        entry["owner"] = int64_t(post.owner);
        entry["holder"] = int64_t(post.holder);
        entry["charge"] = double(post.charge);
        entry["contested"] = post.contested;
        posts.push_back(entry);
    }
    out["posts"] = posts;
    godot::Array powerups;
    const auto& defs = battlefield() ? battlefield()->powerups : std::vector<core::PowerupStation>{};
    for (size_t i = 0; i < match.powerup_health.size(); ++i) {
        godot::Dictionary entry;
        const double hp = double(match.powerup_health[i]);
        const double max_hp = i < defs.size() ? defs[i].max_health : core::PowerupStation::default_max_health;
        entry["health"] = hp;
        entry["max_health"] = max_hp;
        entry["alive"] = hp > 0.0;
        powerups.push_back(entry);
    }
    out["powerups"] = powerups;
    godot::PackedFloat32Array doors;
    for (const float open : match.doors) {
        doors.push_back(open);
    }
    out["doors"] = doors;  // how open each of the battlefield's doors is, 0..1
    godot::PackedFloat32Array destructibles;
    for (const float health : match.destructibles) {
        destructibles.push_back(health);
    }
    out["destructibles"] = destructibles;  // health of each of the battlefield's destructibles; <= 0: destroyed
    godot::PackedFloat32Array shields;
    for (const double left : match.shields) {
        shields.push_back(float(left));
    }
    out["shields"] = shields;  // what's left of each capital ship's shield (the battlefield's shield links)
    out["clock"] = match.clock;  // seconds since the battlefield started: world animations keep to it
    return out;
}

void SwbfoClient::set_simulated_network(double latency_ms, double jitter_ms, double loss) {
    impairment_.latency = latency_ms / 1000;
    impairment_.jitter = jitter_ms / 1000;
    impairment_.loss = loss;
}

godot::Error SwbfoClient::add_building(const godot::String& collision_path, const godot::Vector3& position,
                                     double yaw_degrees) {
    return load_building(buildings_, collision_path, position, yaw_degrees);
}

godot::Error SwbfoClient::start(const godot::String& server, const godot::String& bake_prefix,
                              const godot::String& name) {
    const auto endpoint = core::net::parse_endpoint(to_std(server));
    if (!endpoint) {
        godot::UtilityFunctions::push_error("SwbfoClient: bad server address ", server);
        return godot::ERR_INVALID_PARAMETER;
    }
    session_.reset();  // it refers to the ground and link replaced below
    impaired_.reset();
    try {
        ground_ = core::load_bake(to_std(bake_prefix));
        world_ = make_world(ground_, to_std(bake_prefix), buildings_);
        bake_ = to_std(bake_prefix);
        udp_ = std::make_unique<core::net::UdpLink>();
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("SwbfoClient: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    core::net::Link* link = udp_.get();
    if (impairment_.latency > 0 || impairment_.jitter > 0 || impairment_.loss > 0) {
        impaired_ = std::make_unique<core::net::ImpairedLink>(*udp_, impairment_, [this] { return now(); });
        link = impaired_.get();
    }
    core::ClientConfig config{.server = *endpoint, .name = to_std(name), .loadout = loadout_};
    config.join_token = join_token_;
    config.species = species_;
    config.gender = gender_;
    config.appearance = appearance_;
    config.gm = gm_;
    config.fresh = fresh_;
    config.battlefield = battlefield_;
    config.world_vehicles = world_vehicles_;
    config.structures = structures_;
    // Where vehicles aren't solid to us (set_town_areas): a hosted server's
    // own hub's towns for our planet, over the galaxy's.
    if (town_areas_ && town_areas_->contains("")) {
        auto areas = std::make_shared<std::map<std::string, std::vector<core::GroundCircle>>>(*town_areas_);
        (*areas)[std::filesystem::path(bake_).filename().string()] = areas->at("");
        areas->erase("");
        config.town_areas = std::move(areas);
    } else {
        config.town_areas = town_areas_;
    }
    // Battles a hub sends us to: their battlefield file, by name.
    auto find_battlefield = [dir = battlefield_dir_](const std::string& id) -> std::optional<core::Battlefield> {
        if (dir.empty() || id.find_first_of("/\\.") != std::string::npos) {
            return std::nullopt;
        }
        try {
            return core::load_battlefield_id(std::filesystem::path(dir), id);  // id: file[@mode]
        } catch (const std::exception& error) {
            godot::UtilityFunctions::push_error("SwbfoClient: ", error.what());
            return std::nullopt;
        }
    };
    // And the world it's fought in: its map's, or ours when it names none.
    auto find_world = [](const core::Battlefield& field) { return core::load_battle_world(field); };
    // Another planet a hub sends us to (Stage 13): its bake, next to ours.
    auto find_planet = [dir = std::filesystem::path(bake_).parent_path()](const std::string& planet)
        -> std::shared_ptr<const core::World> {
        if (planet.find_first_of("/\\.") != std::string::npos) {
            return nullptr;
        }
        return core::load_world(dir / planet);
    };
    session_ = std::make_unique<core::ClientSession>(*link, *world_, config, find_battlefield, find_world, find_planet,
                                                     std::filesystem::path(bake_).filename().string());
    return godot::OK;
}

godot::Error SwbfoClient::set_loadout(const godot::String& path) {
    ++step_;
    ++remotes_epoch_;
    bolt_looks_.clear();
    return load_loadout_file(loadout_, path);
}

void SwbfoClient::set_input(const godot::Dictionary& c) {
    ++step_;
    if (!client()) {
        return;
    }
    core::GameClient::Controls controls;
    controls.forward = double(c.get("forward", 0.0));
    controls.right = double(c.get("right", 0.0));
    controls.yaw = double(c.get("yaw", 0.0));
    controls.pitch = double(c.get("pitch", 0.0));
    controls.sprint = bool(c.get("sprint", false));
    controls.jump = bool(c.get("jump", false));
    controls.fire = bool(c.get("fire", false));
    controls.reload = bool(c.get("reload", false));
    controls.secondary = bool(c.get("secondary", false));
    controls.crouch = bool(c.get("crouch", false));
    controls.use = bool(c.get("use", false));
    controls.block = bool(c.get("block", false));
    controls.aim = bool(c.get("aim", false));
    controls.stowed = bool(c.get("stowed", false));
    controls.scanner = int(int64_t(c.get("scanner", 0)));
    controls.weapon = int(int64_t(c.get("weapon", 0)));
    client()->set_input(controls);
}

void SwbfoClient::update() {
    if (client()) {
        if (bot_) {
            if (bot_generation_ != session_->generation()) {
                bot_generation_ = int(session_->generation());
                bot_ = std::make_unique<core::Bot>(uint64_t(start_time_.time_since_epoch().count()));
                navigation_.reset();
            }
            // Its way around the battlefield, worked out as it goes.
            if (!navigation_ && battlefield()) {
                navigation_ = std::make_shared<core::NavGrid>(*world(), *battlefield());
                bot_->set_navigation(navigation_);
            }
            bot_->update(*client(), *world(), now());
        }
        session_->update(now());
    }
    ++step_;
}

void SwbfoClient::leave() {
    if (client()) {
        client()->disconnect();
    }
}

godot::String SwbfoClient::get_status() const {
    if (!client()) {
        return "stopped";
    }
    switch (client()->status()) {
    case core::GameClient::Status::connecting:
        return "connecting";
    case core::GameClient::Status::connected:
        return "connected";
    case core::GameClient::Status::refused:
        return "refused";
    case core::GameClient::Status::timed_out:
        return "timed_out";
    case core::GameClient::Status::disconnected:
        return "disconnected";
    case core::GameClient::Status::transferring:
        return "transferring";
    }
    return "";
}

bool SwbfoClient::is_spawned() const {
    return client() && client()->spawned();
}

int64_t SwbfoClient::get_entity_id() const {
    return client() ? client()->entity_id() : 0;
}

int64_t SwbfoClient::get_character_id() const {
    return client() ? int64_t(client()->character_id()) : 0;
}

godot::String SwbfoClient::get_refusal() const {
    return client() ? godot::String::utf8(client()->refusal().c_str()) : godot::String();
}

namespace {

// A melee fighter's Battlefront II combo as soldier.gd draws it: its name
// (the clips' file loads for it), and out of IDLE the state's clip (its
// full name in <species>_melee.gltf), how far in, whether it loops (a
// Duration(0) state: held until it leaves), whether only the arms play it
// (an _upper/_lower pair: the legs keep walking) and its blends.
void describe_combo(godot::Dictionary& out, const std::string& combo, const core::CombatState& combat) {
    out["combo"] = godot::String::utf8(combo.c_str());
    const core::ComboDef* def = combo.empty() ? nullptr : core::find_melee_combo(combo);
    if (def == nullptr || combat.combo < 0 || size_t(combat.combo) >= def->states.size() ||
        combat.combo == def->idle) {
        out["combo_clip"] = godot::String();
        return;
    }
    const core::ComboState& state = def->states[size_t(combat.combo)];
    const auto clip = def->clips.find(state.clip);
    out["combo_clip"] = godot::String::utf8(clip != def->clips.end() ? clip->second.full.c_str() : "");
    out["combo_state"] = godot::String::utf8(state.name.c_str());
    out["combo_sound"] = godot::String::utf8(state.sound.c_str());
    out["combo_time"] = double(combat.combo_time);
    out["combo_loop"] = def->duration(state) == 0;
    out["combo_split"] = state.split;
    out["combo_blend_in"] = state.blend_in;
    out["combo_blend_out"] = state.blend_out;
}

}  // namespace

godot::Dictionary SwbfoClient::build_presented() const {
    if (!client()) {
        return {};
    }
    godot::Dictionary out = to_dictionary(client()->presented());
    describe(out, client()->self());
    const core::WeaponDef* held = core::weapon_in_slot(loadout(), client()->presented().combat.weapon);
    out["weapon_model"] = godot::String::utf8(held ? held->model.c_str() : "");
    out["anim_set"] = godot::String::utf8(held ? held->anim_set.c_str() : "rifle");
    describe_combo(out, held ? held->combo : std::string(), client()->presented().combat);
    out["saber"] = godot::String::utf8(held ? held->saber_color.c_str() : "");
    out["max_force"] = client()->character_stats().move.max_force;  // 0: the Force not open to them
    out["ghost"] = ghost_of(*client(), uint32_t(client()->entity_id()));  // spectating (bug report 56)
    // A jetpack in the tactical slot: its tank, 0..1 (the HUD's ring); -1 none.
    const core::WeaponDef* tactical = core::weapon_in_slot(loadout(), core::secondary_slot);
    out["jet_fuel"] = tactical != nullptr && tactical->projectile == core::Projectile::jet
                          ? 1.0 - double(client()->presented().combat.weapons[core::secondary_slot].heat)
                          : -1.0;
    return out;
}

godot::Array SwbfoClient::get_bolts() const {
    godot::Array out;
    if (client()) {
        std::optional<std::vector<core::GameClient::Remote>> remotes;
        const std::vector<core::net::BoltState>& sent = client()->sent_bolts();
        const std::vector<core::net::BoltState> moved = client()->bolts(now());
        ++bolt_pass_;
        for (size_t index = 0; index < moved.size(); ++index) {
            const core::net::BoltState& bolt = moved[index];
            godot::Dictionary entry;
            entry["id"] = int64_t(bolt.id);
            entry["owner"] = int64_t(bolt.owner);
            // A creature's spit (npc_specials.ini's [spit]s, by index): drawn
            // from Galaxies' particles, not a gun's bolt.
            if (bolt.weapon >= core::spit_weapon_base && bolt.weapon < core::spit_weapon_base + core::max_spits) {
                entry["spit"] = int64_t(bolt.weapon - core::spit_weapon_base);
                entry["weapon"] = int64_t(0);
                entry["trap"] = false;
                entry["position"] = to_godot(bolt.position);
                entry["velocity"] = to_godot(bolt.velocity);
                entry["kind"] = "spit";
                out.push_back(entry);
                continue;
            }
            // A placed trap's shot: drawn from the trap, not its owner's gun.
            const uint8_t slot = uint8_t(bolt.weapon & ~core::net::trap_shot_flag);
            entry["trap"] = (bolt.weapon & core::net::trap_shot_flag) != 0;
            entry["weapon"] = int64_t(slot);
            entry["deflected"] = bolt.deflected;  // sent back by a lightsaber: drawn from where it is
            entry["muzzle"] = int64_t(bolt.muzzle);  // which of its vehicle gun's fire points (bug report 265)
            entry["ghost"] = ghost_of(*client(), bolt.owner);  // a spectator's: faint and quiet (bug report 56)
            entry["position"] = to_godot(bolt.position);
            entry["velocity"] = to_godot(bolt.velocity);
            // Its owner's guns now (own missiles and grenades: our own; a
            // vehicle's, while it drives).
            const core::Loadout* owner_def = &weapons_of(bolt.owner, owners_once(remotes));
            entry["kind"] = bolt.kind == core::Projectile::bolt      ? "bolt"
                            : bolt.kind == core::Projectile::missile ? "missile"
                            : bolt.kind == core::Projectile::saber   ? "saber"  // (thrown: J5c)
                                                                     : "grenade";
            const core::WeaponDef* weapon = core::weapon_in_slot(*owner_def, slot);
            // (How it looks and sounds, two dozen entries: made once for each
            // one in flight, and copied with the rest put right.)
            BoltLook& look = bolt_looks_[bolt.id];
            if (look.pass == 0 || look.weapon != weapon) {
                look.weapon = weapon;
                look.value = godot::Dictionary();
                add_bolt_look(look.value, weapon != nullptr ? *weapon : core::WeaponDef{});
            }
            look.pass = bolt_pass_;
            godot::Dictionary whole = look.value.duplicate();
            whole.merge(entry, true);
            entry = whole;
            if (weapon != nullptr && weapon->beam_time > 0 && index < sent.size()) {
                // A beam: where it was sent (first, its gun's), not moved on
                // (at its pace, a frame's guess is metres out).
                entry["position"] = to_godot(sent[index].position);
            }
            out.push_back(entry);
        }
        std::erase_if(bolt_looks_, [this](const auto& kept) { return kept.second.pass != bolt_pass_; });  // (landed)
    }
    return out;
}

godot::Array SwbfoClient::take_shots() {
    godot::Array out;
    if (client()) {
        // Its own guns, or its vehicle's (or seat's) while it rides: a
        // starfighter's lasers aren't the pilot's rifle.
        const core::Loadout& own = weapons_of(uint32_t(client()->entity_id()));
        const bool riding = client()->predicted().vehicle >= 0;
        const bool ghost = ghost_of(*client(), uint32_t(client()->entity_id()));  // spectating (bug report 56)
        for (const core::Shot& shot : client()->take_shots()) {
            const core::WeaponDef* weapon = core::weapon_in_slot(own, shot.weapon);
            if (weapon == nullptr) {
                continue;
            }
            const bool cone = weapon->projectile == core::Projectile::cone;
            if (weapon->projectile != core::Projectile::bolt && weapon->projectile != core::Projectile::melee && !cone) {
                // A missile or grenade is drawn from the server's snapshots, but
                // its soldier throws or fires now, as it's predicted, not a ping later.
                godot::Dictionary entry;
                entry["origin"] = to_godot(shot.origin);
                entry["directions"] = godot::Array();
                entry["weapon"] = int64_t(shot.weapon);
                entry["riding"] = riding;
                entry["muzzle"] = int64_t(shot.muzzle);
                entry["projectile"] = weapon->projectile == core::Projectile::missile ? "missile" : "grenade";
                entry["drawn"] = false;
                entry["ghost"] = ghost;
                entry["archetype"] = godot::String::utf8(weapon->archetype.c_str());
                entry["held_model"] = godot::String::utf8(weapon->model.c_str());
                out.push_back(entry);
                continue;
            }
            godot::Dictionary entry;
            entry["origin"] = to_godot(shot.origin);
            godot::Array directions;
            // (A cone hits at once; it's drawn as its streaks, as the server sends others.)
            const std::vector<core::Vec3> streaks =
                cone && !shot.directions.empty() ? core::cone_streaks(shot.directions[0], *weapon) : shot.directions;
            for (const core::Vec3& direction : streaks) {
                directions.push_back(to_godot(direction));
            }
            entry["directions"] = directions;
            entry["weapon"] = int64_t(shot.weapon);
            entry["riding"] = riding;
            entry["muzzle"] = int64_t(shot.muzzle);  // which of its vehicle gun's fire points (bug report 265)
            entry["bolt_speed"] = cone ? std::max(1.0, weapon->cone_length) / core::cone_streak_life : weapon->bolt_speed;
            entry["bolt_life"] = cone ? core::cone_streak_life : weapon->bolt_life;
            entry["bolt_gravity"] = cone ? 0.0 : weapon->bolt_gravity;
            entry["projectile"] = weapon->projectile == core::Projectile::melee ? "melee" : "bolt";
            entry["melee_range"] = weapon->melee_range;
            entry["melee_lunge"] = weapon->melee_lunge;
            entry["melee_stagger"] = weapon->melee_stagger;
            entry["ghost"] = ghost;
            add_bolt_look(entry, *weapon);
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::take_events() {
    godot::Array out;
    if (client()) {
        for (const core::net::CombatEvent& event : client()->take_events()) {
            godot::Dictionary entry;
            switch (event.kind) {
            case core::net::CombatEvent::hit:
                entry["kind"] = "hit";
                break;
            case core::net::CombatEvent::shielded:
                entry["kind"] = "shielded";
                break;
            case core::net::CombatEvent::perk:  // attacker = the character, victim = the perk's index
                entry["kind"] = "perk";
                break;
            case core::net::CombatEvent::deflected:  // attacker = the lightsaber's holder, victim = the shooter
                entry["kind"] = "deflected";
                break;
            case core::net::CombatEvent::force:  // attacker = its user, victim = whom (0: the power used)
                entry["kind"] = "force";
                entry["power"] = int64_t(event.damage);  // core::net::ForcePower
                break;
            case core::net::CombatEvent::kill:
                entry["kind"] = "kill";
                break;
            case core::net::CombatEvent::captured:
                entry["kind"] = "captured";
                break;
            case core::net::CombatEvent::neutralized:
                entry["kind"] = "neutralized";
                break;
            // Stage 11: flags. attacker = the soldier, victim = the flag, damage = the team.
            case core::net::CombatEvent::flag_taken:
                entry["kind"] = "flag_taken";
                break;
            case core::net::CombatEvent::flag_dropped:
                entry["kind"] = "flag_dropped";
                break;
            case core::net::CombatEvent::flag_returned:
                entry["kind"] = "flag_returned";
                break;
            case core::net::CombatEvent::flag_captured:
                entry["kind"] = "flag_captured";
                break;
            }
            entry["attacker"] = int64_t(event.attacker);
            entry["victim"] = int64_t(event.victim);
            entry["damage"] = double(event.damage);
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_perks() const {
    godot::Array out;
    if (!client() || client()->custom_loadouts().empty()) return out;
    const core::Loadout& lo = client()->loadout();
    const core::MoveState& state = client()->predicted();
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const core::TriggeredPerk& p = lo.triggered[i];
        godot::Dictionary entry;
        entry["id"] = godot::String::utf8(p.id.c_str());
        entry["name"] = godot::String::utf8((p.name.empty() ? p.id : p.name).c_str());
        entry["trigger"] = godot::String::utf8(std::string(core::perk_trigger_name(p.trigger)).c_str());
        // Where it fires: "stance" (held while it holds), "simulation" (a
        // roll, an overheat: seen here at once), or "server" (an event).
        entry["where"] = core::is_stance(p.trigger) ? "stance"
                         : p.trigger == core::PerkTrigger::roll || p.trigger == core::PerkTrigger::overheat
                             ? "simulation"
                             : "server";
        entry["active"] = core::perk_active(lo, state, i);
        // Seconds on its timer: what's left of it, or of its cooldown.
        entry["time"] = i < state.perk_time.size() ? double(state.perk_time[i]) : 0.0;
        entry["cooldown"] = p.timer_is_cooldown();
        out.push_back(entry);
    }
    return out;
}

godot::Array SwbfoClient::take_explosions() {
    godot::Array out;
    if (client()) {
        std::optional<std::vector<core::GameClient::Remote>> remotes;
        for (const core::net::Explosion& e : client()->take_explosions()) {
            godot::Dictionary entry;
            entry["position"] = to_godot(e.position);
            entry["normal"] = to_godot(e.normal);
            entry["radius"] = double(e.radius);
            entry["owner"] = int64_t(e.owner);
            entry["ghost"] = ghost_of(*client(), e.owner);  // a spectator's: faint and quiet (bug report 56)
            if (e.weapon == core::net::object_explosion_weapon) {
                continue;  // drawn from the object's own explosion as it's seen to go (Bf2Map)
            }
            if (e.weapon == core::net::vehicle_explosion_weapon) {
                continue;  // drawn from the vehicle's own end as it's seen to go (vehicles.gd)
            }
            if (e.weapon == core::net::droid_explosion_weapon) {
                entry["effect"] = godot::String("com_sfx_explosion_sm");
                entry["sound"] = godot::String("com_weap_obj_small_exp");
                entry["light_color"] = godot::Color(1.0f, 0.72f, 0.3f, 1.0f);
                entry["light_radius"] = 6.0;
                out.push_back(entry);
                continue;
            }
            const core::Loadout* owner_def = &weapons_of(e.owner, owners_once(remotes));
            const core::WeaponDef* weapon = core::weapon_in_slot(*owner_def, e.weapon);
            entry["effect"] = weapon ? godot::String::utf8(weapon->explosion_effect.c_str()) : godot::String();
            entry["sound"] = weapon && !weapon->explosion_sound.empty()
                                 ? godot::String::utf8(weapon->explosion_sound.c_str())
                                 : godot::String("com_weap_thermaldetonator_exp");
            entry["light_color"] = weapon ? to_color(weapon->light_color) : godot::Color(1.0f, 0.7f, 0.3f, 1.0f);
            entry["light_radius"] = weapon && weapon->light_radius > 0 ? weapon->light_radius : double(e.radius) * 2.0;
            if (weapon != nullptr && weapon->explosion_shake > 0) {
                entry["shake"] = weapon->explosion_shake;  // the view near it shaken (admin report 358)
                entry["shake_length"] = weapon->explosion_shake_length;
                entry["shake_radius"] = weapon->explosion_shake_radius;
            }
            if (e.vehicle != 0) {
                entry["vehicle"] = int64_t(e.vehicle);  // on a vehicle it struck, as Impact's (admin report 357)
                entry["offset"] = to_godot(e.offset);
            }
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::take_impacts() {
    godot::Array out;
    if (client()) {
        std::optional<std::vector<core::GameClient::Remote>> remotes;
        for (const core::net::Impact& imp : client()->take_impacts()) {
            if (imp.weapon >= core::spit_weapon_base && imp.weapon < core::spit_weapon_base + core::max_spits) {
                // A spit landing (its [spit]'s Hit, by index).
                godot::Dictionary entry;
                entry["position"] = to_godot(imp.position);
                entry["normal"] = to_godot(imp.normal);
                entry["hit_character"] = imp.hit_character;
                entry["spit"] = int64_t(imp.weapon - core::spit_weapon_base);
                out.push_back(entry);
                continue;
            }
            const core::Loadout* owner_def = &weapons_of(imp.owner, owners_once(remotes));
            const core::WeaponDef* weapon =
                core::weapon_in_slot(*owner_def, uint8_t(imp.weapon & ~core::net::trap_shot_flag));
            godot::Dictionary entry;
            entry["position"] = to_godot(imp.position);
            entry["normal"] = to_godot(imp.normal);
            entry["hit_character"] = imp.hit_character;
            entry["ghost"] = ghost_of(*client(), imp.owner);  // a spectator's: faint and quiet (bug report 56)
            entry["effect"] = weapon ? godot::String::utf8(weapon->impact_effect.c_str()) : godot::String("com_sfx_ord_exp");
            entry["sound"] = godot::String("imp_weap_ord_exp");
            if (imp.vehicle != 0) {
                // On a vehicle (bug reports 357, 358): drawn on it as it's
                // seen (its id, where on it), Battlefront's burst for its hull
                // or its shield, and the sound the shot strikes it with (its
                // CollisionSound; else its explosion's, else the impact's).
                entry["vehicle"] = int64_t(imp.vehicle);
                entry["offset"] = to_godot(imp.offset);
                entry["shield"] = imp.shield;
                if (weapon != nullptr) {
                    const std::string& on = imp.shield ? weapon->impact_effect_shield : weapon->impact_effect_rigid;
                    if (!on.empty()) entry["effect"] = godot::String::utf8(on.c_str());
                    const std::string& sound = !weapon->impact_sound.empty()      ? weapon->impact_sound
                                               : !weapon->explosion_sound.empty() ? weapon->explosion_sound
                                                                                  : std::string("imp_weap_ord_exp");
                    entry["sound"] = godot::String::utf8(sound.c_str());
                }
            }
            entry["color"] = weapon ? to_color(weapon->bolt_color) : godot::Color(1.0f, 0.5f, 0.2f, 1.0f);
            out.push_back(entry);
        }
    }
    return out;
}

godot::Array SwbfoClient::get_pickups() const {
    godot::Array out;
    if (client()) {
        for (const core::net::PickupState& p : client()->pickups()) {
            const core::PickupDef& def = core::pickup_def(p.kind);
            godot::Dictionary entry;
            entry["id"] = int64_t(p.id);
            switch (p.kind) {
            case core::PickupKind::health_small:
                entry["kind"] = "health_small";
                break;
            case core::PickupKind::health_large:
                entry["kind"] = "health_large";
                break;
            case core::PickupKind::ammo:
                entry["kind"] = "ammo";
                break;
            case core::PickupKind::dual:
                entry["kind"] = "dual";
                break;
            case core::PickupKind::energy:
                entry["kind"] = "energy";
                break;
            }
            entry["model"] = godot::String::utf8(def.model);
            entry["position"] = to_godot(p.position);
            entry["time_left"] = double(p.time_left);
            out.push_back(entry);
        }
    }
    return out;
}

godot::Dictionary SwbfoClient::get_secondary() const {
    godot::Dictionary out;
    if (const core::WeaponDef* secondary = core::weapon_in_slot(loadout(), core::secondary_slot)) {
        out["name"] = godot::String::utf8(secondary->name.c_str());
        out["held_model"] = godot::String::utf8(secondary->model.c_str());
        out["fire_sound"] = godot::String::utf8(secondary->fire_sound.c_str());
    }
    return out;
}

godot::Array SwbfoClient::get_weapons() const {
    godot::Array out;
    const core::Loadout& carried = client() ? weapons_of(uint32_t(client()->entity_id())) : loadout();
    for (int slot = 0; slot < core::hand_slots; ++slot) {
        const core::WeaponDef* held = core::weapon_in_slot(carried, slot);
        godot::Dictionary entry;
        if (held == nullptr) {
            out.push_back(entry);
            continue;
        }
        const core::WeaponDef& w = *held;
        entry["name"] = godot::String::utf8(w.name.c_str());
        entry["held_model"] = godot::String::utf8(w.model.c_str());  // what's held: imported_assets/-relative (not "model": the ordnance's)
        entry["anim_set"] = godot::String::utf8(w.anim_set.c_str());  // rifle, pistol or bazooka
        entry["rounds_per_clip"] = int64_t(w.rounds_per_clip);
        entry["reload_time"] = w.reload_time;  // s
        // What it fires (none, standard, heavy): the HUD's ammo readout and
        // the Swap Ammo key's (bug report 189).
        entry["ammo_class"] = godot::String::utf8(std::string(core::ammo_class_name(w.ammo_class)).c_str());
        entry["zoom_min"] = w.zoom_min;
        entry["zoom_max"] = w.zoom_max;
        entry["zoom_first_person"] = w.zoom_first_person;
        entry["recoil"] = w.recoil;        // degrees a shot kicks the aim up
        entry["aim_speed"] = w.aim_speed;  // times the standard zoom-in rate
        entry["swap_time"] = w.swap_time;
        entry["projectile"] = core::projectile_name(w.projectile);
        entry["heal"] = w.heal;            // a medpack's, at once or over heal_time seconds
        entry["heal_time"] = w.heal_time;
        entry["melee_range"] = w.melee_range;
        entry["melee_lunge"] = w.melee_lunge;
        entry["melee_stagger"] = w.melee_stagger;
        entry["heat_per_shot"] = w.heat_per_shot;
        entry["shot_delay"] = w.shot_delay;  // s between shots (its refire)
        entry["bolt_speed"] = w.bolt_speed;
        entry["bolt_life"] = w.bolt_life;
        entry["bolt_gravity"] = w.bolt_gravity;  // times the world's gravity (a shell's arc)
        entry["bolt_color"] = godot::Color(float(w.bolt_color[0]), float(w.bolt_color[1]), float(w.bolt_color[2]),
                                           float(w.bolt_color[3]));
        entry["bolt_length"] = w.bolt_length;
        entry["bolt_width"] = w.bolt_width;
        entry["fire_sound"] = godot::String::utf8(w.fire_sound.c_str());
        entry["fire_empty_sound"] = godot::String::utf8(w.fire_empty_sound.c_str());
        entry["reload_sound"] = godot::String::utf8(w.reload_sound.c_str());
        entry["overheat_sound"] = godot::String::utf8(w.overheat_sound.c_str());
        entry["overheat_stop_sound"] = godot::String::utf8(w.overheat_stop_sound.c_str());
        entry["weapon_change_sound"] = godot::String::utf8(w.weapon_change_sound.c_str());
        out.push_back(entry);
    }
    return out;
}

double SwbfoClient::get_max_health() const {
    return client() ? client()->character_stats().max_health : core::stats_for(loadout_).max_health;
}

double SwbfoClient::get_max_shield() const {
    return client() ? client()->max_shield() : core::stats_for(loadout_).shield_capacity;
}

godot::PackedStringArray SwbfoClient::get_looks() const {
    godot::PackedStringArray out;
    if (client()) {
        for (const std::string& look : client()->looks()) {
            out.push_back(godot::String::utf8(look.c_str()));
        }
    }
    return out;
}

godot::Dictionary SwbfoClient::build_remote(const core::GameClient::Remote& remote, bool ghost) const {
    godot::Dictionary entry = to_dictionary(remote.state);
    entry["id"] = int64_t(remote.id);
    describe(entry, remote);
    // What it's holding: its weapon's model and how it's held.
    const core::WeaponDef* held =
        core::weapon_in_slot(loadout_of(remote.team, remote.loadout), remote.state.combat.weapon);
    entry["weapon_model"] = !remote.weapon_model.empty()
                                ? godot::String::utf8(remote.weapon_model.c_str())
                                : godot::String::utf8(held ? held->model.c_str() : "");
    entry["anim_set"] = !remote.anim_set.empty()
                            ? godot::String::utf8(remote.anim_set.c_str())
                            : godot::String::utf8(held ? held->anim_set.c_str() : "rifle");
    describe_combo(entry, !remote.combo.empty() || !remote.anim_set.empty() ? remote.combo
                          : held ? held->combo : std::string(),
                   remote.state.combat);
    entry["ghost"] = ghost;  // a city battle's spectator (bug report 56)
    // Its lightsaber's blade colour (its weapon look's, else its team loadout's).
    entry["saber"] = godot::String::utf8(!remote.saber.empty() || !remote.anim_set.empty() ? remote.saber.c_str()
                                         : held ? held->saber_color.c_str() : "");
    return entry;
}

// Whether `now` is `last` but for where it is and how it's moving, which
// `last` is given either way (the caller puts the rest right if not).
static bool only_moved(core::GameClient::Remote& last, const core::GameClient::Remote& now) {
    last.state.position = now.state.position;
    last.state.velocity = now.state.velocity;
    last.state.yaw = now.state.yaw;
    last.state.pitch = now.state.pitch;
    return last == now;
}

godot::Array SwbfoClient::get_remotes() const {
    godot::Array out;
    if (!client()) {
        return out;
    }
    if (!remote_cache_on_) {
        remote_cache_.clear();
        for (const core::GameClient::Remote& remote : client()->remotes()) {
            out.push_back(build_remote(remote, ghost_of(*client(), remote.id)));
        }
        return out;
    }
    // Another session, world or set of loadouts: every entry built again.
    if (remote_cache_session_ != session_.get() || remote_cache_generation_ != session_->generation() ||
        remote_cache_epoch_ != remotes_epoch_) {
        remote_cache_.clear();
        remote_cache_session_ = session_.get();
        remote_cache_generation_ = session_->generation();
        remote_cache_epoch_ = remotes_epoch_;
    }
    const uint64_t pass = ++remote_cache_pass_;
    for (const core::GameClient::Remote& remote : client()->remotes()) {
        const bool ghost = ghost_of(*client(), remote.id);
        RemoteEntry& entry = remote_cache_[remote.id];
        const bool kept = entry.pass != 0 && entry.ghost == ghost;
        if (kept && entry.state == remote) {
            // (As it was.)
        } else if (kept && only_moved(entry.state, remote)) {
            // On the move, and nothing else new: the last one copied, with
            // where it is now (its sixty other entries, a dozen of them
            // strings, aren't made again).
            entry.value = entry.value.duplicate();
            entry.value["position"] = to_godot(remote.state.position);
            entry.value["velocity"] = to_godot(remote.state.velocity);
            entry.value["yaw"] = double(remote.state.yaw);
            entry.value["pitch"] = double(remote.state.pitch);
            entry.value.make_read_only();
        } else {
            entry.value = build_remote(remote, ghost);
            entry.value.make_read_only();  // (shared with the last call's callers: duplicate() to change one)
            entry.state = remote;
            entry.ghost = ghost;
        }
        entry.pass = pass;
        out.push_back(entry.value);
    }
    // (Those gone since: forgotten.)
    std::erase_if(remote_cache_, [pass](const auto& kept) { return kept.second.pass != pass; });
    return out;
}

void SwbfoClient::set_remote_cache(bool on) {
    remote_cache_on_ = on;
    remote_cache_.clear();
}

void SwbfoClient::set_shot_owners(bool on) {
    shot_owners_once_ = on;
}

godot::Dictionary SwbfoClient::get_stats() const {
    godot::Dictionary out;
    if (client()) {
        const core::GameClient::Stats& stats = client()->stats();
        out["ticks"] = int64_t(stats.ticks);
        out["snapshots"] = int64_t(stats.snapshots);
        out["corrections"] = int64_t(stats.corrections);
        out["max_correction"] = stats.max_correction;
        out["rtt_ms"] = stats.rtt * 1000;
    }
    return out;
}

godot::String SwbfoClient::get_bake() const {
    if (battlefield() && !battlefield()->terrain.empty() && session_ && &session_->world() != world_.get()) {
        return godot::String::utf8(battlefield()->terrain.generic_string().c_str());
    }
    // Another planet's hub (Stage 13): its bake, next to ours.
    if (!battlefield() && session_ && !session_->planet().empty()) {
        const std::filesystem::path planet = std::filesystem::path(bake_).parent_path() / session_->planet();
        return godot::String::utf8(planet.generic_string().c_str());
    }
    return godot::String::utf8(bake_.c_str());
}

double SwbfoClient::get_ground_height(double x, double z, double below) const {
    // For keeping a camera above the ground: the highest surface at (x, z)
    // under `below` (the terrain where it isn't cut away, buildings, a map's
    // props), so in a cave or a base under a hill it's the floor there, not
    // the hillside overhead. Nothing under it: the terrain.
    if (!world()) {
        return 0;
    }
    const double ground = world()->ground_at(x, z, below, 0).height;
    return ground > -1e8 ? ground : world()->terrain().height_at(x, z);
}

double SwbfoClient::get_swim_floor(double x, double z, double y) const {
    // Deep water's swim floor (World::swim_floor_at): where a swimmer's feet
    // are; NAN where there's none (or, with feet at y, they're deep under
    // its bed: in a cave beneath it).
    if (!world()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const auto floor = world()->swim_floor_at(x, z, y);
    return floor ? *floor : std::numeric_limits<double>::quiet_NaN();
}

double SwbfoClient::get_view_floor(double x, double z, double below) const {
    // For keeping a camera out of the ground and the water: the water is drawn
    // from above only, so from under its surface a lake looked drained.
    return world() ? world()->view_floor_at(x, z, below) : 0;
}

double SwbfoClient::raycast(const godot::Vector3& from, const godot::Vector3& to) const {
    if (!world()) {
        return -1;
    }
    const auto t = world()->raycast({from.x, from.y, from.z}, {to.x, to.y, to.z});
    return t ? *t : -1;
}

godot::Vector3 SwbfoClient::quest_object_floor(const godot::Vector3& at, bool has_height) const {
    if (!world()) {
        return {at.x, std::numeric_limits<float>::quiet_NaN(), at.z};
    }
    const core::Vec3 p = core::quest_object_floor(*world(), {at.x, at.y, at.z}, has_height);
    return {float(p.x), float(p.y), float(p.z)};
}

godot::Array SwbfoClient::quest_object_against_wall(const godot::Vector3& floor_at) const {
    godot::Array out;
    if (!world()) {
        out.push_back(floor_at);
        out.push_back(0.0);
        return out;
    }
    const core::QuestObjectStand s = core::quest_object_against_wall(*world(), {floor_at.x, floor_at.y, floor_at.z});
    out.push_back(godot::Vector3(float(s.at.x), float(s.at.y), float(s.at.z)));
    out.push_back(s.yaw);
    return out;
}

godot::Dictionary SwbfoClient::raycast_part(const godot::Vector3& from, const godot::Vector3& to) const {
    godot::Dictionary out;
    if (!world()) {
        return out;
    }
    if (const auto hit = world()->raycast_hit({from.x, from.y, from.z}, {to.x, to.y, to.z})) {
        out["t"] = hit->t;
        out["part"] = int64_t(hit->destructible);
    }
    return out;
}

godot::Dictionary SwbfoClient::lift_at(const godot::Vector3& feet) const {
    godot::Dictionary out;
    if (!world()) {
        return out;
    }
    const core::Lift* lift = world()->lift_at({feet.x, feet.y, feet.z});
    if (lift == nullptr) {
        return out;
    }
    out["up"] = core::World::lift_stop(*lift, feet.y, 1).has_value();
    out["down"] = core::World::lift_stop(*lift, feet.y, -1).has_value();
    out["floors"] = int64_t(lift->levels.size());
    return out;
}

bool SwbfoClient::in_battlefield(const godot::Vector3& point) const {
    if (!battlefield()) {
        return true;
    }
    // As the server judges it (Server::tick): a pilot by the flight bounds
    // (Orbital Assault's sky between the ground and the ships), others by the map.
    const auto classes = client() ? client()->vehicle_classes() : std::span<const core::VehicleClass>{};
    const int vehicle = client() ? client()->predicted().vehicle : -1;
    const bool in_flyer =
        vehicle >= 0 && size_t(vehicle) < classes.size() && classes[size_t(vehicle)].kind == core::VehicleKind::flyer;
    const core::Vec3 at{point.x, point.y, point.z};
    return in_flyer ? battlefield()->contains_flying(at) : battlefield()->contains(at);
}

void SwbfoClient::_bind_methods() {
    using godot::ClassDB;
    using godot::D_METHOD;
    ClassDB::bind_method(D_METHOD("in_battlefield", "point"), &SwbfoClient::in_battlefield);
    ClassDB::bind_method(D_METHOD("set_simulated_network", "latency_ms", "jitter_ms", "loss"),
                         &SwbfoClient::set_simulated_network);
    ClassDB::bind_method(D_METHOD("add_building", "collision_path", "position", "yaw_degrees"),
                         &SwbfoClient::add_building);
    ClassDB::bind_method(D_METHOD("start", "server", "bake_prefix", "name"), &SwbfoClient::start);
    ClassDB::bind_method(D_METHOD("set_loadout", "path"), &SwbfoClient::set_loadout);
    ClassDB::bind_method(D_METHOD("set_battlefield", "path"), &SwbfoClient::set_battlefield);
    ClassDB::bind_method(D_METHOD("set_world_vehicles", "dir"), &SwbfoClient::set_world_vehicles);
    ClassDB::bind_method(D_METHOD("set_town_areas", "galaxy", "hub"), &SwbfoClient::set_town_areas);
    ClassDB::bind_method(D_METHOD("get_vehicle_classes"), &SwbfoClient::get_vehicle_classes);
    ClassDB::bind_method(D_METHOD("get_vehicle_labels"), &SwbfoClient::get_vehicle_labels);
    ClassDB::bind_method(D_METHOD("set_bot", "enabled"), &SwbfoClient::set_bot);
    ClassDB::bind_method(D_METHOD("set_battlefield_dir", "path"), &SwbfoClient::set_battlefield_dir);
    ClassDB::bind_method(D_METHOD("set_join_token", "token"), &SwbfoClient::set_join_token);
    ClassDB::bind_method(D_METHOD("set_character_look", "species", "gender", "appearance"),
                         &SwbfoClient::set_character_look);
    ClassDB::bind_method(D_METHOD("set_game_master", "gm"), &SwbfoClient::set_game_master);
    ClassDB::bind_method(D_METHOD("set_fresh_character", "fresh"), &SwbfoClient::set_fresh_character);
    ClassDB::bind_method(D_METHOD("get_generation"), &SwbfoClient::get_generation);
    ClassDB::bind_method(D_METHOD("get_bake"), &SwbfoClient::get_bake);
    ClassDB::bind_method(D_METHOD("get_session_error"), &SwbfoClient::get_session_error);
    ClassDB::bind_method(D_METHOD("get_recruiters"), &SwbfoClient::get_recruiters);
    ClassDB::bind_method(D_METHOD("get_quartermasters"), &SwbfoClient::get_quartermasters);
    ClassDB::bind_method(D_METHOD("get_vendors"), &SwbfoClient::get_vendors);
    ClassDB::bind_method(D_METHOD("get_cities"), &SwbfoClient::get_cities);
    ClassDB::bind_method(D_METHOD("get_villagers"), &SwbfoClient::get_villagers);
    ClassDB::bind_method(D_METHOD("get_targets"), &SwbfoClient::get_targets);
    ClassDB::bind_method(D_METHOD("get_vehicles"), &SwbfoClient::get_vehicles);
    ClassDB::bind_method(D_METHOD("get_corpses"), &SwbfoClient::get_corpses);
    ClassDB::bind_method(D_METHOD("get_factions"), &SwbfoClient::get_factions);
    ClassDB::bind_method(D_METHOD("queue", "team", "mode", "battlefield"), &SwbfoClient::queue, DEFVAL("conquest"),
                         DEFVAL(""));
    ClassDB::bind_method(D_METHOD("get_battle_choices"), &SwbfoClient::get_battle_choices);
    ClassDB::bind_method(D_METHOD("get_game_modes"), &SwbfoClient::get_game_modes);
    ClassDB::bind_method(D_METHOD("get_player_status"), &SwbfoClient::get_player_status);
    ClassDB::bind_method(D_METHOD("get_inventory"), &SwbfoClient::get_inventory);
    ClassDB::bind_method(D_METHOD("get_reputation"), &SwbfoClient::get_reputation);
    ClassDB::bind_method(D_METHOD("get_character_loadouts"), &SwbfoClient::get_character_loadouts);
    ClassDB::bind_method(D_METHOD("get_custom_loadouts"), &SwbfoClient::get_custom_loadouts);
    ClassDB::bind_method(D_METHOD("save_loadout", "slot_index", "loadout"), &SwbfoClient::save_loadout);
    ClassDB::bind_method(D_METHOD("copy_loadout", "from_slot", "to_slot"), &SwbfoClient::copy_loadout);
    ClassDB::bind_method(D_METHOD("get_ship_loadouts"), &SwbfoClient::get_ship_loadouts);
    ClassDB::bind_method(D_METHOD("save_ship_loadout", "loadout"), &SwbfoClient::save_ship_loadout);
    ClassDB::bind_method(D_METHOD("summon_ship", "slot"), &SwbfoClient::summon_ship);
    ClassDB::bind_method(D_METHOD("get_hangar_pads"), &SwbfoClient::get_hangar_pads);
    ClassDB::bind_method(D_METHOD("get_pad_here"), &SwbfoClient::get_pad_here);
    ClassDB::bind_method(D_METHOD("get_ship_classes"), &SwbfoClient::get_ship_classes);
    ClassDB::bind_method(D_METHOD("get_ship_class_looks"), &SwbfoClient::get_ship_class_looks);
    ClassDB::bind_method(D_METHOD("switch_loadout", "slot_index"), &SwbfoClient::switch_loadout);
    ClassDB::bind_method(D_METHOD("buy_item", "def_id", "use_faction_points"), &SwbfoClient::buy_item, DEFVAL(true));
    ClassDB::bind_method(D_METHOD("destroy_item", "item_id"), &SwbfoClient::destroy_item);
    ClassDB::bind_method(D_METHOD("take_loot", "corpse_entity", "slot"), &SwbfoClient::take_loot, DEFVAL(-1));
    ClassDB::bind_method(D_METHOD("sell_item", "item_id"), &SwbfoClient::sell_item);
    ClassDB::bind_method(D_METHOD("sell_all_junk"), &SwbfoClient::sell_all_junk);
    ClassDB::bind_method(D_METHOD("use_item", "item_id"), &SwbfoClient::use_item);
    ClassDB::bind_method(D_METHOD("get_quest_npcs"), &SwbfoClient::get_quest_npcs);
    ClassDB::bind_method(D_METHOD("get_mission_terminals"), &SwbfoClient::get_mission_terminals);
    ClassDB::bind_method(D_METHOD("get_gate_panels"), &SwbfoClient::get_gate_panels);
    ClassDB::bind_method(D_METHOD("get_quests"), &SwbfoClient::get_quests);
    ClassDB::bind_method(D_METHOD("get_professions"), &SwbfoClient::get_professions);
    ClassDB::bind_method(D_METHOD("get_career"), &SwbfoClient::get_career);
    ClassDB::bind_method(D_METHOD("set_structures", "structures_ini", "export_dir"), &SwbfoClient::set_structures);
    ClassDB::bind_method(D_METHOD("get_structures"), &SwbfoClient::get_structures);
    ClassDB::bind_method(D_METHOD("get_structure_revision"), &SwbfoClient::get_structure_revision);
    ClassDB::bind_method(D_METHOD("get_structure_type", "type_id"), &SwbfoClient::get_structure_type);
    ClassDB::bind_method(D_METHOD("place_structure", "item_id", "at", "quarter", "check_only"),
                         &SwbfoClient::place_structure);
    ClassDB::bind_method(D_METHOD("take_place_reply"), &SwbfoClient::take_place_reply);
    ClassDB::bind_method(D_METHOD("request_placement", "request"), &SwbfoClient::request_placement);
    ClassDB::bind_method(D_METHOD("request_hub_edit", "request"), &SwbfoClient::request_hub_edit);
    ClassDB::bind_method(D_METHOD("take_hub_edit_reply"), &SwbfoClient::take_hub_edit_reply);
    ClassDB::bind_method(D_METHOD("get_structure_types"), &SwbfoClient::get_structure_types);
    ClassDB::bind_method(D_METHOD("structure_request", "structure", "action", "text", "amount", "note"),
                         &SwbfoClient::structure_request, DEFVAL(godot::String()), DEFVAL(0), DEFVAL(godot::String()));
    ClassDB::bind_method(D_METHOD("take_structure_reply"), &SwbfoClient::take_structure_reply);
    ClassDB::bind_method(D_METHOD("get_decor"), &SwbfoClient::get_decor);
    ClassDB::bind_method(D_METHOD("get_planet_resources"), &SwbfoClient::get_planet_resources);
    ClassDB::bind_method(D_METHOD("get_known_resources"), &SwbfoClient::get_known_resources);
    ClassDB::bind_method(D_METHOD("get_resources_version"), &SwbfoClient::get_resources_version);
    ClassDB::bind_method(D_METHOD("scan_terrain", "category", "x", "z", "radius", "grid_n", "resource_id"),
                         &SwbfoClient::scan_terrain, DEFVAL(60.0), DEFVAL(17), DEFVAL(godot::String()));
    ClassDB::bind_method(D_METHOD("no_extract_grid", "min_x", "min_z", "step", "n"), &SwbfoClient::no_extract_grid);
    ClassDB::bind_method(D_METHOD("get_decor_revision"), &SwbfoClient::get_decor_revision);
    ClassDB::bind_method(D_METHOD("decor_point", "structure", "at"), &SwbfoClient::decor_point);
    ClassDB::bind_method(D_METHOD("decor_edit", "structure", "action", "id", "local", "yaw", "pitch", "roll"),
                         &SwbfoClient::decor_edit);
    ClassDB::bind_method(D_METHOD("take_decor_reply"), &SwbfoClient::take_decor_reply);
    ClassDB::bind_method(D_METHOD("container_request", "structure", "piece", "action", "item"),
                         &SwbfoClient::container_request);
    ClassDB::bind_method(D_METHOD("take_container_sync"), &SwbfoClient::take_container_sync);
    ClassDB::bind_method(D_METHOD("vendor_request", "structure", "piece", "action", "item", "amount", "text", "tier"),
                         &SwbfoClient::vendor_request, DEFVAL(0));
    ClassDB::bind_method(D_METHOD("take_vendor_sync"), &SwbfoClient::take_vendor_sync);
    ClassDB::bind_method(D_METHOD("city_quest_request", "request"), &SwbfoClient::city_quest_request);
    ClassDB::bind_method(D_METHOD("take_city_quest_sync"), &SwbfoClient::take_city_quest_sync);
    ClassDB::bind_method(D_METHOD("get_terrain_patches"), &SwbfoClient::get_terrain_patches);
    ClassDB::bind_method(D_METHOD("get_bank"), &SwbfoClient::get_bank);
    ClassDB::bind_method(D_METHOD("service", "action", "id", "amount", "item_id"), &SwbfoClient::service);
    ClassDB::bind_method(D_METHOD("get_slot_spin"), &SwbfoClient::get_slot_spin);
    ClassDB::bind_method(D_METHOD("get_slot_machine"), &SwbfoClient::get_slot_machine);
    ClassDB::bind_method(D_METHOD("get_roulette_spin"), &SwbfoClient::get_roulette_spin);
    ClassDB::bind_method(D_METHOD("get_beacon"), &SwbfoClient::get_beacon);
    ClassDB::bind_method(D_METHOD("get_roulette_wheel"), &SwbfoClient::get_roulette_wheel);
    ClassDB::bind_method(D_METHOD("get_sabacc"), &SwbfoClient::get_sabacc);
    ClassDB::bind_method(D_METHOD("get_arcade"), &SwbfoClient::get_arcade);
    ClassDB::bind_method(D_METHOD("arcade_steps", "game", "steps"), &SwbfoClient::arcade_steps);
    ClassDB::bind_method(D_METHOD("get_group"), &SwbfoClient::get_group);
    ClassDB::bind_method(D_METHOD("get_social"), &SwbfoClient::get_social);
    ClassDB::bind_method(D_METHOD("group_answer", "accept"), &SwbfoClient::group_answer);
    ClassDB::bind_method(D_METHOD("trip_answer", "accept"), &SwbfoClient::trip_answer);
    ClassDB::bind_method(D_METHOD("group_leave"), &SwbfoClient::group_leave);
    ClassDB::bind_method(D_METHOD("loot_roll", "roll_id", "choice"), &SwbfoClient::loot_roll);
    ClassDB::bind_method(D_METHOD("specialist", "action", "id", "target", "position", "amount", "item_id", "text"),
                         &SwbfoClient::specialist);
    ClassDB::bind_method(D_METHOD("get_specialist"), &SwbfoClient::get_specialist);
    ClassDB::bind_method(D_METHOD("get_field"), &SwbfoClient::get_field);
    ClassDB::bind_method(D_METHOD("get_specialist_book", "path"), &SwbfoClient::get_specialist_book);
    ClassDB::bind_method(D_METHOD("get_workbenches"), &SwbfoClient::get_workbenches);
    ClassDB::bind_method(D_METHOD("get_materials"), &SwbfoClient::get_materials);
    ClassDB::bind_method(D_METHOD("get_materials_revision"), &SwbfoClient::get_materials_revision);
    ClassDB::bind_method(D_METHOD("get_blueprints"), &SwbfoClient::get_blueprints);
    ClassDB::bind_method(D_METHOD("get_presets"), &SwbfoClient::get_presets);
    ClassDB::bind_method(D_METHOD("gather_extract", "category_name", "resource_id"), &SwbfoClient::gather_extract,
                         DEFVAL(godot::String()));
    ClassDB::bind_method(D_METHOD("harvest_corpse", "corpse_entity"), &SwbfoClient::harvest_corpse);
    ClassDB::bind_method(D_METHOD("salvage_item", "item_id"), &SwbfoClient::salvage_item);
    ClassDB::bind_method(D_METHOD("salvage_junk", "item_ids"), &SwbfoClient::salvage_junk);
    ClassDB::bind_method(D_METHOD("craft_item", "schematic_id", "resource_ids", "enhancement_ids", "exp_quality_pct", "batch_count", "mark"),
                         &SwbfoClient::craft_item, DEFVAL(-1));
    ClassDB::bind_method(D_METHOD("dye_item", "item_id", "dye"), &SwbfoClient::dye_item);
    ClassDB::bind_method(D_METHOD("fit_augment", "item_id", "augment_id", "socket"), &SwbfoClient::fit_augment);
    ClassDB::bind_method(D_METHOD("save_recipe_preset", "name", "schematic_id", "resource_ids", "enhancement_defs", "exp_quality_pct", "mark"),
                         &SwbfoClient::save_recipe_preset, DEFVAL(-1));
    ClassDB::bind_method(D_METHOD("delete_recipe_preset", "name"), &SwbfoClient::delete_recipe_preset);
    ClassDB::bind_method(D_METHOD("talk_to", "npc_entity"), &SwbfoClient::talk_to);
    ClassDB::bind_method(D_METHOD("use_quest_object", "quest_id", "index"), &SwbfoClient::use_quest_object);
    ClassDB::bind_method(D_METHOD("apply_quest_item", "quest_id", "entity"), &SwbfoClient::apply_quest_item);
    ClassDB::bind_method(D_METHOD("take_comms"), &SwbfoClient::take_comms);
    ClassDB::bind_method(D_METHOD("choose_reward", "quest_id", "index"), &SwbfoClient::choose_reward);
    ClassDB::bind_method(D_METHOD("skip_quest_step", "quest_id"), &SwbfoClient::skip_quest_step);
    ClassDB::bind_method(D_METHOD("report_screen_opened", "screen"), &SwbfoClient::report_screen_opened);
    ClassDB::bind_method(D_METHOD("use_mission_terminal", "index"), &SwbfoClient::use_mission_terminal);
    ClassDB::bind_method(D_METHOD("use_city_mission_terminal", "structure", "piece"),
                         &SwbfoClient::use_city_mission_terminal);
    ClassDB::bind_method(D_METHOD("accept_quest", "id"), &SwbfoClient::accept_quest);
    ClassDB::bind_method(D_METHOD("abandon_quest", "id"), &SwbfoClient::abandon_quest);
    ClassDB::bind_method(D_METHOD("get_battlefield"), &SwbfoClient::get_battlefield);
    ClassDB::bind_method(D_METHOD("is_allied", "a", "b"), &SwbfoClient::is_allied);
    ClassDB::bind_method(D_METHOD("get_match"), &SwbfoClient::get_match);
    ClassDB::bind_method(D_METHOD("get_city_battle"), &SwbfoClient::get_city_battle);
    ClassDB::bind_method(D_METHOD("move_city_doors", "delta", "people"), &SwbfoClient::move_city_doors);
    ClassDB::bind_method(D_METHOD("get_next_city_battle"), &SwbfoClient::get_next_city_battle);
    ClassDB::bind_method(D_METHOD("request_spawn", "loadout", "post"), &SwbfoClient::request_spawn);
    ClassDB::bind_method(D_METHOD("set_input", "controls"), &SwbfoClient::set_input);
    ClassDB::bind_method(D_METHOD("get_bolts"), &SwbfoClient::get_bolts);
    ClassDB::bind_method(D_METHOD("take_shots"), &SwbfoClient::take_shots);
    ClassDB::bind_method(D_METHOD("take_events"), &SwbfoClient::take_events);
    ClassDB::bind_method(D_METHOD("take_explosions"), &SwbfoClient::take_explosions);
    ClassDB::bind_method(D_METHOD("take_impacts"), &SwbfoClient::take_impacts);
    ClassDB::bind_method(D_METHOD("take_chat"), &SwbfoClient::take_chat);
    ClassDB::bind_method(D_METHOD("send_chat", "text", "target"), &SwbfoClient::send_chat, DEFVAL(0));
    ClassDB::bind_method(D_METHOD("send_target_request", "action", "vehicle"), &SwbfoClient::send_target_request,
                         DEFVAL(0));
    ClassDB::bind_method(D_METHOD("set_aim_assist", "on"), &SwbfoClient::set_aim_assist);
    ClassDB::bind_method(D_METHOD("send_bug_report", "text", "context", "shot"), &SwbfoClient::send_bug_report,
                         DEFVAL(godot::PackedByteArray()));
    ClassDB::bind_method(D_METHOD("send_player_report", "target", "reason", "text"), &SwbfoClient::send_player_report);
    ClassDB::bind_method(D_METHOD("get_bug_shot_upload"), &SwbfoClient::get_bug_shot_upload);
    ClassDB::bind_method(D_METHOD("send_site_shot", "shot", "context"), &SwbfoClient::send_site_shot);
    ClassDB::bind_method(D_METHOD("get_pickups"), &SwbfoClient::get_pickups);
    ClassDB::bind_method(D_METHOD("get_secondary"), &SwbfoClient::get_secondary);
    ClassDB::bind_method(D_METHOD("get_weapons"), &SwbfoClient::get_weapons);
    ClassDB::bind_method(D_METHOD("get_max_health"), &SwbfoClient::get_max_health);
    ClassDB::bind_method(D_METHOD("get_max_shield"), &SwbfoClient::get_max_shield);
    ClassDB::bind_method(D_METHOD("update"), &SwbfoClient::update);
    ClassDB::bind_method(D_METHOD("leave"), &SwbfoClient::leave);
    ClassDB::bind_method(D_METHOD("get_status"), &SwbfoClient::get_status);
    ClassDB::bind_method(D_METHOD("is_spawned"), &SwbfoClient::is_spawned);
    ClassDB::bind_method(D_METHOD("get_entity_id"), &SwbfoClient::get_entity_id);
    ClassDB::bind_method(D_METHOD("get_character_id"), &SwbfoClient::get_character_id);
    ClassDB::bind_method(D_METHOD("get_refusal"), &SwbfoClient::get_refusal);
    ClassDB::bind_method(D_METHOD("get_presented"), &SwbfoClient::get_presented);
    ClassDB::bind_method(D_METHOD("set_getter_cache", "on"), &SwbfoClient::set_getter_cache);
    ClassDB::bind_method(D_METHOD("get_perks"), &SwbfoClient::get_perks);
    ClassDB::bind_method(D_METHOD("get_remotes"), &SwbfoClient::get_remotes);
    ClassDB::bind_method(D_METHOD("set_remote_cache", "on"), &SwbfoClient::set_remote_cache);
    ClassDB::bind_method(D_METHOD("set_shot_owners", "on"), &SwbfoClient::set_shot_owners);
    ClassDB::bind_method(D_METHOD("get_looks"), &SwbfoClient::get_looks);
    ClassDB::bind_method(D_METHOD("get_stats"), &SwbfoClient::get_stats);
    ClassDB::bind_method(D_METHOD("get_ground_height", "x", "z", "below"), &SwbfoClient::get_ground_height,
                         DEFVAL(1e9));
    ClassDB::bind_method(D_METHOD("get_swim_floor", "x", "z", "y"), &SwbfoClient::get_swim_floor,
                         DEFVAL(std::numeric_limits<double>::infinity()));
    ClassDB::bind_method(D_METHOD("get_view_floor", "x", "z", "below"), &SwbfoClient::get_view_floor);
    ClassDB::bind_method(D_METHOD("raycast", "from", "to"), &SwbfoClient::raycast);
    ClassDB::bind_method(D_METHOD("raycast_part", "from", "to"), &SwbfoClient::raycast_part);
    ClassDB::bind_method(D_METHOD("quest_object_floor", "at", "has_height"), &SwbfoClient::quest_object_floor);
    ClassDB::bind_method(D_METHOD("quest_object_against_wall", "floor_at"), &SwbfoClient::quest_object_against_wall);
    ClassDB::bind_method(D_METHOD("lift_at", "feet"), &SwbfoClient::lift_at);
}

SwbfoServer::~SwbfoServer() {
    stop();
}

void SwbfoServer::set_database(const godot::String& path) {
    database_ = to_std(path);
}

godot::Error SwbfoServer::add_building(const godot::String& collision_path, const godot::Vector3& position,
                                     double yaw_degrees) {
    return load_building(buildings_, collision_path, position, yaw_degrees);
}

godot::Error SwbfoServer::set_loadout(const godot::String& path) {
    return load_loadout_file(loadout_, path);
}

godot::Error SwbfoServer::set_battlefield(const godot::String& path) {
    return load_battlefield_file(battlefield_, path);
}

void SwbfoServer::set_bots(int64_t count) {
    bot_count_ = int(std::clamp<int64_t>(count, 0, 64));
}

godot::Error SwbfoServer::set_hub(const godot::String& path) {
    try {
        hub_config_ = core::load_hub(to_std(path));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_hub: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoServer::set_galaxy(const godot::String& path) {
    try {
        galaxy_config_ = core::load_galaxy(to_std(path));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_galaxy: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoServer::set_catalog(const godot::String& catalog_ini, const godot::String& bf2_items_dir) {
    try {
        catalog_.load(to_std(catalog_ini), to_std(bf2_items_dir));
        has_catalog_ = true;
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_catalog: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoServer::set_world_vehicles(const godot::String& dir) {
    try {
        world_vehicles_ = core::load_vehicle_classes(to_std(dir));
        // Then the ships flown from the starports' pads, as the server has
        // them (docs/CITY_BATTLES.md, Part 3): game/imported_assets/vehicles.
        for (core::VehicleClass& ship : core::load_world_ships(core::world_ships_dir(to_std(dir)))) {
            world_vehicles_.push_back(std::move(ship));
        }
        // And the ground vehicles a city battle's posts give (Part 4).
        for (core::VehicleClass& ground : core::load_world_ground_vehicles(core::world_ships_dir(to_std(dir)))) {
            world_vehicles_.push_back(std::move(ground));
        }
        // And the guns aboard a big town's capital ships (Part 6).
        for (core::VehicleClass& turret : core::load_world_turrets(core::world_ships_dir(to_std(dir)))) {
            world_vehicles_.push_back(std::move(turret));
        }
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_world_vehicles: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoServer::set_professions(const godot::String& path) {
    try {
        professions_.load(to_std(path));
        has_professions_ = true;
        // Stage 12: the specialists' abilities and companions, next to it.
        const std::filesystem::path specialists = std::filesystem::path(to_std(path)).parent_path() / "specialists.ini";
        if (std::filesystem::exists(specialists)) {
            specialists_.load(specialists);
            has_specialists_ = true;
        }
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_professions: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoServer::set_crafting(const godot::String& resources_path, const godot::String& schematics_path) {
    try {
        crafting_.load_resources(to_std(resources_path));
        crafting_.load_schematics(to_std(schematics_path));
        has_crafting_ = true;
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("set_crafting: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    return godot::OK;
}

godot::Error SwbfoServer::start(int64_t port, const godot::String& bake_prefix, const godot::Vector2& spawn) {
    stop();  // the server refers to the ground, store and link replaced below
    ready_ = false;
    if (galaxy_config_) {
        // This server's own planet (its bake's) is the galaxy's home: hosted
        // on Coronet, Corellia is home, not the galaxy's first planet.
        const std::string stem = std::filesystem::path(to_std(bake_prefix)).filename().string();
        auto& planets = galaxy_config_->planets;
        const auto own = std::find_if(planets.begin(), planets.end(),
                                      [&](const core::PlanetConfig& p) { return p.stem() == stem; });
        if (own != planets.end()) {
            std::rotate(planets.begin(), own, own + 1);
        }
    }
    try {
        ground_ = core::load_bake(to_std(bake_prefix));
        world_ = make_world(ground_, to_std(bake_prefix), buildings_);
        if (!database_.empty()) {
            store_ = std::make_unique<core::SqliteCharacterStore>(database_);
        }
        udp_ = std::make_unique<core::net::UdpLink>(uint16_t(port));
    } catch (const std::exception& error) {
        godot::UtilityFunctions::push_error("SwbfoServer: ", error.what());
        return godot::ERR_CANT_OPEN;
    }
    core::ServerConfig config;
    config.loadout = loadout_;
    config.battlefield = battlefield_;
    config.catalog = has_catalog_ ? &catalog_ : nullptr;
    config.professions = has_professions_ ? &professions_ : nullptr;
    config.specialists = has_specialists_ ? &specialists_ : nullptr;
    if (!battlefield_) {
        config.world_vehicles = world_vehicles_;
    }
    config.crafting = has_crafting_ ? &crafting_ : nullptr;
    config.spawn = {-spawn.x, 0, spawn.y};  // Galaxies to game coordinates
    if (galaxy_config_ && !battlefield_) {
        config.planet = galaxy_config_->planets[0].name;
    }
    server_ = std::make_unique<core::GameServer>(*udp_, *world_, config, store_.get());
    server_->log = [](const std::string& line) { godot::UtilityFunctions::print("server: ", line.c_str()); };
    if (hub_config_) {
        core::HubConfig hub_config = *hub_config_;
        if (galaxy_config_) {
            hub_config.planet = galaxy_config_->planets[0].stem();
        }
        hub_ = std::make_unique<core::Hub>(*server_, udp_->port(), *world_, std::move(hub_config), hub_network_);
        hub_->log = server_->log;
        if (galaxy_config_) {
            try {
                galaxy_ = std::make_unique<core::Galaxy>(*server_, udp_->port(), *galaxy_config_, config, store_.get(),
                                                         hub_network_, server_->log);
            } catch (const std::exception& error) {
                godot::UtilityFunctions::push_error("SwbfoServer: galaxy: ", error.what());
            }
        }
    }
    if (bot_count_ > 0 || (battlefield_ && battlefield_->natives)) {  // (and the battlefield's natives)
        core::ClientConfig bot_config;
        bot_config.server = *core::net::parse_endpoint("127.0.0.1:" + std::to_string(udp_->port()));
        bot_config.loadout = loadout_;
        bot_config.battlefield = battlefield_;
        try {
            bots_ = std::make_unique<core::BotPlayers>(bot_count_, *world_, bot_config, core::BotPlayers::LinkFactory{}, bot_skill_);
        } catch (const std::exception& error) {
            godot::UtilityFunctions::push_error("SwbfoServer: bots: ", error.what());
        }
    }
    return godot::OK;
}

void SwbfoServer::update() {
    if (running_) {
        return;  // (the worker updates it)
    }
    update_now();
}

void SwbfoServer::run_in_background() {
    if (running_ || !server_) {
        return;
    }
    running_ = true;
    worker_ = std::thread([this] {
        while (running_) {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                update_now();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
}

namespace {

// A hosted server pass that threw (SwbfoServer::update_now): said once,
// then a count every 5 s while they go on failing.
void report_failed_pass(const char* what, double now, std::atomic<int64_t>& failed, std::atomic<double>& next_report) {
    const int64_t count = ++failed;
    if (now < next_report.load()) {
        return;
    }
    next_report = now + 5;
    godot::UtilityFunctions::push_error("SwbfoServer: a server pass failed (", what, "); ", count,
                                        " failed so far. The game goes on; save and restart if it misbehaves.");
}

}  // namespace

void SwbfoServer::update_now() {
    if (!server_) {
        return;
    }
    // Whatever a pass throws is caught here. Out of the worker's thread,
    // std::terminate would end the whole game: 0xc0000409 at abort() in
    // this dll with nothing in the log (the release build's crash 2 s after
    // a first spawn, 2026-12-23, the machine short of memory). The
    // dedicated server's loop catches it too (and stops). A hosted game
    // logs it and tries the next pass, at most one line in 5 s.
    static std::atomic<int64_t> failed{0};
    static std::atomic<double> next_report{0};
    const double now = seconds_since(start_time_);
    try {
        server_->update(now);
        if (bots_) {
            bots_->update(now);
        }
        if (hub_) {
            hub_->update(now);
        }
        if (galaxy_) {
            galaxy_->update(now);
        }
        ready_ = true;  // (the first pass: every hub's people and population up)
        return;
    } catch (const std::exception& error) {
        report_failed_pass(error.what(), now, failed, next_report);
    } catch (...) {
        report_failed_pass("an unknown exception", now, failed, next_report);
    }
}

void SwbfoServer::stop() {
    if (running_) {
        running_ = false;
        if (worker_.joinable()) {
            worker_.join();
        }
    }
    if (galaxy_ && galaxy_config_) {
        for (const auto& planet : galaxy_config_->planets) {
            if (core::GameServer* other = galaxy_->server(planet.name); other && other != server_.get()) {
                other->save_all();
            }
        }
    }
    galaxy_.reset();
    hub_.reset();
    if (bots_) {
        bots_->disconnect();
    }
    bots_.reset();
    if (server_) {
        server_->save_all();
    }
    server_.reset();
    store_.reset();
    udp_.reset();
}

int64_t SwbfoServer::get_client_count() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return server_ ? int64_t(server_->client_count()) : 0;
}

int64_t SwbfoServer::get_port() const {
    return udp_ ? udp_->port() : 0;
}

bool SwbfoServer::is_ready() const {
    return ready_;
}

void SwbfoServer::_bind_methods() {
    using godot::ClassDB;
    using godot::D_METHOD;
    ClassDB::bind_method(D_METHOD("set_database", "path"), &SwbfoServer::set_database);
    ClassDB::bind_method(D_METHOD("set_loadout", "path"), &SwbfoServer::set_loadout);
    ClassDB::bind_method(D_METHOD("set_battlefield", "path"), &SwbfoServer::set_battlefield);
    ClassDB::bind_method(D_METHOD("set_bots", "count"), &SwbfoServer::set_bots);
    ClassDB::bind_method(D_METHOD("set_hub", "path"), &SwbfoServer::set_hub);
    ClassDB::bind_method(D_METHOD("set_galaxy", "path"), &SwbfoServer::set_galaxy);
    ClassDB::bind_method(D_METHOD("set_catalog", "catalog_ini", "bf2_items_dir"), &SwbfoServer::set_catalog);
    ClassDB::bind_method(D_METHOD("set_professions", "path"), &SwbfoServer::set_professions);
    ClassDB::bind_method(D_METHOD("set_world_vehicles", "dir"), &SwbfoServer::set_world_vehicles);
    ClassDB::bind_method(D_METHOD("set_crafting", "resources_path", "schematics_path"), &SwbfoServer::set_crafting);
    ClassDB::bind_method(D_METHOD("add_building", "collision_path", "position", "yaw_degrees"),
                         &SwbfoServer::add_building);
    ClassDB::bind_method(D_METHOD("start", "port", "bake_prefix", "spawn"), &SwbfoServer::start);
    ClassDB::bind_method(D_METHOD("update"), &SwbfoServer::update);
    ClassDB::bind_method(D_METHOD("run_in_background"), &SwbfoServer::run_in_background);
    ClassDB::bind_method(D_METHOD("stop"), &SwbfoServer::stop);
    ClassDB::bind_method(D_METHOD("get_client_count"), &SwbfoServer::get_client_count);
    ClassDB::bind_method(D_METHOD("get_port"), &SwbfoServer::get_port);
    ClassDB::bind_method(D_METHOD("is_ready"), &SwbfoServer::is_ready);
}

} // namespace swbfo::godot_bindings
