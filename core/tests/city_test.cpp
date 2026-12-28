// Player cities (docs/HOUSING.md, Part 6; H8a): the rules (cities.ini's
// ranks scaled, one rank a week toward what the citizens support, limits by
// rank, names); the store (memory and SQLite) and the wire; and a session:
// only a Politician founds a city, past a town and clear of another city's
// limits, one at a time; its hall founds it with a deadline; citizens are
// the owners of houses in its limits who live there; the first come in time
// found it, the week's updates grow and shrink it a rank at a time, the
// mayor names it, a missed deadline packs the hall up (its deed given back),
// and redeeding the hall ends the city.
//
// H8b (test_civic): the mayor's civic buildings, by rank, within the limits,
// one of each and gardens by rank; their service points (a bank used, a
// cantina's Sabacc table where its room is) sent to clients; a rank lost
// warns the mayor, a rank regained in time keeps them, a week unsupported
// packs them up (deeds back); the city's end packs up the rest.
//
// H8c (test_treasury): anyone deposits into a city's treasury; its mayor
// sets its taxes, within their limits, and registers it; its own upkeep
// and its civic buildings' (less the Civic Planner's 15%) come out of the
// treasury, which a home's property tax, a vendor's sales tax, a ticket's
// travel fee and the week's income tax (from citizens online or away) pay
// into; short, its buildings decay, and a deposit repairs them; the mayor
// earns experience for what the treasury spends.
//
// H8d (test_politics): citizens with the Politician licence stand for mayor
// (the mayor always does); citizens vote and change their vote; at the
// term's end the leader is mayor (the hall and civic buildings theirs) and
// a new race begins; the mayor names citizens to the militia, who with the
// mayor ban visitors (never citizens) from the city's services.
//
// H8e (the end of test_politics): the mayor zones the city; then only its
// mayor, citizens and those on its permit list (given by the mayor or the
// militia, never to a citizen) build within its limits; unzoned, anyone.
//
// H8f (test_politics too): the rules' specializations; the mayor takes one
// she knows the Politician perk for, from its rank, one at a time, changed
// after the cooldown (given up any time); its upkeep comes from the
// treasury; it works within the limits only; a new mayor without the perk
// loses it at the hour's check.
//
// H8g (test_politics too): the planet's cities ride with the structures
// (name, middle, limits, rank, registered) for the map; a player crossing
// a city's limits is told "Leaving ..." and "Entering ..., an Outpost".
//
// H11 (test_settlement): a Politician with three houses together declares a
// settlement, a faction city or a sanctuary; houses given to villagers of its
// side (any side, a sanctuary's) cost a fifth of their upkeep and can't be
// redeeded, lived in or given away; villagers ride with the structures and
// earn the mayor a weekly wage; a city hall in its limits makes it an Outpost
// once its citizens and villagers support one; only the Galactic Senate (a
// Game Master's /judge, on an appeal, one an account a week) evicts one.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "swbfo/core/cities.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

void test_rules() {
    CityRules rules;
    if (std::filesystem::exists("game/structures/cities.ini")) rules.load("game/structures/cities.ini");
    CHECK(rules.max_rank() == 5 && rules.citizen_scale == 0.3);
    // Galaxies' 10/20/35/55/85, at the alpha's 0.3.
    CHECK(rules.citizens_for(1) == 3 && rules.citizens_for(2) == 6 && rules.citizens_for(3) == 11 &&
          rules.citizens_for(4) == 17 && rules.citizens_for(5) == 26 && rules.citizens_for(0) == 0);
    CHECK(rules.radius(1) == 150 && rules.radius(3) == 300 && rules.max_radius() == 450 && rules.radius(0) == 75);
    CHECK(rules.rank_name(1) == "Outpost" && rules.rank_name(5) == "Metropolis" && rules.rank_name(0) == "Settlement");
    // H11: settlements and villagers.
    CHECK(rules.settlement_radius == 75 && rules.settlement_houses == 3 && rules.settlement_wage == 0.1 &&
          rules.villager_upkeep == 0.2 && rules.villager_citizen == 0.2 && rules.appeal_seconds == 7 * 86400);
    {
        City s;
        s.rank = 0;
        CHECK(is_settlement(s));
        s.deadline = 5;
        CHECK(!is_settlement(s));  // (a hall's city, founding)
        s.deadline = 0, s.rank = 1;
        CHECK(!is_settlement(s));
    }
    CHECK(rules.founding_hours == 24 && rules.campaigner_hours == 48 && rules.town_distance == 1000 &&
          rules.update_seconds == 7 * 86400);
    CHECK(supported_rank(rules, 2) == 0 && supported_rank(rules, 3) == 1 && supported_rank(rules, 10) == 2 &&
          supported_rank(rules, 11) == 3 && supported_rank(rules, 100) == 5);
    // A rank a week, up or down; never below an Outpost.
    CHECK(next_city_rank(rules, 1, 26) == 2 && next_city_rank(rules, 2, 26) == 3);
    CHECK(next_city_rank(rules, 4, 0) == 3 && next_city_rank(rules, 1, 0) == 1 && next_city_rank(rules, 3, 11) == 3);
    CHECK(next_city_rank(rules, 5, 100) == 5);
    City c;
    c.center = {100, 0, 100};
    c.rank = 1;
    CHECK(in_city(rules, c, {240, 50, 100}) && !in_city(rules, c, {260, 0, 100}));
    c.rank = 2;
    CHECK(in_city(rules, c, {260, 0, 100}));
    // Names.
    CHECK(city_name_problem("Dune Sea Haven").empty() && city_name_problem("Mos-Kar'ra").empty());
    CHECK(!city_name_problem("Ab").empty() && !city_name_problem("1st City").empty() &&
          !city_name_problem("Twin  Suns").empty() && !city_name_problem("City!").empty() &&
          !city_name_problem("A very long city name indeed").empty());
    CHECK(same_city_name("Dune Sea", "dunesea") && !same_city_name("Dune Sea", "Dune Sea Haven"));
    // H8b: gardens by rank, one of each civic building, a week's warning.
    CHECK(rules.gardens(1) == 2 && rules.gardens(2) == 4 && rules.gardens(5) == 10 && rules.gardens(0) == 0);
    CHECK(rules.civic_limit == 1 && rules.warning_seconds == 7 * 86400);
    CHECK(civic_service("bank").kind == "bank" && civic_service("hospital").kind == "clinic" &&
          civic_service("shuttleport").kind == "travel" && civic_service("cantina").kind == "gambling" &&
          civic_service("theater").kind.empty() && civic_service("garden").kind.empty());
    CHECK(civic_venue("cantina") && civic_venue("theater") && !civic_venue("bank"));
    // H8c: each rank's upkeep, registration's, and the taxes' limits.
    CHECK(rules.weekly_upkeep(1, false) == 500 && rules.weekly_upkeep(5, true) == 6000 &&
          rules.weekly_upkeep(0, false) == 500);
    CHECK(rules.max_tax("income") == 2000 && rules.max_tax("property") == 50 && rules.max_tax("sales") == 20 &&
          rules.max_tax("travel") == 500 && rules.max_tax("customs") == -1);
    // H8f: the specializations, their rank and cooldown.
    CHECK(rules.specializations.size() == 8 && rules.specialization_rank == 3 &&
          rules.specialization_cooldown == 7 * 86400 && rules.max_permits == 50);
    CHECK(rules.specialization("clone_lab") && rules.specialization("clone_lab")->value == 0.08 &&
          rules.specialization("clone_lab")->perk == "pol_clone_lab" && rules.specialization("sample_rich")->value == 0.2);
    CHECK(rules.specialization("improved_job_market") && rules.specialization("improved_job_market")->value == 0.15 &&
          !rules.specialization("farming_community") && !rules.specialization(""));
    for (const CitySpecialization& s : rules.specializations) {
        CHECK(s.upkeep == 1500 && !s.effect.empty() && s.perk.starts_with("pol_"));
    }
    if (std::filesystem::exists("game/professions/professions.ini")) {
        ProfessionBook book;
        book.load("game/professions/professions.ini");
        for (const CitySpecialization& s : rules.specializations) {
            const ProfessionPerkDef* perk = book.find_perk(s.perk);
            CHECK(perk != nullptr && perk->needs.empty());
        }
    }
    // H8d: a three-week term; the count.
    CHECK(rules.term_seconds == 21 * 86400 && rules.max_candidates == 20 && rules.max_militia == 20 &&
          rules.max_bans == 50);
    {
        City e;
        e.mayor = 1;
        e.mayor_name = "Mara";
        e.candidates = {{2, "Ann"}, {3, "Bo"}};
        e.votes = {{2, 2}, {3, 3}, {4, 2}, {5, 3}, {6, 1}, {9, 2}};  // (9 no citizen)
        const std::vector<uint64_t> voters{1, 2, 3, 4, 5, 6};
        std::vector<CityTally> t = count_city_votes(e, voters);
        CHECK(t.size() == 3 && t[0].id == 1 && t[0].votes == 1 && t[1].votes == 2 && t[2].votes == 2);
        CHECK(city_election_winner(e, t) == 2);  // (a tie: the first to stand)
        e.votes.push_back({1, 1});
        t = count_city_votes(e, voters);
        CHECK(city_election_winner(e, t) == 1);  // (the mayor keeps a tie)
        e.votes = {};
        t = count_city_votes(e, voters);
        CHECK(city_election_winner(e, t) == 1);  // (nobody voting)
    }
    // A bad file says so.
    CityRules bad;
    bool threw = false;
    try {
        bad.parse(Ini::parse("[rank]\nName = A\nCitizens = 10\nRadius = 100\n[rank]\nName = B\nCitizens = 5\nRadius = 200\n"),
                  "test");
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
}

void check_store(StructureStore& store) {
    City a;
    a.planet = "tatooine";
    a.name = "Dune Sea Haven";
    a.hall = 7;
    a.center = {-400, 5.5, 400};
    a.mayor = 3;
    a.mayor_name = "Mara";
    a.rank = 2;
    a.founded_at = 1000;
    a.deadline = 0;
    a.ranked_at = 2000;
    a.warned_at = 1500;
    a.treasury = 1234.5;
    a.income_tax = 100;
    a.property_tax = 10;
    a.sales_tax = 5;
    a.travel_fee = 25;
    a.perk_sales = 3;  // (H12)
    a.perk_travel = 5;
    a.perk_build = 6;
    a.registered = true;
    a.candidates = {{4, "Ann"}, {5, "Bo"}};
    a.votes = {{4, 4}, {6, 3}};
    a.militia = {{6, "Cy"}};
    a.bans = {{8, "Pell"}};
    a.term_ends = 2500;
    a.ledger = {{20000, "deposit", "Pell", 3000}, {20001, "upkeep", "Tatooine City Hall", -71.4286}};
    const City saved = store.create_city(a);
    CHECK(saved.id != 0);
    City b = a;
    b.planet = "naboo";
    b.name = "Lake Retreat";
    const City other = store.create_city(b);
    CHECK(other.id != saved.id);
    std::vector<City> listed = store.list_cities("tatooine");
    CHECK(listed.size() == 1 && listed[0] == saved);
    City changed = saved;
    changed.rank = 3;
    changed.name = "Haven";
    changed.treasury = 99.25;
    changed.registered = false;
    changed.votes = {{4, 3}};
    changed.bans.push_back({9, "Vel"});
    changed.zoned = true;
    changed.permits.push_back({11, "Kel"});
    changed.specialization = "clone_lab";
    changed.specialized_at = 1796169600;
    store.save_city(changed);
    listed = store.list_cities("tatooine");
    CHECK(listed.size() == 1 && listed[0] == changed);
    CHECK(store.remove_city(saved.id) && !store.remove_city(saved.id));
    CHECK(store.list_cities("tatooine").empty() && store.list_cities("naboo").size() == 1);
}

// A city's ledger: a line a day for each kind and whose, merged; the newest
// 60, none older than 30 days; as text and back.
void test_ledger() {
    std::vector<CityLedgerLine> ledger;
    const int64_t day = 86400, t0 = 20000 * day;
    add_to_ledger(ledger, t0, "deposit", "Pell", 3000);
    add_to_ledger(ledger, t0 + 60, "deposit", "Pell", 500);
    add_to_ledger(ledger, t0 + 60, "deposit", "Ann", 100);
    add_to_ledger(ledger, t0 + 120, "upkeep", "Tatooine City Hall", -2.5);
    add_to_ledger(ledger, t0 + 120, "upkeep", "Tatooine City Hall", 0);  // (nothing)
    CHECK(ledger.size() == 3 && ledger[0].amount == 3500 && ledger[1].who == "Ann" && ledger[2].amount == -2.5);
    add_to_ledger(ledger, t0 + day, "deposit", "Pell", 10);  // another day: another line
    CHECK(ledger.size() == 4 && ledger.back().day == 20001);
    CHECK(parse_city_ledger(city_ledger_text(ledger)) == ledger);
    ledger.back().who = "Tab\there";
    CHECK(parse_city_ledger(city_ledger_text(ledger)).back().who == "Tab here");
    CHECK(parse_city_ledger("junk\n1\tdeposit\tPell\t5\n").size() == 1);
    // A month on, the old lines are gone; never more than 60.
    add_to_ledger(ledger, t0 + 31 * day, "deposit", "Bo", 1);
    CHECK(ledger.size() == 1 && ledger[0].who == "Bo");
    for (int i = 0; i < 70; ++i) add_to_ledger(ledger, t0 + 31 * day, "deposit", "P" + std::to_string(i), 1);
    CHECK(ledger.size() == max_city_ledger && ledger.back().who == "P69");
}

void test_store() {
    MemoryStructureStore memory;
    check_store(memory);
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_city_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_store(*sqlite.structures());
    }
    {
        SqliteCharacterStore again(db);
        CHECK(again.structures()->list_cities("naboo").size() == 1);
    }
    std::filesystem::remove(db);
}

// H11: a house's villager is saved with it, and cleared.
void check_villager_store(StructureStore& store) {
    StructureRecord r{"tatooine", "house_generic_small_1", PlacedStructure{}};
    r.placed.owner = 3;
    r.placed.owner_name = "Mara";
    r.placed.villager = "Tarvo Senn";
    r.placed.admins = {"Ann"};
    const StructureRecord made = store.create_structure(r);
    std::vector<StructureRecord> back = store.list_structures("tatooine");
    CHECK(back.size() == 1 && back[0].placed.villager == "Tarvo Senn" && back[0].placed.admins == r.placed.admins);
    r.placed.id = made.placed.id;
    r.placed.villager.clear();
    store.save_structure(r);
    back = store.list_structures("tatooine");
    CHECK(back.size() == 1 && back[0].placed.villager.empty() && back[0].placed.admins == r.placed.admins);
}

