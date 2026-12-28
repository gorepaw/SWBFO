#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/ini.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// Player cities (docs/HOUSING.md, Part 6; H8a): founded by a Politician's
// city hall, grown by citizens (characters whose declared residence stands
// within the limits), ranked once a week. Its mayor puts up the civic
// buildings its rank allows (H8b), each doing its job.

// A rank's needs and reach (game/structures/cities.ini's [rank]s, Galaxies'
// numbers for a full server).
struct CityRank {
    std::string name;   // Outpost, Village, Township, City, Metropolis
    int citizens = 0;   // to reach it (before CitizenScale)
    double radius = 0;  // meters from its city hall
    int gardens = 0;    // gardens it keeps (H8b)
    int64_t upkeep = 0; // H8c: the city's own maintenance, credits a week from its treasury
};

// H8f: a specialization a city may take (one at a time): what it does
// within the limits, the Politician perk its mayor must know, its weekly
// maintenance and its number (Value: what the effect is, by id).
struct CitySpecialization {
    std::string id;      // sample_rich, medical_center ...
    std::string name;
    std::string perk;    // a Politician perk's id
    std::string effect;  // for the terminal (within its limits)
    int64_t upkeep = 0;  // credits a week from its treasury
    double value = 0;
};

// A city's War Terminal (docs/HOUSING.md, Civic structures): a decor
// terminal (Terminal = war) that queues for every battle once its city is
// a Township (proposal), one a city (proposal), used from this near (m).
inline constexpr int city_war_terminal_rank = 3;
inline constexpr int city_war_terminals_a_city = 1;
inline constexpr double city_war_terminal_reach = 3.0;
// A city's mission terminals (the same section): a general one and the
// profession ones, decor, from a Village (proposal), one of each kind a
// city (proposal). Each offers what the nearest town's terminal of its kind
// on the planet does (the user's, 2026-12-27).
inline constexpr int city_mission_terminal_rank = 2;
inline constexpr double city_mission_terminal_reach = 3.0;  // m
// The character extra keeping the general missions taken at a city's mission
// terminal, its city an Improved Job Market, and how much more each pays.
inline constexpr std::string_view city_mission_extra = "city_missions";

// game/structures/cities.ini. The defaults are its values, so a server
// without the file still has cities.
struct CityRules {
    std::vector<CityRank> ranks{{"Outpost", 10, 150, 2, 500}, {"Village", 20, 200, 4, 1000},
                                {"Township", 35, 300, 6, 2000}, {"City", 55, 400, 8, 3000},
                                {"Metropolis", 85, 450, 10, 5000}};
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
    // H8b: how many of each civic building (but gardens: by rank) a city
    // keeps; and the warning its mayor has, once it no longer supports one
    // (a rank lost), before it's packed up.
    int civic_limit = 1;
    int64_t warning_seconds = 7 * 86400;
    // H8c: a registered city's extra weekly maintenance, and the most each
    // tax may be (city.stf's tax screens; the last three are proposals):
    // income, credits a week from each citizen; property, percent on top of
    // the maintenance of every structure in the limits; sales, percent on
    // top of what its vendors sell; travel, credits on top of a ticket from
    // its shuttleport.
    int64_t registered_upkeep = 1000;
    int max_income_tax = 2000;
    int max_property_tax = 50;
    int max_sales_tax = 20;
    int max_travel_fee = 500;
    // H8d: a mayor's term (an election's count at its end, a proposal: 3
    // weeks), and the most candidates (but the mayor), militia and bans.
    int64_t term_seconds = 21 * 86400;
    int max_candidates = 20;
    int max_militia = 20;
    int max_bans = 50;
    // H8e: the most on its permit list (those, besides its citizens, who may
    // put up structures within a zoned city's limits).
    int max_permits = 50;
    // H8f: the rank a city takes a specialization at, the time between its
    // mayor's choices, and what there is (Galaxies' seven but Farming
    // Community, which Stronghold replaced, 2026-12-27).
    int specialization_rank = 3;
    int64_t specialization_cooldown = 7 * 86400;
    std::vector<CitySpecialization> specializations{
        {"improved_job_market", "Improved Job Market", "pol_improved_job_market",
         "Missions from its terminals pay 15% more.", 1500, 0.15},
        {"sample_rich", "Sample Rich", "pol_sample_rich", "Hand extraction yields 20% more.", 1500, 0.2},
        {"medical_center", "Medical Center", "pol_medical_center", "Doctors heal 10% more.", 1500, 0.1},
        {"entertainment_district", "Entertainment District", "pol_entertainment_district",
         "Entertainers heal and inspire 10% more.", 1500, 0.1},
        {"manufacturing_center", "Manufacturing Center", "pol_manufacturing_center",
         "Crafting at stations and factories takes 10% fewer materials.", 1500, 0.1},
        {"research_center", "Research Center", "pol_research_center", "Crafts roll their grades 0.1 better.", 1500, 0.1},
        {"clone_lab", "Clone Lab", "pol_clone_lab", "Clone kept here: wild deaths cost 8%, not 10%.",
         1500, 0.08},
        {"stronghold", "Stronghold", "pol_stronghold",
         "Its side has 50% more reinforcements defending its command posts.", 1500, 0.5}};
    // Settlements (docs/HOUSING.md, H11): a Politician declares one at a
    // house of theirs with this many of their houses within settlement_radius
    // of it (rank 0, below an Outpost: no hall, no treasury); a city hall
    // within its limits makes it an Outpost. Its mayor's houses given to
    // villagers (roster bots of its faction) pay villager_upkeep of their
    // maintenance and no tax. In the weekly wage a settlement's rank factor is
    // settlement_wage (an Outpost's 0.25) and a villager counts as
    // villager_citizen of a citizen. One Senate appeal (to evict a villager)
    // an account every appeal_seconds.
    double settlement_radius = 75;
    int settlement_houses = 3;
    double settlement_wage = 0.1;
    double villager_upkeep = 0.2;
    double villager_citizen = 0.2;
    int64_t appeal_seconds = 7 * 86400;

