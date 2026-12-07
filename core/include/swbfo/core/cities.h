#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/ini.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// Player cities (docs/HOUSING.md, Part 6; H8a): founded by a Politician's
// city hall, grown by citizens (characters whose declared residence stands
// within the limits), ranked once a week.

// A rank's needs and reach (game/structures/cities.ini's [rank]s, Galaxies'
// numbers for a full server).
struct CityRank {
    std::string name;   // Outpost, Village, Township, City, Metropolis
    int citizens = 0;   // to reach it (before CitizenScale)
    double radius = 0;  // meters from its city hall
};

// game/structures/cities.ini. The defaults are its values, so a server
// without the file still has cities.
struct CityRules {
    std::vector<CityRank> ranks{{"Outpost", 10, 150}, {"Village", 20, 200}, {"Township", 35, 300},
                                {"City", 55, 400}, {"Metropolis", 85, 450}};
    // Every rank's citizens are multiplied by this (rounded up): 0.3 for the
    // alpha (3, 6, 11, 17, 26).
    double citizen_scale = 0.3;
    // A new city must gain its first rank's citizens within this many hours
    // (a Campaigner's, longer), or its hall is packed up.
    double founding_hours = 24;
    double campaigner_hours = 48;
    // Meters a city hall stands at least past an NPC town's edge.
    double town_distance = 1000;
    // Seconds between a city's rank updates (a week).
    int64_t update_seconds = 7 * 86400;

    // Throws std::runtime_error on a malformed file.
    void load(const std::filesystem::path& file);
    void parse(const Ini& ini, const std::string& where);

    int max_rank() const { return int(ranks.size()); }
    // Citizens a rank needs (1..max_rank), scaled; 0 for rank 0 or less.
    int citizens_for(int rank) const;
    // Its limits' radius at a rank (rank 1's below 1, the top's above it).
    double radius(int rank) const;
    double max_radius() const { return radius(max_rank()); }
    std::string rank_name(int rank) const;
};

// The rules for a file, loaded once and shared while anyone holds them (as
// shared_structure_book). Throws as CityRules::load.
std::shared_ptr<const CityRules> shared_city_rules(const std::filesystem::path& file);

// A city (one planet's).
struct City {
    uint64_t id = 0;           // PersistentId: the store's (never reused, never 0)
    std::string planet;
    std::string name;
    uint64_t hall = 0;         // its city hall (a PlacedStructure id)
    Vec3 center;               // its hall's position
    uint64_t mayor = 0;        // a character's id
    std::string mayor_name;
    int rank = 1;
    int64_t founded_at = 0;    // unix seconds: its hall placed
    // Unix seconds its first rank's citizens are due by (0: they came; the
    // city stands). Missed, its hall is packed up.
    int64_t deadline = 0;
    int64_t ranked_at = 0;     // unix seconds: its last rank update (founded_at at first)
    std::string faction;       // (the open-world Civil War, later; unused)

    friend bool operator==(const City&, const City&) = default;
};

// A mayor's Politician experience (docs/HOUSING.md, The Politician; before
// the pace): each citizen moving in, the city standing (its first citizens
// come), and the rank it reaches each time it grows (times that rank).
inline constexpr int64_t city_citizen_xp = 50;
inline constexpr int64_t city_founded_xp = 250;
inline constexpr int64_t city_rank_xp = 250;

// The highest rank `citizens` support (0: fewer than the first's).
int supported_rank(const CityRules& rules, int citizens);
// A week's update: one step from `rank` toward what its citizens support,
// never below 1 (a standing city stays an Outpost at least).
int next_city_rank(const CityRules& rules, int rank, int citizens);
// Whether a point is within a city's limits (on the ground: x and z).
bool in_city(const CityRules& rules, const City& city, Vec3 point);
// Why a city name won't do, or "" if it will: 3 to 24 characters of
// letters, spaces, apostrophes and hyphens, starting with a letter.
std::string city_name_problem(std::string_view name);
// Two names the same, case and spaces aside (unique on a planet).
bool same_city_name(std::string_view a, std::string_view b);

} // namespace swbfo::core