void test_villager_store() {
    MemoryStructureStore memory;
    check_villager_store(memory);
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_city_villager_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_villager_store(*sqlite.structures());
    }
    std::filesystem::remove(db);
}

// H11: the Senate's appeals, as text and back; what's typed into one, cleaned.
void test_appeals_text() {
    SenateAppeal a;
    a.id = 1;
    a.filed_at = 1796169600;
    a.account = 7;
    a.character = 3;
    a.name = "Mara";
    a.planet = "tatooine";
    a.structure = 12;
    a.villager = "Tarvo Senn";
    a.place = "Mara's Settlement";
    a.reason = "I need the room";
    a.argument = "My workshop goes here. They never pay rent!";
    SenateAppeal b = a;
    b.id = 2;
    b.ruling = 5000;
    b.ruled_at = 1796170000;
    b.judge = "Senate";
    b.closed = true;
    const std::vector<SenateAppeal> both{a, b};
    CHECK(parse_senate_appeals(senate_appeals_text(both)) == both);
    CHECK(parse_senate_appeals("").empty());
    CHECK(clean_appeal_text("  two\nlines\there\x01 ", 100) == "two lines here");
    CHECK(clean_appeal_text("abcdef", 3) == "abc");
    // (Never half a character: "\xc3\xa9" is one.)
    CHECK(clean_appeal_text("ab\xc3\xa9", 3) == "ab");
    // Separators typed in can't break the text apart.
    SenateAppeal c = a;
    c.reason = "one\x1ftwo\x1ethree";
    const std::vector<SenateAppeal> sneaky = parse_senate_appeals(senate_appeals_text({c}));
    CHECK(sneaky.size() == 1 && sneaky[0].reason.find('\x1f') == std::string::npos && sneaky[0].argument == c.argument);
}

void test_wire() {
    net::StructureReply r;
    r.serial = 4;
    net::StructureDetail d;
    d.id = 9;
    d.city = "Dune Sea Haven";
    d.is_city_hall = true;
    d.city_hall = {12, "Dune Sea Haven", "Mara", true, 2, "Village", 7, 11, 200, 0, 3600, {"Ann", "Bo"},
                   {{"Tatooine Bank", ""}, {"Tatooine Cantina", "Dune Sea Haven must be a Village to keep a cantina"}},
                   5000};
    d.city_hall.treasury = 123456;
    d.city_hall.income_tax = 2000;
    d.city_hall.property_tax = 50;
    d.city_hall.sales_tax = 20;
    d.city_hall.travel_fee = 500;
    d.city_hall.perk_sales = 4;  // (H12)
    d.city_hall.perk_travel = 6;
    d.city_hall.perk_build = 3;
    d.city_hall.my_standing = 5;
    d.city_hall.registered = true;
    d.city_hall.weekly_upkeep = 2928;
    d.city_hall.ballot = {{"Mara", 2}, {"Ann", 3}};
    d.city_hall.term_in = 86400;
    d.city_hall.my_vote = "Ann";
    d.city_hall.is_citizen = true;
    d.city_hall.standing = false;
    d.city_hall.may_stand = true;
    d.city_hall.is_militia = true;
    d.city_hall.militia = {"Cy"};
    d.city_hall.bans = {"Pell", "Vel"};
    d.city_hall.zoned = true;
    d.city_hall.may_build = true;
    d.city_hall.permits = {"Kel"};
    d.city_hall.specialization = "clone_lab";
    d.city_hall.specialize_in = 3600;
    d.city_hall.specialization_rank = 3;
    d.city_hall.specializations = {{"clone_lab", "Clone Lab", "Cheaper deaths.", 1500, true},
                                   {"sample_rich", "Sample Rich", "More samples.", 1500, false}};
    d.city_hall.ledger = {{2, "deposit", "Pell", 3000}, {0, "upkeep", "Tatooine City Hall", -500}};
    r.structures = {d, net::StructureDetail{}};
    r.structures[1].city = "Dune Sea Haven";
    r.structures[1].civic_note = "Dune Sea Haven's bank: anyone may bank here.";
    CHECK(std::get<net::StructureReply>(net::decode(net::encode(r))) == r);
    // H8b: cities' service points ride with the structures.
    net::StructureSync sync;
    sync.revision = 3;
    sync.structures = {{4, "civic_bank_tatooine", {1, 2, 3}, 1, "Mara", "", 1, 0, 100, false, 0}};
    sync.services = {{"Dune Sea Haven Bank", "bank", {1, 2, 3}, 11.5, ""},
                     {"Dune Sea Haven Shuttleport", "travel", {4, 5, 6}, 20, "Dune Sea Haven"}};
    sync.cities = {{"Dune Sea Haven", {1, 2, 3}, 150, 1, true}, {"Lake Retreat", {-4, 0, 9}, 450, 0, false}};
    CHECK(std::get<net::StructureSync>(net::decode(net::encode(sync))) == sync);
    net::StructureRequest q;
    q.structure = 9;
    q.action = net::StructureRequest::city_rename;
    q.text = "Haven";
    CHECK(std::get<net::StructureRequest>(net::decode(net::encode(q))) == q);
    q.action = net::StructureRequest::city_tax;
    q.text = "sales";
    q.amount = 10;
    CHECK(std::get<net::StructureRequest>(net::decode(net::encode(q))) == q);
    // H11: settlements, villagers and the Senate's appeals.
    q.action = net::StructureRequest::senate_appeal;
    q.text = "I need the room";
    q.note = std::string(1500, 'x');
    q.amount = 0;
    CHECK(std::get<net::StructureRequest>(net::decode(net::encode(q))) == q);
    sync.cities[1].settlement = true;
    sync.villagers = {{4, "Tarvo Senn", {1, 2, 3}, 1.5f, "armor/a.gltf,armor/b.gltf"}, {9, "Jessa Varn", {-4, 0, 9}, -0.5f, ""}};
    CHECK(std::get<net::StructureSync>(net::decode(net::encode(sync))) == sync);
    net::StructureDetail v;
    v.id = 4;
    v.villager = "Tarvo Senn";
    v.villager_faction = "empire";
    v.may_settle = true;
    v.may_house_villager = true;
    v.appeal = "The Galactic Senate ruled on appeal #1: evicting Tarvo Senn costs 5000 credits.";
    v.appeal_cost = 5000;
    v.appeal_wait = 86400;
    v.is_city_hall = true;
    v.city_hall.settlement = true;
    v.city_hall.faction = "sanctuary";
    v.city_hall.villagers = {"Tarvo Senn", "Jessa Varn"};
    r.structures = {v};
    CHECK(std::get<net::StructureReply>(net::decode(net::encode(r))) == r);
}

StructureType box_type(const char* id, StructureKind kind, double half, int lots, const char* function = "") {
    StructureType t;
    t.id = id;
    t.name = id;
    t.kind = kind;
    t.template_name = "t.iff";
    t.exported = true;
    t.min_x = -half, t.max_x = half, t.min_z = -half, t.max_z = half;
    t.lots = lots;
    t.maintenance = 10;
    t.build_seconds = 10;
    t.function = function;
    if (kind == StructureKind::civic) t.city_rank = 1;
    return t;
}

void test_session() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    CHECK(professions.find("politician") != nullptr);
    auto book = std::make_shared<StructureBook>();
    book->add(box_type("house_generic_small_1", StructureKind::house, 4, 2));
    book->add(box_type("civic_cityhall_tatooine", StructureKind::civic, 6, 0, "city_hall"));
    // A smaller scale, so a few citizens show every step: 2, 3, 6, 9, 13.
    auto rules = std::make_shared<CityRules>();
    rules->citizen_scale = 0.15;
    CHECK(rules->citizens_for(1) == 2 && rules->citizens_for(2) == 3 && rules->citizens_for(3) == 6);

    // 2 km square (game x from -2048 to 0, z from 0 to 2048), flat.
    const int samples = 1025;
    const Heightfield ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const Heightfield c_ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const World world(ground), c_world(c_ground);
    const Vec3 center{-400, 5, 400};
    MemoryCharacterStore store;
    const auto politician = [&](const char* name, const char* licence) {
        const CharacterRecord who = store.create(name, center, 0);
        store.save_professions(who.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(5), 0}});
        store.set_extra(who.id, std::string("perks:politician"), licence);
        return who;
    };
    const CharacterRecord mara = politician("Mara", "pol_civic_planner");
    const CharacterRecord vel = politician("Vel", "pol_campaigner");
    const CharacterRecord pell = store.create("Pell", center, 0);
    std::vector<CharacterRecord> folk;
    for (const char* name : {"Ann", "Bo", "Cy"}) folk.push_back(store.create(name, center, 0));
    const ItemInstance hall_deed = store.grant_item({0, mara.id, "deed_civic_cityhall_tatooine"});
    const ItemInstance spare_deed = store.grant_item({0, mara.id, "deed_civic_cityhall_tatooine"});
    const ItemInstance vel_deed = store.grant_item({0, vel.id, "deed_civic_cityhall_tatooine"});
    const ItemInstance pell_deed = store.grant_item({0, pell.id, "deed_civic_cityhall_tatooine"});
    std::vector<ItemInstance> house_deeds;
    for (const CharacterRecord& f : folk) {
        house_deeds.push_back(store.grant_item({0, f.id, "deed_house_generic_small_1"}));
        store.update_economy(f.id, 10000, 0, 0, 0);
    }
    store.update_economy(mara.id, 10000, 0, 0, 0);

    int64_t clock = 1796169600;
    net::LoopbackHub hub;
    net::LoopbackLink s_link(hub, {1, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.spawn = center;
    config.planet = "tatooine";
    config.pvp_enabled = false;
    GameServer server(s_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_city_rules(rules);
    server.set_towns({{"testtown", "Testtown", {-400, 0, 1700}, 100}});
    server.set_structure_book(book);
    struct Player {
        std::unique_ptr<net::LoopbackLink> link;
        std::unique_ptr<GameClient> client;
    };
    std::vector<Player> players;
    uint32_t port = 2;
    for (const char* name : {"Mara", "Vel", "Pell", "Ann", "Bo", "Cy"}) {
        Player p;
        p.link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
        p.client = std::make_unique<GameClient>(*p.link, c_world,
                                                ClientConfig{.server = {1, 1}, .name = name, .structures = book});
        players.push_back(std::move(p));
    }
    GameClient& m = *players[0].client;
    GameClient& v = *players[1].client;
    GameClient& p = *players[2].client;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            for (Player& pl : players) pl.client->update(now);
            server.update(now);
        }
    };
    run(2.0);
    for (Player& pl : players) CHECK(pl.client->status() == GameClient::Status::connected);
    const auto place = [&](GameClient& who, uint64_t item, Vec3 at, bool check_only) {
        const uint16_t serial = who.place_structure(item, at, 0, check_only);
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    // (A deed's structure goes up within 64 m of its owner.)
    const auto move_to = [&](GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(who.entity_id(), st);
        run(0.5);
    };
    using A = net::StructureRequest;
    const auto ask = [&](GameClient& who, uint8_t action, uint64_t id, const std::string& text = {},
                         int64_t amount = 0) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text, amount);
        run(0.5);
        return who.take_structure_reply();
    };
    const auto politician_xp = [&](GameClient& who) {
        for (const ProfessionProgress& pr : who.professions().professions) {
            if (pr.id == "politician") return pr.xp;
        }
        return int64_t(0);
    };
    const auto hall_of = [&](uint64_t mayor) -> uint64_t {
        for (const PlacedStructure& s : server.structures()) {
            if (s.owner == mayor && book->types()[size_t(s.type)].function == "city_hall") return s.id;
        }
        return 0;
    };

    // Only a Politician; not too near a town.
    // (Nobody else may stand where a structure goes up: docs/HOUSING.md, Placement overhaul.)
    for (Player& pl : players) move_to(*pl.client, {center.x + 20, 0, center.z});
    net::StructurePlaceReply placed = place(p, pell_deed.id, center, true);
    CHECK(!placed.ok && placed.reason.find("Politician") != std::string::npos);
    move_to(v, {-400, 0, 1000});
    placed = place(v, vel_deed.id, {-400, 0, 1000}, true);
    CHECK(!placed.ok && placed.reason.find("Testtown") != std::string::npos);
    move_to(v, {-1600, 0, 1600});
    CHECK(place(v, vel_deed.id, {-1600, 0, 1600}, true).ok);

    // Mara founds one: due its first 2 citizens in 24 hours.
    placed = place(m, hall_deed.id, center, false);
    CHECK(placed.ok && placed.placed);
    CHECK(server.cities().size() == 1);
    if (server.cities().size() != 1) return;
    const uint64_t hall = hall_of(mara.id);
    CHECK(hall != 0 && server.cities()[0].hall == hall);
    CHECK(server.cities()[0].mayor == mara.id && server.cities()[0].name == "Mara's City");
    CHECK(server.cities()[0].deadline == clock + 24 * 3600 && server.cities()[0].rank == 1);
    // One city at a time; none whose limits could meet hers.
    placed = place(m, spare_deed.id, {-400, 0, 450}, true);
    CHECK(!placed.ok && placed.reason.find("mayor") != std::string::npos);
    // (Clear of Testtown, but too near her city.)
    move_to(v, {-1100, 0, 400});
    placed = place(v, vel_deed.id, {-1100, 0, 400}, true);
    CHECK(!placed.ok && placed.reason.find("Mara's City") != std::string::npos);

    // Its name: the mayor's to give, a good one, not a town's.
    std::optional<net::StructureReply> reply = ask(m, A::city_rename, hall, "X");
    CHECK(reply && !reply->ok);
    reply = ask(m, A::city_rename, hall, "testtown");
    CHECK(reply && !reply->ok && reply->message.find("town") != std::string::npos);
    reply = ask(p, A::city_rename, hall, "Pell Town");
    CHECK(reply && !reply->ok && reply->message.find("mayor") != std::string::npos);
    reply = ask(m, A::city_rename, hall, "Dune Sea Haven");
    CHECK(reply && reply->ok && server.cities()[0].name == "Dune Sea Haven");
    CHECK(reply && !reply->structures.empty() && reply->structures[0].is_city_hall);
    if (reply && !reply->structures.empty()) {
        const net::StructureDetail::CityHall& h = reply->structures[0].city_hall;
        CHECK(h.name == "Dune Sea Haven" && h.mayor == "Mara" && h.is_mayor && h.rank == 0 && h.rank_name == "Founding");
        CHECK(h.citizens == 0 && h.next_citizens == 2 && h.radius == 150 && h.deadline_in == 24 * 3600);
    }

    // Houses in its limits, built; their owners move in.
    std::vector<uint64_t> houses;
    const Vec3 spots[] = {{-370, 0, 400}, {-400, 0, 430}, {-430, 0, 400}};
    for (size_t i = 0; i < folk.size(); ++i) {
        GameClient& f = *players[3 + i].client;
        CHECK(place(f, house_deeds[i].id, spots[i], false).placed);
        for (const PlacedStructure& s : server.structures()) {
            if (s.owner == folk[i].id) houses.push_back(s.id);
        }
    }
    CHECK(houses.size() == 3);
    if (houses.size() != 3) return;
    clock += 11;
    run(1.5);
    const int64_t xp0 = politician_xp(m);
    reply = ask(*players[3].client, A::residence, houses[0]);
    CHECK(reply && reply->ok && reply->message.find("Dune Sea Haven") != std::string::npos);
    CHECK(reply && !reply->structures.empty() && reply->structures[0].city == "Dune Sea Haven");
    run(1.0);
    CHECK(politician_xp(m) > xp0);  // (a citizen moving in)
    const int64_t citizen_xp = politician_xp(m) - xp0;
    CHECK(server.cities()[0].deadline != 0);
    // The second: it stands, an Outpost.
    reply = ask(*players[4].client, A::residence, houses[1]);
    CHECK(reply && reply->ok);
    CHECK(server.cities()[0].deadline == 0 && server.cities()[0].rank == 1);
    CHECK(server.city_citizens(server.cities()[0]) == (std::vector<std::string>{"Ann", "Bo"}));
    reply = ask(*players[5].client, A::residence, houses[2]);
    CHECK(reply && reply->ok);
    reply = ask(m, A::info, hall);
    if (reply && !reply->structures.empty()) {
        const net::StructureDetail::CityHall& h = reply->structures[0].city_hall;
        CHECK(h.rank == 1 && h.rank_name == "Outpost" && h.citizens == 3 && h.next_citizens == 3 && h.deadline_in == 0);
        CHECK(h.update_in == 7 * 86400 && h.citizen_names == (std::vector<std::string>{"Ann", "Bo", "Cy"}));
    }

    // Vel's city, far off, gains nobody: at its deadline (48 hours, a
    // Campaigner's) its hall is packed up, its deed back with Vel.
    move_to(v, {-1600, 0, 1600});
    placed = place(v, vel_deed.id, {-1600, 0, 1600}, false);
    CHECK(placed.placed && server.cities().size() == 2);
    const uint64_t vel_hall = hall_of(vel.id);
    CHECK(server.cities().size() == 2 && server.cities()[1].deadline == clock + 48 * 3600);
    clock += 30 * 3600;
    run(1.0);
    CHECK(server.cities().size() == 2 && hall_of(vel.id) == vel_hall);

    // A week: three citizens make a Village.
    const int64_t xp1 = politician_xp(m);
    clock += 7 * 86400 - 30 * 3600 + 60;
    run(1.0);
    CHECK(server.cities().size() == 1 && hall_of(vel.id) == 0);
    bool deed_back = false;
    for (const ItemInstance& i : store.list_items(vel.id)) deed_back = deed_back || i.def_id == "deed_civic_cityhall_tatooine";
    CHECK(deed_back);
    CHECK(server.cities()[0].rank == 2);
    CHECK(politician_xp(m) > xp1);
    // Another: still three, still a Village (a Township needs 6).
    clock += 7 * 86400;
    run(1.0);
    CHECK(server.cities()[0].rank == 2);
    // Cy takes their house back to its deed: two citizens, an Outpost a week on.
    reply = ask(*players[5].client, A::redeed, houses[2]);
    CHECK(reply && reply->ok);
    CHECK(server.city_citizens(server.cities()[0]).size() == 2);
    clock += 7 * 86400;
    run(1.0);
    CHECK(server.cities()[0].rank == 1);

    // The mayor offline: experience saved to the store all the same.
    const auto stored_xp = [&] {
        for (const ProfessionProgress& pr : store.list_professions(mara.id)) {
            if (pr.id == "politician") return pr.xp;
        }
        return int64_t(0);
    };
    players[0].client->disconnect();
    run(2.0);
    const int64_t xp2 = stored_xp();
    CHECK(xp2 > 0);
    // Cy builds again and moves back in: Mara, away, earns for it.
    const ItemInstance again = [&] {
        for (const ItemInstance& i : store.list_items(folk[2].id)) {
            if (i.def_id == "deed_house_generic_small_1") return i;
        }
        return ItemInstance{};
    }();
    CHECK(again.id != 0 && place(*players[5].client, again.id, spots[2], false).placed);
    clock += 11;
    run(1.5);
    uint64_t rebuilt = 0;
    for (const PlacedStructure& s : server.structures()) {
        if (s.owner == folk[2].id) rebuilt = s.id;
    }
    reply = ask(*players[5].client, A::residence, rebuilt);
    CHECK(reply && reply->ok);
    CHECK(stored_xp() > xp2);
    // (Cy lived here before: a tenth, docs/XP_BALANCE.md.)
    CHECK(std::abs((stored_xp() - xp2) * 10 - citizen_xp) <= 10);

    // Its hall redeeded (Mara back), the city is no more. (The memory
    // store's save keeps no credits: hers again.)
    store.update_economy(mara.id, 10000, 0, 0, 0);
    players[0].link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
    players[0].client = std::make_unique<GameClient>(*players[0].link, c_world,
                                                     ClientConfig{.server = {1, 1}, .name = "Mara", .structures = book});
    run(2.0);
    CHECK(players[0].client->status() == GameClient::Status::connected);
    // (Its upkeep unpaid these weeks, it's condemned: its repairs first.)
    reply = ask(*players[0].client, A::redeed, hall);
    CHECK(reply && !reply->ok && reply->message.find("condemned") != std::string::npos);
    reply = ask(*players[0].client, A::pay, hall, {}, 9000);
    CHECK(reply && reply->ok);
    reply = ask(*players[0].client, A::redeed, hall);
    CHECK(reply && reply->ok);
    CHECK(server.cities().empty());
}