    // Throws std::runtime_error on a malformed file.
    void load(const std::filesystem::path& file);
    void parse(const Ini& ini, const std::string& where);

    int max_rank() const { return int(ranks.size()); }
    // Citizens a rank needs (1..max_rank), scaled; 0 for rank 0 or less.
    int citizens_for(int rank) const;
    // Its limits' radius at a rank (a settlement's at 0 or below, the top's above it).
    double radius(int rank) const;
    double max_radius() const { return radius(max_rank()); }
    std::string rank_name(int rank) const;
    // Gardens a rank keeps (0 below the first).
    int gardens(int rank) const;
    // Command posts a faction city keeps (docs/CITY_BATTLES.md Part 7, the
    // user's): 2 a rank, at least 2 (a settlement's, an Outpost's), at most 8.
    static int command_posts(int rank) { return rank <= 1 ? 2 : rank >= 4 ? 8 : 2 * rank; }
    // Landing pads a city keeps (Architect and Politician 60, proposal): 1 at
    // a settlement or an Outpost, a rank more each to 4 (a City, a Metropolis).
    static int landing_pads(int rank) { return rank <= 1 ? 1 : rank >= 4 ? 4 : rank; }
    // H8c: a city's own maintenance, credits a week, at a rank (registered or not).
    int64_t weekly_upkeep(int rank, bool registered) const;
    // The most a tax ("income", "property", "sales", "travel") may be; -1 for no such tax.
    int max_tax(std::string_view tax) const;
    // H8f: a specialization by id (null: none such, or "").
    const CitySpecialization* specialization(std::string_view id) const;
};

// The rules for a file, loaded once and shared while anyone holds them (as
// shared_structure_book). Throws as CityRules::load.
std::shared_ptr<const CityRules> shared_city_rules(const std::filesystem::path& file);

// A city (one planet's).
// H8d: a character a city keeps a list of (candidates, militia, bans; H8e
// permits), and
// a citizen's vote.
struct CityPerson {
    uint64_t id = 0;
    std::string name;
    friend bool operator==(const CityPerson&, const CityPerson&) = default;
};
struct CityVote {
    uint64_t voter = 0;
    uint64_t candidate = 0;
    friend bool operator==(const CityVote&, const CityVote&) = default;
};

