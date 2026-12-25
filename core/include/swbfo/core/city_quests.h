#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/items.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// Player-made city quests (docs/HOUSING.md, H12). Any citizen of a player
// city writes one at a City Quest Terminal in it: 1 to 4 steps, a reward
// for each of up to 20 completions, escrowed when it's posted (credits, and
// up to one item a completion), and the standing with the city it asks for.
// Anyone with that standing takes it at one of the city's terminals; done,
// they're paid from the escrow, earn standing with the city ("city:<id>")
// and, for their first few city quests a day, mission experience.
enum class CityQuestStepKind : uint8_t {
    bring = 0,  // carry `count` of item `target` to the city's quest terminal: handed to the author
    kill = 1,   // kill `count` of creature type `target` (inside `where`/`radius` if it has one)
    go_to = 2,  // reach `where` (within `radius`)
    visit = 3,  // visit the city's villager `target` (H11), who stands at `where`
    craft = 4,  // craft `count` of item `target`
};
inline constexpr int city_quest_step_kinds = 5;
std::string_view city_quest_step_kind_name(CityQuestStepKind kind);

struct CityQuestStep {
    CityQuestStepKind kind = CityQuestStepKind::go_to;
    std::string target;  // an item's id (bring, craft), a creature type's (kill), a villager's name (visit)
    std::string label;   // what it's called: the item's, creature's or villager's name; a go_to's place
    int count = 1;
    std::optional<Vec3> where;  // game space (y unused)
    double radius = 0;

    friend bool operator==(const CityQuestStep&, const CityQuestStep&) = default;
};

struct CityQuest {
    uint64_t id = 0;
    uint64_t city = 0;       // City::id
    std::string planet;      // the city's (normalized: normalize_planet)
    std::string city_name;
    uint64_t author = 0;     // a character's id
    std::string author_name;
    Vec3 terminal;           // the terminal it was posted at: its waypoint for a bring step
    std::string title;
    std::string text;
    std::vector<CityQuestStep> steps;
    int64_t credits = 0;              // to each completion
    std::vector<ItemInstance> items;  // escrowed: the next one to each completion, in order
    int times = 1;                    // completions still to pay
    int tier = int(RepTier::neutral);  // the standing with the city it asks for (a RepTier)
    int64_t posted_at = 0;            // unix seconds
    std::vector<uint64_t> takers;     // characters who have it (each holds one of `times`)
    std::vector<uint64_t> finished;   // characters who have done it (each does it once)

    friend bool operator==(const CityQuest&, const CityQuest&) = default;
};

inline constexpr size_t city_quest_title_max = 48;
inline constexpr size_t city_quest_text_max = 400;
inline constexpr size_t city_quest_steps_max = 4;
inline constexpr int city_quest_bring_max = 100;
inline constexpr int city_quest_kill_max = 50;
inline constexpr int city_quest_craft_max = 20;
inline constexpr double city_quest_kill_area = 300;  // a kill step's area, if it has a spot
inline constexpr double city_quest_go_radius_min = 10;
inline constexpr double city_quest_go_radius_max = 100;
inline constexpr double city_quest_visit_radius = 6;
inline constexpr int64_t city_quest_credits_max = 100000;  // to each completion
inline constexpr int city_quest_times_max = 20;
inline constexpr size_t city_quest_items_max = 10;
inline constexpr int city_quests_per_author = 3;  // posted at once, in all cities
inline constexpr int city_quests_per_rank = 5;    // posted at once in a city, a rank (a settlement: as 1)
inline constexpr int city_quest_days = 14;        // then it's taken down: what's left goes back
inline constexpr int city_quests_xp_daily = 5;    // city quests a day that pay experience
inline constexpr std::string_view city_quest_prefix = "mission:city:";

// Its quest id ("mission:city:7"), and the number in one (0: not a city quest's).
std::string city_quest_id(uint64_t id);
uint64_t city_quest_number(std::string_view quest_id);
// Standing with a player city (CharacterStats' reputation key).
std::string city_reputation_key(uint64_t city);
// How many more may take it: completions left, less those who have it.
int city_quest_open(const CityQuest& quest);
// Why a written quest can't be posted ("" it can): its text (lengths, not
// offensive), steps (kinds, counts, places) and reward (credits, times, at
// most one item a completion, something paid). The server checks what only
// it knows (the items held, the creature types, the villagers, the credits).
std::string city_quest_problem(const CityQuest& quest);
// The quest a journal holds for it (a mission: QuestDef::mission), its
// steps as QuestBook runs them. `terminal_name`: whom a bring step hands
// over to (QuestBook::on_talk), city_quest_terminal_name.
QuestDef city_quest_def(const CityQuest& quest);
std::string city_quest_terminal_name(uint64_t id);

// As text for the store (CharacterStore::get_extra(0, "city_quests")), and back.
std::string city_quests_text(const std::vector<CityQuest>& quests);
std::vector<CityQuest> parse_city_quests(std::string_view text);

} // namespace swbfo::core