// H8b: a mayor's civic buildings.
void test_civic() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    auto book = std::make_shared<StructureBook>();
    const auto civic = [&](const char* id, double half, const char* function, int rank) {
        StructureType t = box_type(id, StructureKind::civic, half, 0, function);
        t.city_rank = rank;
        t.maintenance = 0;  // (no upkeep these weeks)
        return t;
    };
    StructureType house = box_type("house_generic_small_1", StructureKind::house, 4, 2);
    house.maintenance = 0;  // (unpaid, a house is condemned: its owner no citizen)
    book->add(house);
    book->add(civic("civic_cityhall_tatooine", 6, "city_hall", 1));
    book->add(civic("civic_bank_tatooine", 5, "bank", 2));
    // A cantina's one room, its floor a square off its middle: its table there.
    StructureType cantina = civic("civic_cantina_tatooine", 8, "cantina", 2);
    cantina.building = true;
    cantina.rooms.push_back({1, "main", {{Vec3{2, 0.5, 2}, Vec3{8, 0.5, 2}, Vec3{8, 0.5, 8}},
                                         {Vec3{2, 0.5, 2}, Vec3{8, 0.5, 8}, Vec3{2, 0.5, 8}}}});
    book->add(cantina);
    book->add(civic("civic_shuttleport_tatooine", 8, "shuttleport", 4));
    book->add(civic("garden_tatooine_sml_1", 3, "garden", 1));
    auto rules = std::make_shared<CityRules>();
    rules->citizen_scale = 0.15;  // 2, 3, 6...
    for (CityRank& rank : rules->ranks) rank.upkeep = 0;  // (no treasury here: test_treasury's)

    const int samples = 1025;
    const Heightfield ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const Heightfield c_ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const World world(ground), c_world(c_ground);
    const Vec3 center{-400, 5, 400};
    MemoryCharacterStore store;
    const CharacterRecord mara = store.create("Mara", center, 0);
    store.save_professions(mara.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(5), 0}});
    store.set_extra(mara.id, std::string("perks:politician"), "pol_civic_planner");
    store.update_economy(mara.id, 10000, 0, 0, 0);
    const CharacterRecord pell = store.create("Pell", center, 0);
    std::vector<CharacterRecord> folk;
    for (const char* name : {"Ann", "Bo", "Cy"}) folk.push_back(store.create(name, center, 0));
    const auto deed = [&](uint64_t owner, const char* def) { return store.grant_item({0, owner, def}).id; };
    const uint64_t hall_deed = deed(mara.id, "deed_civic_cityhall_tatooine");
    const uint64_t bank_deed = deed(mara.id, "deed_civic_bank_tatooine");
    const uint64_t bank2_deed = deed(mara.id, "deed_civic_bank_tatooine");
    const uint64_t cantina_deed = deed(mara.id, "deed_civic_cantina_tatooine");
    const uint64_t port_deed = deed(mara.id, "deed_civic_shuttleport_tatooine");
    std::vector<uint64_t> garden_deeds;
    for (int i = 0; i < 3; ++i) garden_deeds.push_back(deed(mara.id, "deed_garden_tatooine_sml_1"));
    const uint64_t pell_garden = deed(pell.id, "deed_garden_tatooine_sml_1");
    std::vector<uint64_t> house_deeds;
    for (const CharacterRecord& f : folk) {
        house_deeds.push_back(deed(f.id, "deed_house_generic_small_1"));
        store.update_economy(f.id, 10000, 0, 0, 0);
    }

    int64_t clock = 1796169600;
    net::LoopbackHub hub;
    net::LoopbackLink s_link(hub, {1, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.spawn = center;
    config.planet = "tatooine";
    config.pvp_enabled = false;
    GameServer server(s_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_city_rules(rules);
    server.set_vendors({{"Testtown Bank", "bank", {-400, 5, 1700}, 4, ""}});
    server.set_structure_book(book);
    struct Player {
        std::unique_ptr<net::LoopbackLink> link;
        std::unique_ptr<GameClient> client;
    };
    std::vector<Player> players;
    uint32_t port = 2;
    for (const char* name : {"Mara", "Pell", "Ann", "Bo", "Cy"}) {
        Player p;
        p.link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
        p.client = std::make_unique<GameClient>(*p.link, c_world,
                                                ClientConfig{.server = {1, 1}, .name = name, .structures = book});
        players.push_back(std::move(p));
    }
    GameClient& m = *players[0].client;
    GameClient& p = *players[1].client;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            for (Player& pl : players) pl.client->update(now);
            server.update(now);
        }
    };
    run(2.0);
    for (Player& pl : players) CHECK(pl.client->status() == GameClient::Status::connected);
    const auto move_to = [&](GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(who.entity_id(), st);
        run(0.5);
    };
    const auto place = [&](GameClient& who, uint64_t item, Vec3 at) {
        move_to(who, at);
        const uint16_t serial = who.place_structure(item, at, 0, false);
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    using A = net::StructureRequest;
    const auto ask = [&](GameClient& who, uint8_t action, uint64_t id, const std::string& text = {}) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text, 0);
        run(0.5);
        return who.take_structure_reply();
    };
    const auto id_of = [&](uint64_t owner, const char* type) -> uint64_t {
        for (const PlacedStructure& s : server.structures()) {
            if (s.owner == owner && book->types()[size_t(s.type)].id == type) return s.id;
        }
        return 0;
    };
    const auto politician_xp = [&] {
        for (const ProfessionProgress& pr : m.professions().professions) {
            if (pr.id == "politician") return pr.xp;
        }
        return int64_t(0);
    };
    const auto has_deed = [&](uint64_t owner, const char* def) {
        int n = 0;
        for (const ItemInstance& i : store.list_items(owner)) n += i.def_id == def ? 1 : 0;
        return n;
    };
    const auto week = [&] {
        clock += 7 * 86400;
        run(1.0);
    };

    // Not before there's a city of hers.
    net::StructurePlaceReply placed = place(m, garden_deeds[0], {-330, 0, 400});
    CHECK(!placed.ok && placed.reason.find("mayor") != std::string::npos);
    // Mara's city, named; Ann and Bo move in: it stands, an Outpost.
    // (Nobody else may stand where a structure goes up: docs/HOUSING.md, Placement overhaul.)
    for (Player& pl : players) move_to(*pl.client, {center.x + 20, 0, center.z});
    CHECK(place(m, hall_deed, center).placed);
    const uint64_t hall = id_of(mara.id, "civic_cityhall_tatooine");
    CHECK(hall != 0 && server.cities().size() == 1);
    if (server.cities().size() != 1) return;
    CHECK(ask(m, A::city_rename, hall, "Dune Sea Haven").value_or(net::StructureReply{}).ok);
    // (Founding still: not yet.)
    placed = place(m, garden_deeds[0], {-330, 0, 400});
    CHECK(!placed.ok && placed.reason.find("stand first") != std::string::npos);
    const Vec3 spots[] = {{-370, 0, 440}, {-400, 0, 430}, {-430, 0, 440}};
    std::vector<uint64_t> houses;
    for (size_t i = 0; i < folk.size(); ++i) {
        CHECK(place(*players[2 + i].client, house_deeds[i], spots[i]).placed);
        houses.push_back(id_of(folk[i].id, "house_generic_small_1"));
    }
    clock += 11;
    run(1.5);
    for (size_t i = 0; i < 2; ++i) CHECK(ask(*players[2 + i].client, A::residence, houses[i]).value_or(net::StructureReply{}).ok);
    CHECK(server.cities()[0].deadline == 0 && server.cities()[0].rank == 1);

    // An Outpost: two gardens, not three; no bank yet; nobody's but the mayor's.
    const int64_t xp0 = politician_xp();
    CHECK(place(m, garden_deeds[0], {-330, 0, 400}).placed);
    run(0.5);
    CHECK(politician_xp() > xp0);
    CHECK(place(m, garden_deeds[1], {-470, 0, 400}).placed);
    placed = place(m, garden_deeds[2], {-470, 0, 360});
    CHECK(!placed.ok && placed.reason.find("2 gardens") != std::string::npos);
    placed = place(m, bank_deed, {-400, 0, 330});
    CHECK(!placed.ok && placed.reason.find("Village") != std::string::npos);
    placed = place(p, pell_garden, {-470, 0, 360});
    CHECK(!placed.ok && placed.reason.find("mayor") != std::string::npos);

    // Cy moves in: a Village in a week. A bank and a cantina; one bank only;
    // a shuttleport waits for a City; nothing past the limits (200 m).
    CHECK(ask(*players[4].client, A::residence, houses[2]).value_or(net::StructureReply{}).ok);
    week();
    CHECK(server.cities()[0].rank == 2);
    placed = place(m, bank_deed, {-400, 0, 180});
    CHECK(!placed.ok && placed.reason.find("limits") != std::string::npos);
    const int64_t xp1 = politician_xp();
    CHECK(place(m, bank_deed, {-400, 0, 330}).placed);
    CHECK(place(m, cantina_deed, {-330, 0, 330}).placed);
    placed = place(m, bank2_deed, {-470, 0, 330});
    CHECK(!placed.ok && placed.reason.find("a bank already") != std::string::npos);
    placed = place(m, port_deed, {-470, 0, 330});
    CHECK(!placed.ok && placed.reason.find("City first") != std::string::npos);
    const uint64_t bank = id_of(mara.id, "civic_bank_tatooine");
    const uint64_t cantina_id = id_of(mara.id, "civic_cantina_tatooine");
    CHECK(bank != 0 && cantina_id != 0);
    // Going up: no services yet. Built: its bank and its Sabacc table, sent.
    CHECK(server.civic_services().empty());
    clock += 11;
    run(1.5);
    CHECK(politician_xp() > xp1);
    CHECK(server.civic_services().size() == 2);
    const auto service = [&](const std::vector<net::Vendor>& list, const std::string& name) -> const net::Vendor* {
        for (const net::Vendor& v : list) {
            if (v.name == name) return &v;
        }
        return nullptr;
    };
    const net::Vendor* bank_point = service(m.vendors(), "Dune Sea Haven Bank");
    const net::Vendor* table = service(m.vendors(), "Dune Sea Haven Sabacc Table");
    CHECK(bank_point && bank_point->kind == "bank" && service(m.vendors(), "Testtown Bank") != nullptr);
    CHECK(table && table->kind == "gambling");
    const PlacedStructure* cantina_s = server.find_structure(cantina_id);
    if (table && cantina_s) {
        const Vec3 room = place_point(cantina_s->placement, {5, 0.5, 5});
        CHECK(std::hypot(table->position.x - room.x, table->position.z - room.z) < 0.01);
    }
    // Ann banks there.
    if (bank_point) {
        move_to(*players[2].client, bank_point->position);
        players[2].client->service(net::ServiceRequest::bank_deposit_credits, "", 100, 0);
        run(0.5);
        CHECK(store.get_extra(folk[0].id, "bank_credits") == "100");
    }
    std::optional<net::StructureReply> reply = ask(m, A::info, bank);
    CHECK(reply && !reply->structures.empty() && reply->structures[0].civic_note.find("bank") != std::string::npos);
    reply = ask(m, A::transfer, bank, "Ann");  // (a city's stay with its mayor)
    CHECK(reply && !reply->ok && server.find_structure(bank)->owner == mara.id);
    reply = ask(m, A::info, hall);
    if (reply && !reply->structures.empty()) {
        const net::StructureDetail::CityHall& h = reply->structures[0].city_hall;
        CHECK(h.civic.size() == 4 && h.warning_in == 0);
        for (const auto& c : h.civic) CHECK(c.problem.empty());
    }

    // Cy goes: an Outpost a week on, and its bank and cantina unsupported,
    // their mayor warned.
    CHECK(ask(*players[4].client, A::redeed, houses[2]).value_or(net::StructureReply{}).ok);
    week();
    CHECK(server.cities()[0].rank == 1 && server.cities()[0].warned_at != 0);
    CHECK(server.civic_services().empty());
    reply = ask(m, A::info, bank);
    CHECK(reply && !reply->structures.empty() && reply->structures[0].civic_note.find("Not working") != std::string::npos &&
          reply->structures[0].civic_note.find("Packed up in") != std::string::npos);
    reply = ask(m, A::info, hall);
    if (reply && !reply->structures.empty()) {
        const net::StructureDetail::CityHall& h = reply->structures[0].city_hall;
        int unsupported = 0;
        for (const auto& c : h.civic) unsupported += c.problem.empty() ? 0 : 1;
        CHECK(unsupported == 2 && h.warning_in > 6 * 86400);
    }
    // Cy back within the week: a Village again, and they're kept.
    const auto cy_house = [&] {
        for (const ItemInstance& i : store.list_items(folk[2].id)) {
            if (i.def_id == "deed_house_generic_small_1") return i.id;
        }
        return uint64_t(0);
    };
    CHECK(place(*players[4].client, cy_house(), spots[2]).placed);
    clock += 11;
    run(1.5);
    houses[2] = id_of(folk[2].id, "house_generic_small_1");
    CHECK(ask(*players[4].client, A::residence, houses[2]).value_or(net::StructureReply{}).ok);
    week();
    CHECK(server.cities()[0].rank == 2 && server.cities()[0].warned_at == 0);
    CHECK(server.find_structure(bank) != nullptr && server.civic_services().size() == 2);

    // Gone again: warned, and a week later packed up, their deeds back.
    CHECK(ask(*players[4].client, A::redeed, houses[2]).value_or(net::StructureReply{}).ok);
    week();
    CHECK(server.cities()[0].rank == 1 && server.cities()[0].warned_at != 0);
    const int bank_deeds = has_deed(mara.id, "deed_civic_bank_tatooine");
    week();
    CHECK(server.find_structure(bank) == nullptr && server.find_structure(cantina_id) == nullptr);
    CHECK(has_deed(mara.id, "deed_civic_bank_tatooine") == bank_deeds + 1);
    CHECK(has_deed(mara.id, "deed_civic_cantina_tatooine") == 1);
    CHECK(server.cities()[0].warned_at == 0 && id_of(mara.id, "garden_tatooine_sml_1") != 0);

    // The hall redeeded: the city is no more, its gardens packed up with it.
    const int gardens_held = has_deed(mara.id, "deed_garden_tatooine_sml_1");
    CHECK(ask(m, A::redeed, hall).value_or(net::StructureReply{}).ok);
    CHECK(server.cities().empty() && id_of(mara.id, "garden_tatooine_sml_1") == 0);
    CHECK(has_deed(mara.id, "deed_garden_tatooine_sml_1") == gardens_held + 2);
    CHECK(has_deed(mara.id, "deed_civic_cityhall_tatooine") == 1);
}