// A city's ledger (after H9): what came into its treasury and went out. A
// line a day for each kind and whose (merged as they come), the newest last;
// at most max_city_ledger lines and none older than city_ledger_days.
struct CityLedgerLine {
    int64_t day = 0;   // unix days
    std::string kind;  // deposit, income_tax, property_tax, sales_tax, travel_fee, upkeep, repairs
    std::string who;   // a character's or a building's name ("" none)
    double amount = 0;  // credits: in above 0, out below
    friend bool operator==(const CityLedgerLine&, const CityLedgerLine&) = default;
};
inline constexpr size_t max_city_ledger = 60;
inline constexpr int64_t city_ledger_days = 30;
void add_to_ledger(std::vector<CityLedgerLine>& ledger, int64_t now, std::string_view kind, std::string_view who,
                   double amount);
// As text for a store, and back (malformed lines are skipped).
std::string city_ledger_text(const std::vector<CityLedgerLine>& ledger);
std::vector<CityLedgerLine> parse_city_ledger(std::string_view text);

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
    // A settlement's (H11), chosen when it's declared: a faction city (a
    // playable faction: rebellion, empire, republic, separatists), whose
    // villagers are all its side's; or a sanctuary ("sanctuary"), whose come
    // from any side and which never holds command posts. Kept when its hall
    // makes it a city; for the open-world Civil War, later. "" for a city
    // founded by its hall alone (no villagers).
    std::string faction;
    // H8b: unix seconds its mayor was warned that it no longer supports some
    // of its civic buildings (0: it supports them all). A warning's time
    // past, those still unsupported are packed up.
    int64_t warned_at = 0;
    // H8c: its treasury (credits: anyone deposits; its maintenance and its
    // civic buildings' come out of it), its taxes, and whether it's registered
    // (on the planetary map, H8g; more maintenance).
    double treasury = 0;
    int income_tax = 0;    // credits a week from each citizen
    int property_tax = 0;  // percent
    int sales_tax = 0;     // percent
    int travel_fee = 0;    // credits
    bool registered = false;
    // H8d: its election (the mayor stands always; others stand, citizens
    // with the Politician licence; each citizen's vote, changed any time;
    // counted when the term ends), its militia (citizens the mayor names)
    // and those banned from its services (by the mayor or its militia).
    std::vector<CityPerson> candidates;
    std::vector<CityVote> votes;
    std::vector<CityPerson> militia;
    std::vector<CityPerson> bans;
    int64_t term_ends = 0;  // unix seconds (0: not standing yet)
    // H8e: zoned (its mayor's choice), only its mayor, its citizens and
    // those on its permit list (by the mayor or its militia) put up
    // structures within its limits.
    bool zoned = false;
    std::vector<CityPerson> permits;
    // H12: its mayor's perks, each the standing with the city (a RepTier:
    // Friendly 3 to Exalted 6; 0 none) from which its sales tax is waived,
    // its travel fee waived, and building allowed while it's zoned.
    uint8_t perk_sales = 0;
    uint8_t perk_travel = 0;
    uint8_t perk_build = 0;
    // H8f: its specialization ("" none; its mayor's choice, a perk they
    // know, from its specialization rank), and when it was last chosen.
    std::string specialization;
    int64_t specialized_at = 0;
    // After H9: its ledger.
    std::vector<CityLedgerLine> ledger;

    friend bool operator==(const City&, const City&) = default;
};

// H11: a settlement is a city of rank 0 that stands (no deadline): declared
// at a house of its mayor's (its `hall`), no hall, no treasury, until a city
// hall within its limits makes it an Outpost.
inline bool is_settlement(const City& city) { return city.rank == 0 && city.deadline == 0; }
// H11: a sanctuary city's faction (City::faction).
inline constexpr std::string_view sanctuary_city = "sanctuary";

// H11: the mayor's experience for a settlement declared, and for each house
// given to a villager (a citizen's moving in, times CityRules::villager_citizen).
inline constexpr int64_t settlement_declared_xp = 5'000;

