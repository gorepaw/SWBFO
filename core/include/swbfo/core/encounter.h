#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/loadout.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

class GameServer;
class WorldPopulation;
class World;

// docs/DUNGEONS.md, E2: an encounter, a boss fight's script. A hub's
// [encounter] (a heroic's rooms, a dungeon's bosses): its room, its bosses
// at their spots, its waves of adds, and what winning it does. It wakes when
// a living player comes into its room (once its Requires flag is set), and
// it's won when its bosses are dead: it Sets its flag (a gate's Requires
// opens on it, another encounter's wakes) and raises its quest Event. With
// no living player in its room for ResetSeconds it starts over: its foes
// taken away, its bosses back, whole, on their spots.
struct EncounterBoss {
    std::string type;    // a creature or humanoid type of the hub's spawns
    Vec3 at;             // game space; y the floor's height when has_height
    bool has_height = false;
    double yaw = 0;      // radians (game yaw)
};

struct EncounterWave {
    // When it comes: as the fight starts; `value` seconds after; once a boss
    // is down to `value` percent of its health; or once the room is clear
    // (every foe that came before it dead, the bosses aside).
    enum class When : uint8_t { start, seconds, health, cleared };
    When when = When::start;
    double value = 0;
    std::string type;
    int count = 1;
    Vec3 at;
    bool has_height = false;
    // `hunt`: its adds go for the newest ward still standing (the Caretaker's
    // Executioner after his prisoners) rather than a player.
    bool hunt = false;
};

// A ward (docs/DUNGEONS.md, E2): a friend an encounter brings, a spawns
// file's [ward_type] (Id, Name, Template, Health; with Damage it fights:
// every AttackCooldown s a blow of DamageType on the nearest foe within
// Range it can see). The foes go for them as for players.
struct WardType {
    std::string id;
    std::string name;
    std::string template_path;
    double health = 1500;
    double damage = 0;
    double range = 25;
    double cooldown = 1.5;
    DamageType damage_type = DamageType::laser;
    uint16_t look = 0;  // the hub's look for its Template (Hub sets it)
    std::string weapon;  // an item it holds (Weapon =, Echo Base's Vader his lightsaber); "" none
};

// Ward = <when> <ward type> <count> x z [height] [to x z, x z, ...]: when as
// a wave's; with `to`, they walk those points in turn and are safe at the
// last (taken away); without, they stand and (with Damage) fight. A fight
// isn't won while a ward still walks.
struct EncounterWard {
    EncounterWave::When when = EncounterWave::When::start;
    double value = 0;
    std::string type;
    WardType def;  // the type's (the hub fills it in)
    int count = 1;
    Vec3 at;
    bool has_height = false;
    std::vector<Vec3> path;  // game space; y unused (each step on the floor where it is)
};

struct EncounterConfig {
    std::string name;
    Vec3 center;  // its room (game space; y its floor's height when has_height)
    double radius = 15;
    bool has_height = false;
    std::vector<EncounterBoss> bosses;
    std::vector<EncounterWave> waves;
    // Shielded = yes: its bosses take no harm while any of its adds lives.
    bool shielded = false;
    std::string requires_flag;  // Requires: flags (a console's Sets, another encounter's; a comma list, all) before it wakes
    std::string sets;           // Sets: the flag it sets when won
    std::string event;          // Event: the quest event it raises when won
    std::string start_text;     // told to those in its room as it starts
    std::string win_text;       // ...and when it's won
    double reset_seconds = 20;
    // Its wards: FailDeaths of them dead (0: no count) or any of a MustLive
    // type, and it's lost: FailText, and it starts over.
    std::vector<EncounterWard> wards;
    int fail_deaths = 0;
    std::vector<std::string> must_live;
    std::string fail_text;
};

// How far a player may be above or below a room's floor and count as in it
// (a storey is about 4 m).
inline constexpr double encounter_room_height = 3.5;
// A player this much further out than the room's radius still counts as in
// the fight (a boss pulled to the doorway).
inline constexpr double encounter_reset_margin = 10;

class Encounter {
public:
    enum class Phase : uint8_t { waiting, ready, fighting, won };

    // Its bosses come once its Requires is met (at once without one).
    Encounter(GameServer& server, WorldPopulation& population, const World& world, EncounterConfig config);

    void update(double now);

    Phase phase() const { return phase_; }
    // Its wards out now (standing or walking), how many have died this run,
    // how many reached safety, and how many times it was lost.
    std::vector<uint32_t> wards_alive() const;
    int ward_deaths() const { return ward_deaths_; }
    int wards_saved() const { return wards_saved_; }
    int failures() const { return failures_; }
    const EncounterConfig& config() const { return config_; }
    const std::vector<uint32_t>& bosses() const { return bosses_; }
    // Its adds alive now.
    std::vector<uint32_t> adds_alive() const;
    int resets() const { return resets_; }

private:
    bool in_room(Vec3 p, double extra) const;
    std::vector<uint32_t> players_in_room(double extra) const;
    Vec3 on_floor(Vec3 at, bool has_height) const;
    void spawn_bosses();
    void spawn_wave(size_t index, uint32_t target);
    void spawn_ward(size_t index);
    void clear_wards();
    // Wards: walking, fighting, dying, arriving. False: it's lost.
    bool update_wards(double now);
    bool due(EncounterWave::When when, double value, size_t before, double now, double lowest) const;
    void reset();
    void tell(const std::string& text) const;
    bool alive(uint32_t entity) const;

    GameServer& server_;
    WorldPopulation& population_;
    const World& world_;
    EncounterConfig config_;
    Phase phase_ = Phase::waiting;
    std::vector<uint32_t> bosses_;
    std::vector<uint32_t> adds_;              // every add of this run, dead or alive
    std::vector<size_t> add_wave_;            // ...the wave each came with
    std::vector<bool> wave_done_;
    double started_ = 0;
    double empty_since_ = -1;
    int resets_ = 0;
    struct WardRun {
        uint32_t entity = 0;
        size_t line = 0;   // config_.wards' index
        size_t next = 0;   // its path's next point
        double next_blow = 0;
        // A walker's way to its next point (round what stands between),
        // the corner of it it's making for, the point it's the way to, and
        // where it was when last looked at (not moved since: the way's
        // worked out again).
        std::vector<Vec3> route;
        size_t corner = 0;
        size_t routed = size_t(-1);
        Vec3 was;
        double look_at = 0;
        bool over = false; // dead (counted) or safe
    };
    std::vector<WardRun> wards_;
    std::vector<bool> ward_done_;  // each Ward line come
    int ward_deaths_ = 0;
    int wards_saved_ = 0;
    int failures_ = 0;
};

} // namespace swbfo::core