// The memory store, its save keeping each character's credits (the SQLite
// store's saves position, look and place only).
struct EconomyKeepingStore : MemoryCharacterStore {
    void save(std::span<const CharacterRecord> characters) override {
        std::vector<CharacterRecord> kept(characters.begin(), characters.end());
        for (CharacterRecord& c : kept) {
            if (const auto was = find(c.id)) {
                c.credits = was->credits;
                c.faction_points = was->faction_points;
                c.experience = was->experience;
                c.active_loadout = was->active_loadout;
            }
        }
        MemoryCharacterStore::save(kept);
    }
};

void test_treasury() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    auto book = std::make_shared<StructureBook>();
    StructureType hall_type = box_type("civic_cityhall_tatooine", StructureKind::civic, 6, 0, "city_hall");
    hall_type.maintenance = 0;  // (the city's own upkeep only)
    book->add(hall_type);
    book->add(box_type("civic_shuttleport_tatooine", StructureKind::civic, 8, 0, "shuttleport"));  // 10 an hour
    book->add(box_type("house_generic_small_1", StructureKind::house, 4, 2));                     // 10 an hour
    auto rules = std::make_shared<CityRules>();
    rules->citizen_scale = 0.15;  // 2, 3, 6...

    const int samples = 1025;
    const Heightfield ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const Heightfield c_ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const World world(ground), c_world(c_ground);
    const Vec3 center{-400, 5, 400};
    EconomyKeepingStore store;
    const CharacterRecord mara = store.create("Mara", center, 0);
    store.save_professions(mara.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(5), 0}});
    store.set_extra(mara.id, std::string("perks:politician"), "pol_civic_planner");
    store.update_economy(mara.id, 10000, 0, 0, 0);
    const CharacterRecord pell = store.create("Pell", center, 0);
    store.update_economy(pell.id, 10000, 0, 0, 0);
    std::vector<CharacterRecord> folk;
    for (const char* name : {"Ann", "Bo", "Cy"}) {
        folk.push_back(store.create(name, center, 0));
        store.update_economy(folk.back().id, 20000, 0, 0, 0);
    }
    const auto deed = [&](uint64_t owner, const char* def) { return store.grant_item({0, owner, def}).id; };
    const uint64_t hall_deed = deed(mara.id, "deed_civic_cityhall_tatooine");
    const uint64_t port_deed = deed(mara.id, "deed_civic_shuttleport_tatooine");
    std::vector<uint64_t> house_deeds;
    for (const CharacterRecord& f : folk) house_deeds.push_back(deed(f.id, "deed_house_generic_small_1"));

    int64_t clock = 1796169600;
    net::LoopbackHub hub;
    net::LoopbackLink s_link(hub, {1, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.spawn = center;
    config.planet = "tatooine";
    config.pvp_enabled = false;
    GameServer server(s_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_city_rules(rules);
    const net::Vendor testtown_port{"Testtown Shuttleport", "travel", {-400, 5, 1700}, 4, ""};
    server.set_vendors({testtown_port});
    server.set_structure_book(book);
    struct Player {
        std::unique_ptr<net::LoopbackLink> link;
        std::unique_ptr<GameClient> client;
    };
    std::vector<Player> players;
    uint32_t port = 2;
    for (const char* name : {"Mara", "Pell", "Ann", "Bo", "Cy"}) {
        Player p;
        p.link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
        p.client = std::make_unique<GameClient>(*p.link, c_world,
                                                ClientConfig{.server = {1, 1}, .name = name, .structures = book});
        players.push_back(std::move(p));
    }
    GameClient& m = *players[0].client;
    GameClient& p = *players[1].client;
    GameClient& ann = *players[2].client;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            for (Player& pl : players) pl.client->update(now);
            server.update(now);
        }
    };
    run(2.0);
    for (Player& pl : players) CHECK(pl.client->status() == GameClient::Status::connected);
    const auto move_to = [&](GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(who.entity_id(), st);
        run(0.5);
    };
    const auto place = [&](GameClient& who, uint64_t item, Vec3 at) {
        move_to(who, at);
        const uint16_t serial = who.place_structure(item, at, 0, false);
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    using A = net::StructureRequest;
    const auto ask = [&](GameClient& who, uint8_t action, uint64_t id, const std::string& text = {}, int64_t amount = 0) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text, amount);
        run(0.5);
        return who.take_structure_reply().value_or(net::StructureReply{});
    };
    const auto id_of = [&](uint64_t owner, const char* type) -> uint64_t {
        for (const PlacedStructure& s : server.structures()) {
            if (s.owner == owner && book->types()[size_t(s.type)].id == type) return s.id;
        }
        return 0;
    };
    const auto politician_xp = [&] {
        for (const ProfessionProgress& pr : m.professions().professions) {
            if (pr.id == "politician") return pr.xp;
        }
        return int64_t(0);
    };
    const auto credits = [&](uint64_t id) { return store.find(id).value_or(CharacterRecord{}).credits; };
    const auto treasury = [&] { return server.cities().empty() ? -1.0 : server.cities()[0].treasury; };
    const auto near = [](double a, double b, double within) { return std::abs(a - b) <= within; };

    // Mara's city, standing with Ann and Bo; Cy's house in its limits too.
    // (Nobody else may stand where a structure goes up: docs/HOUSING.md, Placement overhaul.)
    for (Player& pl : players) move_to(*pl.client, {center.x + 20, 0, center.z});
    CHECK(place(m, hall_deed, center).placed);
    const uint64_t hall = id_of(mara.id, "civic_cityhall_tatooine");
    CHECK(hall != 0 && server.cities().size() == 1);
    if (server.cities().size() != 1) return;
    CHECK(ask(m, A::city_rename, hall, "Dune Sea Haven").ok);
    const Vec3 spots[] = {{-370, 0, 440}, {-400, 0, 430}, {-430, 0, 440}};
    std::vector<uint64_t> houses;
    for (size_t i = 0; i < folk.size(); ++i) {
        CHECK(place(*players[2 + i].client, house_deeds[i], spots[i]).placed);
        houses.push_back(id_of(folk[i].id, "house_generic_small_1"));
    }
    clock += 11;
    run(1.5);
    for (size_t i = 0; i < folk.size(); ++i) {
        CHECK(ask(*players[2 + i].client, A::pay, houses[i], "", 8000).ok);
    }
    for (size_t i = 0; i < 2; ++i) CHECK(ask(*players[2 + i].client, A::residence, houses[i]).ok);
    CHECK(server.cities()[0].deadline == 0 && server.cities()[0].rank == 1);
    // A shuttleport, up; a gear vendor in the city.
    CHECK(place(m, port_deed, {-330, 0, 400}).placed);
    const uint64_t port_id = id_of(mara.id, "civic_shuttleport_tatooine");
    clock += 11;
    run(1.5);
    const Vec3 gear_at{-380, 5, 380};
    server.set_vendors({testtown_port, {"Haven Gear", "gear_vendor", gear_at, 4, ""}});
    run(0.5);

    // Anyone deposits; only the mayor taxes.
    CHECK(treasury() == 0);
    CHECK(!ask(p, A::city_deposit, hall, "", 0).ok);
    CHECK(ask(p, A::city_deposit, hall, "", 3000).ok);
    CHECK(treasury() == 3000 && credits(pell.id) == 7000);
    CHECK(!ask(p, A::city_tax, hall, "income", 100).ok);
    CHECK(!ask(p, A::city_register, hall, "", 1).ok);
    // Within their limits.
    net::StructureReply r = ask(m, A::city_tax, hall, "income", 2001);
    CHECK(!r.ok && r.message.find("2000") != std::string::npos);
    CHECK(!ask(m, A::city_tax, hall, "customs", 5).ok);
    CHECK(!ask(m, A::city_tax, hall, "sales", -1).ok);
    CHECK(ask(m, A::city_tax, hall, "income", 100).ok);
    CHECK(ask(m, A::city_tax, hall, "property", 10).ok);
    CHECK(ask(m, A::city_tax, hall, "sales", 10).ok);
    CHECK(ask(m, A::city_tax, hall, "travel", 20).ok);
    // The hall says so: its upkeep an Outpost's, and the shuttleport's less 15%.
    const auto hall_info = [&] {
        net::StructureReply info = ask(m, A::info, hall);
        return info.structures.empty() ? net::StructureDetail::CityHall{} : info.structures[0].city_hall;
    };
    net::StructureDetail::CityHall h = hall_info();
    CHECK(h.treasury == 3000 && h.income_tax == 100 && h.property_tax == 10 && h.sales_tax == 10 && h.travel_fee == 20 &&
          !h.registered);
    CHECK(h.weekly_upkeep == 500 + 1428);
    // Pell sees the treasury too.
    r = ask(p, A::info, hall);
    CHECK(!r.structures.empty() && r.structures[0].city_hall.treasury == 3000);

    // Sales tax at a vendor in the city.
    const ItemDef* buy = nullptr;
    for (const ItemDef& d : catalog.all()) {
        if (gear_vendor_sells(d) && d.kind != ItemKind::ammo && d.cost_credits >= 100) {
            buy = &d;
            break;
        }
    }
    CHECK(buy != nullptr);
    if (buy != nullptr) {
        move_to(ann, gear_at);
        const int64_t before = credits(folk[0].id);
        const double t = treasury();
        ann.buy_item(buy->id, false);
        run(0.5);
        const int64_t tax = int64_t(std::ceil(double(buy->cost_credits) * 0.1));
        CHECK(credits(folk[0].id) == before - buy->cost_credits - tax);
        // (Marked bought: salvaged at the floor, docs/XP_BALANCE.md.)
        CHECK(std::any_of(ann.items().begin(), ann.items().end(), [&](const ItemInstance& i) {
            return i.def_id == buy->id && item_json_field(i.color_json, "bought") == "1";
        }));
        CHECK(near(treasury(), t + double(tax), 0.01));
    }
    // A ticket from its shuttleport: the fare and its fee.
    {
        const net::Vendor* from = nullptr;
        for (const net::Vendor& v : server.civic_services()) {
            if (v.kind == "travel") from = &v;
        }
        CHECK(from != nullptr);
        if (from != nullptr) {
            move_to(ann, from->position);
            const int64_t before = credits(folk[0].id);
            const double t = treasury();
            ann.service(net::ServiceRequest::travel, testtown_port.name, 0, 0);
            run(0.5);
            CHECK(credits(folk[0].id) == before - 120);
            CHECK(near(treasury(), t + 20, 0.01));
            CHECK(server.state_of(ann.entity_id())->position.z > 1600);
        }
    }

    // H12: the mayor's perks, for those whose standing with the city meets a
    // tier. Dee, Honored with it, buys untaxed, rides with no fee and builds
    // while it's zoned; Ann, Neutral, paid both above.
    CHECK(!ask(p, A::city_perk, hall, "sales", 4).ok);    // (only its mayor)
    CHECK(!ask(m, A::city_perk, hall, "customs", 4).ok);
    CHECK(!ask(m, A::city_perk, hall, "sales", 2).ok);    // (Neutral isn't one)
    CHECK(ask(m, A::city_perk, hall, "sales", 4).ok && server.cities()[0].perk_sales == 4);
    CHECK(ask(m, A::city_perk, hall, "travel", 4).ok);
    CHECK(!ask(m, A::city_perk, hall, "travel", 4).ok);   // (so already)
    CHECK(store.structures()->list_cities("tatooine")[0].perk_travel == 4);
    {
        const CharacterRecord dee = store.create("Dee", center, 0);
        store.update_economy(dee.id, 20000, 0, 0, 0);
        store.save_reputation(dee.id, {{city_reputation_key(server.cities()[0].id), reputation_threshold(RepTier::honored)}});
        Player d;
        d.link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
        d.client = std::make_unique<GameClient>(*d.link, c_world, ClientConfig{.server = {1, 1}, .name = "Dee", .structures = book});
        players.push_back(std::move(d));
        GameClient& dc = *players.back().client;
        run(2.0);
        CHECK(dc.status() == GameClient::Status::connected);
        net::StructureReply info = ask(dc, A::info, hall);
        CHECK(!info.structures.empty() && info.structures[0].city_hall.perk_sales == 4 &&
              info.structures[0].city_hall.perk_travel == 4 && info.structures[0].city_hall.perk_build == 0 &&
              info.structures[0].city_hall.my_standing == uint8_t(RepTier::honored));
        if (buy != nullptr) {
            move_to(dc, gear_at);
            const int64_t before = credits(dee.id);
            dc.buy_item(buy->id, false);
            run(0.5);
            CHECK(credits(dee.id) == before - buy->cost_credits);  // (no sales tax)
        }
        for (const net::Vendor& v : server.civic_services()) {
            if (v.kind != "travel") continue;
            move_to(dc, v.position);
            const int64_t before = credits(dee.id);
            const double t = treasury();
            dc.service(net::ServiceRequest::travel, testtown_port.name, 0, 0);
            run(0.5);
            CHECK(credits(dee.id) == before - 100);  // (the fare, no fee)
            CHECK(near(treasury(), t, 0.01));
            break;
        }
        // Zoned: Dee builds once the build perk is Honored, not before.
        CHECK(ask(m, A::city_zoning, hall, "", 1).ok);
        info = ask(dc, A::info, hall);
        CHECK(!info.structures.empty() && !info.structures[0].city_hall.may_build);
        CHECK(ask(m, A::city_perk, hall, "build", 5).ok);
        info = ask(dc, A::info, hall);
        CHECK(!info.structures.empty() && !info.structures[0].city_hall.may_build);  // (Revered asked)
        CHECK(ask(m, A::city_perk, hall, "build", 4).ok);
        info = ask(dc, A::info, hall);
        CHECK(!info.structures.empty() && info.structures[0].city_hall.may_build);
        CHECK(ask(m, A::city_zoning, hall, "", 0).ok);
        // None again: Dee pays the tax.
        CHECK(ask(m, A::city_perk, hall, "sales", 0).ok && server.cities()[0].perk_sales == 0);
        dc.disconnect();
        run(1.0);
    }

    // A week: the city's upkeep and the shuttleport's from the treasury; each
    // house's property tax and each citizen's income tax into it (Bo's while
    // away).
    players[3].client->disconnect();
    run(1.0);
    const double t0 = treasury();
    const int64_t ann0 = credits(folk[0].id), bo0 = credits(folk[1].id), cy0 = credits(folk[2].id);
    const double pool0 = server.find_structure(houses[0])->pool;
    const int64_t xp0 = politician_xp();
    clock += 7 * 86400;
    run(1.0);
    CHECK(credits(folk[0].id) == ann0 - 100 && credits(folk[1].id) == bo0 - 100 && credits(folk[2].id) == cy0);
    CHECK(near(pool0 - server.find_structure(houses[0])->pool, 11 * 168, 1));
    // + 200 income, + 3 x 168 property, - 500 hall, - 1428 shuttleport.
    CHECK(near(treasury(), t0 + 200 + 504 - 500 - 1428, 2));
    CHECK(server.find_structure(port_id)->condition == 1 && server.find_structure(hall)->condition == 1);
    run(1.0);  // (its ProfessionSync)
    // The mayor's weekly wage (pay_civic_week): at least half a rank 1 city's, 600,000 / 4 x 1 x 1/2.
    CHECK(politician_xp() >= xp0 + 75000);
    // Kept.
    CHECK(near(store.structures()->list_cities("tatooine")[0].treasury, treasury(), 0.01));
    // Its ledger, the mayor's to see (and its militia's), not Pell's: what came
    // in and went out, and from whom.
    h = hall_info();
    const auto line = [&](const std::string& kind, const std::string& who) {
        int64_t sum = 0;
        for (const auto& l : h.ledger) {
            if (l.kind == kind && (who.empty() || l.who == who)) sum += l.amount;
        }
        return sum;
    };
    CHECK(line("deposit", "Pell") == 3000 && line("travel_fee", "Ann") == 20 && line("sales_tax", "Ann") > 0);
    CHECK(line("income_tax", "Ann") == 100 && line("income_tax", "Bo") == 100);
    CHECK(std::abs(line("property_tax", "Cy") - 168) <= 2);
    CHECK(std::abs(line("upkeep", "") + 500 + 1428) <= 4);
    r = ask(p, A::info, hall);
    CHECK(!r.structures.empty() && r.structures[0].city_hall.ledger.empty());
    CHECK(store.structures()->list_cities("tatooine")[0].ledger == server.cities()[0].ledger);
    // Bo, away, hears at his next login what he paid, and of a new tax.
    CHECK(ask(m, A::city_tax, hall, "sales", 12).ok);
    const std::string bo_notices = store.get_extra(folk[1].id, "city_notices");
    CHECK(bo_notices.find("You paid 100 Cr income tax to Dune Sea Haven while you were away.") != std::string::npos);
    CHECK(bo_notices.find("Dune Sea Haven's mayor has set a sales tax of 12% for the city.") != std::string::npos);
    CHECK(store.get_extra(folk[0].id, "city_notices").empty());  // (Ann, here, was told then)

    // Registered: 1000 a week more; short now, its buildings decay.
    CHECK(ask(m, A::city_register, hall, "", 1).ok);
    h = hall_info();
    CHECK(h.registered && h.weekly_upkeep == 1500 + 1428);
    clock += 7 * 86400;
    run(1.0);
    const double worn = std::min(server.find_structure(port_id)->condition, server.find_structure(hall)->condition);
    CHECK(worn < 1);
    // A deposit, and the next hour repairs them.
    CHECK(ask(p, A::city_deposit, hall, "", 5000).ok);
    const double t1 = treasury();
    clock += 3600;
    run(1.0);
    CHECK(server.find_structure(port_id)->condition == 1 && server.find_structure(hall)->condition == 1);
    CHECK(treasury() < t1);
    // No longer registered.
    CHECK(ask(m, A::city_register, hall, "", 0).ok && !server.cities()[0].registered);
}