// H11: an appeal to the Galactic Senate (the game's owner, at a Game
// Master's /appeals) to evict a villager from a house its owner gave up.
// The Senate rules a credit cost (paid at the house's terminal) or "just"
// (evicted at once, free).
struct SenateAppeal {
    uint64_t id = 0;
    int64_t filed_at = 0;   // unix seconds
    uint64_t account = 0;   // the filer's (their character's id with no accounts)
    uint64_t character = 0;
    std::string name;       // the filer's
    std::string planet;
    uint64_t structure = 0;  // the villager's house
    std::string villager;
    std::string place;      // the settlement or city it stands in ("" none)
    std::string reason;     // at most max_appeal_reason characters
    std::string argument;   // at most max_appeal_argument
    int64_t ruling = -1;    // -1 waiting; 0 just (free); above 0, credits to evict
    int64_t ruled_at = 0;
    std::string judge;      // the Game Master who ruled
    bool closed = false;    // evicted (or the house gone)
    friend bool operator==(const SenateAppeal&, const SenateAppeal&) = default;
};
inline constexpr size_t max_appeal_reason = 120;
inline constexpr size_t max_appeal_argument = 2000;
inline constexpr size_t max_senate_appeals = 200;  // kept: the newest, closed ones dropped first
// As text for the store (CharacterStore::get_extra(0, "senate_appeals")),
// and back (malformed records skipped). Control characters in what players
// wrote are dropped first.
std::string senate_appeals_text(const std::vector<SenateAppeal>& appeals);
std::vector<SenateAppeal> parse_senate_appeals(std::string_view text);
// What a player typed into an appeal: control characters dropped (a new
// line kept in an argument as a space), trimmed, at most `most` bytes.
std::string clean_appeal_text(std::string_view text, size_t most);

// A mayor's Politician experience (docs/HOUSING.md, The Politician;
// docs/XP_BALANCE.md, Politician): each citizen moving in (once a city), the
// city standing (its first citizens come), and the rank it reaches each time
// it grows (times that rank). On the new curve since 2026-12-22 (founding
// 4,000, a rank 4,000, a civic building 1,600 and an election 8,000 before).
inline constexpr int64_t city_citizen_xp = 800;
inline constexpr int64_t city_founded_xp = 20'000;
inline constexpr int64_t city_rank_xp = 50'000;
inline constexpr int64_t city_civic_xp = 25'000;  // each civic building put up (H8b)
// Each week in office: this x the rank's factor (a quarter a rank: an Outpost
// 0.25 to a Metropolis 1.25) x its citizens seen in the week over its rank's
// threshold, at most 1. It replaced the treasury's upkeep, which paid 8 for
// every 5 credits spent until 2026-12-22.
inline constexpr int64_t city_weekly_xp = 600'000;
inline constexpr int64_t city_active_seconds = 7 * 86'400;
inline constexpr double max_city_treasury = 100'000'000;
inline constexpr int64_t city_elected_xp = 150'000;  // H8d: each election won (a re-election too)

// What a civic building does (StructureType::function, H8b), as a service
// point (net::Vendor) its city's people use: its kind ("bank", "cloning",
// "clinic", "travel", "garage", "gambling"; "" for none: a city hall's is
// its terminal, a theater's its stage, a garden is looked at), and what the
// point is called in a city (its name's "<city> " first).
struct CivicService {
    std::string kind;
    std::string name;
};
CivicService civic_service(std::string_view function);
// Whether its function is an entertainer's venue (gigs: cantinas, theaters).
bool civic_venue(std::string_view function);

// The highest rank `citizens` support (0: fewer than the first's).
int supported_rank(const CityRules& rules, int citizens);
// A week's update: one step from `rank` toward what its citizens support,
// never below 1 (a standing city stays an Outpost at least).
int next_city_rank(const CityRules& rules, int rank, int citizens);
// Whether a point is within a city's limits (on the ground: x and z).
bool in_city(const CityRules& rules, const City& city, Vec3 point);
// H8d: an election's count: the mayor's votes then each candidate's (in the
// order they stood), counting only `voters`' (its citizens now) and
// candidates `eligible` says may win. Its winner: the most votes; a tie
// keeps the mayor, else the first of them to stand. 0 if nobody may win.
struct CityTally {
    uint64_t id = 0;
    std::string name;
    int votes = 0;
};
std::vector<CityTally> count_city_votes(const City& city, std::span<const uint64_t> voters);
uint64_t city_election_winner(const City& city, std::span<const CityTally> tally);
// Why a city name won't do, or "" if it will: 3 to 24 characters of
// letters, spaces, apostrophes and hyphens, starting with a letter.
std::string city_name_problem(std::string_view name);
// Two names the same, case and spaces aside (unique on a planet).
bool same_city_name(std::string_view a, std::string_view b);

} // namespace swbfo::core