// H11: villager settlements.
void test_settlement() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    auto book = std::make_shared<StructureBook>();
    book->add(box_type("house_generic_small_1", StructureKind::house, 4, 2));
    book->add(box_type("civic_cityhall_tatooine", StructureKind::civic, 6, 0, "city_hall"));
    {
        // A command post: Battlefront's control zone, drawn from its model
        // (docs/CITY_BATTLES.md Part 7).
        StructureType post = box_type("civic_command_post", StructureKind::civic, 1.5, 0, "command_post");
        post.template_name.clear();
        post.model = "com_bldg_controlzone";
        post.maintenance = 0;
        post.city_rank = 0;
        book->add(post);
        // A landing pad: ground alone, a starport's large pad's box.
        StructureType pad = box_type("civic_landing_pad", StructureKind::civic, 12, 0, "landing_pad");
        pad.template_name.clear();
        pad.min_x = -12.4, pad.max_x = 12.4, pad.min_z = -14, pad.max_z = 14;
        pad.maintenance = 0;
        pad.city_rank = 0;
        book->add(pad);
        // A city ship (Part 8): Politician 70, floating 40 m over the ground,
        // a hold to stand in (its floor solid) with a lift to a deck 5 m up.
        StructureType ship = box_type("civic_city_ship_yt1300", StructureKind::civic, 10, 0, "city_ship");
        ship.city_rank = 0;
        ship.politician_level = 70;
        ship.hover = 40;
        ship.bottom = -3, ship.top = 8;
        ship.board = "hold";
        ship.building = true;
        const Vec3 h0{-4, 0, -4}, h1{-4, 0, 4}, h2{4, 0, 4}, h3{4, 0, -4};
        ship.collision.triangles = {{h0, h1, h2}, {h0, h2, h3}};
        ship.rooms = {{1, "hold", {{h0, h1, h2}, {h0, h2, h3}}}};
        ship.lifts = {{-1, -1, 1, 1, {0, 5}}};
        book->add(ship);
    }
    auto rules = std::make_shared<CityRules>();
    rules->citizen_scale = 0.15;  // (an Outpost: 2 citizens)

    const int samples = 1025;
    const Heightfield ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const Heightfield c_ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const World world(ground), c_world(c_ground);
    const Vec3 center{-400, 5, 400}, vel_at{-1600, 5, 1600};
    MemoryCharacterStore store;
    const auto politician = [&](const char* name) {
        const CharacterRecord who = store.create(name, center, 0);
        store.save_professions(who.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(5), 0}});
        store.set_extra(who.id, std::string("perks:politician"), "pol_civic_planner");
        return who;
    };
    const CharacterRecord mara = politician("Mara");
    const CharacterRecord vel = politician("Vel");
    const CharacterRecord pell = store.create("Pell", center, 0);
    const auto deeds = [&](const CharacterRecord& who, int n) {
        std::vector<ItemInstance> out;
        for (int i = 0; i < n; ++i) out.push_back(store.grant_item({0, who.id, "deed_house_generic_small_1"}));
        store.update_economy(who.id, 20000, 0, 0, 0);
        return out;
    };
    const std::vector<ItemInstance> mara_deeds = deeds(mara, 4), vel_deeds = deeds(vel, 4), pell_deeds = deeds(pell, 1);
    const ItemInstance hall_deed = store.grant_item({0, mara.id, "deed_civic_cityhall_tatooine"});
    const ItemInstance vel_post = store.grant_item({0, vel.id, "deed_civic_command_post"});
    std::vector<ItemInstance> posts;
    for (int i = 0; i < 3; ++i) posts.push_back(store.grant_item({0, mara.id, "deed_civic_command_post"}));
    std::vector<ItemInstance> vel_pads;
    for (int i = 0; i < 2; ++i) vel_pads.push_back(store.grant_item({0, vel.id, "deed_civic_landing_pad"}));
    std::vector<ItemInstance> vel_ships;
    for (int i = 0; i < 2; ++i) vel_ships.push_back(store.grant_item({0, vel.id, "deed_civic_city_ship_yt1300"}));
    const auto house_deeds_of = [&](uint64_t owner) {
        int n = 0;
        for (const ItemInstance& i : store.list_items(owner)) n += i.def_id == "deed_house_generic_small_1";
        return n;
    };

    int64_t clock = 1796169600;
    net::LoopbackHub hub;
    net::LoopbackLink s_link(hub, {1, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.spawn = center;
    config.planet = "tatooine";
    config.pvp_enabled = false;
    GameServer server(s_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_city_rules(rules);
    server.set_towns({{"testtown", "Testtown", {-2000, 0, 100}, 50}});
    server.set_structure_book(book);
    struct Player {
        std::unique_ptr<net::LoopbackLink> link;
        std::unique_ptr<GameClient> client;
    };
    std::vector<Player> players;
    uint32_t port = 2;
    for (const char* name : {"Mara", "Vel", "Pell", "Senate"}) {
        Player p;
        p.link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
        p.client = std::make_unique<GameClient>(
            *p.link, c_world,
            ClientConfig{.server = {1, 1}, .name = name, .gm = std::string_view(name) == "Senate", .structures = book});
        players.push_back(std::move(p));
    }
    GameClient& m = *players[0].client;
    GameClient& v = *players[1].client;
    GameClient& p = *players[2].client;
    GameClient& senate = *players[3].client;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            for (Player& pl : players) pl.client->update(now);
            server.update(now);
        }
    };
    run(2.0);
    for (Player& pl : players) CHECK(pl.client->status() == GameClient::Status::connected);
    CHECK(senate.player_status().gm && !m.player_status().gm);
    const auto move_to = [&](GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(who.entity_id(), st);
        run(0.5);
    };
    const auto place = [&](GameClient& who, uint64_t item, Vec3 at, bool check_only) {
        const uint16_t serial = who.place_structure(item, at, 0, check_only);
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    using A = net::StructureRequest;
    const auto ask = [&](GameClient& who, uint8_t action, uint64_t id, const std::string& text = {}, int64_t amount = 0,
                         const std::string& note = {}) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text, amount, note);
        run(0.5);
        return who.take_structure_reply();
    };
    const auto detail = [&](GameClient& who, uint64_t id) {
        const std::optional<net::StructureReply> r = ask(who, A::info, id);
        return r && !r->structures.empty() ? r->structures[0] : net::StructureDetail{};
    };
    const auto politician_xp = [&](GameClient& who) {
        for (const ProfessionProgress& pr : who.professions().professions) {
            if (pr.id == "politician") return pr.xp;
        }
        return int64_t(0);
    };
    // Puts up a house (built at once), giving its id.
    const auto build = [&](GameClient& who, uint64_t owner, const ItemInstance& deed, Vec3 at) -> uint64_t {
        move_to(who, {at.x + 12, 0, at.z + 12});
        const net::StructurePlaceReply r = place(who, deed.id, at, false);
        if (!r.placed) {
            std::printf("  (not placed at %.0f, %.0f: %s)\n", at.x, at.z, r.reason.c_str());
            return 0;
        }
        clock += 11;
        run(1.0);
        uint64_t id = 0;
        for (const PlacedStructure& s : server.structures()) {
            if (s.owner == owner && std::abs(s.placement.position.x - at.x) < 0.5 &&
                std::abs(s.placement.position.z - at.z) < 0.5) {
                id = s.id;
            }
        }
        return id;
    };
    const auto find = [&](uint64_t id) -> const PlacedStructure* {
        for (const PlacedStructure& s : server.structures()) {
            if (s.id == id) return &s;
        }
        return nullptr;
    };
    // (Everyone stands aside, out of the way of what goes up.)
    move_to(senate, {-1000, 0, 1000});
    move_to(v, {-1500, 0, 1500});

    // Only a Politician declares one.
    const uint64_t pell_house = build(p, pell.id, pell_deeds[0], {-1000, 0, 700});
    CHECK(pell_house != 0);
    std::optional<net::StructureReply> reply = ask(p, A::settlement_declare, pell_house, "empire");
    CHECK(reply && !reply->ok && reply->message.find("Politician") != std::string::npos);
    move_to(p, {-1100, 0, 700});

    // Mara's houses: one isn't enough, nor two.
    const Vec3 spots[] = {{-400, 0, 400}, {-370, 0, 400}, {-400, 0, 430}, {-430, 0, 400}};
    std::vector<uint64_t> houses;
    houses.push_back(build(m, mara.id, mara_deeds[0], spots[0]));
    houses.push_back(build(m, mara.id, mara_deeds[1], spots[1]));
    CHECK(houses[0] != 0 && houses[1] != 0);
    CHECK(!detail(m, houses[0]).may_settle);
    reply = ask(m, A::settlement_declare, houses[0], "empire");
    CHECK(reply && !reply->ok && reply->message.find("3 of your houses") != std::string::npos);
    houses.push_back(build(m, mara.id, mara_deeds[2], spots[2]));
    houses.push_back(build(m, mara.id, mara_deeds[3], spots[3]));
    CHECK(houses[2] != 0 && houses[3] != 0);
    if (houses[0] == 0 || houses[1] == 0 || houses[2] == 0 || houses[3] == 0) return;
    move_to(m, {-385, 0, 385});
    CHECK(detail(m, houses[0]).may_settle && !detail(m, houses[1]).may_house_villager);
    // No faction but the four (and a sanctuary).
    reply = ask(m, A::settlement_declare, houses[0], "hutts");
    CHECK(reply && !reply->ok && reply->message.find("sanctuary") != std::string::npos);
    CHECK(server.cities().empty());
    const int64_t xp0 = politician_xp(m);
    reply = ask(m, A::settlement_declare, houses[0], "Empire");
    CHECK(reply && reply->ok && reply->message.find("the Empire") != std::string::npos);
    CHECK(server.cities().size() == 1);
    if (server.cities().size() != 1) return;
    {
        const City& c = server.cities()[0];
        CHECK(c.name == "Mara's Settlement" && c.faction == "empire" && c.hall == houses[0] && is_settlement(c));
        CHECK(c.mayor == mara.id && c.center.x == spots[0].x && c.center.z == spots[0].z);
    }
    run(1.0);
    CHECK(politician_xp(m) - xp0 >= settlement_declared_xp);
    // One at a time; and the anchor's no second settlement.
    reply = ask(m, A::settlement_declare, houses[1], "empire");
    CHECK(reply && !reply->ok);
    // Its name, as a city's.
    reply = ask(m, A::city_rename, houses[0], "Dune Rest");
    CHECK(reply && reply->ok && server.cities()[0].name == "Dune Rest");
    // On the map, a settlement.
    run(2.0);
    CHECK(m.structures().cities.size() == 1 && m.structures().cities[0].settlement &&
          m.structures().cities[0].radius == 75 && m.structures().cities[0].rank == 0);
    {
        const net::StructureDetail d = detail(m, houses[0]);
        CHECK(d.is_city_hall && d.city_hall.settlement && d.city_hall.faction == "empire" &&
              d.city_hall.rank_name == "Settlement" && !d.can_move);
        // (No politics at a settlement's house.)
        reply = ask(m, A::city_tax, houses[0], "income", 100);
        CHECK(reply && !reply->ok);
    }

    // Mara lives in its first house: hers, no villager's.
    reply = ask(m, A::residence, houses[0]);
    CHECK(reply && reply->ok);
    reply = ask(m, A::villager_house, houses[0]);
    CHECK(reply && !reply->ok && reply->message.find("home") != std::string::npos);
    // Too few citizens for a hall yet (2: only Mara lives here).
    move_to(m, {-385, 0, 360});
    net::StructurePlaceReply placed = place(m, hall_deed.id, {-400, 0, 362}, true);
    CHECK(!placed.ok);
    move_to(m, {-385, 0, 385});

    // Two houses to villagers: the Empire's, each their own; a fifth of the upkeep.
    const float upkeep = detail(m, houses[1]).maintenance;
    CHECK(upkeep > 0);
    const int64_t xp1 = politician_xp(m);
    reply = ask(m, A::villager_house, houses[1]);
    CHECK(reply && reply->ok && reply->message.find("the Empire") != std::string::npos);
    reply = ask(m, A::villager_house, houses[2]);
    CHECK(reply && reply->ok);
    run(1.0);
    CHECK(politician_xp(m) > xp1);
    const net::StructureDetail b = detail(m, houses[1]), c = detail(m, houses[2]);
    CHECK(!b.villager.empty() && !c.villager.empty() && b.villager != c.villager);
    CHECK(b.villager_faction == "empire" && c.villager_faction == "empire");
    CHECK(std::abs(b.maintenance - upkeep * 0.2f) < 1e-3f && !b.can_move && !b.may_house_villager);
    reply = ask(m, A::villager_house, houses[1]);
    CHECK(reply && !reply->ok && reply->message.find("lives here") != std::string::npos);
    // Its deed is given up: no redeed, home or new owner.
    reply = ask(m, A::redeed, houses[1]);
    CHECK(reply && !reply->ok && reply->message.find("Senate") != std::string::npos);
    reply = ask(m, A::residence, houses[1]);
    CHECK(reply && !reply->ok);
    reply = ask(m, A::transfer, houses[1], "Vel");
    CHECK(reply && !reply->ok);
    CHECK(find(houses[1]) && find(houses[1])->owner == mara.id && !find(houses[1])->villager.empty());
    // Villagers stand in their houses, for everyone.
    run(2.0);
    CHECK(p.structures().villagers.size() == 2);
    if (p.structures().villagers.size() == 2) {
        CHECK(p.structures().villagers[0].structure == houses[1] && p.structures().villagers[0].name == b.villager);
        CHECK(!p.structures().villagers[0].worn.empty());  // (dressed as the roster has them)
        const Vec3 at = p.structures().villagers[0].position;
        CHECK(std::abs(at.x - spots[1].x) < 4 && std::abs(at.z - spots[1].z) < 4);
    }
    {
        const net::StructureDetail d = detail(m, houses[0]);
        CHECK(d.city_hall.villagers.size() == 2 && d.city_hall.citizens == 3);
    }

    // Vel's sanctuary, far off: villagers from any side.
    std::vector<uint64_t> vel_houses;
    const Vec3 vel_spots[] = {{-1600, 0, 1600}, {-1570, 0, 1600}, {-1600, 0, 1630}};
    for (int i = 0; i < 3; ++i) vel_houses.push_back(build(v, vel.id, vel_deeds[size_t(i)], vel_spots[i]));
    CHECK(vel_houses[0] != 0 && vel_houses[1] != 0 && vel_houses[2] != 0);
    move_to(v, {-1585, 0, 1585});
    reply = ask(v, A::settlement_declare, vel_houses[0], "sanctuary");
    CHECK(reply && reply->ok && server.cities().size() == 2);
    CHECK(server.cities().size() == 2 && server.cities()[1].faction == "sanctuary");
    reply = ask(v, A::villager_house, vel_houses[1]);
    CHECK(reply && reply->ok);
    {
        const net::StructureDetail d = detail(v, vel_houses[1]);
        CHECK(!d.villager.empty() && std::find(playable_factions.begin(), playable_factions.end(),
                                               std::string_view(d.villager_faction)) != playable_factions.end());
        CHECK(d.villager != b.villager && d.villager != c.villager);
    }
    // (Not Mara's to give.)
    reply = ask(m, A::villager_house, vel_houses[2]);
    CHECK(reply && !reply->ok);

    // Command posts (docs/CITY_BATTLES.md Part 7): a faction city's, never a
    // sanctuary's; its mayor at Politician 40; 2 at a settlement.
    {
        CHECK(CityRules::command_posts(0) == 2 && CityRules::command_posts(1) == 2 &&
              CityRules::command_posts(2) == 4 && CityRules::command_posts(3) == 6 &&
              CityRules::command_posts(4) == 8 && CityRules::command_posts(5) == 8);
        move_to(v, {-1585, 0, 1585});
        placed = place(v, vel_post.id, {-1580, 0, 1620}, true);
        CHECK(!placed.ok && placed.reason.find("sanctuary") != std::string::npos);
        move_to(v, {-1500, 0, 1500});
        move_to(m, {-420, 0, 420});
        placed = place(m, posts[0].id, {-440, 0, 440}, true);
        CHECK(!placed.ok && placed.reason.find("Politician 40") != std::string::npos);
        server.award_profession_xp("Mara", {{"politician", professions.xp_for_level(41)}}, 0);
        run(1.0);
        CHECK(professions.level_for(politician_xp(m)) >= 40);
        placed = place(m, posts[0].id, {-440, 0, 440}, false);
        CHECK(placed.ok && placed.placed);
        move_to(m, {-380, 0, 420});
        placed = place(m, posts[1].id, {-360, 0, 440}, false);
        CHECK(placed.ok && placed.placed);
        clock += 31;
        run(1.0);
        placed = place(m, posts[2].id, {-380, 0, 445}, true);
        CHECK(!placed.ok && placed.reason.find("a Settlement keeps 2 command posts") != std::string::npos);
        int standing = 0;
        for (const PlacedStructure& s : server.structures()) {
            standing += book->types()[size_t(s.type)].function == "command_post" && s.owner == mara.id;
        }
        CHECK(standing == 2);
        // Everyone sees them, the model theirs to draw.
        run(1.0);
        int seen = 0;
        for (const net::StructureEntry& s : p.structures().structures) {
            seen += s.type == "civic_command_post";
        }
        CHECK(seen == 2);
        move_to(m, {-385, 0, 385});
    }

    // Landing pads (Part 7): any city's, a sanctuary's too; its mayor at
    // Politician 60; 1 at a settlement. Standing, it's a summon pad for
    // everyone, on the server and in each client's world.
    {
        CHECK(CityRules::landing_pads(0) == 1 && CityRules::landing_pads(1) == 1 && CityRules::landing_pads(2) == 2 &&
              CityRules::landing_pads(3) == 3 && CityRules::landing_pads(4) == 4 && CityRules::landing_pads(5) == 4);
        const Vec3 pad_at{-1560, 0, 1650};
        move_to(v, {-1530, 0, 1620});
        placed = place(v, vel_pads[0].id, pad_at, true);
        CHECK(!placed.ok && placed.reason.find("a landing pad takes Politician 60") != std::string::npos);
        server.award_profession_xp("Vel", {{"politician", professions.xp_for_level(61)}}, 0);
        run(1.0);
        placed = place(v, vel_pads[0].id, pad_at, false);
        if (!placed.placed) std::printf("  (pad not placed: %s)\n", placed.reason.c_str());
        CHECK(placed.ok && placed.placed);
        CHECK(server.world_pads().empty());  // (still going up)
        move_to(v, {-1535, 0, 1545});
        placed = place(v, vel_pads[1].id, {-1560, 0, 1560}, true);
        CHECK(!placed.ok && placed.reason.find("a Settlement keeps 1 landing pad") != std::string::npos);
        clock += 31;
        run(2.0);
        const auto is_ours = [&](const ShipPad& pad) {
            return std::abs(pad.position.x - pad_at.x) < 0.01 && std::abs(pad.position.z - pad_at.z) < 0.01 &&
                   std::abs(pad.half_width - 12.4) < 1e-6 && std::abs(pad.half_length - 14) < 1e-6 && pad.team == -1;
        };
        CHECK(server.world_pads().size() == 1 && is_ours(server.world_pads()[0]));
        for (GameClient* who : {&m, &v, &p}) {
            const HangarPlan* plan = who->hangar_plan();
            CHECK(plan != nullptr && plan->pads.size() == 1 && is_ours(plan->pads[0]));
        }
        // A summon pad where Vel stands on it (anyone's).
        CHECK(summon_pad_at(*p.hangar_plan(), {pad_at.x + 5, 5, pad_at.z - 8}, -1).has_value());
        move_to(v, {-1585, 0, 1585});
    }

    // City ships (Part 8): its mayor at the type's Politician level, one a
    // city, floating Hover over the ground (its lowest point) with nothing
    // flattened under it. Boarded from under it, set down in its Board room;
    // left from there, back to the ground under it. Its lifts work aboard.
    {
        const Vec3 ship_at{-1640, 0, 1560};
        move_to(v, {-1620, 0, 1580});
        placed = place(v, vel_ships[0].id, ship_at, true);
        CHECK(!placed.ok && placed.reason.find("a city ship takes Politician 70") != std::string::npos);
        server.award_profession_xp("Vel", {{"politician", professions.xp_for_level(71)}}, 0);
        run(1.0);
        placed = place(v, vel_ships[0].id, ship_at, false);
        if (!placed.placed) std::printf("  (ship not placed: %s)\n", placed.reason.c_str());
        CHECK(placed.ok && placed.placed);
        uint64_t ship_id = 0;
        Placement ship_place;
        for (const PlacedStructure& s : server.structures()) {
            if (book->types()[size_t(s.type)].function == "city_ship") ship_id = s.id, ship_place = s.placement;
        }
        CHECK(ship_id != 0 && std::abs(ship_place.position.y - (5 + 40 + 3)) < 1e-3);  // (its bottom 3 m under its origin)
        placed = place(v, vel_ships[1].id, {-1640, 0, 1620}, true);
        CHECK(!placed.ok && placed.reason.find("has a city ship already") != std::string::npos);
        // Still going up: nobody boards.
        move_to(v, {ship_at.x + 2, 0, ship_at.z + 2});
        std::optional<net::StructureReply> r = ask(v, A::city_ship_board, ship_id, "", 1);
        CHECK(r && !r->ok && r->message.find("isn't finished") != std::string::npos);
        clock += 61;
        run(2.0);
        CHECK(std::abs(world.terrain().height_at(ship_at.x, ship_at.z) - 5) < 1e-6);  // (no ground flattened 48 m up)
        // From beside it, no; from under it, aboard.
        move_to(v, {ship_at.x + 30, 0, ship_at.z});
        r = ask(v, A::city_ship_board, ship_id, "", 1);
        CHECK(r && !r->ok && r->message.find("Stand under") != std::string::npos);
        move_to(v, {ship_at.x + 2, 0, ship_at.z + 2});
        r = ask(v, A::city_ship_board, ship_id, "", 1);
        CHECK(r && r->ok && r->message.find("aboard") != std::string::npos);
        const Vec3 spot = place_point(ship_place, Vec3{-4.0 / 3, 0, 4.0 / 3});  // (its hold's first floor triangle's middle)
        Vec3 at = server.state_of(v.entity_id())->position;
        CHECK(std::abs(at.x - spot.x) < 0.05 && std::abs(at.z - spot.z) < 0.05 && std::abs(at.y - spot.y) < 0.3);
        // Its lift, in the world for the server and every client.
        const Lift* lift = world.lift_at({ship_place.position.x, ship_place.position.y, ship_place.position.z});
        CHECK(lift != nullptr && lift->levels.size() == 2 && std::abs(lift->levels[1] - (ship_place.position.y + 5)) < 1e-3);
        CHECK(c_world.lift_at({ship_place.position.x, ship_place.position.y, ship_place.position.z}) != nullptr);
        // Left from where Vel came aboard: on the ground under it.
        r = ask(v, A::city_ship_board, ship_id, "", 0);
        CHECK(r && r->ok && r->message.find("back on the ground") != std::string::npos);
        at = server.state_of(v.entity_id())->position;
        CHECK(std::abs(at.y - 5) < 0.3 && std::abs(at.x - spot.x) < 0.05);
        // Only from there.
        r = ask(v, A::city_ship_board, ship_id, "", 0);
        CHECK(r && !r->ok && r->message.find("Go back to where you came aboard") != std::string::npos);
        move_to(v, {-1585, 0, 1585});
    }

    // A week: the mayor's wage, Mara's settlement still a settlement.
    const int64_t xp2 = politician_xp(m);
    clock += 7 * 86400 + 60;
    run(2.0);
    CHECK(politician_xp(m) > xp2);
    CHECK(is_settlement(server.cities()[0]));

    // A city hall too far off is refused; in its limits, it's an Outpost at once.
    move_to(m, {-385, 0, 300});
    placed = place(m, hall_deed.id, {-400, 0, 290}, true);
    CHECK(!placed.ok);
    move_to(m, {-385, 0, 360});
    placed = place(m, hall_deed.id, {-400, 0, 362}, false);
    CHECK(placed.ok && placed.placed);
    CHECK(server.cities().size() == 2);
    {
        const City& city = server.cities()[0];
        CHECK(city.rank == 1 && city.deadline == 0 && city.hall != houses[0] && !is_settlement(city));
        CHECK(city.name == "Dune Rest" && city.faction == "empire");
    }
    move_to(m, {-385, 0, 385});

    // An appeal: a reason and an argument.
    reply = ask(m, A::senate_appeal, houses[1], "I need the room");
    CHECK(reply && !reply->ok && reply->message.find("argument") != std::string::npos);
    reply = ask(m, A::senate_appeal, houses[1], "I need the room", 0, "My workshop goes here.\nThey never pay rent!");
    CHECK(reply && reply->ok && reply->message.find("#1") != std::string::npos);
    {
        const net::StructureDetail d = detail(m, houses[1]);
        CHECK(d.appeal.find("#1") != std::string::npos && d.appeal_cost == -1 && d.appeal_wait == 7 * 86400);
    }
    // One an account a week.
    reply = ask(m, A::senate_appeal, houses[2], "Too", 0, "Also mine.");
    CHECK(reply && !reply->ok && reply->message.find("again in 7 days") != std::string::npos);
    // The Senate hears it: /appeals for others is no command.
    (void)m.take_chat();
    m.send_chat("/appeals");
    run(0.5);
    bool refused = false;
    for (const ChatLine& line : m.take_chat()) refused = refused || line.text.find("No command") != std::string::npos;
    CHECK(refused);
    (void)senate.take_chat();
    senate.send_chat("/appeals 1");
    run(0.5);
    bool heard = false;
    for (const ChatLine& line : senate.take_chat()) {
        heard = heard || line.text.find("They never pay rent!") != std::string::npos;
    }
    CHECK(heard);
    senate.send_chat("/judge 1 5000");
    run(0.5);
    (void)m.take_chat();
    {
        const net::StructureDetail d = detail(m, houses[1]);
        CHECK(d.appeal_cost == 5000 && d.villager == b.villager);
    }
    // The ruling paid, exactly: evicted, and hers to redeed again.
    reply = ask(m, A::appeal_pay, houses[1], {}, 4000);
    CHECK(reply && !reply->ok && reply->message.find("5000") != std::string::npos);
    const int64_t credits = m.player_status().credits;
    reply = ask(m, A::appeal_pay, houses[1], {}, 5000);
    CHECK(reply && reply->ok);
    run(0.5);
    CHECK(find(houses[1]) && find(houses[1])->villager.empty());
    CHECK(m.player_status().credits == credits - 5000);
    const int deeds_before = house_deeds_of(mara.id);
    reply = ask(m, A::redeed, houses[1]);
    CHECK(reply && reply->ok && house_deeds_of(mara.id) == deeds_before + 1);
    // A week on, another; this one just: evicted, free.
    clock += 7 * 86400 + 60;
    run(1.0);
    reply = ask(m, A::senate_appeal, houses[2], "Too", 0, "Also mine.");
    CHECK(reply && reply->ok && reply->message.find("#2") != std::string::npos);
    senate.send_chat("/judge 2 just");
    run(0.5);
    CHECK(find(houses[2]) && find(houses[2])->villager.empty());
    CHECK(m.player_status().notice.find("found your appeal (#2) just") != std::string::npos);

    // A Game Master's packing up a villager's house gives no deed back.
    reply = ask(m, A::villager_house, houses[3]);
    CHECK(reply && reply->ok);
    const int deeds_then = house_deeds_of(mara.id);
    reply = ask(senate, A::gm_pack_up, houses[3]);
    CHECK(reply && reply->ok);
    run(0.5);
    CHECK(find(houses[3]) == nullptr && house_deeds_of(mara.id) == deeds_then);
}

void test_politics() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    auto book = std::make_shared<StructureBook>();
    for (StructureType t : {box_type("civic_cityhall_tatooine", StructureKind::civic, 6, 0, "city_hall"),
                            box_type("civic_bank_tatooine", StructureKind::civic, 5, 0, "bank"),
                            box_type("house_generic_small_1", StructureKind::house, 4, 2)}) {
        t.maintenance = 0;  // (none of upkeep's business here)
        book->add(t);
    }
    auto rules = std::make_shared<CityRules>();
    rules->citizen_scale = 0.15;  // 2, 3, 6...
    for (CityRank& rank : rules->ranks) rank.upkeep = 0;
    rules->specialization_rank = 1;  // (H8f: from an Outpost)

    const int samples = 1025;
    const Heightfield ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const Heightfield c_ground(samples, 2, 0, 0, std::vector<float>(size_t(samples) * samples, 5.0f));
    const World world(ground), c_world(c_ground);
    const Vec3 center{-400, 5, 400};
    EconomyKeepingStore store;
    const CharacterRecord mara = store.create("Mara", center, 0);
    store.save_professions(mara.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(5), 0}});
    store.set_extra(mara.id, std::string("perks:politician"), "pol_civic_planner");
    store.update_economy(mara.id, 10000, 0, 0, 0);
    const CharacterRecord pell = store.create("Pell", center, 0);
    store.update_economy(pell.id, 10000, 0, 0, 0);
    std::vector<CharacterRecord> folk;
    for (const char* name : {"Ann", "Bo", "Cy"}) {
        folk.push_back(store.create(name, center, 0));
        store.update_economy(folk.back().id, 10000, 0, 0, 0);
    }
    // Ann knows the Politician; Bo and Cy don't.
    store.save_professions(folk[0].id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(1), 0}});
    store.set_extra(folk[0].id, std::string("perks:politician"), "pol_campaigner");  // (the licence)
    // Mara knows four specializations' perks (H8f).
    store.save_professions(mara.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(85), 0}});
    store.set_extra(mara.id, std::string("perks:politician"),
                    "pol_civic_planner,pol_sample_rich,pol_medical_center,pol_research_center,pol_clone_lab");
    const auto deed = [&](uint64_t owner, const char* def) { return store.grant_item({0, owner, def}).id; };
    const uint64_t hall_deed = deed(mara.id, "deed_civic_cityhall_tatooine");
    const uint64_t bank_deed = deed(mara.id, "deed_civic_bank_tatooine");
    std::vector<uint64_t> house_deeds;
    for (const CharacterRecord& f : folk) house_deeds.push_back(deed(f.id, "deed_house_generic_small_1"));
    // (Zoning's, H8e.)
    const uint64_t mara_house = deed(mara.id, "deed_house_generic_small_1");
    const uint64_t pell_house = deed(pell.id, "deed_house_generic_small_1");
    const uint64_t bo_house = deed(folk[1].id, "deed_house_generic_small_1");

    int64_t clock = 1796169600;
    net::LoopbackHub hub;
    net::LoopbackLink s_link(hub, {1, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.spawn = center;
    config.planet = "tatooine";
    config.pvp_enabled = false;
    GameServer server(s_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_city_rules(rules);
    server.set_vendors({{"Testtown Bank", "bank", {-400, 5, 1700}, 4, ""}});
    server.set_structure_book(book);
    struct Player {
        std::unique_ptr<net::LoopbackLink> link;
        std::unique_ptr<GameClient> client;
    };
    std::vector<Player> players;
    uint32_t port = 2;
    for (const char* name : {"Mara", "Pell", "Ann", "Bo", "Cy"}) {
        Player p;
        p.link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{port++, 1});
        p.client = std::make_unique<GameClient>(*p.link, c_world,
                                                ClientConfig{.server = {1, 1}, .name = name, .structures = book});
        players.push_back(std::move(p));
    }
    GameClient& m = *players[0].client;
    GameClient& p = *players[1].client;
    GameClient& ann = *players[2].client;
    GameClient& bo = *players[3].client;
    GameClient& cy = *players[4].client;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            for (Player& pl : players) pl.client->update(now);
            server.update(now);
        }
    };
    run(2.0);
    for (Player& pl : players) CHECK(pl.client->status() == GameClient::Status::connected);
    const auto move_to = [&](GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(who.entity_id(), st);
        run(0.5);
    };
    const auto place = [&](GameClient& who, uint64_t item, Vec3 at) {
        move_to(who, at);
        const uint16_t serial = who.place_structure(item, at, 0, false);
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    using A = net::StructureRequest;
    const auto ask = [&](GameClient& who, uint8_t action, uint64_t id, const std::string& text = {}, int64_t amount = 0) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text, amount);
        run(0.5);
        return who.take_structure_reply().value_or(net::StructureReply{});
    };
    const auto id_of = [&](uint64_t owner, const char* type) -> uint64_t {
        for (const PlacedStructure& s : server.structures()) {
            if (s.owner == owner && book->types()[size_t(s.type)].id == type) return s.id;
        }
        return 0;
    };
    const auto politician_xp = [&](uint64_t id) {
        for (const ProfessionProgress& pr : store.list_professions(id)) {
            if (pr.id == "politician") return pr.xp;
        }
        return int64_t(0);
    };

    // Mara's city stands with Ann, Bo and Cy; her bank.
    // (Nobody else may stand where a structure goes up: docs/HOUSING.md, Placement overhaul.)
    for (Player& pl : players) move_to(*pl.client, {center.x + 20, 0, center.z});
    CHECK(place(m, hall_deed, center).placed);
    const uint64_t hall = id_of(mara.id, "civic_cityhall_tatooine");
    CHECK(hall != 0 && server.cities().size() == 1);
    if (server.cities().size() != 1) return;
    CHECK(ask(m, A::city_rename, hall, "Dune Sea Haven").ok);
    // (Founding: no election yet, nor specialization.)
    CHECK(!ask(m, A::city_vote, hall, "Mara").ok);
    CHECK(!ask(m, A::city_specialize, hall, "research_center").ok);
    const Vec3 spots[] = {{-370, 0, 440}, {-400, 0, 430}, {-430, 0, 440}};
    for (size_t i = 0; i < folk.size(); ++i) CHECK(place(*players[2 + i].client, house_deeds[i], spots[i]).placed);
    clock += 11;
    run(1.5);
    for (size_t i = 0; i < folk.size(); ++i) {
        CHECK(ask(*players[2 + i].client, A::residence, id_of(folk[i].id, "house_generic_small_1")).ok);
    }
    CHECK(server.cities()[0].deadline == 0 && server.cities()[0].term_ends == clock + 21 * 86400);
    CHECK(place(m, bank_deed, {-400, 0, 330}).placed);
    const uint64_t bank = id_of(mara.id, "civic_bank_tatooine");
    clock += 11;
    run(1.5);
    CHECK(server.civic_services().size() == 1);

    // H8g: the city on the map; "Leaving" and "Entering" at its limits.
    {
        const auto& marks = p.structures().cities;
        CHECK(marks.size() == 1 && marks[0].name == "Dune Sea Haven" && marks[0].rank == 1 && !marks[0].registered &&
              marks[0].radius == float(rules->radius(1)) && std::abs(marks[0].center.z - 400) < 1);
        move_to(p, {-400, 5, 1400});
        run(1.2);
        CHECK(p.player_status().notice.find("Leaving Dune Sea Haven") != std::string::npos);
        move_to(p, {-400, 5, 420});
        run(1.2);
        CHECK(p.player_status().notice.find("Entering Dune Sea Haven, an Outpost") != std::string::npos);
    }

    // Standing: Ann (a Politician); not Bo, Pell (no citizen) or the mayor.
    net::StructureReply r = ask(bo, A::city_stand, hall, "", 1);
    CHECK(!r.ok && r.message.find("Politician") != std::string::npos);
    CHECK(!ask(p, A::city_stand, hall, "", 1).ok);
    CHECK(!ask(m, A::city_stand, hall, "", 1).ok);
    const auto hall_of = [&](GameClient& who) {
        net::StructureReply info = ask(who, A::info, hall);
        return info.structures.empty() ? net::StructureDetail::CityHall{} : info.structures[0].city_hall;
    };
    net::StructureDetail::CityHall h = hall_of(ann);
    CHECK(h.is_citizen && h.may_stand && !h.standing && h.term_in > 20 * 86400);
    CHECK(ask(ann, A::city_stand, hall, "", 1).ok);
    CHECK(!ask(ann, A::city_stand, hall, "", 1).ok);
    h = hall_of(ann);
    CHECK(h.standing && !h.may_stand && h.ballot.size() == 2 && h.ballot[0].name == "Mara" && h.ballot[1].name == "Ann");

    // Votes: citizens only; changed any time.
    CHECK(!ask(p, A::city_vote, hall, "Ann").ok);
    CHECK(!ask(bo, A::city_vote, hall, "Bo").ok);
    CHECK(ask(bo, A::city_vote, hall, "ann").ok);
    CHECK(ask(ann, A::city_vote, hall, "Ann").ok);
    CHECK(ask(cy, A::city_vote, hall, "Mara").ok);
    h = hall_of(cy);
    CHECK(h.my_vote == "Mara" && h.ballot[0].votes == 1 && h.ballot[1].votes == 2);
    CHECK(ask(cy, A::city_vote, hall, "Ann").ok);
    h = hall_of(p);
    CHECK(!h.is_citizen && h.my_vote.empty() && h.ballot[0].votes == 0 && h.ballot[1].votes == 3);

    // H8f, specializations: the mayor's, of the perks she knows.
    CHECK(!ask(ann, A::city_specialize, hall, "research_center").ok);
    r = ask(m, A::city_specialize, hall, "manufacturing_center");
    CHECK(!r.ok && r.message.find("Learn") != std::string::npos);
    // (Stronghold, the 85 B perk since 2026-12-27: only for a faction city.)
    r = ask(m, A::city_specialize, hall, "stronghold");
    CHECK(!r.ok && r.message.find("faction city") != std::string::npos);
    CHECK(!ask(m, A::city_specialize, hall, "nonsense").ok);
    h = hall_of(m);
    CHECK(h.specialization.empty() && h.specializations.size() == 8 && h.weekly_upkeep == 0 &&
          h.specialization_rank == 1);
    CHECK(std::count_if(h.specializations.begin(), h.specializations.end(), [](const auto& s) { return s.known; }) == 4);
    const Vec3 inside{-400, 5, 420};
    CHECK(server.specialization_at(inside, "research_center") == nullptr);
    CHECK(ask(m, A::city_specialize, hall, "research_center").ok);
    h = hall_of(cy);
    CHECK(h.specialization == "research_center" && h.specialize_in > 6 * 86400 && h.weekly_upkeep == 1500);
    const CitySpecialization* spec = server.specialization_at(inside, "research_center");
    CHECK(spec != nullptr && spec->value == 0.1);
    CHECK(server.specialization_at(inside, "clone_lab") == nullptr);
    CHECK(server.specialization_at({-400, 5, 1400}, "research_center") == nullptr);  // (outside its limits)
    // One at a time: changed after a week; given up any time.
    r = ask(m, A::city_specialize, hall, "clone_lab");
    CHECK(!r.ok && r.message.find("again") != std::string::npos);
    CHECK(ask(m, A::city_specialize, hall, "").ok && server.cities()[0].specialization.empty());
    CHECK(!ask(m, A::city_specialize, hall, "clone_lab").ok);
    clock += 7 * 86400 + 1;
    run(1.5);
    CHECK(ask(m, A::city_specialize, hall, "clone_lab").ok);
    CHECK(server.specialization_at(inside, "clone_lab") != nullptr);
    CHECK(store.structures()->list_cities("tatooine")[0].specialization == "clone_lab");

    // The militia: the mayor names citizens.
    CHECK(!ask(ann, A::city_militia_add, hall, "Bo").ok);
    CHECK(!ask(m, A::city_militia_add, hall, "Pell").ok);
    CHECK(ask(m, A::city_militia_add, hall, "Bo").ok);
    CHECK(hall_of(bo).is_militia && !hall_of(cy).is_militia);
    // Bans: the mayor or militia; no citizen.
    CHECK(!ask(cy, A::city_ban_add, hall, "Pell").ok);
    r = ask(bo, A::city_ban_add, hall, "Ann");
    CHECK(!r.ok && r.message.find("citizen") != std::string::npos);
    CHECK(!ask(bo, A::city_ban_add, hall, "Nobody Here").ok);
    CHECK(ask(bo, A::city_ban_add, hall, "Pell").ok);
    h = hall_of(m);
    CHECK(h.militia == std::vector<std::string>{"Bo"} && h.bans == std::vector<std::string>{"Pell"});
    // Pell, banned, can't bank at the city's bank; the towns' are his still.
    const net::Vendor* bank_point = nullptr;
    for (const net::Vendor& v : server.civic_services()) {
        if (v.kind == "bank") bank_point = &v;
    }
    CHECK(bank_point != nullptr);
    if (bank_point != nullptr) {
        const Vec3 at = bank_point->position;
        move_to(p, at);
        p.service(net::ServiceRequest::bank_deposit_credits, "", 100, 0);
        run(0.5);
        CHECK(store.get_extra(pell.id, "bank_credits").empty() || store.get_extra(pell.id, "bank_credits") == "0");
        // Unbanned, he can.
        CHECK(ask(bo, A::city_ban_remove, hall, "Pell").ok);
        p.service(net::ServiceRequest::bank_deposit_credits, "", 100, 0);
        run(0.5);
        CHECK(store.get_extra(pell.id, "bank_credits") == "100");
        CHECK(ask(m, A::city_ban_add, hall, "Pell").ok);
    }

    // The count: Ann is mayor; the hall and bank hers; a new race.
    const int64_t ann_xp = politician_xp(folk[0].id);
    clock = server.cities()[0].term_ends + 1;
    run(1.5);
    const City& c = server.cities()[0];
    CHECK(c.mayor == folk[0].id && c.mayor_name == "Ann");
    CHECK(c.candidates.empty() && c.votes.empty() && c.term_ends > clock + 20 * 86400);
    // (Ann knows no Clone Lab: the city isn't one now, H8f.)
    CHECK(c.specialization.empty() && server.specialization_at(inside, "clone_lab") == nullptr);
    CHECK(server.find_structure(hall)->owner == folk[0].id && server.find_structure(bank)->owner == folk[0].id);
    CHECK(server.civic_services().size() == 1);  // (still supported: the new mayor's)
    CHECK(politician_xp(folk[0].id) > ann_xp);
    CHECK(hall_of(ann).is_mayor && !hall_of(m).is_mayor);
    // Her militia and bans carry on; Mara, no citizen, may not stand.
    CHECK(c.militia.size() == 1 && c.bans.size() == 1);
    CHECK(!ask(m, A::city_stand, hall, "", 1).ok);
    CHECK(ask(ann, A::city_militia_remove, hall, "Bo").ok && server.cities()[0].militia.empty());
    // Kept.
    const std::vector<City> kept = store.structures()->list_cities("tatooine");
    CHECK(kept.size() == 1 && kept[0].mayor == folk[0].id && kept[0].bans.size() == 1);
    // Nobody votes next term: she stays.
    clock = server.cities()[0].term_ends + 1;
    run(1.5);
    CHECK(server.cities()[0].mayor == folk[0].id);

    // H8e, zoning: only the mayor zones.
    CHECK(!ask(bo, A::city_zoning, hall, "", 1).ok);
    CHECK(ask(ann, A::city_zoning, hall, "", 1).ok && server.cities()[0].zoned);
    CHECK(!ask(ann, A::city_zoning, hall, "", 1).ok);
    h = hall_of(p);
    CHECK(h.zoned && !h.may_build);
    CHECK(hall_of(bo).may_build && hall_of(ann).may_build);
    // Mara and Pell, no citizens, may not build within its limits; Bo may.
    net::StructurePlaceReply placed = place(m, mara_house, {-340, 0, 380});
    CHECK(!placed.placed && placed.reason.find("zoned") != std::string::npos);
    CHECK(!place(p, pell_house, {-460, 0, 380}).placed);
    CHECK(place(bo, bo_house, {-400, 0, 480}).placed);
    // Permits: the mayor or militia give them, never to a citizen.
    CHECK(!ask(bo, A::city_permit_add, hall, "Mara").ok);
    CHECK(ask(ann, A::city_militia_add, hall, "Cy").ok);
    r = ask(cy, A::city_permit_add, hall, "Bo");
    CHECK(!r.ok && r.message.find("citizen") != std::string::npos);
    CHECK(!ask(cy, A::city_permit_add, hall, "Nobody Here").ok);
    CHECK(ask(cy, A::city_permit_add, hall, "Mara").ok);
    CHECK(!ask(cy, A::city_permit_add, hall, "mara").ok);
    CHECK(hall_of(m).may_build && hall_of(ann).permits == std::vector<std::string>{"Mara"});
    CHECK(place(m, mara_house, {-340, 0, 380}).placed);
    // Kept.
    const std::vector<City> zoned = store.structures()->list_cities("tatooine");
    CHECK(zoned.size() == 1 && zoned[0].zoned && zoned[0].permits.size() == 1 && zoned[0].permits[0].name == "Mara");
    // Withdrawn; then unzoned, anyone builds.
    CHECK(!ask(bo, A::city_permit_remove, hall, "Mara").ok);
    CHECK(ask(ann, A::city_permit_remove, hall, "Mara").ok && server.cities()[0].permits.empty());
    CHECK(!ask(ann, A::city_permit_remove, hall, "Mara").ok);
    CHECK(ask(ann, A::city_zoning, hall, "", 0).ok && !server.cities()[0].zoned);
    CHECK(hall_of(p).may_build);
    // Pell is still banned: the city's houses lock to him, even one whose Entry
    // list has him, and he can't build within its limits; unbanned, he may.
    const uint64_t anns_house = id_of(folk[0].id, "house_generic_small_1");
    const auto pell_locked_out = [&] {
        run(0.5);
        for (const net::StructureEntry& e : p.structures().structures) {
            if (e.id == anns_house) return e.locked;
        }
        return false;
    };
    CHECK(anns_house != 0);
    CHECK(ask(ann, A::entry_add, anns_house, "Pell").ok);
    CHECK(pell_locked_out());
    placed = place(p, pell_house, {-460, 0, 380});
    CHECK(!placed.placed && placed.reason.find("banned") != std::string::npos);
    CHECK(ask(ann, A::city_ban_remove, hall, "Pell").ok && !pell_locked_out());
    CHECK(place(p, pell_house, {-460, 0, 380}).placed);
}

} // namespace

int main() {
    test_rules();
    test_ledger();
    test_store();
    test_villager_store();
    test_appeals_text();
    test_wire();
    test_session();
    test_settlement();
    test_civic();
    test_treasury();
    test_politics();
    return swbfo::test::finish("city_test");
}
