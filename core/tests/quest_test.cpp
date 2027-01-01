// Stage 5 quests: the quest book's steps (go to, kill, collect, talk to,
// deliver), prerequisites, missions from lairs and camps, the shipped
// Tatooine quests, and a quest taken, advanced and turned in through a
// server, its journal saved.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <map>
#include <numbers>
#include <fstream>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/quest_looks.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

QuestDef hunt_quest() {
    QuestDef def;
    def.id = "hunt";
    def.title = "The Hunt";
    def.giver = "Hunter";
    QuestStep go;
    go.kind = QuestStepKind::go_to;
    go.where = Vec3{100, 0, 0};
    go.radius = 10;
    QuestStep kill;
    kill.kind = QuestStepKind::kill;
    kill.target = "womp_rat";
    kill.count = 2;
    kill.where = Vec3{100, 0, 0};
    kill.radius = 50;
    QuestStep collect;
    collect.kind = QuestStepKind::collect;
    collect.target = "trophy";
    collect.count = 1;
    collect.drop_from = "Rat Gang";
    QuestStep deliver;
    deliver.kind = QuestStepKind::deliver;
    deliver.target = "trophy";
    deliver.npc = "Hunter";
    def.steps = {go, kill, collect, deliver};
    def.reward.credits = 100;
    return def;
}

void test_book_steps() {
    QuestBook book;
    book.add(hunt_quest());
    QuestDef next;
    next.id = "next";
    next.giver = "Hunter";
    next.prerequisites = {"hunt"};
    QuestStep talk;
    talk.kind = QuestStepKind::talk_to;
    talk.npc = "Elder";
    next.steps = {talk};
    next.repeatable = true;
    book.add(next);

    std::vector<QuestProgress> journal;
    CHECK(book.offered_by("hunter", journal).size() == 1);  // names ignore case; "next" needs "hunt"
    CHECK(book.offered_by("Elder", journal).empty());
    CHECK(book.why_none("Hunter", journal).empty());  // it offers "hunt"
    CHECK(book.why_none("Elder", journal) == "Elder has no more work for you.");
    CHECK(book.can_accept(*book.find("hunt"), journal));
    CHECK(!book.can_accept(*book.find("next"), journal));
    book.accept(journal, *book.find("hunt"));
    CHECK(journal.size() == 1 && journal[0].step == 0);
    // On it: the hunter says so ("next" waits for it).
    CHECK(book.why_none("Hunter", journal).starts_with("You're already doing "));
    CHECK(!book.can_accept(*book.find("hunt"), journal));  // already taken

    // Go to: not there yet, then there.
    CHECK(!book.on_position(journal, {50, 0, 0}).changed);
    QuestEffects arrived = book.on_position(journal, {95, 0, 3});
    CHECK(arrived.changed && journal[0].step == 1);

    // Kill: the wrong kind, and the right kind outside the area, don't count.
    CHECK(!book.on_kill(journal, {"worrt", "", false}, {100, 0, 0}).changed);
    CHECK(!book.on_kill(journal, {"womp_rat", "", false}, {300, 0, 0}).changed);
    // ...unless it lives there (pulled out of the area before it fell).
    KillTags pulled{"womp_rat", "", false};
    pulled.home = Vec3{-30, 0, 0};  // its lair, 130 m off: 25 m of spread misses the 50 m area
    pulled.home_radius = 25;
    CHECK(!book.on_kill(journal, pulled, {300, 0, 0}).changed);
    pulled.home = Vec3{170, 0, 0};  // 70 m off: its spread reaches in
    CHECK(book.on_kill(journal, pulled, {300, 0, 0}).changed);
    CHECK(journal[0].step == 1 && journal[0].count == 1);
    book.on_kill(journal, {"womp_rat", "", false}, {110, 0, 0});
    CHECK(journal[0].step == 2 && journal[0].count == 0);

    // Collect: a kill by the gang drops it; the inventory then counts.
    int trophies = 0;
    const auto held = [&](const std::string& item) { return item == "trophy" ? trophies : 0; };
    const auto carried = [&](std::string_view item) { return item == "trophy" ? trophies : 0; };
    QuestEffects dropped = book.on_kill(journal, {"rat_boss", "Rat Gang", true}, {0, 0, 0}, carried);
    CHECK(dropped.grant.size() == 1 && dropped.grant[0] == "trophy");  // every one carries it
    CHECK(journal[0].step == 2);
    trophies = 1;
    CHECK(book.on_kill(journal, {"rat_boss", "Rat Gang", true}, {0, 0, 0}, carried).grant.empty());  // enough
    CHECK(book.on_inventory(journal, held).changed && journal[0].step == 3);

    // Deliver: talking to someone else does nothing; to the hunter hands it over.
    CHECK(book.on_talk(journal, "Elder", held).take.empty());
    QuestEffects delivered = book.on_talk(journal, "Hunter", held);
    CHECK(delivered.take.size() == 1 && delivered.take[0].first == "trophy" && delivered.take[0].second == 1);
    CHECK(delivered.completed.size() == 1 && delivered.completed[0] == "hunt");
    CHECK(journal.size() == 1 && journal[0].done);
    CHECK(!book.can_accept(*book.find("hunt"), journal));  // done, not repeatable

    // Its follow-up, repeatable: done, it leaves the journal and can be taken again.
    CHECK(book.offered_by("Hunter", journal).size() == 1);
    book.accept(journal, *book.find("next"));
    QuestEffects talked = book.on_talk(journal, "Elder", held);
    CHECK(talked.completed.size() == 1);
    CHECK(journal.size() == 1 && journal[0].id == "hunt");
    CHECK(book.can_accept(*book.find("next"), journal));

    // Abandoning.
    book.accept(journal, *book.find("next"));
    CHECK(book.abandon(journal, "next").changed && journal.size() == 1);
    CHECK(!book.abandon(journal, "hunt").changed);  // a finished quest stays finished
}

// What a kill step means in the world: the names to mark, where to go, and
// who still has work.
void test_targets_and_waiting_givers() {
    WorldSpawns spawns;
    spawns.creatures.push_back({.id = "womp_rat", .name = "Lesser Womp Rat", .tier = 1});
    spawns.creatures.push_back({.id = "worrt", .name = "Worrt", .tier = 1});
    spawns.lairs.push_back({"womp_rat", {0, 0, 300}, 25, 4});
    spawns.lairs.push_back({"womp_rat", {0, 0, 900}, 25, 4});
    spawns.bandits.push_back({.id = "thug", .name = "Syndicate Thug", .gang = "Syndicate", .tier = 1});
    spawns.bandits.push_back({.id = "boss", .name = "Syndicate Boss", .gang = "Syndicate", .tier = 2});
    spawns.camps.push_back({"Syndicate Camp", {600, 0, 0}, 22, {"thug", "boss"}});
    QuestBook book;
    book.set_world(&spawns, {0, 0, 0});

    CHECK(book.target_names("womp_rat") == std::vector<std::string>{"Lesser Womp Rat"});
    CHECK(book.target_names("Syndicate").size() == 2);
    CHECK(book.target_names("creature").size() == 2);
    CHECK(book.target_names("bandit").size() == 2);
    CHECK(book.target_names("nothing").empty());
    const auto near = book.nearest_of("womp_rat", {0, 0, 800});
    CHECK(near && near->z == 900);
    const auto camp = book.nearest_of("Syndicate", {0, 0, 0});
    CHECK(camp && camp->x == 600);
    CHECK(!book.nearest_of("worrt", {0, 0, 0}));
    {
        // A camp on a cave's floor (Height): its waypoint is there, not on
        // the terrain over it, where the client drops a waypoint at y 0
        // (admin report 378: the sand splitters' leaders, 30 m down).
        WorldSpawns cave = spawns;
        cave.camps.push_back({.name = "Leaders", .position = {0, 0, -300}, .radius = 4, .members = {"boss"},
                              .height = -29.3});
        cave.camps.push_back({.name = "Floor", .position = {0, 0, -600}, .radius = 4, .members = {"thug"},
                              .height = 0.0});
        QuestBook down;
        down.set_world(&cave, {0, 0, 0});
        const auto leaders = down.nearest_of("boss", {0, 0, -280});
        CHECK(leaders && leaders->z == -300 && std::abs(leaders->y + 29.3) < 1e-9);
        const auto floor = down.nearest_of("thug", {0, 0, -590});
        CHECK(floor && floor->z == -600 && floor->y > 0 && floor->y < 0.01);  // (0 reads as none)
        CHECK(down.nearest_of("Syndicate", {600, 0, 10})->y == 0);  // no Height: across only
        // A step's own place on such a camp takes its floor (floor_near):
        // within the step's radius and the camp's, the nearest one only.
        const auto on = down.floor_near("boss", {0, 0, -310}, 15);
        CHECK(on && std::abs(*on + 29.3) < 1e-9);
        CHECK(!down.floor_near("boss", {0, 0, -330}, 15));  // 30 m off a 4 m camp: not there
        const auto zero = down.floor_near("thug", {0, 0, -600}, 15);
        CHECK(zero && *zero > 0 && *zero < 0.01);  // (0 reads as none)
        CHECK(!down.floor_near("Syndicate", {600, 0, 0}, 50));  // the camp there stands on the terrain
        cave.camps.push_back({.name = "Cellar", .position = {640, 0, 0}, .radius = 4, .members = {"thug"},
                              .height = -8.0});
        CHECK(!down.floor_near("thug", {610, 0, 0}, 50));  // nearer the camp on the terrain than the cellar
        const auto cellar = down.floor_near("thug", {636, 0, 0}, 50);
        CHECK(cellar && *cellar == -8.0);
        CHECK(!down.floor_near("worrt", {0, 0, -300}, 15));  // not its foes
    }

    QuestDef first;
    first.id = "first";
    first.giver = "Ana";
    first.steps = {QuestStep{}};
    QuestDef second;
    second.id = "second";
    second.giver = "Ben";
    second.prerequisites = {"first"};
    second.steps = {QuestStep{}};
    book.add(first);
    book.add(second);
    std::vector<QuestProgress> journal;
    CHECK(book.has_work_left("Ana", journal) && book.has_work_left("Ben", journal));
    CHECK(book.offered_by("Ben", journal).empty());  // waiting on Ana's
    journal.push_back({"first", 0, 0, true});
    CHECK(!book.has_work_left("Ana", journal));       // all done: nothing more
    CHECK(book.has_work_left("Ben", journal) && !book.offered_by("Ben", journal).empty());
}

// Clearing where a quest sends players is enough (the Legacy's Respect: five
// coins from a gang of five, every one carrying one): camps and lairs grow
// to what their steps take, and the waypoint is a place holding enough.
void test_clearing_is_enough() {
    WorldSpawns spawns;
    spawns.creatures.push_back({.id = "womp_rat", .name = "Womp Rat"});
    spawns.lairs.push_back({"womp_rat", {0, 0, 300}, 25, 4});
    spawns.lairs.push_back({"womp_rat", {0, 0, 900}, 25, 4});
    spawns.bandits.push_back({.id = "thug", .name = "Thug", .gang = "Syndicate"});
    spawns.bandits.push_back({.id = "boss", .name = "Boss", .gang = "Syndicate", .boss = true});
    spawns.bandits.push_back({.id = "punk", .name = "Punk", .gang = "Swoopers"});
    spawns.camps.push_back({"Boss Camp", {100, 0, 0}, 10, {"boss"}});
    spawns.camps.push_back({"Thug Camp", {600, 0, 0}, 22, {"thug", "thug", "boss"}});
    spawns.camps.push_back({"Swooper Camp", {0, 0, -600}, 22, {"punk", "punk"}});

    QuestDef def;
    def.id = "clear";
    QuestStep rats;  // kill 6, then 2 drops from them: 8 in a lair
    rats.kind = QuestStepKind::kill;
    rats.target = "womp_rat";
    rats.count = 6;
    QuestStep tails;
    tails.kind = QuestStepKind::collect;
    tails.target = "tail";
    tails.count = 2;
    tails.drop_from = "womp_rat";
    QuestStep talk;
    talk.kind = QuestStepKind::talk_to;
    QuestStep gang;  // 5 of the gang: the boss's camp of 1 isn't enough, the thugs' grows
    gang.kind = QuestStepKind::kill;
    gang.target = "Syndicate";
    gang.count = 5;
    QuestStep swoopers;  // 4 in the area; an ambush brings 1
    swoopers.kind = QuestStepKind::kill;
    swoopers.target = "Swoopers";
    swoopers.count = 5;
    swoopers.where = Vec3{0, 0, -620};
    swoopers.radius = 10;  // the camp's spread (22 m) reaches in
    swoopers.ambush = {"punk", 1};
    def.steps = {rats, tails, talk, gang, swoopers};
    CHECK(QuestBook::clear_need(def, 0) == 6 && QuestBook::clear_need(def, 1) == 8);
    CHECK(QuestBook::clear_need(def, 2) == 0 && QuestBook::clear_need(def, 3) == 5);
    CHECK(QuestBook::clear_need(def, 4) == 5 && QuestBook::clear_need(def, 4, &spawns) == 4);

    QuestBook book;
    book.add(def);
    book.set_world(&spawns, {0, 0, 0});
    // Before fitting: the waypoint is the camp holding the most.
    CHECK(book.nearest_of("Syndicate", {0, 0, 0}, 5)->x == 600);
    CHECK(book.nearest_of("Syndicate", {0, 0, 0}, 1)->x == 100);  // one's enough: the nearest
    std::vector<std::string> grown;
    book.fit_spawns(spawns, &grown);
    CHECK(spawns.lairs[0].count == 8 && spawns.lairs[1].count == 8);
    CHECK(spawns.camps[0].members.size() == 1);  // a boss is never cloned
    CHECK(spawns.camps[1].members.size() == 5 &&
          std::count(spawns.camps[1].members.begin(), spawns.camps[1].members.end(), "thug") == 4);
    CHECK(spawns.camps[2].members.size() == 4 && spawns.camps[2].members.back() == "punk");
    CHECK(grown.size() == 6 && grown[4] == "camp Thug Camp at -600 0: 3 -> 5");  // (the lairs 4 -> 6 -> 8)
    // Fitted again (the hub fits twice), nothing more grows.
    std::vector<std::string> again;
    book.fit_spawns(spawns, &again);
    CHECK(again.empty());
    CHECK(book.nearest_of("womp_rat", {0, 0, 800}, 8)->z == 900);
}

// Admin report 386: a collect step counts what's held, so the items an
// earlier step had players collect are in hand. The Legacy's Barada's
// Suspicions takes 5 fuel cells from the mechanics, then 12 in all: 7 from
// the crew chiefs, not 12 (their bunker had grown to 12 crew chiefs, 8 once
// thinned, where 7 and 5 were enough).
void test_collect_counts_what_is_held() {
    const auto collect = [](const char* item, int count, const char* from) {
        QuestStep s;
        s.kind = QuestStepKind::collect;
        s.target = item;
        s.count = count;
        s.drop_from = from;
        return s;
    };
    QuestDef def;
    def.id = "barada";
    QuestStep schedule;
    schedule.kind = QuestStepKind::use;
    QuestStep deliver;
    deliver.kind = QuestStepKind::deliver;
    deliver.target = "fuel_cell";
    deliver.count = 12;
    def.steps = {schedule, collect("fuel_cell", 5, "mechanic"), collect("fuel_cell", 12, "crew_chief"), deliver};
    CHECK(QuestBook::clear_need(def, 1) == 5);
    CHECK(QuestBook::clear_need(def, 2) == 7);
    // Off the same foes: 4 teeth, then 10 in all, is 10 of them.
    QuestDef rats;
    rats.id = "teeth";
    rats.steps = {collect("tooth", 4, "rat"), collect("tooth", 10, "rat")};
    CHECK(QuestBook::clear_need(rats, 0) == 4 && QuestBook::clear_need(rats, 1) == 10);
    // Handed over in between, none are held: the next step's Count in full.
    QuestDef again;
    again.id = "again";
    QuestStep give = deliver;
    give.target = "tooth";
    give.count = 4;
    again.steps = {collect("tooth", 4, "rat"), give, collect("tooth", 6, "boar")};
    CHECK(QuestBook::clear_need(again, 2) == 6);

    // The bunker as written (3 and 3) grows to 5 mechanics and 7 crew chiefs.
    WorldSpawns spawns;
    spawns.bandits.push_back({.id = "mechanic", .name = "Mechanic", .gang = "Pod Racers"});
    spawns.bandits.push_back({.id = "crew_chief", .name = "Crew Chief", .gang = "Pod Racers"});
    spawns.camps.push_back(
        {"Bunker", {0, 0, 0}, 4, {"mechanic", "mechanic", "mechanic", "crew_chief", "crew_chief", "crew_chief"}});
    QuestBook book;
    book.add(def);
    book.set_world(&spawns, {0, 0, 0});
    book.fit_spawns(spawns);
    const std::vector<std::string>& m = spawns.camps[0].members;
    CHECK(std::count(m.begin(), m.end(), "mechanic") == 5 && std::count(m.begin(), m.end(), "crew_chief") == 7);
}

void test_missions() {
    WorldSpawns spawns;
    spawns.creatures.push_back({.id = "womp_rat", .name = "Lesser Womp Rat", .tier = 1, .xp_reward = 30});
    spawns.lairs.push_back({"womp_rat", {0, 0, -100}, 25, 4});     // too close
    spawns.lairs.push_back({"womp_rat", {0, 0, 800}, 25, 4});      // 800 m north
    spawns.lairs.push_back({"womp_rat", {-1500, 0, 0}, 25, 5});    // 1.5 km east (x is negated)
    spawns.lairs.push_back({"womp_rat", {0, 0, -9000}, 25, 4});    // too far
    spawns.bandits.push_back({.id = "thug", .name = "Thug", .gang = "Thugs", .tier = 2, .xp_reward = 50});
    spawns.camps.push_back({"Thug Camp", {600, 0, -600}, 22, {"thug", "thug", "thug"}});
    QuestBook book;
    book.set_world(&spawns, {0, 0, 0});

    std::vector<QuestProgress> journal;
    const auto offered = book.missions(0, journal);
    CHECK(offered.size() == 3);
    CHECK(offered.size() == 3 && offered[0]->id == "mission:lair:1");  // nearest first
    const QuestDef* east = book.find("mission:lair:2");
    // One step, its waypoint the lair: no step to reach it first, which its
    // creatures, defending it, made come only once they were dead (bug report 139).
    CHECK(east != nullptr && east->mission && east->steps.size() == 1);
    // A lair's: its den destroyed (Galaxies'), once.
    CHECK(east && east->steps[0].kind == QuestStepKind::kill && east->steps[0].count == 1 &&
          east->steps[0].target == "lair:womp_rat" && east->steps[0].text == "Destroy the lair" &&
          east->steps[0].where && east->steps[0].where->x == -1500);
    CHECK(east && east->summary.find("Destroy it") != std::string::npos);
    CHECK(book.target_names("lair:womp_rat") == std::vector<std::string>{"Lesser Womp Rat Lair"});
    CHECK(east && east->summary.find("1.5 km east") != std::string::npos);
    CHECK(east && east->reward.credits == 30 * 1 * 5 + 375);
    const QuestDef* camp = book.find("mission:camp:0");
    CHECK(camp && camp->steps[0].target == "Thugs" && camp->steps[0].count == 3 &&
          camp->steps[0].text == "Break up the camp: kill Thugs");
    // No distance baked into a step (measured once, it went stale as the
    // player moved): the client adds one from the player, live (bug report 183).
    for (const QuestDef* m : offered) {
        CHECK(m->steps[0].text.find(" m ") == std::string::npos && m->steps[0].text.find(" km ") == std::string::npos);
    }
    CHECK(camp && camp->summary.find("south-west") != std::string::npos);
    CHECK(book.find("mission:lair:99") == nullptr && book.find("mission:junk") == nullptr);
    CHECK(describe_direction({0, 0, 0}, {0, 0, 300}) == "300 m north");

    // Up to max_active_missions (25, bug report 137) at once; a finished one leaves the journal.
    static_assert(max_active_missions == 25);
    book.accept(journal, *book.find("mission:lair:1"));
    book.accept(journal, *east);
    CHECK(book.can_accept(*camp, journal));  // a third: room for it
    CHECK(book.missions(0, journal).size() == 1);  // what's taken isn't offered again
    book.on_position(journal, {-1500, 0, 10});
    // Its creatures alone don't do it; its den does.
    for (int i = 0; i < 5; ++i) {
        book.on_kill(journal, {"womp_rat", "", false}, {-1510, 0, 0});
    }
    CHECK(journal.size() == 2);
    book.on_kill(journal, {lair_target("womp_rat"), "", false, true}, {-1500, 0, 0});
    CHECK(journal.size() == 1 && journal[0].id == "mission:lair:1");
    // A den is no creature: "kill creatures" (or any) steps don't count it.
    CHECK(!target_matches("creature", {lair_target("womp_rat"), "", false, true}));
    CHECK(!target_matches("any", {lair_target("womp_rat"), "", false, true}));
    CHECK(!target_matches("womp_rat", {lair_target("womp_rat"), "", false, true}));
    CHECK(target_matches("lair", {lair_target("womp_rat"), "", false, true}));
    CHECK(book.can_accept(*camp, journal));
    // Missions are a pool of their own: they leave the journal's room to
    // quests, as quests leave theirs to them (bug report 137).
    {
        std::vector<QuestProgress> full;
        for (int i = 0; i < max_active_quests; ++i) full.push_back({"quest" + std::to_string(i), 0, 0, false});
        CHECK(book.can_accept(*camp, full));
        for (int i = 0; i < max_active_missions; ++i) {
            full.push_back({"mission:lair:" + std::to_string(100 + i), 0, 0, false});
        }
        CHECK(!book.can_accept(*camp, full) && book.can_accept(*camp, full, nullptr, 0, 1));  // (a Courier's one more)
    }

    // Named with their planet: one carried to another planet isn't its lair 2.
    QuestBook naboo;
    naboo.set_world(&spawns, {0, 0, 0});
    naboo.set_planet("naboo");
    const auto there = naboo.missions(0, {});
    CHECK(!there.empty() && there[0]->id == "mission:lair:naboo:1");
    CHECK(naboo.find("mission:lair:naboo:2") != nullptr && naboo.find("mission:lair:naboo:2")->steps[0].target ==
                                                               "lair:womp_rat");
    CHECK(naboo.find("mission:lair:2") != nullptr);  // (saved before: this planet's)
    CHECK(naboo.find("mission:lair:naboo:x2") == nullptr);
    QuestBook dathomir;
    dathomir.set_world(&spawns, {0, 0, 0});
    dathomir.set_planet("dathomir");
    const QuestDef* away = dathomir.find("mission:lair:naboo:2");
    CHECK(away != nullptr && away->steps.size() == 1 && away->planet == "naboo" &&
          away->steps[0].text == "Travel to the lair on Naboo and clear it" && !dathomir.here(away->steps[0]));
    // Saved when it had two steps (a place to reach, then the kill): on its kill step again.
    std::vector<QuestProgress> carried = {{"mission:lair:naboo:2", 1, 3, false}};
    CHECK(dathomir.fit_saved(carried) && carried[0].step == 0 && carried[0].count == 3 && !dathomir.fit_saved(carried));
    dathomir.on_kill(carried, {lair_target("womp_rat"), "", false, true}, {-1500, 0, 0});
    CHECK(carried.size() == 1 && !carried[0].done);  // a Dathomir lair doesn't count
    CHECK(dathomir.find("mission:camp:yavin4:0")->title == "Destroy: a camp on Yavin 4");
    // Paid by its level: tier 1-4 once paid 30-120 a head at levels 1-10.
    WorldSpawns high = spawns;
    high.creatures[0].level = 80;
    QuestBook climbed;
    climbed.set_world(&high, {0, 0, 0});
    CHECK(climbed.find("mission:lair:2")->reward.credits == (24 + 6 * 80) * 5 + 375);
}

// Every quest a hub loads for its planet (its own, and the Legacy's and the
// themeparks' there) names people, items, enemies and quests that exist. A
// quest without a giver is started by another's Next. A step on another
// planet (Planet =) is checked by that planet's hub: its people and enemies.
void check_planet_quests(const HubConfig& hub, const ItemCatalog& catalog, const std::string& planet) {
    const auto person = [&](const std::string& name) {
        return std::any_of(hub.people.begin(), hub.people.end(), [&](const HubPerson& p) { return p.name == name; });
    };
    const auto known_target = [&](const std::string& target) {
        if (target == "any" || target == "creature" || target == "bandit") return true;
        for (const auto& c : hub.spawns->creatures) if (c.id == target) return true;
        for (const auto& b : hub.spawns->bandits) if (b.id == target || b.gang == target) return true;
        return false;
    };
    CHECK(hub.spawns.has_value());
    const auto started_by_next = [&](const std::string& id) {
        for (const QuestDef& other : hub.quests.quests()) {
            if (std::find(other.next.begin(), other.next.end(), id) != other.next.end()) return true;
        }
        return false;
    };
    for (const QuestDef& def : hub.quests.quests()) {
        if (!def.planet.empty() && def.planet != planet) {
            for (const QuestStep& step : def.steps) {
                if (step.planet != planet) continue;
                if (!step.npc.empty() && step.kind != QuestStepKind::escort) CHECK(person(step.npc));
                if (step.kind == QuestStepKind::kill) CHECK(known_target(step.target));
                if (!step.drop_from.empty()) CHECK(known_target(step.drop_from));
            }
            continue;
        }
        // (A collection and its slots have no giver: QuestBook::settle starts them;
        // nor a new character's leads: NewCharacter = yes; nor a comm-called quest: CallsAt.)
        CHECK(!def.giver.empty() || def.id.starts_with("legacy_") || started_by_next(def.id) ||
              QuestBook::collection_part(def) || def.start || !def.calls.empty() || def.calls_any.first > 0);
        if (!def.giver.empty()) CHECK(person(def.giver));
        for (const std::string& required : def.prerequisites) CHECK(hub.quests.find(required) != nullptr);
        for (const std::string& next : def.next) CHECK(hub.quests.find(next) != nullptr);
        for (const std::string& other : def.excludes) CHECK(hub.quests.find(other) != nullptr);
        for (const std::string& item : def.reward.items) {
            if (item.starts_with(collection_piece_prefix)) {
                // A piece of a collection: it names one with collect slots.
                const QuestDef* collection = hub.quests.find(item.substr(collection_piece_prefix.size()));
                CHECK(collection != nullptr && !collection->collection.empty());
                continue;
            }
            CHECK(catalog.find(item) != nullptr);
        }
        for (const std::string& slot : def.slots) CHECK(hub.quests.find(slot) != nullptr);
        for (const std::string& item : def.reward.choices) CHECK(catalog.find(item) != nullptr);
        for (size_t si = 0; si < def.steps.size(); ++si) {
            const QuestStep& step = def.steps[si];
            CHECK(!step.text.empty());
            if (!step.planet.empty() && step.planet != planet) continue;  // (that planet's hub checks it)
            // (Aboard an instance: its own hub's, galaxy_test's test_game_instances.)
            if (!QuestBook::instance_of(def, int(si)).empty()) continue;
            // (An escort's Npc is the step's own person, put out by the server.)
            if (!step.npc.empty() && step.kind != QuestStepKind::escort) CHECK(person(step.npc));
            if (step.kind == QuestStepKind::escort) CHECK(!step.look.empty());
            if (step.kind == QuestStepKind::emote) {
                for (const std::string& name : step.spot_names) CHECK(person(name));
            }
            if (step.kind == QuestStepKind::kill) CHECK(known_target(step.target));
            if (step.kind == QuestStepKind::collect || step.kind == QuestStepKind::deliver) {
                CHECK(catalog.find(step.target) != nullptr);
            }
            if (!step.drop_from.empty()) CHECK(known_target(step.drop_from));
            if (!step.gives.empty()) CHECK(catalog.find(step.gives) != nullptr);
            if (!step.skip_to.empty()) CHECK(hub.quests.find(step.skip_to) != nullptr);
            if (step.kind == QuestStepKind::quest) {
                // Another quest or collection, not a repeatable one without a
                // Cooldown (its tidy takes it out of the journal at once).
                const QuestDef* named = hub.quests.find(step.target);
                CHECK(named != nullptr && (!named->repeatable || named->cooldown_hours > 0));
            }
        }
    }
}

void test_tatooine_quests() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "mos_eisley.ini");
    CHECK(hub.quests.quests().size() >= 5);
    CHECK(hub.mission_terminals.size() >= 10);
    bool has_bounty = false, has_artisan = false, has_imperial = false, has_rebel = false;
    int republic = 0, separatist = 0, general = 0;
    for (const net::MissionTerminal& t : hub.mission_terminals) {
        has_bounty |= (t.kind == "bounty");
        has_artisan |= (t.kind == "artisan");
        has_imperial |= (t.kind == "imperial");
        has_rebel |= (t.kind == "rebel");
        republic += t.kind == "republic" ? 1 : 0;  // (admin request 267: every side's)
        separatist += t.kind == "separatist" ? 1 : 0;
        general += t.kind == "general" ? 1 : 0;
    }
    CHECK(has_bounty && has_artisan && has_imperial && has_rebel);
    // Mos Eisley's, Bestine's and Mos Espa's: a dispatch has another town's to go to.
    CHECK(republic >= 2 && separatist >= 2 && general >= 10);
    const QuestDef* stewpot = hub.quests.find("something_for_the_stewpot");
    CHECK(stewpot != nullptr && !stewpot->steps.empty() && stewpot->steps[0].track == "worrt");
    CHECK(hub.spawns.has_value());
    const auto person = [&](const std::string& name) {
        return std::any_of(hub.people.begin(), hub.people.end(), [&](const HubPerson& p) { return p.name == name; });
    };
    // Its services: trainers are people (of the same name) who teach real professions.
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    int trainers = 0, banks = 0, clones = 0, clinics = 0;
    for (const net::Vendor& v : hub.vendors) {
        trainers += v.kind == "trainer";
        banks += v.kind == "bank";
        clones += v.kind == "cloning";
        clinics += v.kind == "clinic";
        if (v.kind != "trainer") continue;
        CHECK(person(v.name));
        CHECK(!v.detail.empty());
        for (size_t at = 0, next = 0; at < v.detail.size(); at = next + 1) {
            next = v.detail.find(',', at);
            if (next == std::string::npos) next = v.detail.size();
            const ProfessionDef* def = professions.find(v.detail.substr(at, next - at));
            CHECK(def != nullptr && def->available && def->chooses());
        }
    }
    CHECK(trainers >= 5 && banks >= 4 && clones >= 1 && clinics >= 1);
    // The opening chain asks for what the services do.
    const QuestDef* opening = hub.quests.find("stranger_in_mos_eisley");
    CHECK(opening != nullptr && std::any_of(opening->steps.begin(), opening->steps.end(), [](const QuestStep& st) {
        return st.kind == QuestStepKind::event && st.target == "bank";
    }));
    // Every quest it loads (its own and the Legacy's on Tatooine) names
    // people, items, enemies and quests that exist.
    check_planet_quests(hub, catalog, "tatooine");
    // The Legacy's part 1 runs from Han's speeder to the choice of side, each
    // hand-off starting the next.
    for (const char* id : {"legacy_1_a_speeder_for_me", "legacy_1_respect", "legacy_1_shipping_out",
                           "legacy_1_starting_the_search_rebel", "legacy_1_starting_the_search_imperial"}) {
        CHECK(hub.quests.find(id) != nullptr);
    }
    const QuestDef* speeder = hub.quests.find("legacy_1_a_speeder_for_me");
    CHECK(speeder != nullptr && speeder->steps.size() == 4 && speeder->steps[0].kind == QuestStepKind::use &&
          !speeder->steps[0].comm.empty() && speeder->next == std::vector<std::string>{"legacy_1_talk_to_pall"});
    if (speeder != nullptr) {
        // Each part is salvaged standing at it (docs/notes.md: the engine wasn't).
        std::vector<QuestProgress> parts = {{speeder->id, 0, 0, false}};
        for (int step = 0; step < 4; ++step) {
            const Vec3 at = speeder->steps[size_t(step)].spots.at(0) + Vec3{1.5, 0, 0};
            CHECK(hub.quests.on_use(parts, speeder->id, 0, at).changed);
            CHECK(parts[0].step == step + 1);
        }
    }
    const QuestDef* shipping = hub.quests.find("legacy_1_shipping_out");
    CHECK(shipping != nullptr && shipping->reward.choices.size() == 7);
    // Jabba's Theme Park: seven of his court in order, Jabba himself last.
    const char* park[] = {"jabba_1_reelo_baruk", "jabba_2_ree_yees", "jabba_3_ephant_mon", "jabba_4_porcellus",
                          "jabba_5_barada", "jabba_6_bib_fortuna", "jabba_7_jabba"};
    for (size_t i = 0; i < std::size(park); ++i) {
        const QuestDef* part = hub.quests.find(park[i]);
        CHECK(part != nullptr && part->level >= 18);
        if (part != nullptr && i > 0) CHECK(part->prerequisites == std::vector<std::string>{park[i - 1]});
    }
    // Part 2: both sides' Starting the Search lead to Tosche Station, and Jem
    // Lavar offers the version for the side the player met.
    for (const char* side : {"legacy_1_starting_the_search_rebel", "legacy_1_starting_the_search_imperial"}) {
        const QuestDef* start = hub.quests.find(side);
        CHECK(start != nullptr && start->next == std::vector<std::string>{"legacy_2_tosche_station"});
    }
    std::vector<QuestProgress> rebel = {{"legacy_1_starting_the_search_rebel", 1, 0, true},
                                        {"legacy_2_darklighter_cache", 4, 0, true}};
    const auto jem = hub.quests.offered_by("Jem Lavar", rebel);
    CHECK(jem.size() == 1 && jem[0]->id == "legacy_2_rebel_spy");
    // The breadcrumb to him, the cache's Next, missed or dropped: the guard
    // the cache was turned in to offers it again, for the side met.
    const auto guard = hub.quests.offered_by("Darklighter Guard", rebel);
    CHECK(guard.size() == 1 && guard[0]->id == "legacy_2_find_jem_lavar_rebel");
    // Watto's errands, one after another, from his slave Arlo (Watto is away:
    // no Toydarian in the Total Experience, admin report 314); the last part
    // lies deep in the Squill cave.
    const char* errands[] = {"legacy_2_go_see_watto", "legacy_2_wattos_bargain", "legacy_2_body_building",
                             "legacy_2_leg_work", "legacy_2_pod_retrieval", "legacy_2_repo_man",
                             "legacy_2_squill_diving"};
    for (size_t i = 1; i < std::size(errands); ++i) {
        const QuestDef* errand = hub.quests.find(errands[i]);
        CHECK(errand != nullptr && errand->giver == "Arlo Venn" &&
              errand->prerequisites == std::vector<std::string>{errands[i - 1]});
    }
    const QuestDef* squill = hub.quests.find("legacy_2_squill_diving");
    CHECK(squill != nullptr && squill->steps[1].spot_heights && squill->reward.choices.size() == 7);
    // Phase 1e: Pod Retrieval's three races, and the clocks on the bomb and the cache.
    const QuestDef* pods = hub.quests.find("legacy_2_pod_retrieval");
    int races = 0;
    for (const QuestStep& step : pods ? pods->steps : std::vector<QuestStep>{}) {
        if (step.kind == QuestStepKind::race) {
            ++races;
            CHECK(step.time > 0 && step.spots.size() >= 8);
        }
    }
    CHECK(races == 3);
    const QuestDef* lars = hub.quests.find("legacy_2_lars_homestead");
    CHECK(lars != nullptr && lars->steps[1].time == 300 && lars->steps[2].timed &&
          QuestBook::timer_start(*lars, 2) == 1);
    // Out of time, back to Zef (not a fresh clock, and its ambush, every five minutes).
    CHECK(lars != nullptr && lars->steps[1].timeout_step == 0);
    // Dropped, Zef offers it again (QuestBook::regiver).
    CHECK(hub.quests.regiver("legacy_2_lars_homestead") == "Zef Ando");
    // ... and when it goes off, womp rats of a kind the planet has.
    CHECK(lars != nullptr && lars->steps[1].timeout_ambush == (QuestAmbush{"greater_desert_womp_rat", 10, 1}) &&
          std::any_of(hub.spawns->creatures.begin(), hub.spawns->creatures.end(),
                      [](const CreatureArchetype& c) { return c.id == "greater_desert_womp_rat"; }));
    const QuestDef* cache = hub.quests.find("legacy_2_darklighter_cache");
    CHECK(cache != nullptr && cache->steps[1].time == 900 && QuestBook::timer_start(*cache, 2) == 1 &&
          QuestBook::timer_start(*cache, 3) == -1);
    // Out of time (or dead) in the cave, back to the guard outside it, the
    // clock stopped till he's talked to again (bug report 169).
    CHECK(cache != nullptr && QuestBook::timeout_step(*cache, 1) == 0 && QuestBook::death_step(*cache, 2) == 0);
    // ... and the items used on someone: the chip on the load lifter, the datadisc on the droids.
    const QuestDef* remodeling = hub.quests.find("legacy_2_remodeling");
    CHECK(remodeling != nullptr && remodeling->steps[1].kind == QuestStepKind::apply &&
          remodeling->steps[1].npc == "Binary Load Lifter" && remodeling->steps[1].consume);
    const QuestDef* ground = hub.quests.find("legacy_2_runaways_ground");
    CHECK(ground != nullptr && ground->grants == std::vector<std::string>{"quest_legacy_runaway_datadisc"} &&
          ground->steps[0].kind == QuestStepKind::apply && ground->steps[0].on == "runaway_droid" &&
          ground->steps[0].defeats && catalog.find("quest_legacy_runaway_datadisc") != nullptr);
    // EV-9D9: the head needs Jabba's trust (his theme park, or a pilot's
    // Honored standing); Runaways' space battle can be skipped for its
    // ground version, and both hand the droid to Arlo in Watto's shop.
    const QuestDef* head = hub.quests.find("legacy_2_tracking_the_head");
    CHECK(head != nullptr && head->any_quests == std::vector<std::string>{"jabba_7_jabba"} &&
          (head->any_standing == std::vector<QuestStanding>{{"group:jabba", 9000}}));
    const QuestDef* space = hub.quests.find("legacy_2_runaways_space");
    CHECK(space != nullptr && space->steps[0].kind == QuestStepKind::battle &&
          space->steps[0].skip_to == "legacy_2_runaways_ground");
    for (const char* run : {"legacy_2_runaways_space", "legacy_2_runaways_ground"}) {
        const QuestDef* runaways = hub.quests.find(run);
        CHECK(runaways != nullptr && runaways->next == std::vector<std::string>{"legacy_2_putting_it_together"});
    }
    std::vector<QuestProgress> runner = {{"legacy_2_remodeling", 5, 0, true}};
    hub.quests.accept(runner, *space);
    CHECK(hub.quests.skip(runner, "legacy_2_runaways_space").changed && runner.back().id == "legacy_2_runaways_ground");
    const QuestDef* barada = hub.quests.find("jabba_5_barada");
    CHECK(barada != nullptr && barada->steps[0].kind == QuestStepKind::use && barada->steps[0].spot_heights);
    const ItemDef* ledger = catalog.find("quest_valarian_ledger");
    CHECK(ledger != nullptr && ledger->kind == ItemKind::quest && ledger->sell_value == 0);

    QuestBook book = hub.quests;
    book.set_world(&*hub.spawns, *hub.spawn);
    const auto missions = book.missions(1234, {});
    CHECK(missions.size() == 6);
    for (const QuestDef* m : missions) CHECK(m->reward.credits > 0 && !m->summary.empty());
    // A quest's own camps (Missions = no: Durr Roddack, Viagon Shinn) are
    // never a mission's, in any ten minutes.
    for (int window = 0; window < 40; ++window) {
        for (const QuestDef* m : book.missions(600.0 * window, {}, 6)) {
            if (!m->id.starts_with("mission:camp:")) continue;
            const size_t index = std::stoul(m->id.substr(13));
            CHECK(index < hub.spawns->camps.size() && hub.spawns->camps[index].missions);
        }
    }
    // Part 1's side chains: the mayor's choice rules out the other two.
    std::vector<QuestProgress> chose = {{"legacy_1_bibs_offer", 1, 0, true}, {"legacy_1_if_it_helps", 1, 0, true}};
    CHECK(hub.quests.offered_by("Mayor Mikdanyell Guh'rantt", chose).size() == 3);
    hub.quests.accept(chose, *hub.quests.find("legacy_1_wild_vermin"));
    CHECK(hub.quests.offered_by("Mayor Mikdanyell Guh'rantt", chose).empty());
    // Bib's Offer's three answers: Vourk offers Short Walk, If It Helps,
    // Find Trehla and a pilot trainer (one of three); Trehla's The First Step
    // and the pilot trainers come back by Go Speak with Vourk, as the
    // mayor's chains do.
    std::vector<QuestProgress> offered = {{"legacy_1_bibs_offer", 1, 0, true}};
    CHECK(hub.quests.offered_by("Vourk ver'Zemp", offered).size() == 6);
    hub.quests.accept(offered, *hub.quests.find("legacy_1_find_rebel_pilot_trainer"));
    CHECK(hub.quests.offered_by("Vourk ver'Zemp", offered).size() == 3);  // (the other two trainers ruled out)
    for (const char* id : {"legacy_1_the_first_step", "legacy_1_find_smuggler_pilot_trainer",
                           "legacy_1_find_rebel_pilot_trainer", "legacy_1_find_imperial_pilot_trainer",
                           "legacy_1_animal_control_report", "legacy_1_hoodlums_report",
                           "legacy_1_tusken_infestation_warriors"}) {
        const QuestDef* def = hub.quests.find(id);
        CHECK(def != nullptr && def->next == std::vector<std::string>{"legacy_1_go_speak_with_vourk"});
    }
    const QuestDef* first_step = hub.quests.find("legacy_1_the_first_step");
    CHECK(first_step != nullptr && first_step->giver == "Trehla Keelo" && first_step->reward.credits == 1000 &&
          first_step->steps.size() == 6 && first_step->steps[2].target == "open" &&
          first_step->steps[2].detail == "bazaar");  // (browsing the terminal is enough)
    for (const char* trainer : {"Dravis", "Commander Da'la Socuna", "Lt. Akal Colzet"}) {
        CHECK(std::any_of(hub.people.begin(), hub.people.end(), [&](const HubPerson& p) { return p.name == trainer; }));
    }
    const QuestDef* census = hub.quests.find("legacy_1_the_census");
    CHECK(census != nullptr && census->steps.size() == 6);  // the wiki's five areas, then Entha
    // Shock Rods: three objects in any order; the Sarlacc eats five livers.
    const QuestDef* rods = hub.quests.find("legacy_2_shock_rods");
    CHECK(rods != nullptr && rods->steps[0].spots.size() == 3 && rods->steps[0].count == 3 &&
          QuestBook::object_name(rods->steps[0], 2) == "Sarlacc Bait Drum" &&
          QuestBook::object_needs(rods->steps[0], 2).second == 5 && rods->steps[0].drop_from == "jundland_eopie");
    // Its drum stands well off the Pit of Carkoon (-6174 -3361), not on the
    // Sarlacc the Zicx Bug Bomb takes its bile from (admin report 391).
    if (rods != nullptr && rods->steps[0].spots.size() == 3) {
        const Vec3 drum = rods->steps[0].spots[2];
        CHECK(std::hypot(drum.x - 6174, drum.z + 3361) > 60);
    }
    // Another ten minutes, another set (most likely: 22 lairs and camps).
    const auto later = book.missions(1234 + 600, {});
    CHECK(later.size() == 6);
}

void test_server_quest() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_quest_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};

    QuestBook book;
    {
        QuestDef def;
        def.id = "rats";
        def.title = "Rats";
        def.giver = "Hunter";
        def.summary = "Kill two rats and bring me a ledger.";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "womp_rat";
        kill.count = 2;
        kill.text = "Kill womp rats";
        QuestStep collect;
        collect.kind = QuestStepKind::collect;
        collect.target = "quest_valarian_ledger";
        collect.drop_from = "womp_rat";
        collect.text = "Find the ledger";
        QuestStep deliver;
        deliver.kind = QuestStepKind::deliver;
        deliver.target = "quest_valarian_ledger";
        deliver.npc = "Hunter";
        deliver.text = "Bring it back";
        def.steps = {kill, collect, deliver};
        def.reward.credits = 250;
        def.reward.experience = 40;
        def.reward.items = {"supply_bacta_stim"};
        book.add(def);
    }
    WorldSpawns spawns;
    spawns.creatures.push_back({.id = "womp_rat", .name = "Lesser Womp Rat", .tier = 1, .xp_reward = 30});
    spawns.lairs.push_back({"womp_rat", {0, 0, 500}, 25, 4});
    book.set_world(&spawns, {0, 0, 0});

    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        const uint32_t hunter = server.add_npc("Hunter", {3, 0, 0}, 0, 1);
        server.set_quests(&book, {{hunter, "Hunter", {3, 0, 0}, true}}, {{"Mission Terminal", {0, 0, 3}, 3}});
        // Two towns: the hunter's, and one by the lair (city reputation).
        server.set_towns({{"home", "Home", {0, 0, 0}, 100}, {"far", "Far", {0, 0, 650}, 100}});
        CHECK(server.town_at({0, 0, 500}) && server.town_at({0, 0, 500})->id == "far");
        CHECK(server.town_at({3, 0, 0}) && server.town_at({3, 0, 0})->id == "home");
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Questor"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(client.quest_npcs().size() == 1 && client.quest_npcs()[0].giver);
        CHECK(client.mission_terminals().size() == 1);
        const int64_t credits = client.player_status().credits;
        const size_t items = client.items().size();

        // Talk to the hunter: his offer arrives.
        const uint16_t serial = client.quests().offer_serial;
        client.talk_to(hunter);
        run(0.3);
        CHECK(client.quests().offer_serial != serial);
        CHECK(client.quests().offer_source == "Hunter");
        CHECK(client.quests().offers.size() == 1 && client.quests().offers[0].steps.size() == 3);
        // Accepting what wasn't offered does nothing; what was, takes it.
        client.accept_quest("mission:lair:0");
        client.accept_quest("rats");
        run(0.3);
        CHECK(client.quests().active.size() == 1);
        CHECK(client.quests().active.size() == 1 && client.quests().active[0].needed == 2 &&
              client.quests().active[0].steps.size() == 1);

        // Two kills, then the ledger drops on the next.
        server.quest_kill(client.entity_id(), {"womp_rat", "", false}, {10, 0, 10});
        run(0.2);
        CHECK(client.quests().active.size() == 1 && client.quests().active[0].count == 1);
        server.quest_kill(client.entity_id(), {"womp_rat", "", false}, {10, 0, 10});
        server.quest_kill(client.entity_id(), {"womp_rat", "", false}, {10, 0, 10});
        run(0.8);
        CHECK(client.items().size() == items + 1);
        CHECK(client.quests().active.size() == 1 && client.quests().active[0].step == 2);
        CHECK(client.quests().active.size() == 1 && client.quests().active[0].has_waypoint);  // the hunter

        // Hand it over: the ledger goes, the reward comes.
        client.talk_to(hunter);
        run(0.3);
        CHECK(client.quests().active.empty());
        CHECK(client.quests().offer_note == "__completed__");
        CHECK(client.quests().completed.size() == 1 && client.quests().completed[0] == "Rats");
        CHECK(client.player_status().credits == credits + 250);
        // ... and standing with the giver's town, saved.
        CHECK(client.reputation().contains("town:home") &&
              client.reputation().at("town:home") == quest_town_reputation(1, false));
        CHECK(!client.reputation().contains("town:far"));
        CHECK(store.list_reputation(client.character_id())["town:home"] == quest_town_reputation(1, false));
        CHECK(client.items().size() == items + 1);  // the stim, not the ledger
        CHECK(std::none_of(client.items().begin(), client.items().end(),
                           [](const ItemInstance& i) { return i.def_id == "quest_valarian_ledger"; }));

        // The mission terminal: offers, then one taken.
        client.use_mission_terminal(0);
        run(0.3);
        CHECK(client.quests().offer_source == "Mission Terminal");
        CHECK(client.quests().offers.size() == 1 && client.quests().offers[0].mission);
        client.accept_quest("mission:lair:0");
        run(0.3);
        CHECK(client.quests().active.size() == 1 && client.quests().active[0].has_waypoint);
        client.disconnect();
        run(0.1);
    }
    {
        SqliteCharacterStore store(db_path);
        const auto saved = store.find_by_name("Questor");
        CHECK(saved.has_value());
        const auto journal = saved ? store.list_quests(saved->id) : std::vector<QuestProgress>{};
        CHECK(journal.size() == 2);
        CHECK(journal.size() == 2 && journal[0].id == "rats" && journal[0].done);
        CHECK(journal.size() == 2 && journal[1].id == "mission:lair:0" && !journal[1].done);
    }
    std::filesystem::remove(db_path);
}

// The Legacy's needs (docs/LEGACY.md, phase 1a): quests across planets,
// branches that rule each other out, comms when a step starts, quest files
// from a folder, and finished quests kept on planets that don't know them.
void test_legacy_book() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_legacy_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream a(dir / "a_tatooine.ini");
        a << "[quest]\nId = search_rebel\nTitle = Starting the Search\nGiver = Reimos\nPlanet = tatooine\n"
             "Excludes = search_imperial\nNext = to_naboo\n"
             "[step]\nKind = talk_to\nNpc = Captain Bastra\nCommFrom = Jabba\nComm = Find the head.\n"
             "[quest]\nId = search_imperial\nTitle = Starting the Search\nGiver = Reimos\nPlanet = tatooine\n"
             "[step]\nKind = talk_to\nNpc = Commander Barrezz\n";
        std::ofstream b(dir / "b_naboo.ini");
        b << "[quest]\nId = to_naboo\nTitle = To Naboo\nPlanet = tatooine\nRequires = search_rebel\n"
             "[step]\nKind = go_to\nPosition = 10 0\nRadius = 5\nText = Leave Tatooine\n"
             "[step]\nKind = talk_to\nNpc = Tchorshel\nPlanet = Naboo\nCommFrom = Panaka\nComm = Come to Kaadara.\n"
             "[step]\nKind = kill\nTarget = skaak\nCount = 1\nPlanet = naboo\n";
        std::ofstream ignored(dir / "notes.txt");
        ignored << "not a quest file";
    }
    QuestBook tatooine;
    tatooine.load(dir);
    tatooine.set_planet("Tatooine");
    QuestBook naboo;
    naboo.load(dir);
    naboo.set_planet("naboo");
    CHECK(tatooine.quests().size() == 3 && naboo.quests().size() == 3);
    CHECK(normalize_planet("Yavin 4") == "yavin4");
    const QuestDef* to_naboo = naboo.find("to_naboo");
    CHECK(to_naboo != nullptr && to_naboo->steps[0].planet == "tatooine" && to_naboo->steps[1].planet == "naboo");
    CHECK(to_naboo != nullptr && to_naboo->steps[1].comm_from == "Panaka");

    // Givers are only looked for on their own planet.
    // (Captain Bastra: to_naboo's regiver, the one search_rebel ends with.)
    CHECK((tatooine.givers() == std::vector<std::string>{"Reimos", "Captain Bastra"}));
    CHECK(naboo.givers().empty());

    // A branch: taking one rules the other out, both ways, and isn't work left.
    std::vector<QuestProgress> journal;
    CHECK(tatooine.offered_by("Reimos", journal).size() == 2);
    QuestEffects took = tatooine.accept(journal, *tatooine.find("search_rebel"));
    CHECK(took.comms.size() == 1 && took.comms[0].from == "Jabba" && took.comms[0].text == "Find the head.");
    CHECK(tatooine.offered_by("Reimos", journal).empty());
    CHECK(!tatooine.can_accept(*tatooine.find("search_imperial"), journal));
    tatooine.on_talk(journal, "Captain Bastra", {});
    CHECK(journal[0].done);
    CHECK(!tatooine.has_work_left("Reimos", journal));  // the Imperial branch isn't owed
    CHECK(tatooine.why_none("Reimos", journal) == "Reimos has no more work for you.");

    // The chain's next quest; its steps only advance on their planet.
    CHECK(tatooine.can_accept(*to_naboo, journal));
    tatooine.accept(journal, *tatooine.find("to_naboo"));
    CHECK(naboo.on_position(journal, {-10, 0, 0}).changed == false);  // Tatooine's spot, but on Naboo
    QuestEffects left = tatooine.on_position(journal, {-10, 0, 0});
    CHECK(journal[1].step == 1);
    CHECK(left.comms.size() == 1 && left.comms[0].from == "Panaka");  // the step that started calls
    CHECK(!tatooine.on_talk(journal, "Tchorshel", {}).changed);  // a namesake on Tatooine doesn't count
    CHECK(naboo.on_talk(journal, "Tchorshel", {}).changed && journal[1].step == 2);
    CHECK(!tatooine.on_kill(journal, {"skaak", "", false}, {}, {}).changed);
    CHECK(naboo.on_kill(journal, {"skaak", "", false}, {}, {}).changed && journal[1].done);

    // A finished quest a planet doesn't know is kept there (it was erased).
    QuestBook elsewhere;
    QuestDef other = hunt_quest();
    elsewhere.add(other);
    std::vector<QuestProgress> kept = {{"search_rebel", 1, 0, true}, {"mission:lair:1", 2, 0, true}};
    elsewhere.on_event(kept, "bank");
    CHECK(kept.size() == 1 && kept[0].id == "search_rebel");

    // Lairs grow for this planet's kill steps only.
    WorldSpawns spawns;
    spawns.creatures.push_back({.id = "skaak", .name = "Skaak"});
    spawns.lairs.push_back({"skaak", {0, 0, 0}, 20, 0});
    tatooine.fit_spawns(spawns);
    CHECK(spawns.lairs[0].count == 0);
    naboo.fit_spawns(spawns);
    CHECK(spawns.lairs[0].count == 1);
    std::filesystem::remove_all(dir);
}

// Legacy phase 1b: use steps (quest objects), each object once, in reach.
void test_use_steps() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_use_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = crates\nTitle = Crates\nPlanet = tatooine\n"
        "[step]\nKind = use\nObject = Supply Crate\nTemplate = object/tangible/container/shared_crate.iff\n"
        "Gives = datadisk\nCount = 2\nPosition = 10 0\nPosition = 20 0\nPosition = 30 0\n"
        "[step]\nKind = use\nObject = Bomb\nPosition = 0 50 -12\nRadius = 4\n");
    book.set_planet("tatooine");
    const QuestDef* def = book.find("crates");
    CHECK(def != nullptr && def->steps[0].kind == QuestStepKind::use && def->steps[0].spots.size() == 3);
    CHECK(def != nullptr && def->steps[0].count == 2 && def->steps[0].radius == 3 && !def->steps[0].spot_heights);
    CHECK(def != nullptr && def->steps[0].spots[1].x == -20 && def->steps[0].look.ends_with("shared_crate.iff"));
    CHECK(def != nullptr && def->steps[1].spot_heights && def->steps[1].spots[0].y == -12 && def->steps[1].radius == 4);
    if (def == nullptr) return;

    std::vector<QuestProgress> journal;
    book.accept(journal, *def);
    CHECK(!book.on_use(journal, "crates", 0, {-15, 0, 0}).changed);  // 5 m away: out of reach
    CHECK(!book.on_use(journal, "crates", 3, {-10, 0, 0}).changed);  // no such object
    CHECK(!book.on_use(journal, "other", 0, {-10, 0, 0}).changed);
    QuestEffects first = book.on_use(journal, "crates", 0, {-11, 0, 1});
    CHECK(first.changed && first.grant == std::vector<std::string>{"datadisk"} && journal[0].step == 0);
    CHECK(QuestBook::objects_used(journal[0].count) == 1 && QuestBook::object_used(journal[0].count, 0));
    CHECK(!book.on_use(journal, "crates", 0, {-10, 0, 0}).changed);  // each once
    QuestEffects second = book.on_use(journal, "crates", 2, {-30, 0, 0});
    CHECK(second.changed && journal[0].step == 1 && journal[0].count == 0);  // 2 of 3 is enough
    // An object with a height: a floor above or below it is out of reach.
    CHECK(!book.on_use(journal, "crates", 0, {0, 0, 50}).changed);
    CHECK(!book.on_use(journal, "crates", 0, {0, -25, 50}).changed);  // a floor further down
    CHECK(book.on_use(journal, "crates", 0, {0, -11, 50}).completed == std::vector<std::string>{"crates"});

    // On another planet nothing is used.
    QuestBook naboo = load(
        "[quest]\nId = far\nTitle = Far\nPlanet = naboo\n[step]\nKind = use\nObject = Panel\nPosition = 0 0\n");
    naboo.set_planet("tatooine");
    std::vector<QuestProgress> far;
    naboo.accept(far, *naboo.find("far"));
    CHECK(!naboo.on_use(far, "far", 0, {0, 0, 0}).changed);

    // Malformed use steps.
    const auto fails = [&](const std::string& text) {
        try {
            load("[quest]\nId = bad\nTitle = Bad\n[step]\nKind = use\n" + text);
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    CHECK(fails("Object = Panel\n"));                                   // no Position
    CHECK(fails("Position = 1 2\n"));                                   // no Object
    CHECK(fails("Object = Panel\nPosition = 1 2\nPosition = 1 2 3\n"));  // a height on only one

    // Different objects in any order (the Legacy's Shock Rods): the third
    // needs five livers, which eopies drop while it still wants them.
    QuestBook rods = load(
        "[quest]\nId = rods\nTitle = Rods\nPlanet = tatooine\n[step]\nKind = use\nText = Gather\n"
        "Object = Bone\nTemplate = bone.iff\nPosition = 10 0\nObject = Bag\nTemplate = bag.iff\nPosition = 20 0\n"
        "Object = Pit\nTemplate = pit.iff\nPosition = 30 0\nNeeds = 3 liver 5\nDropFrom = eopie\n"
        "[step]\nKind = go_to\nPosition = 0 0\n");
    rods.set_planet("tatooine");
    const QuestDef* rod = rods.find("rods");
    CHECK(rod != nullptr && rod->steps[0].count == 3 && QuestBook::object_name(rod->steps[0], 1) == "Bag" &&
          QuestBook::object_look(rod->steps[0], 2) == "pit.iff" &&
          (QuestBook::object_needs(rod->steps[0], 2) == std::pair<std::string, int>{"liver", 5}) &&
          QuestBook::object_needs(rod->steps[0], 0).first.empty());
    if (rod != nullptr) {
        std::vector<QuestProgress> gather;
        rods.accept(gather, *rod);
        int livers = 0;
        const auto held = [&](std::string_view item) { return item == "liver" ? livers : 0; };
        const auto drop = [&] { return rods.on_kill(gather, KillTags{"eopie"}, {0, 0, 500}, held).grant; };
        CHECK(drop() == std::vector<std::string>{"liver"});  // every one, while it's wanted
        CHECK(!rods.on_use(gather, "rods", 2, {-30, 0, 0}, held).changed);  // the pit wants its livers
        CHECK(rods.on_use(gather, "rods", 1, {-20, 0, 0}, held).changed);   // the bag first
        livers = 5;
        CHECK(drop().empty());                                       // enough: no more drops
        const QuestEffects fed = rods.on_use(gather, "rods", 2, {-30, 0, 0}, held);
        CHECK(fed.changed && fed.take == (std::vector<std::pair<std::string, int>>{{"liver", 5}}) &&
              gather[0].step == 0);
        livers = 0;
        CHECK(drop().empty());  // fed: none wanted
        CHECK(rods.on_use(gather, "rods", 0, {-10, 0, 0}, held).changed && gather[0].step == 1);
    }
    CHECK(fails("Object = A\nObject = B\nPosition = 1 2\nPosition = 3 4\nPosition = 5 6\n"));  // 2 names, 3 spots
    CHECK(fails("Object = A\nPosition = 1 2\nNeeds = 2 liver 5\n"));                         // no object 2
    CHECK(fails("Object = A\nPosition = 1 2\nDropFrom = eopie\n"));                          // drops for nothing
    std::filesystem::remove_all(dir);
}

// Legacy 1c: a choice of rewards; the quest is done when one is chosen.
// docs/DUNGEONS.md, D1: a person hands something over as a talk_to or
// deliver step is done (Gives: G12-4J's cure, Haldo's battery), and a
// quest's ClearsZone (the bunker's vents) parses as minutes and a name.
void test_people_give() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_give_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "q.ini")
        << "[quest]\nId = cure\nTitle = Cure\nPlanet = endor\nClearsZone = 60 the Death Watch mine\n"
           "[step]\nKind = talk_to\nNpc = G12-4J\nGives = dwb_alum_cure\n"
           "[step]\nKind = deliver\nNpc = Haldo\nTarget = dwb_alum_cure\nGives = dwb_drill_battery\n"
           "[step]\nKind = talk_to\nNpc = Japer\n";
    QuestBook book;
    book.load(dir / "q.ini");
    book.set_planet("endor");
    const QuestDef* def = book.find("cure");
    CHECK(def != nullptr && def->reward.clears_zone == "the Death Watch mine" && def->reward.clears_minutes == 60);
    if (def == nullptr) return;
    std::vector<QuestProgress> journal;
    book.accept(journal, *def);
    int cures = 0;
    const auto held = [&](const std::string& item) { return item == "dwb_alum_cure" ? cures : 0; };
    const QuestEffects droid = book.on_talk(journal, "G12-4J", held);
    CHECK(droid.given == std::vector<std::string>{"dwb_alum_cure"} && journal[0].step == 1);
    cures = 1;
    const QuestEffects haldo = book.on_talk(journal, "Haldo", held);
    CHECK(haldo.given == std::vector<std::string>{"dwb_drill_battery"} && haldo.take.size() == 1 && journal[0].step == 2);
    const QuestEffects japer = book.on_talk(journal, "Japer", held);
    CHECK(japer.given.empty() && japer.completed == std::vector<std::string>{"cure"});
    // Malformed ClearsZone: no minutes, no name.
    for (const char* bad : {"ClearsZone = the mine\n", "ClearsZone = 60\n"}) {
        std::ofstream(dir / "q.ini") << "[quest]\nId = bad\nTitle = Bad\n" << bad << "[step]\nKind = talk_to\nNpc = A\n";
        bool threw = false;
        try {
            QuestBook b;
            b.load(dir / "q.ini");
        } catch (const std::runtime_error&) {
            threw = true;
        }
        CHECK(threw);
    }
}

// The Force's call (docs/JEDI.md, J4): CallsAt names the levels that bring a
// quest over the comm; The Call itself, at the Dantooine ruins, and its
// Keeper, who trains the Force there.
void test_force_call() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_call_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& calls) {
        std::ofstream(dir / "q.ini") << "[quest]\nId = call\nTitle = Call\nCallsAt = " << calls
                                     << "\n[step]\nKind = talk_to\nNpc = A\n";
        QuestBook book;
        book.load(dir / "q.ini");
        return book.find("call") ? book.find("call")->calls : std::vector<std::pair<std::string, int>>{};
    };
    CHECK((load("unarmored 100, melee 100") ==
           std::vector<std::pair<std::string, int>>{{"unarmored", 100}, {"melee", 100}}));
    {
        std::ofstream(dir / "q.ini") << "[quest]\nId = call\nTitle = Call\nCallsAt = any 2 at 100\n"
                                     << "[step]\nKind = talk_to\nNpc = A\n";
        QuestBook any;
        any.load(dir / "q.ini");
        CHECK(any.find("call") && any.find("call")->calls.empty() &&
              (any.find("call")->calls_any == std::pair<int, int>{2, 100}));
    }
    for (const char* bad : {"melee", "melee 101", "melee 0", "melee x", "any 2", "any 0 at 100", "any 2 at 101",
                            "any 2 to 100", "any two at 100", "any 2 at 100 x"}) {
        bool threw = false;
        try {
            load(bad);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        CHECK(threw);
    }
    std::filesystem::remove_all(dir);

    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "jedi" / "quests" / "force_awakening.ini");
    const QuestDef* call = book.find("force_awakening");
    CHECK(call != nullptr);
    if (call == nullptr) return;
    CHECK(call->calls.empty() && (call->calls_any == std::pair<int, int>{2, 100}));
    CHECK(call->planet == "dantooine" && call->done_from == "Keeper Orren Vaal" && call->steps.size() == 5);
    CHECK(call->steps[0].kind == QuestStepKind::go_to && call->steps[1].kind == QuestStepKind::use &&
          call->steps[2].kind == QuestStepKind::kill && call->steps[3].kind == QuestStepKind::use &&
          call->steps[4].kind == QuestStepKind::talk_to && call->steps[4].npc == "Keeper Orren Vaal");
    // Every planet's hub has it (the call comes wherever the levels are
    // reached); Dantooine's has the Keeper, who trains the Force.
    const HubConfig dantooine = load_hub(repo_root() / "game" / "hubs" / "dantooine_imperial_outpost.ini");
    CHECK(dantooine.quests.find("force_awakening") != nullptr);
    CHECK(std::any_of(dantooine.vendors.begin(), dantooine.vendors.end(), [](const net::Vendor& v) {
        return v.name == "Keeper Orren Vaal" && v.kind == "trainer" && v.detail == "force";
    }));
    CHECK(load_hub(repo_root() / "game" / "hubs" / "mos_eisley.ini").quests.find("force_awakening") != nullptr);
}

void test_reward_choice() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_choice_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = pick\nTitle = Pick One\nGiver = Vourk\nCredits = 50\nItem = stim\n"
        "Choice = rifle\nChoice = pistol\nChoice = carbine\n"
        "[step]\nKind = talk_to\nNpc = Vourk\n"
        "[quest]\nId = after\nTitle = After\nGiver = Vourk\nRequires = pick\n[step]\nKind = talk_to\nNpc = Vourk\n");
    const QuestDef* def = book.find("pick");
    CHECK(def != nullptr && def->reward.choices == std::vector<std::string>({"rifle", "pistol", "carbine"}));
    CHECK(def != nullptr && def->reward.items == std::vector<std::string>{"stim"});
    if (def == nullptr) return;
    std::vector<QuestProgress> journal;
    book.accept(journal, *def);
    QuestEffects talked = book.on_talk(journal, "Vourk", {});
    CHECK(talked.changed && talked.completed.empty() && !journal[0].done && QuestBook::choosing(journal[0], *def));
    CHECK(!talked.notes.empty() && talked.notes.back().text.find("choose your reward") != std::string::npos);
    CHECK(book.offered_by("Vourk", journal).empty());  // After waits on it
    CHECK(!book.choose(journal, "pick", 3).changed);   // no such choice
    CHECK(!book.choose(journal, "after", 0).changed);
    QuestEffects chose = book.choose(journal, "pick", 1);
    CHECK(chose.changed && journal[0].done && chose.completed == std::vector<std::string>{"pick"});
    CHECK(chose.chosen.size() == 1 && chose.chosen[0].first == "pick" && chose.chosen[0].second == "pistol");
    CHECK(!book.choose(journal, "pick", 0).changed);  // once
    CHECK(book.offered_by("Vourk", journal).size() == 1);

    bool threw = false;
    try {
        load("[quest]\nId = one\nTitle = One\nChoice = rifle\n[step]\nKind = talk_to\nNpc = Vourk\n");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);  // a choice of one isn't a choice
    std::filesystem::remove_all(dir);
}

// Legacy 1d: battle steps, fought or skipped (to the ground version).
void test_battle_steps() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_battle_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = runaways_space\nTitle = Runaways (space)\nExcludes = runaways_ground\n"
        "[step]\nKind = battle\nWin = yes\nSkipTo = runaways_ground\nText = Catch the runaways\n"
        "[step]\nKind = talk_to\nNpc = Vourk\n"
        "[quest]\nId = runaways_ground\nTitle = Runaways (ground)\n[step]\nKind = talk_to\nNpc = Vourk\n"
        "[quest]\nId = drill\nTitle = Drill\n[step]\nKind = battle\nBattle = ground\nCount = 2\n");
    const QuestDef* space = book.find("runaways_space");
    CHECK(space != nullptr && space->steps[0].kind == QuestStepKind::battle && space->steps[0].target == "space");
    CHECK(space != nullptr && space->steps[0].win && space->steps[0].skip_to == "runaways_ground");
    CHECK(book.find("drill") != nullptr && book.find("drill")->steps[0].target == "ground" &&
          !book.find("drill")->steps[0].win);
    if (space == nullptr) return;

    std::vector<QuestProgress> journal;
    book.accept(journal, *space);
    CHECK(!book.on_battle(journal, false, true).changed);  // a ground battle
    CHECK(!book.on_battle(journal, true, false).changed);  // lost: only a win counts
    CHECK(book.on_battle(journal, true, true).changed && journal[0].step == 1);
    CHECK(!book.skip(journal, "runaways_space").changed);  // not on the battle any more

    // Skipping takes the ground version in its place, though they exclude each other.
    journal.clear();
    book.accept(journal, *space);
    QuestEffects skipped = book.skip(journal, "runaways_space");
    CHECK(skipped.changed && journal.size() == 1 && journal[0].id == "runaways_ground" && journal[0].step == 0);
    CHECK(!skipped.notes.empty() && skipped.notes[0].text.find("skipped") != std::string::npos);

    // Without a SkipTo the step just passes; two ground battles, one at a time.
    journal.clear();
    book.accept(journal, *book.find("drill"));
    CHECK(book.on_battle(journal, false, false).changed && journal[0].count == 1 && !journal[0].done);
    CHECK(book.skip(journal, "drill").completed == std::vector<std::string>{"drill"});

    bool threw = false;
    try {
        load("[quest]\nId = air\nTitle = Air\n[step]\nKind = battle\nBattle = air\n");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    std::filesystem::remove_all(dir);
}

// Next = through a server: completing a quest starts the next one by itself,
// with its comm.
void test_server_chain() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef first;
        first.id = "short_walk";
        first.title = "Short Walk";
        first.giver = "Vourk";
        first.next = {"respect"};
        first.done_text = "Good. Now go and earn some respect.";
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Vourk";
        first.steps = {talk};
        book.add(first);
        QuestDef second;
        second.id = "respect";
        second.title = "Respect";
        second.prerequisites = {"short_walk"};
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "swooper";
        kill.text = "Kill swoopers";
        kill.comm_from = "Bib Fortuna";
        kill.comm = "You work for Jabba now.";
        second.steps = {kill};
        book.add(second);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Chainer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    CHECK(client.quests().offers.size() == 1 && client.quests().offers[0].id == "short_walk");
    client.accept_quest("short_walk");
    run(0.3);
    client.talk_to(vourk);  // completes it: Respect starts by itself
    run(0.3);
    CHECK(client.quests().active.size() == 1 && client.quests().active[0].id == "respect");
    CHECK(client.quests().completed.size() == 1);
    CHECK(client.player_status().notice.find("Short Walk") != std::string::npos ||
          client.player_status().notice.find("Respect") != std::string::npos);
    const auto journal = server.quests_of(client.entity_id());
    CHECK(journal != nullptr && journal->size() == 2 && journal->at(1).id == "respect" && !journal->at(1).done);
    // Short Walk's last words (from its giver: no step spoke over the comm),
    // then Respect's comm, reach the comm window, once.
    const auto comms = client.take_comms();
    CHECK(comms.size() == 2 && comms[0].from == "Vourk" && comms[0].quest_id == "short_walk" &&
          comms[0].text == "Good. Now go and earn some respect.");
    CHECK(comms.size() == 2 && comms[1].from == "Bib Fortuna" && comms[1].text == "You work for Jabba now." &&
          comms[1].quest_id == "respect");
    run(0.3);
    CHECK(client.take_comms().empty());
    client.disconnect();
    run(0.1);
}

// Where a quest object stands (quest_object_floor, what the client draws it
// on): admin report 390, the owner: "thing is up in the sky". The Shock
// Rods' Sarlacc drum stood on the pit's unseen rim floor, 21 m over the sand,
// the client having cast down from over the player as they came over a dune.
// Without a height: on the terrain, or a floor a little over it, never one
// higher up; with one, on the floor at or below it.
void test_quest_object_floor() {
    Heightfield sand{201, 2.0, -200, -200, std::vector<float>(201 * 201, 20.0f)};
    World world{sand};
    BuildingCollision built;
    const auto square = [&](double x0, double x1, double z0, double z1, double y) {
        built.floors.push_back({{x0, y, z0}, {x0, y, z1}, {x1, y, z1}});
        built.floors.push_back({{x0, y, z0}, {x1, y, z1}, {x1, y, z0}});
    };
    square(-20, 20, -20, 20, 41);   // the pit's rim floor, nothing drawn on it, 21 m up
    square(40, 60, -10, 10, 21);    // a porch 1 m over the sand
    square(80, 100, -10, 10, 28);   // a house's upper storey, 8 m up
    square(80, 100, -10, 10, 20.5); // and its ground floor
    square(120, 130, -5, 5, 21.5);  // a ledge inside a model (a moisture harvester's),
    square(120, 130, -5, 5, 22.4);  // its top 0.9 m over it
    world.add_building(built, {});
    const Vec3 drum = quest_object_floor(world, {10, 0, 5}, false);
    CHECK(std::abs(drum.y - 20) < 0.01 && drum.x == 10 && drum.z == 5);  // on the sand, under the rim
    CHECK(std::abs(quest_object_floor(world, {50, 0, 0}, false).y - 21) < 0.01);   // on the porch
    CHECK(std::abs(quest_object_floor(world, {90, 0, 0}, false).y - 20.5) < 0.01); // the ground floor, not the roof
    CHECK(std::abs(quest_object_floor(world, {125, 0, 0}, false).y - 20) < 0.01);  // not inside the harvester
    // (The terrain's met to within a centimeter: World::cast bisects it.)
    // With a height: the floor at or below it (from 1.5 m over it).
    CHECK(std::abs(quest_object_floor(world, {90, 28.5, 0}, true).y - 28) < 0.01);
    CHECK(std::abs(quest_object_floor(world, {90, 26, 0}, true).y - 20.5) < 0.01);
    CHECK(std::abs(quest_object_floor(world, {150, 22, 0}, true).y - 20) < 0.01);  // the terrain
    // Under the world (nothing in 30 m under it): as given.
    CHECK(std::abs(quest_object_floor(world, {150, 80, 0}, true).y - 80) < 0.01);
}

// Against a wall (quest_object_against_wall, where the client draws a quest
// object on its floor): its back to the nearest wall as wide as it, facing
// out (admin report 283); not to a doorway's frame, the doorway beside it
// (player report 399: an antenna panel stood in a bunker's doorway).
void test_quest_object_against_wall() {
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world{flat};
    BuildingCollision built;
    built.walls.push_back({{1, 0, -5}, {1, 0, 5}, 3});        // a wall 1 m east of the first
    built.walls.push_back({{11, 0, -5}, {11, 0, -0.8}, 3});   // and one with a doorway 1.6 m wide
    built.walls.push_back({{11, 0, 0.8}, {11, 0, 5}, 3});
    world.add_building(built, {});
    const QuestObjectStand walled = quest_object_against_wall(world, {0, 0, 0});
    CHECK(walled.against_wall);
    CHECK(std::abs(walled.at.x - (1 - quest_wall_gap)) < 0.02 && std::abs(walled.at.z) < 0.01 && std::abs(walled.at.y) < 0.01);
    CHECK(std::abs(walled.toward.x - 1) < 1e-9 && std::abs(walled.yaw + std::numbers::pi / 2) < 1e-9);  // facing west, out
    // 0.8 m in front of the doorway: the frames are within reach, but no
    // wall as wide as it is; it stays where it's put.
    const QuestObjectStand door = quest_object_against_wall(world, {10.2, 0, 0});
    CHECK(!door.against_wall && door.at == (Vec3{10.2, 0, 0}));
    // In front of the wall beside it: against that.
    const QuestObjectStand beside = quest_object_against_wall(world, {10.2, 0, 3});
    CHECK(beside.against_wall && std::abs(beside.at.x - (11 - quest_wall_gap)) < 0.02 && std::abs(beside.at.z - 3) < 0.01);
}

// A use step through a server: its objects in the log, used in reach.
void test_server_use() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef search;
        search.id = "search";
        search.title = "The Search";
        search.giver = "Vourk";
        QuestStep use;
        use.kind = QuestStepKind::use;
        use.target = "Datapad";
        use.look = "object/tangible/loot/shared_datapad.iff";
        use.spots = {Vec3{1, 0, 0}, Vec3{60, 0, 0}};
        use.where = use.spots[0];
        use.radius = 3;
        use.count = 1;
        search.steps = {use};
        book.add(search);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Searcher"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("search");
    run(0.3);
    CHECK(client.quests().active.size() == 1);
    if (client.quests().active.size() == 1) {
        const net::QuestInfo& q = client.quests().active[0];
        CHECK(q.objects.size() == 2 && q.objects[0].name == "Datapad" && q.objects[1].index == 1);
        CHECK(q.objects.size() == 2 && q.objects[0].look.ends_with("shared_datapad.iff") && !q.objects[0].has_height);
        CHECK(q.has_waypoint && q.waypoint.x == 1);  // the nearer
        CHECK(q.steps.size() == 1 && q.steps[0] == "Use the Datapad");
    }
    client.use_quest_object("search", 1);  // 60 m away
    run(0.3);
    CHECK(client.quests().active.size() == 1 && client.quests().completed.empty());
    client.use_quest_object("search", 0);
    run(0.3);
    CHECK(client.quests().active.empty() && client.quests().completed.size() == 1);
    client.disconnect();
    run(0.1);
}

// A reward choice through a server: the log shows the choices and waits;
// choosing completes the quest and gives the item.
void test_server_choice() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef pick;
        pick.id = "pick";
        pick.title = "Pick One";
        pick.giver = "Vourk";
        pick.reward.credits = 40;
        pick.reward.choices = {"choice_rifle", "choice_pistol"};
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Vourk";
        talk.text = "Talk to Vourk";
        pick.steps = {talk};
        book.add(pick);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Chooser"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    CHECK(client.quests().offers.size() == 1 && client.quests().offers[0].choices.size() == 2 &&
          !client.quests().offers[0].choosing);
    client.accept_quest("pick");
    run(0.3);
    client.talk_to(vourk);
    run(0.3);
    CHECK(client.quests().active.size() == 1 && client.quests().completed.empty());
    if (client.quests().active.size() == 1) {
        const net::QuestInfo& q = client.quests().active[0];
        CHECK(q.choosing && q.step == 1 && !q.has_waypoint && q.choices[1] == "choice_pistol");
    }
    client.choose_reward("pick", 7);  // no such choice
    run(0.3);
    CHECK(client.quests().active.size() == 1);
    client.choose_reward("pick", 1);
    run(0.3);
    CHECK(client.quests().active.empty() && client.quests().completed.size() == 1);
    CHECK(client.player_status().notice.find("choice_pistol") != std::string::npos);
    const auto journal = server.quests_of(client.entity_id());
    CHECK(journal != nullptr && journal->size() == 1 && journal->at(0).done);
    client.disconnect();
    run(0.1);
}

// Battle steps through a server: the log offers Skip and points at the
// nearest Space Terminal; a battle fought (by name) or a skip advances it.
void test_server_battle() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef leg;
        leg.id = "leg";
        leg.title = "Space Leg";
        leg.giver = "Vourk";
        QuestStep fight;
        fight.kind = QuestStepKind::battle;
        fight.target = "space";
        fight.count = 2;
        leg.steps = {fight};
        book.add(leg);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    server.set_recruiters({{"Ground Battle Terminal", {5, 0, 0}, 4, net::Recruiter::ground},
                           {"Space Terminal", {-40, 0, 10}, 4, net::Recruiter::space}},
                          {"Rebellion", "Empire"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Pilot"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("leg");
    run(0.3);
    CHECK(client.quests().active.size() == 1);
    if (client.quests().active.size() == 1) {
        const net::QuestInfo& q = client.quests().active[0];
        CHECK(q.can_skip && q.skip_to.empty() && q.has_waypoint && q.waypoint.x == -40);  // the Space Terminal
        CHECK(q.steps.size() == 1 && q.steps[0] == "Fight a space battle (2 times)");
    }
    CHECK(!server.quest_battle("Nobody", true, true));
    CHECK(server.quest_battle("Pilot", true, false));  // one fought
    run(0.3);
    CHECK(client.quests().active.size() == 1 && client.quests().active[0].count == 1);
    client.skip_quest_step("leg");  // and the other skipped
    run(0.3);
    CHECK(client.quests().active.empty() && client.quests().completed.size() == 1);
    client.disconnect();
    run(0.1);
}

// A War Terminal (both kinds, every hub's since 2026-12-12) queues for a
// space battle for Space Assault and for a ground one otherwise: the hub is
// told so, and a "queue space" or "queue ground" step counts the right one.
void test_war_terminal_queue() {
    CHECK(net::Recruiter::queues_space(net::Recruiter::both, uint8_t(GameMode::space_assault)));
    CHECK(!net::Recruiter::queues_space(net::Recruiter::both, uint8_t(GameMode::conquest)));
    CHECK(!net::Recruiter::queues_space(net::Recruiter::both, net::QueueRequest::any_mode));
    CHECK(net::Recruiter::queues_space(net::Recruiter::space, uint8_t(GameMode::ctf)));
    CHECK(!net::Recruiter::queues_space(net::Recruiter::ground, uint8_t(GameMode::space_assault)));
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    for (const char* detail : {"ground", "space"}) {
        QuestDef def;
        def.id = detail;
        def.title = detail;
        def.giver = "Dask";
        QuestStep step;
        step.kind = QuestStepKind::event;
        step.target = "queue";
        step.detail = detail;
        step.text = detail;
        def.steps = {step};
        book.add(def);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    server.set_recruiters({{"War Terminal", {1, 0, 0}, 4, net::Recruiter::both}}, {"Rebellion", "Empire"});
    std::vector<std::pair<uint8_t, uint8_t>> asked;  // (mode, terminal)
    server.on_queue = [&](uint32_t, int team, uint8_t mode, uint8_t terminal, const std::string&) {
        if (team >= 0) asked.emplace_back(mode, terminal);
    };
    const uint32_t dask = server.add_npc("Dask", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{dask, "Dask", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Recruit"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    for (const char* id : {"ground", "space"}) {
        client.talk_to(dask);
        run(0.3);
        client.accept_quest(id);
        run(0.3);
    }
    CHECK(client.quests().active.size() == 2);
    const auto done = [&](const std::string& id) {
        return std::any_of(client.quests().completed.begin(), client.quests().completed.end(),
                           [&](const auto& c) { return c == id; });
    };
    client.queue(0, uint8_t(GameMode::conquest));
    run(0.3);
    CHECK(!asked.empty() && asked.back() == std::make_pair(uint8_t(GameMode::conquest), uint8_t(net::Recruiter::both)));
    CHECK(done("ground") && !done("space"));
    client.queue(0, uint8_t(GameMode::space_assault));
    run(0.3);
    CHECK(!asked.empty() && asked.back().first == uint8_t(GameMode::space_assault));
    CHECK(done("space"));
    client.disconnect();
    run(0.1);
}

// Event steps with no Position point at the nearest place that does them:
// "sell" a junk dealer, "learn" a trainer of the profession, "bank" a bank;
// one done anywhere ("equip") has no waypoint.
void test_server_event_places() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    const auto add = [&](const std::string& id, const std::string& target, const std::string& detail) {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = "Ilsa";
        QuestStep step;
        step.kind = QuestStepKind::event;
        step.target = target;
        step.detail = detail;
        step.text = id;
        def.steps = {step};
        book.add(def);
    };
    add("sell", "sell", "");
    add("learn", "learn", "rifles");
    add("bank", "bank", "item");
    add("equip", "equip", "");
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    server.set_vendors({{"Far Junk Dealer", "junk_dealer", {90, 0, 0}, 4, ""},
                        {"Junk Dealer", "junk_dealer", {30, 0, 0}, 4, ""},
                        {"Gear Vendor", "gear_vendor", {10, 0, 0}, 4, ""},
                        {"Sergeant Tavel", "trainer", {12, 0, 0}, 4, "pistols"},
                        {"Rifleman Garvin", "trainer", {-25, 0, 0}, 4, "carbines, rifles"},
                        {"Bank", "bank", {0, 0, -50}, 4, ""}});
    const uint32_t ilsa = server.add_npc("Ilsa", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{ilsa, "Ilsa", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Newcomer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    for (const char* id : {"sell", "learn", "bank", "equip"}) {
        client.talk_to(ilsa);
        run(0.3);
        client.accept_quest(id);
        run(0.3);
    }
    const auto find = [&](const std::string& id) -> const net::QuestInfo* {
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.id == id) return &q;
        }
        return nullptr;
    };
    const net::QuestInfo* sell = find("sell");
    const net::QuestInfo* learn = find("learn");
    const net::QuestInfo* bank = find("bank");
    const net::QuestInfo* equip = find("equip");
    CHECK(sell && sell->has_waypoint && sell->waypoint.x == 30);  // the nearer junk dealer
    CHECK(learn && learn->has_waypoint && learn->waypoint.x == -25);  // the rifles trainer
    CHECK(bank && bank->has_waypoint && bank->waypoint.z == -50);
    CHECK(equip && !equip->has_waypoint);
    client.disconnect();
    run(0.1);
}

// An "any two of these places" event step (bug report 239: the Lucky
// Despot's data terminal stayed the waypoint once read). Each place counts
// once, its progress a mask of those done; an event at none of them doesn't
// count; a plain event step still counts every time. EachPlace in a file,
// and Getting Started's data terminals step has it.
void test_each_place_events() {
    QuestBook book;
    QuestStep read;
    read.kind = QuestStepKind::event;
    read.target = "open";
    read.detail = "data_terminal";
    read.count = 2;
    read.each_place = true;
    read.text = "Read two data terminals";
    {
        QuestDef def;
        def.id = "terminals";
        def.title = "Terminals";
        def.giver = "Vekk";
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Vekk";
        def.steps = {read, talk};
        book.add(def);
        QuestDef plain = def;
        plain.id = "plain";
        plain.steps[0].each_place = false;
        book.add(plain);
    }
    const auto at = [](int place) { return [place](const QuestStep&) { return place; }; };
    std::vector<QuestProgress> journal;
    book.accept(journal, *book.find("terminals"));
    CHECK(!book.on_event(journal, "open", "data_terminal").changed);  // (where isn't known)
    CHECK(!book.on_event(journal, "open", "data_terminal", at(-1)).changed);  // at none of them
    CHECK(journal[0].count == 0);
    CHECK(book.on_event(journal, "open", "data_terminal", at(2)).changed);
    CHECK(journal[0].step == 0 && journal[0].count == 4 && QuestBook::step_done(read, journal[0].count) == 1);
    // The same terminal again: no second count (and it says so).
    const QuestEffects again = book.on_event(journal, "open", "data_terminal", at(2));
    CHECK(!again.changed && again.completed.empty() && journal[0].count == 4 && journal[0].step == 0);
    CHECK(again.notes.size() == 1);
    CHECK(!book.on_event(journal, "open", "newsnet", at(0)).changed);  // another screen
    CHECK(book.on_event(journal, "open", "data_terminal", at(0)).changed);
    CHECK(journal[0].step == 1 && journal[0].count == 0);  // the next step, from nothing
    // A plain event step: every time counts, wherever.
    std::vector<QuestProgress> other;
    book.accept(other, *book.find("plain"));
    book.on_event(other, "open", "data_terminal");
    CHECK(other[0].step == 0 && other[0].count == 1 && QuestBook::step_done(book.find("plain")->steps[0], 1) == 1);
    book.on_event(other, "open", "data_terminal", at(1));
    CHECK(other[0].step == 1);

    // From a file.
    const auto path = std::filesystem::temp_directory_path() / "swbfo_each_place.ini";
    std::ofstream(path) << "[quest]\nId = q\nTitle = Q\nGiver = Vekk\n"
                           "[step]\nKind = event\nTarget = open\nDetail = data_terminal\nCount = 2\nEachPlace = yes\n"
                           "[step]\nKind = event\nTarget = sell\nCount = 3\n";
    QuestBook loaded;
    loaded.load(path);
    const QuestDef* q = loaded.find("q");
    CHECK(q != nullptr && q->steps.size() == 2 && q->steps[0].each_place && !q->steps[1].each_place);
    std::filesystem::remove(path);

    // Getting Started's: two of Mos Eisley's data terminals, each once.
    const HubConfig hub = load_hub(repo_root() / "game" / "hubs" / "mos_eisley.ini");
    const QuestDef* games = hub.quests.find("gs_games_of_chance");
    CHECK(games != nullptr && games->steps.size() == 4 && games->steps[2].target == "open" &&
          games->steps[2].each_place && games->steps[2].count == 2);
    const auto terminals = std::count_if(hub.vendors.begin(), hub.vendors.end(),
                                         [](const net::Vendor& v) { return v.kind == "data_terminal"; });
    CHECK(games == nullptr || terminals >= games->steps[2].count);
}

// The same as the client sees it (bug report 239): the waypoint is the
// nearest data terminal not read yet; reading one again, or away from
// them all, doesn't count; what's read is saved and kept over a relog.
void test_server_each_place() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_each_place_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef def;
        def.id = "terminals";
        def.title = "Terminals";
        def.giver = "Ilsa";
        QuestStep read;
        read.kind = QuestStepKind::event;
        read.target = "open";
        read.detail = "data_terminal";
        read.count = 2;
        read.each_place = true;
        read.text = "Read two data terminals";
        def.steps = {read};
        book.add(def);
    }
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        server.set_vendors({{"Lucky Despot Terminal", "data_terminal", {10, 0, 0}, 3.5, ""},
                            {"Cantina Data Terminal", "data_terminal", {40, 0, 0}, 3.5, ""},
                            {"Theater Schedule Terminal", "data_terminal", {-60, 0, 0}, 3.5, ""},
                            {"Bank", "bank", {0, 0, -30}, 4, ""}});
        const uint32_t ilsa = server.add_npc("Ilsa", {3, 0, 0}, 0, 1);
        server.set_quests(&book, {{ilsa, "Ilsa", {3, 0, 0}, true}}, {});
        double now = 0;
        const auto find = [](const GameClient& c) -> const net::QuestInfo* {
            for (const net::QuestInfo& q : c.quests().active) {
                if (q.id == "terminals") return &q;
            }
            return nullptr;
        };
        {
            net::Endpoint client_ep{2, 1};
            net::LoopbackLink cli_link{links, client_ep};
            GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Reader"});
            const auto run = [&](double seconds) {
                for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                    server.update(now);
                    client.update(now);
                }
            };
            const auto stand = [&](double x) {
                if (const MoveState* state = server.state_of(client.entity_id())) {
                    MoveState moved = *state;
                    moved.position = {x, 0, 0};
                    server.set_state(client.entity_id(), moved);
                }
                run(0.2);
            };
            run(0.5);
            client.talk_to(ilsa);
            run(0.3);
            client.accept_quest("terminals");
            run(0.3);
            const net::QuestInfo* q = find(client);
            CHECK(q != nullptr && q->needed == 2 && q->count == 0 && q->has_waypoint && q->waypoint.x == 10);
            // 15 m from the nearest terminal: it doesn't count.
            stand(25);
            client.report_screen_opened("data_terminal");
            run(0.3);
            q = find(client);
            CHECK(q != nullptr && q->count == 0);
            // At the Lucky Despot's: one, and the waypoint goes on to the
            // nearest not read (the cantina's), not this one.
            stand(10);
            client.report_screen_opened("data_terminal");
            run(0.3);
            q = find(client);
            CHECK(q != nullptr && q->count == 1 && q->has_waypoint && q->waypoint.x == 40);
            // Read again: still one.
            client.report_screen_opened("data_terminal");
            run(0.3);
            q = find(client);
            CHECK(q != nullptr && q->count == 1 && q->has_waypoint && q->waypoint.x == 40);
            client.disconnect();
            run(0.5);
        }
        // Saved: the Lucky Despot's read (the mask's first bit).
        const auto saved = store.find_by_name("Reader");
        const auto journal = saved ? store.list_quests(saved->id) : std::vector<QuestProgress>{};
        CHECK(journal.size() == 1 && journal[0].id == "terminals" && journal[0].count == 1 && !journal[0].done);
        {
            net::Endpoint client_ep{3, 1};
            net::LoopbackLink cli_link{links, client_ep};
            GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Reader"});
            const auto run = [&](double seconds) {
                for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                    server.update(now);
                    client.update(now);
                }
            };
            run(0.5);
            CHECK(client.status() == GameClient::Status::connected);
            // Back: still the cantina's (the Lucky Despot's is nearer, but read).
            const net::QuestInfo* q = find(client);
            CHECK(q != nullptr && q->count == 1 && q->has_waypoint && q->waypoint.x == 40);
            // The theater's: two, done.
            if (const MoveState* state = server.state_of(client.entity_id())) {
                MoveState moved = *state;
                moved.position = {-60, 0, 0};
                server.set_state(client.entity_id(), moved);
            }
            run(0.2);
            client.report_screen_opened("data_terminal");
            run(0.3);
            CHECK(find(client) == nullptr);
            CHECK(!client.quests().completed.empty() && client.quests().completed.back() == "Terminals");
            client.disconnect();
            run(0.1);
        }
    }
    std::filesystem::remove(db_path);
}

// Every shipped EachPlace step (bug report 239) is on an event the server
// knows places for, with at least its Count of them on a hub of its planet:
// one with fewer could never be finished.
void test_each_place_steps_have_places() {
    const auto root = repo_root();
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    std::vector<std::filesystem::path> hubs;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root / "game" / "hubs")) {
        if (!entry.is_regular_file() || entry.path().extension() != ".ini") continue;
        std::ifstream in(entry.path());
        std::string line;
        bool hub = false;
        while (!hub && std::getline(in, line)) hub = line.starts_with("[hub]");
        if (hub) hubs.push_back(entry.path());
    }
    CHECK(hubs.size() >= 10);
    std::map<std::string, size_t> steps;  // "<quest>#<step> ...": the most places, if enough
    for (const auto& path : hubs) {
        const HubConfig hub = load_hub(path);
        net::LoopbackHub links;
        net::LoopbackLink link{links, net::Endpoint{1, 1}};
        ServerConfig config;
        config.pvp_enabled = false;
        GameServer server(link, world, config, nullptr);
        server.set_vendors(hub.vendors);
        server.set_quartermasters(hub.quartermasters);
        server.set_recruiters(hub.recruiters, hub.sides);
        server.set_quests(&hub.quests, {}, hub.mission_terminals);
        for (const QuestDef& def : hub.quests.quests()) {
            for (size_t i = 0; i < def.steps.size(); ++i) {
                const QuestStep& step = def.steps[i];
                if (step.kind != QuestStepKind::event || !step.each_place) continue;
                // (The most places any hub it happens on has; an instance's
                // hub sharing its planet may have none.)
                size_t& most = steps[std::format("{}#{} ({} {}, Count {})", def.id, i + 1, step.target,
                                                 step.detail, step.count)];
                if (!hub.quests.here(step)) continue;
                const size_t places = server.event_places(step).size();
                if (places >= size_t(step.count)) most = std::max(most, places);
            }
        }
    }
    CHECK(!steps.empty());  // (Getting Started's data terminals, at least)
    for (const auto& [key, most] : steps) {
        if (most == 0) std::printf("  EachPlace step %s: no hub it happens on has that many places\n", key.c_str());
        CHECK(most > 0);
    }
}

// Legacy phase 1e: steps against the clock (one timer over several steps,
// sent back when it runs out) and checkpoint races.
void test_timers_and_races() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_timer_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = cache\nTitle = Cache\n"
        "[step]\nKind = talk_to\nNpc = Guard\nText = Talk to the guard\n"
        "[step]\nKind = kill\nTarget = looter\nCount = 2\nTime = 900\nTimeoutText = The looters got away\n"
        "Text = Clear the looters\n"
        "[step]\nKind = use\nObject = Terminal\nPosition = 10 0\nPosition = 20 0\nTimed = yes\n"
        "[step]\nKind = talk_to\nNpc = Guard\n"
        "[quest]\nId = derby\nTitle = Derby\n[step]\nKind = race\nText = Race of Speed\nTime = 60\nRadius = 10\n"
        "Position = 0 0\nPosition = -100 0\nPosition = -200 0\n");
    const QuestDef* cache = book.find("cache");
    const QuestDef* derby = book.find("derby");
    CHECK(cache != nullptr && cache->steps[1].time == 900 && cache->steps[2].timed && !cache->steps[3].timed);
    CHECK(derby != nullptr && derby->steps[0].kind == QuestStepKind::race && derby->steps[0].spots.size() == 3 &&
          derby->steps[0].spots[1].x == 100 && derby->steps[0].radius == 10 && derby->steps[0].count == 3);
    if (cache == nullptr || derby == nullptr) return;
    CHECK(QuestBook::timer_start(*cache, 0) == -1 && QuestBook::timer_start(*cache, 1) == 1 &&
          QuestBook::timer_start(*cache, 2) == 1 && QuestBook::timer_start(*cache, 3) == -1);
    // No Timeout: out of time goes back to the talk that set the clock going
    // (bug report 169); a race, to its own start.
    CHECK(QuestBook::timeout_step(*cache, 1) == 0 && QuestBook::timeout_step(*derby, 0) == 0);
    CHECK(QuestBook::death_step(*cache, 1) == 0 && QuestBook::death_step(*cache, 2) == 0);
    const auto held = [](const std::string&) { return 0; };
    const KillTags looter{"looter", "", true};

    // The clock starts with the kill step, runs on through the Timed one,
    // and out of time sends the quest back to the talk to the guard, the
    // clock stopped until he's talked to again (bug report 169: it started
    // over wherever the player was).
    std::vector<QuestProgress> journal;
    book.accept(journal, *cache);
    CHECK(!book.tick(journal, 100).changed && journal[0].deadline == 0);  // talking isn't timed
    book.on_talk(journal, "Guard", held);
    CHECK(book.tick(journal, 100).changed && journal[0].deadline == 1000);
    CHECK(!book.tick(journal, 500).changed);
    book.on_kill(journal, looter, {}, {});
    book.on_kill(journal, looter, {}, {});
    CHECK(journal[0].step == 2 && journal[0].deadline == 1000);  // carried on
    book.on_use(journal, "cache", 0, {-10, 0, 0});
    QuestEffects late = book.tick(journal, 1000);
    CHECK(late.changed && journal[0].step == 0 && journal[0].count == 0 && journal[0].deadline == 0);
    CHECK(!late.notes.empty() && late.notes[0].text == "The looters got away. Talk to the guard");
    CHECK(!book.tick(journal, 3000).changed && journal[0].step == 0 && journal[0].deadline == 0);  // nothing ticks
    book.on_talk(journal, "Guard", held);
    CHECK(book.tick(journal, 3000).changed && journal[0].step == 1 && journal[0].deadline == 3900);  // a fresh 15 minutes
    book.on_kill(journal, looter, {}, {});
    book.on_kill(journal, looter, {}, {});
    book.on_use(journal, "cache", 0, {-10, 0, 0});
    book.on_use(journal, "cache", 1, {-20, 0, 0});
    CHECK(journal[0].step == 3 && journal[0].deadline == 0);  // done in time: the clock stops
    CHECK(!book.tick(journal, 5000).changed && journal[0].step == 3);

    // A race: from its start, checkpoints in order, passed on the way.
    journal.clear();
    book.accept(journal, *derby);
    CHECK(!book.tick(journal, 0).changed);                    // not started
    CHECK(!book.on_position(journal, {50, 0, 0}).changed);    // not at the start
    QuestEffects go = book.on_position(journal, {3, 0, 0});
    CHECK(go.changed && journal[0].count == 1 && !go.notes.empty() &&
          go.notes[0].text == "Race of Speed: go! 1 min to finish");
    CHECK(book.tick(journal, 10).changed && journal[0].deadline == 70);
    CHECK(!book.on_position(journal, {200, 0, 0}).changed);   // a checkpoint skipped doesn't count
    const Vec3 before{60, 0, 0};
    CHECK(book.on_position(journal, {140, 0, 0}, &before).changed && journal[0].count == 2);  // passed through it
    QuestEffects slow = book.tick(journal, 80);
    CHECK(slow.changed && journal[0].count == 0 && journal[0].deadline == 0 && !slow.notes.empty() &&
          slow.notes[0].text.find("out of time") != std::string::npos);
    book.on_position(journal, {0, 0, 0});
    book.tick(journal, 100);
    book.on_position(journal, {105, 0, 0});
    QuestEffects won = book.on_position(journal, {195, 0, 0});
    CHECK(won.completed == std::vector<std::string>{"derby"} && journal.size() == 1 && journal[0].done);

    const auto throws = [&](const std::string& text) {
        try {
            load(text);
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    CHECK(throws("[quest]\nId = a\n[step]\nKind = race\nTime = 30\nPosition = 0 0\n"));     // one checkpoint
    CHECK(throws("[quest]\nId = a\n[step]\nKind = race\nPosition = 0 0\nPosition = 5 0\n")); // no Time
    CHECK(throws("[quest]\nId = a\n[step]\nKind = talk_to\nNpc = X\nTimed = yes\n"));        // no Time to carry on
    CHECK(throws("[quest]\nId = a\n[step]\nKind = talk_to\nNpc = X\nTime = 5\nTimeout = 2\n"
                 "[step]\nKind = talk_to\nNpc = Y\n"));                                       // Timeout ahead of it
    std::filesystem::remove_all(dir);
}

// Every race's rings on the ground, where a speeder drives into them (bug
// report 330: the Race of Navigation's second ring was drawn up on Mos Entha
// starport's wall, over the landing area it was raced from): the highest
// surface over each checkpoint, where the client draws its ring (hub_ui's
// _update_race_gates casts down from over the racer), at most 2 m over the
// terrain, not on a roof, a wall, a rock or a cliff's ledge; deep water a
// speeder skims. On each planet whose terrain bake is here (none: skipped).
// swbfo_hub_audit --races drives each leg too (a ring on ground too steep
// to drive, a leg that can't get to its ring), and drives up to the few
// rings Galaxies put up on something on purpose, allowed here as high as
// they are.
void test_race_rings_on_ground() {
    struct Raised {
        const char* id;
        size_t checkpoint;  // from 1
        double most;        // m over the terrain
    };
    const Raised raised[] = {
        {"race_narmle", 8, 7.5},  // the Overlook, up its ramp
        {"race_narmle", 9, 3.0},  // the Overlook Egress
    };
    const std::filesystem::path root = repo_root();
    const GalaxyConfig galaxy = load_galaxy(root / "game" / "hubs" / "galaxy.ini");
    int checked = 0;
    for (const PlanetConfig& planet : galaxy.planets) {
        const HubConfig hub = load_hub(planet.hub);
        const std::string slug = normalize_planet(hub.planet.empty() ? planet.name : hub.planet);
        std::vector<std::pair<std::string, const QuestStep*>> races;
        for (const QuestDef& def : hub.quests.quests()) {
            for (const QuestStep& step : def.steps) {
                const std::string& on = step.planet.empty() ? def.planet : step.planet;
                if (step.kind == QuestStepKind::race && on == slug) races.emplace_back(def.id, &step);
            }
        }
        if (races.empty()) continue;
        if (!std::filesystem::exists(planet.bake.string() + ".json")) {
            std::printf("%s's terrain bake not present, its races skipped\n", planet.name.c_str());
            continue;
        }
        const auto world = load_world(planet.bake);
        for (const auto& [id, step] : races) {
            for (size_t i = 0; i < step->spots.size(); ++i) {
                const Vec3 at = step->spots[i];
                ++checked;
                if (world->swim_floor_at(at.x, at.z)) continue;
                const double terrain = world->terrain().height_at(at.x, at.z);
                const double ring = world->ground_at(at.x, at.z, terrain + 60, 0.5).height;
                double most = 2.0;
                for (const Raised& r : raised) {
                    if (id == r.id && i + 1 == r.checkpoint) most = r.most;
                }
                if (ring - terrain > most) {
                    std::printf("FAIL: %s checkpoint %zu at %.0f %.0f: its ring is %.1f m up, on something there\n",
                                id.c_str(), i + 1, -at.x, at.z, ring - terrain);
                }
                CHECK(ring - terrain <= most);
            }
        }
    }
    std::printf("%d race checkpoints checked\n", checked);
}

// The Bell, the Book and the Candle's cave, the sand splitters' west of
// Jabba's palace (a player's report, 2026-12-28: "one cave for the bell the
// book and the candle questline im on is utterly broken ... im getting shot
// through the walls of the cave when i cant see enemys and i suspect i am
// unable to enter it due to theyre being a floor that shouldnt be there").
// Its ledger, its bell and its three camps stood round the cave's spot with
// no height: on the hill over its first tunnel, inside the rock mound round
// its mouth, under the mound's top. And the cave stood on the terrain at its
// middle, its mouth's sill 2.9 m under the hill in front of it: players
// dropped in and couldn't climb back out. Now each is on one of its rooms'
// floors, with nothing of the cave over it, walked to from the open ground
// outside its mouth and back out; and a shot from the ledger's chamber up
// through the hill, or out to the hill north of the mouth, meets the rock.
void test_sand_splitter_cave() {
    const std::filesystem::path root = repo_root();
    const GalaxyConfig galaxy = load_galaxy(root / "game" / "hubs" / "galaxy.ini");
    const PlanetConfig* tatooine = galaxy.find("Tatooine");
    CHECK(tatooine != nullptr);
    if (tatooine == nullptr) return;
    if (!std::filesystem::exists(tatooine->bake.string() + ".json")) {
        std::printf("Tatooine's terrain bake not present, the sand splitters' cave skipped\n");
        return;
    }
    const HubConfig hub = load_hub(tatooine->hub);
    const QuestDef* quest = hub.quests.find("jabba_2_ree_yees");
    CHECK(quest != nullptr);
    if (quest == nullptr) return;
    const auto world = load_world(tatooine->bake);
    std::vector<std::pair<std::string, Vec3>> spots;
    for (const QuestStep& step : quest->steps) {
        if (step.kind != QuestStepKind::use) continue;
        CHECK(step.spot_heights);
        for (size_t i = 0; i < step.spots.size(); ++i) {
            spots.emplace_back(QuestBook::object_name(step, int(i)), step.spots[i]);
        }
    }
    CHECK(spots.size() == 2);
    CHECK(hub.spawns.has_value());
    if (hub.spawns) {
        for (const CampSpawn& camp : hub.spawns->camps) {
            if (!camp.name.starts_with("Sand Splitter")) continue;
            CHECK(camp.height.has_value());
            spots.emplace_back(camp.name, Vec3{camp.position.x, camp.height.value_or(0.0), camp.position.z});
        }
    }
    CHECK(spots.size() == 5);
    // Walked to from the open ground north of the cave's mouth (Galaxies
    // -6829 -5570), over a grid of the cave and round it.
    Battlefield around;
    around.min_x = 6700, around.max_x = 7100, around.min_z = -6000, around.max_z = -5500;
    NavGrid::Settings settings;  // (a player's body, as swbfo_hub_audit walks: no bot's margin)
    settings.clearance = 0;
    settings.max_expansions = 2'000'000;
    const NavGrid grid(*world, around, MoveParams{}, settings);
    // (And a bot's, with its margin: the sand splitters chase players out
    // and go home through the same tunnels.)
    NavGrid::Settings bot_settings;
    bot_settings.max_expansions = 2'000'000;
    const NavGrid bots(*world, around, MoveParams{}, bot_settings);
    const Vec3 outside{6829, world->terrain().height_at(6829, -5570), -5570};
    CHECK(grid.walkable(outside));
    for (const auto& [what, at] : spots) {
        const World::Ground g = world->ground_at(at.x, at.z, at.y + 0.5, 0.5);
        const bool on_floor = g.on_floor && std::abs(g.height - at.y) < 0.6;
        // (Nothing of the cave over it but the chamber's own roof: no floor,
        // and the terrain far over it.)
        const bool under_rock = world->floor_between(at.x, at.z, g.height + 2.0, g.height + 60.0);
        const double hill = world->terrain().height_at(at.x, at.z) - g.height;
        const Vec3 feet{at.x, g.height, at.z};
        // (Not searched for off a floor: under the hill, round it all.)
        const std::vector<Vec3> path = on_floor ? grid.find_path(outside, feet) : std::vector<Vec3>{};
        const bool walked = !path.empty() && std::hypot(path.back().x - feet.x, path.back().z - feet.z) < 1.5 &&
                            std::abs(path.back().y - feet.y) < 1.5;
        const std::vector<Vec3> back = walked ? grid.find_path(feet, outside) : std::vector<Vec3>{};
        const bool walked_out = !back.empty() && std::hypot(back.back().x - outside.x, back.back().z - outside.z) < 1.5 &&
                                std::abs(back.back().y - outside.y) < 1.5;
        if (!on_floor || under_rock || hill < 6 || !walked || !walked_out) {
            const Vec3 end = !walked ? (path.empty() ? Vec3{} : path.back()) : (back.empty() ? Vec3{} : back.back());
            std::printf("FAIL: %s at %.0f %.0f %.1f: %s%s%s%s%s (the way ends at %.0f %.0f %.1f)\n", what.c_str(), -at.x, at.z,
                        at.y, on_floor ? "" : "not on a floor; ", under_rock ? "a floor over it; " : "",
                        hill < 6 ? "not deep under the hill; " : "", walked ? "" : "not walked to from outside",
                        walked && !walked_out ? "not walked back out" : "", -end.x, end.z, end.y);
        }
        CHECK(on_floor && !under_rock && hill >= 6 && walked && walked_out);
        if (!on_floor) continue;
        const std::vector<Vec3> bot_in = bots.find_path(outside, feet);
        const std::vector<Vec3> bot_out = bots.find_path(feet, outside);
        const bool bot_walked = !bot_in.empty() && std::hypot(bot_in.back().x - feet.x, bot_in.back().z - feet.z) < 1.5 &&
                                std::abs(bot_in.back().y - feet.y) < 1.5;
        const bool bot_walked_out = !bot_out.empty() &&
                                    std::hypot(bot_out.back().x - outside.x, bot_out.back().z - outside.z) < 1.5 &&
                                    std::abs(bot_out.back().y - outside.y) < 1.5;
        if (!bot_walked || !bot_walked_out) {
            std::printf("FAIL: %s at %.0f %.0f %.1f: a bot %s\n", what.c_str(), -at.x, at.z, at.y,
                        bot_walked ? "can't walk back out" : "can't walk to it from outside");
        }
        CHECK(bot_walked && bot_walked_out);
        // Shots between it and the hill over it, or the ground north of the
        // mouth, meet the rock, either way.
        const Vec3 eye = feet + Vec3{0, 1.5, 0};
        const Vec3 over{at.x, world->terrain().height_at(at.x, at.z) + 1.5, at.z};
        const Vec3 north = outside + Vec3{0, 1.5, 0};
        CHECK(world->raycast(eye, over) && world->raycast(over, eye));
        CHECK(world->raycast(eye, north) && world->raycast(north, eye));
    }
}

// A timed step whose own Ambush brought its foes: out of time, the quest
// goes back to the talk, use or place before it, as dying does, and doing
// that again springs the ambush again. Teach the Ragtags a Lesson's
// Timeouts named their own steps and AT-ST Destruction's named its own
// ambush, so running out of time started the step over with its foes gone
// (taken back with the clock, ambush_lasts) and nobody new: a fresh 10
// minutes with nothing to fight, over and over.
void test_timeouts_spring_again() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_timeout_ambush_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "q.ini")
        << "[quest]\nId = lesson\nTitle = Lesson\n"
           "[step]\nKind = talk_to\nNpc = Ames\nText = Find Ames\n"
           "[step]\nKind = kill\nTarget = bully\nCount = 1\nAmbush = bully 1\nTime = 600\nTimeout = 2\n"
           "TimeoutText = The bully's gone\nText = Beat up the bully\n"
           "[step]\nKind = talk_to\nNpc = Ames\n"
           "[quest]\nId = walker\nTitle = Walker\n"
           "[step]\nKind = kill\nTarget = walker\nCount = 1\n"
           "[step]\nKind = kill\nTarget = trooper\nCount = 2\nAmbush = trooper 2\nTime = 600\nTimeout = 2\n";
    QuestBook book;
    book.load(dir / "q.ini");
    std::filesystem::remove_all(dir);
    const QuestDef* lesson = book.find("lesson");
    const QuestDef* walker = book.find("walker");
    CHECK(lesson != nullptr && walker != nullptr);
    if (lesson == nullptr || walker == nullptr) return;
    // Its Timeout names the ambush step itself: back to the talk before it.
    CHECK(QuestBook::timeout_step(*lesson, 1) == 0 && QuestBook::death_step(*lesson, 1) == 0);
    CHECK(QuestBook::springs_again(*lesson, 1) == 0 && QuestBook::springs_again(*lesson, 0) == 0 &&
          QuestBook::springs_again(*lesson, 2) == 2);
    // Nothing to go back to before the ambush (a kill): it stays its own.
    CHECK(QuestBook::timeout_step(*walker, 1) == 1 && QuestBook::springs_again(*walker, 1) == 1);

    const auto held = [](const std::string&) { return 0; };
    std::vector<QuestProgress> journal;
    book.accept(journal, *lesson);
    QuestEffects talked = book.on_talk(journal, "Ames", held);
    CHECK(journal[0].step == 1 && talked.ambushes.size() == 1);
    CHECK(book.tick(journal, 100).changed && journal[0].deadline == 700);
    QuestEffects late = book.tick(journal, 700);
    CHECK(journal[0].step == 0 && journal[0].deadline == 0);
    CHECK(!late.notes.empty() && late.notes[0].text == "The bully's gone. Find Ames");
    CHECK(!book.tick(journal, 2000).changed && journal[0].deadline == 0);  // the clock waits for Ames
    QuestEffects again = book.on_talk(journal, "Ames", held);
    CHECK(journal[0].step == 1 && again.ambushes.size() == 1 && again.ambushes[0].ambush.type == "bully");
    CHECK(book.tick(journal, 2000).changed && journal[0].deadline == 2600);

    // The shipped quests: no clock running out goes back to a step whose
    // own Ambush (not an escort's) would bring nobody.
    const auto hubs = repo_root() / "game" / "hubs";
    int files = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(hubs)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".ini") continue;
        std::ifstream in(entry.path());
        std::string line;
        bool quests = false;
        while (!quests && std::getline(in, line)) quests = line.starts_with("[quest]");
        if (!quests) continue;
        ++files;
        QuestBook shipped;
        shipped.load(entry.path());
        for (const QuestDef& def : shipped.quests()) {
            for (size_t i = 0; i < def.steps.size(); ++i) {
                const QuestStep& step = def.steps[i];
                if (step.time <= 0 || step.kind == QuestStepKind::race) continue;
                const int back = QuestBook::timeout_step(def, int(i));
                const bool nobody = back >= 0 && !def.steps[size_t(back)].ambush.empty() &&
                                    def.steps[size_t(back)].kind != QuestStepKind::escort;
                if (nobody) {
                    std::printf("  %s: step %zu's clock goes back to step %d, whose ambush won't spring again\n",
                                def.id.c_str(), i + 1, back + 1);
                }
                CHECK(!nobody);
            }
        }
    }
    CHECK(files > 10);
    // Teach the Ragtags a Lesson: each fight, back to Ames Miss'd.
    QuestBook parks;
    parks.load(hubs / "themeparks" / "quests" / "corellia.ini");
    const QuestDef* ragtags = parks.find("ml_teach_ragtags");
    CHECK(ragtags != nullptr && ragtags->steps[1].time > 0 && ragtags->steps[3].time > 0 &&
          QuestBook::timeout_step(*ragtags, 1) == 0 && QuestBook::timeout_step(*ragtags, 3) == 2 &&
          ragtags->steps[0].npc == "Ames Miss'd" && ragtags->steps[2].npc == "Ames Miss'd");
    // AT-ST Destruction: the reinforcements, back to waiting in the clearing,
    // which brings them again (out of time or dead).
    const QuestDef* atst = parks.find("reb_atst_destruction");
    CHECK(atst != nullptr && atst->steps.size() == 5 && atst->steps[2].kind == QuestStepKind::go_to &&
          atst->steps[3].ambush.type == "reb_atst_trooper" && QuestBook::timeout_step(*atst, 3) == 2 &&
          QuestBook::death_step(*atst, 3) == 2);
}

// The clock through a server: the time left and a race's course reach the
// client, and a timer out of time starts over.
void test_server_timers() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef bomb;
        bomb.id = "bomb";
        bomb.title = "Bomb";
        bomb.giver = "Vourk";
        QuestStep defuse;
        defuse.kind = QuestStepKind::kill;
        defuse.target = "nobody";
        defuse.time = 2;
        bomb.steps = {defuse};
        book.add(bomb);
        QuestDef derby;
        derby.id = "derby";
        derby.title = "Derby";
        derby.giver = "Vourk";
        QuestStep race;
        race.kind = QuestStepKind::race;
        race.spots = {{0, 0, 0}, {100, 0, 0}, {150, 0, 50}};
        race.where = race.spots[0];
        race.radius = 12;
        race.count = 3;
        race.time = 90;
        derby.steps = {race};
        book.add(derby);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Racer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto find = [&](const std::string& id) -> const net::QuestInfo* {
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.id == id) return &q;
        }
        return nullptr;
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("bomb");
    client.accept_quest("derby");
    run(0.5);
    const net::QuestInfo* bomb = find("bomb");
    CHECK(bomb != nullptr && bomb->time_limit == 2 && bomb->time_left > 1 && bomb->time_left <= 2);
    // The player stands at the race's start: it's begun.
    const net::QuestInfo* derby = find("derby");
    CHECK(derby != nullptr && derby->needed == 2 && derby->count == 0 && derby->time_left > 80 &&
          derby->course.size() == 2 && derby->has_waypoint && derby->waypoint.x == 100 && derby->area_radius == 12);
    run(1.8);  // past the bomb's 2 s: it starts over
    bomb = find("bomb");
    CHECK(bomb != nullptr && bomb->time_left > 1.2);
    client.disconnect();
    run(0.1);
}

// Emotes done to people (Twelve Angry Meatlumps): each wants its own, in any
// order; and townspeople given something (the Meatlump Recruiter), one now
// and then turning the player in.
void test_emote_steps() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_emote_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = angry\nTitle = Angry\n"
        "[step]\nKind = emote\nText = Cheer them up\nNpc = Grumpy\nEmote = /cheer, applaud\nNpc = Sulky\nEmote = hug\n"
        "Npc = Moody\nEmote = wave\nCount = 2\n"
        "[quest]\nId = recruit\nTitle = Recruit\nGrant = manifesto\n"
        "[step]\nKind = apply\nItem = manifesto\nOn = citizen\nCount = 2\nConsume = yes\n"
        "Caught = 0.2 corsec_officer 3\nCaughtText = Someone called CorSec!\n");
    const QuestDef* angry = book.find("angry");
    const QuestDef* recruit = book.find("recruit");
    CHECK(angry != nullptr && angry->steps[0].kind == QuestStepKind::emote && angry->steps[0].count == 2 &&
          angry->steps[0].spot_names == (std::vector<std::string>{"Grumpy", "Sulky", "Moody"}) &&
          angry->steps[0].emotes[0] == (std::vector<std::string>{"cheer", "applaud"}) && angry->steps[0].npc == "Grumpy");
    CHECK(recruit != nullptr && recruit->steps[0].caught_chance == 0.2 &&
          recruit->steps[0].caught_ambush.type == "corsec_officer" && recruit->steps[0].caught_ambush.count == 3);
    if (angry == nullptr || recruit == nullptr) return;
    CHECK(QuestBook::emote_pleases(angry->steps[0], 0, "APPLAUD") && !QuestBook::emote_pleases(angry->steps[0], 1, "cheer"));

    std::vector<QuestProgress> journal;
    book.accept(journal, *angry);
    CHECK(!book.on_emote(journal, "Nobody", "cheer").changed);
    QuestEffects wrong = book.on_emote(journal, "Sulky", "cheer");  // not what Sulky wants: said, not counted
    CHECK(!wrong.changed && wrong.notes.size() == 1 && wrong.notes[0].text == "Cheer them up: /cheer doesn't do it for Sulky");
    QuestEffects one = book.on_emote(journal, "sulky", "hug");
    CHECK(one.changed && one.notes.size() == 1 && one.notes[0].text == "Cheer them up: sulky (1/2)");
    CHECK(!book.on_emote(journal, "Sulky", "hug").changed);  // (each once)
    CHECK(book.on_emote(journal, "Grumpy", "applaud").completed == std::vector<std::string>{"angry"});

    book.accept(journal, *recruit);
    const KillTags citizen{quest_citizens, "", false};
    const KillTags rat{"womp_rat", "", false};
    CHECK(!target_matches("creature", citizen) && !target_matches("any", citizen) && target_matches("citizen", citizen));
    CHECK(!book.on_apply(journal, "recruit", "", &rat, {}).changed);
    QuestEffects caught = book.on_apply(journal, "recruit", "", &citizen, {}, true);
    CHECK(caught.changed && caught.take == (std::vector<std::pair<std::string, int>>{{"manifesto", 1}}) &&
          caught.ambushes.size() == 1 && caught.ambushes[0].ambush.type == "corsec_officer" &&
          caught.notes.size() == 1 && caught.notes[0].text == "Someone called CorSec!");
    CHECK(book.on_apply(journal, "recruit", "", &citizen, {}).changed);
    CHECK(book.on_apply(journal, "recruit", "", &citizen, {}).completed == std::vector<std::string>{"recruit"});

    const auto throws = [&](const std::string& text) {
        try {
            load(text);
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    CHECK(throws("[quest]\nId = a\nTitle = A\n[step]\nKind = emote\nEmote = cheer\n"));  // no one
    CHECK(throws("[quest]\nId = a\nTitle = A\n[step]\nKind = emote\nNpc = X\nNpc = Y\nEmote = a\nEmote = b\nEmote = c\n"));
    CHECK(throws("[quest]\nId = a\nTitle = A\n[step]\nKind = apply\nItem = x\nOn = bandit\nCaught = 0.2\n"));  // not citizens
    std::filesystem::remove_all(dir);
}

// Legacy phase 1e: an item used on someone (Galaxies' "drag it onto"): a
// person, or creatures and bandits by kill target; Grant hands the item over.
void test_apply_steps() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_apply_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = lifter\nTitle = Lifter\n"
        "[step]\nKind = apply\nItem = chip\nNpc = Load Lifter\nConsume = yes\n"
        "[quest]\nId = runaways\nTitle = Runaways\nGrant = disc\n"
        "[step]\nKind = apply\nItem = disc\nOn = runaway_droid\nCount = 2\nDefeats = yes\nText = Load the disc\n");
    const QuestDef* lifter = book.find("lifter");
    const QuestDef* runaways = book.find("runaways");
    CHECK(lifter != nullptr && lifter->steps[0].kind == QuestStepKind::apply && lifter->steps[0].target == "chip" &&
          lifter->steps[0].npc == "Load Lifter" && lifter->steps[0].consume && !lifter->steps[0].defeats);
    CHECK(runaways != nullptr && runaways->grants == std::vector<std::string>{"disc"} &&
          runaways->steps[0].on == "runaway_droid" && runaways->steps[0].defeats && !runaways->steps[0].consume);
    if (lifter == nullptr || runaways == nullptr) return;

    std::vector<QuestProgress> journal;
    book.accept(journal, *lifter);
    CHECK(!book.on_apply(journal, "lifter", "Somebody Else", nullptr, {}).changed);
    QuestEffects fitted = book.on_apply(journal, "lifter", "Load Lifter", nullptr, {});
    CHECK(fitted.changed && fitted.take == (std::vector<std::pair<std::string, int>>{{"chip", 1}}) &&
          fitted.completed == std::vector<std::string>{"lifter"});

    QuestEffects taken = book.accept(journal, *runaways);
    CHECK(taken.given == std::vector<std::string>{"disc"});
    const KillTags droid{"runaway_droid", "Runaway Droids", true};
    const KillTags rat{"womp_rat", "", false};
    CHECK(!book.on_apply(journal, "runaways", "", &rat, {}).changed);             // not what it's for
    CHECK(!book.on_apply(journal, "runaways", "Load Lifter", nullptr, {}).changed);  // nor a person
    QuestEffects one = book.on_apply(journal, "runaways", "", &droid, {});
    CHECK(one.changed && one.take.empty() && !one.notes.empty() && one.notes[0].text == "Load the disc: 1/2");
    CHECK(book.on_apply(journal, "runaways", "", &droid, {}).completed == std::vector<std::string>{"runaways"});

    const auto throws = [&](const std::string& text) {
        try {
            load(text);
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    CHECK(throws("[quest]\nId = a\n[step]\nKind = apply\nNpc = X\n"));                     // no Item
    CHECK(throws("[quest]\nId = a\n[step]\nKind = apply\nItem = i\n"));                    // nothing to use it on
    CHECK(throws("[quest]\nId = a\n[step]\nKind = apply\nItem = i\nNpc = X\nOn = rat\n"));  // both
    std::filesystem::remove_all(dir);
}

// Through a server: the item handed over with the quest, used on a quest
// person (taken) and on a bandit (it's defeated); not without the item,
// not out of reach, not on the wrong one.
void test_server_apply() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef def;
        def.id = "remodel";
        def.title = "Remodel";
        def.giver = "Ev";
        def.grants = {"quest_legacy_runaway_datadisc"};
        QuestStep lifter;
        lifter.kind = QuestStepKind::apply;
        lifter.target = "quest_legacy_runaway_datadisc";
        lifter.npc = "Lifter";
        QuestStep droids;
        droids.kind = QuestStepKind::apply;
        droids.target = "quest_legacy_runaway_datadisc";
        droids.on = "runaway_droid";
        droids.count = 1;
        droids.defeats = true;
        QuestStep back;
        back.kind = QuestStepKind::talk_to;
        back.npc = "Ev";
        def.steps = {lifter, droids, back};
        book.add(def);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t ev = server.add_npc("Ev", {3, 0, 0}, 0, 1);
    const uint32_t lifter = server.add_npc("Lifter", {0, 0, 4}, 0, 1);
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 3;
    spec.passive = true;
    spec.max_health = 380;
    const uint32_t droid = server.add_combat_npc("Runaway Droid", {-3, 0, 0}, 0, 0, spec);
    const uint32_t far_droid = server.add_combat_npc("Runaway Droid", {-40, 0, 0}, 0, 0, spec);
    const uint32_t rat = server.add_combat_npc("Womp Rat", {0, 0, -3}, 0, 0, spec);
    server.kill_tags_of = [&](uint32_t entity) {
        return entity == droid || entity == far_droid ? KillTags{"runaway_droid", "Runaway Droids", true}
               : entity == rat                         ? KillTags{"womp_rat", "", false}
                                                       : KillTags{};
    };
    server.set_quests(&book, {{ev, "Ev", {3, 0, 0}, true}, {lifter, "Lifter", {0, 0, 4}, false}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Fixer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto step = [&] {
        return client.quests().active.empty() ? -1 : int(client.quests().active[0].step);
    };
    run(0.5);
    client.talk_to(ev);
    run(0.3);
    client.accept_quest("remodel");
    run(0.5);
    CHECK(step() == 0 && client.quests().active[0].apply_item == "EV-9D9's Datadisc" &&
          client.quests().active[0].step_npc == "Lifter");
    client.apply_quest_item("remodel", ev);  // not the one it's for
    run(0.3);
    CHECK(step() == 0);
    client.apply_quest_item("remodel", lifter);
    run(0.3);
    CHECK(step() == 1);  // (the datadisc is kept: no Consume)
    if (step() == 1) {
        const net::QuestInfo& q = client.quests().active[0];
        CHECK(q.targets.empty() || std::find(q.targets.begin(), q.targets.end(), "Runaway Droid") != q.targets.end());
    }
    client.apply_quest_item("remodel", rat);        // the wrong kind
    client.apply_quest_item("remodel", far_droid);  // out of reach
    run(0.3);
    CHECK(step() == 1 && server.npc_info(far_droid)->life == Life::alive);
    client.apply_quest_item("remodel", droid);
    run(0.3);
    CHECK(step() == 2 && server.npc_info(droid) && server.npc_info(droid)->life == Life::dead);
    client.disconnect();
    run(0.1);
}

// Admin report 370 ("i cant figure out why these guys have objective markers
// i dont have quests for them"): Reelo Baruk's step wants his compound's
// Valarian Thugs (valarian_compound_thug, level 18), and the planet's own
// level 4 valarian_thug by Mos Eisley has the same name. The chevrons went by
// name, the kills by kind. Now the field names the quest's prey near the
// player by the kills' own test: the compound thug, not the look-alike nor
// a womp rat, and nothing once the step's done.
void test_server_quest_prey() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef def;
        def.id = "errands";
        def.title = "Reelo Baruk's Errands";
        def.giver = "Reelo";
        QuestStep debts;
        debts.kind = QuestStepKind::kill;
        debts.target = "valarian_compound_thug";
        debts.count = 2;
        debts.text = "Collect the Valarians' gambling debts";
        QuestStep back;
        back.kind = QuestStepKind::talk_to;
        back.npc = "Reelo";
        def.steps = {debts, back};
        book.add(def);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_tatooine_valarian_thug.iff"});
    const uint32_t reelo = server.add_npc("Reelo", {3, 0, 0}, 0, 1);
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 3;
    spec.passive = true;
    spec.max_health = 440;
    const uint32_t compound = server.add_combat_npc("Valarian Thug", {-6, 0, 0}, 0, 0, spec);
    const uint32_t lookalike = server.add_combat_npc("Valarian Thug", {6, 0, 6}, 0, 0, spec);
    const uint32_t rat = server.add_combat_npc("Womp Rat", {0, 0, -6}, 0, 0, spec);
    const KillTags compound_tags{"valarian_compound_thug", "Valarian Syndicate", true};
    const KillTags lookalike_tags{"valarian_thug", "Valarian Syndicate", true};
    server.kill_tags_of = [&](uint32_t entity) {
        return entity == compound    ? compound_tags
               : entity == lookalike ? lookalike_tags
               : entity == rat       ? KillTags{"womp_rat", "", false}
                                     : KillTags{};
    };
    server.set_quests(&book, {{reelo, "Reelo", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Collector"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto prey = [&] {
        std::vector<uint32_t> out = client.field().quest_prey;
        std::sort(out.begin(), out.end());
        return out;
    };
    run(0.5);
    CHECK(prey().empty());  // (no quest yet)
    client.talk_to(reelo);
    run(0.3);
    client.accept_quest("errands");
    run(0.5);
    CHECK(!client.quests().active.empty() && client.quests().active[0].step == 0);
    if (client.quests().active.empty()) return;
    // Both wear the name, but only the compound's is its prey, as only its kill counts.
    CHECK(prey() == std::vector<uint32_t>{compound});
    const uint32_t me = client.entity_id();
    server.quest_kill(me, lookalike_tags, {6, 0, 6});
    run(0.3);
    CHECK(client.quests().active[0].count == 0);
    server.quest_kill(me, compound_tags, {-6, 0, 0});
    run(0.3);
    CHECK(client.quests().active[0].count == 1);
    server.quest_kill(me, compound_tags, {-6, 0, 0});
    run(0.5);
    CHECK(!client.quests().active.empty() && client.quests().active[0].step == 1);
    CHECK(prey().empty());  // (on to Reelo: nothing to fight)
    client.disconnect();
    run(0.1);
}

// A step that names its own place, on a camp in a building's cellar or a
// cave: its waypoint stands at the camp's floor, as one nearest_of finds does
// (admin report 378: a Position or Area was only across, and the client put
// the marker on the ground over the cave). A place on the terrain stays across.
void test_server_place_on_floor() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    WorldSpawns spawns;
    spawns.bandits.push_back({.id = "raider", .name = "Desert Demon", .gang = "Desert Demons", .tier = 1});
    spawns.camps.push_back({.name = "Warehouse", .position = {-40, 0, 0}, .radius = 4, .members = {"raider", "raider"},
                            .height = -6.5});
    spawns.camps.push_back({.name = "Yard", .position = {60, 0, 0}, .radius = 22, .members = {"raider", "raider"}});
    QuestBook book;
    book.set_world(&spawns, {0, 0, 0});
    const auto quest = [&](const std::string& id, Vec3 where, double radius) {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = "Janus";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "Desert Demons";
        kill.count = 2;
        kill.where = where;
        kill.radius = radius;
        def.steps = {kill};
        book.add(def);
    };
    quest("cellar", {-42, 0, 1}, 12);   // Area on the warehouse's cellar camp
    quest("yard", {58, 0, 0}, 15);      // on the camp in the open
    quest("nowhere", {0, 0, 120}, 15);  // no camp of theirs near
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    const uint32_t janus = server.add_npc("Janus", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{janus, "Janus", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Raider Hunter"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    client.talk_to(janus);
    run(0.3);
    for (const char* id : {"cellar", "yard", "nowhere"}) {
        client.accept_quest(id);
        run(0.3);
    }
    run(0.3);
    const auto info = [&](const std::string& id) -> const net::QuestInfo* {
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.id == id) return &q;
        }
        return nullptr;
    };
    const net::QuestInfo* cellar = info("cellar");
    const net::QuestInfo* yard = info("yard");
    const net::QuestInfo* nowhere = info("nowhere");
    CHECK(cellar && yard && nowhere);
    if (!cellar || !yard || !nowhere) return;
    // The step's own place, at the cellar camp's floor; the area is the step's.
    CHECK(cellar->has_waypoint && cellar->waypoint.x == -42 && cellar->waypoint.z == 1);
    CHECK(std::abs(cellar->waypoint.y + 6.5) < 1e-4 && cellar->area_radius == 12);
    CHECK(yard->has_waypoint && yard->waypoint.x == 58 && yard->waypoint.y == 0);  // (y 0: on the ground)
    CHECK(nowhere->has_waypoint && nowhere->waypoint.z == 120 && nowhere->waypoint.y == 0);
    client.disconnect();
    run(0.1);
}

// Legacy phase 1e: ambushes, when a step starts and when a clock runs out.
// A chain quest (no Giver: another's Next starts it) whose hand-off was
// missed, dropped or the journal full, is offered again by its regiver: the
// person its first step sends the player to, else the one the quest before
// ends with. Not before that quest is done, nor while it's in the journal.
void test_chain_regivers() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_chain_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "q.ini")
        << "[quest]\nId = station\nTitle = Station\nGiver = Cuan\nNext = homestead\nNext = tracks\n"
           "[step]\nKind = talk_to\nNpc = Janus\n[step]\nKind = talk_to\nNpc = Cuan\n"
           "[quest]\nId = homestead\nTitle = Homestead\n"
           "[step]\nKind = talk_to\nNpc = Zef\n[step]\nKind = kill\nTarget = droid\nCount = 2\n"
           "[quest]\nId = tracks\nTitle = Tracks\n"
           "[step]\nKind = kill\nTarget = tusken\nCount = 3\n"
           // A breadcrumb (one talk) to whoever gives the next quest: offered
           // again by the one the quest before was turned in to.
           "[quest]\nId = cache\nTitle = Cache\nGiver = Guard\nNext = crumb\n"
           "[step]\nKind = talk_to\nNpc = Guard\n"
           "[quest]\nId = crumb\nTitle = Find Jem\n"
           "[step]\nKind = talk_to\nNpc = Jem\n";
    QuestBook book;
    book.load(dir / "q.ini");
    CHECK(book.regiver("homestead") == "Zef" && book.regiver("tracks") == "Cuan" && book.regiver("station").empty());
    CHECK(book.regiver("crumb") == "Guard");
    const auto givers = book.givers();
    CHECK(std::find(givers.begin(), givers.end(), "Zef") != givers.end());
    const auto ids = [&](std::string_view who, const std::vector<QuestProgress>& journal) {
        std::vector<std::string> out;
        for (const QuestDef* def : book.offered_by(who, journal)) out.push_back(def->id);
        return out;
    };
    std::vector<QuestProgress> journal;
    CHECK(ids("Zef", journal).empty());  // not before the station's done
    CHECK(ids("Cuan", journal) == std::vector<std::string>{"station"});
    book.accept(journal, *book.find("station"));
    book.on_talk(journal, "Janus", {});
    book.on_talk(journal, "Cuan", {});
    const QuestProgress* station = nullptr;
    for (const QuestProgress& p : journal) station = p.id == "station" ? &p : station;
    CHECK(station != nullptr && station->done);
    // (The server takes Next itself; here the hand-off was missed.)
    CHECK(ids("Zef", journal) == std::vector<std::string>{"homestead"});
    CHECK(ids("Cuan", journal) == std::vector<std::string>{"tracks"});
    book.accept(journal, *book.find("homestead"));
    CHECK(ids("Zef", journal).empty());  // taken
    book.abandon(journal, "homestead");
    CHECK(ids("Zef", journal) == std::vector<std::string>{"homestead"});  // dropped: Zef has it again
    CHECK(book.why_none("Zef", journal).empty());
    std::filesystem::remove_all(dir);
}

// The Legacy, the shipped quests, has no gaps (admin report 296: Darklighter
// Cache's turn-in offered nothing next): walked as a player would, from its
// first lead to its last quest, every turn-in starts the next quest (Next),
// or a breadcrumb (Next) to the one who offers it, or is to the one who
// offers it, for either side and each branch of a choice. A Next never
// starts a quest someone else gives (the owner, after report 296: "i dont
// want it to start the next quest for you i want it to give you a
// breadcrumb"). (Levels aside: a Next held back for combat level is taken
// when they're there, GameServer::resume_hand_offs.)
QuestBook shipped_legacy_book() {
    const auto root = repo_root();
    QuestBook book;  // (no planet: every quest's givers are here)
    book.load(root / "game" / "hubs" / "legacy" / "quests");
    // The Meatlump Themepark's hideout, which part 18 runs through.
    book.load(root / "game" / "hubs" / "themeparks" / "quests");
    return book;
}

void test_legacy_no_gaps() {
    const QuestBook book = shipped_legacy_book();
    const char* first = "legacy_0_meet_trehla";
    const char* last = "legacy_18_bounty_by_proxy";
    CHECK(book.find(first) != nullptr && book.find(last) != nullptr);
    if (book.find(first) == nullptr || book.find(last) == nullptr) return;
    // (No Next starts a quest someone else gives: test_breadcrumbs_not_starts,
    // over every chain.)
    std::set<std::string> reached;
    for (const char* side : {"rebel", "imperial"}) {
        const std::string sided = std::string("legacy_1_starting_the_search_") + side;
        for (int pick = 0; pick < 3; ++pick) {
            std::vector<QuestProgress> journal;
            std::vector<std::string> doing = {first};
            book.accept(journal, *book.find(first));
            std::string stopped;  // the turn-in after which nothing was left
            int turned_in = 0;
            while (!doing.empty() && turned_in < 2000) {
                const std::string id = doing.front();
                doing.erase(doing.begin());
                const QuestDef* def = book.find(id);
                QuestProgress* p = nullptr;
                for (QuestProgress& q : journal) p = q.id == id ? &q : p;
                if (def == nullptr || p == nullptr) continue;
                p->done = true;
                p->step = int(def->steps.size());
                ++turned_in;
                reached.insert(id);
                for (const std::string& next_id : def->next) {
                    const QuestDef* next = book.find(next_id);
                    CHECK(next != nullptr);
                    if (next == nullptr || !book.open_to(*next, journal)) continue;
                    book.accept(journal, *next);
                    doing.push_back(next->id);
                }
                // Turned in to someone: what they offer now (one branch of each choice).
                const QuestStep& end = def->steps.back();
                if (end.kind == QuestStepKind::talk_to || end.kind == QuestStepKind::deliver) {
                    const auto offers = book.offered_by(end.npc, journal);
                    for (const QuestDef* offer : offers) {
                        if (!book.open_to(*offer, journal)) continue;  // (its other branch taken just now)
                        if (offer->id.starts_with("legacy_1_starting_the_search_") && offer->id != sided) continue;
                        if (!offer->id.starts_with("legacy_1_starting_the_search_")) {
                            std::vector<std::string> branches = {offer->id};
                            for (const QuestDef* other : offers) {
                                if (std::find(offer->excludes.begin(), offer->excludes.end(), other->id) !=
                                    offer->excludes.end()) {
                                    branches.push_back(other->id);
                                }
                            }
                            std::sort(branches.begin(), branches.end());
                            if (branches[std::min<size_t>(size_t(pick), branches.size() - 1)] != offer->id) continue;
                        }
                        book.accept(journal, *offer);
                        doing.push_back(offer->id);
                    }
                }
                if (doing.empty()) stopped = id;
            }
            const bool finished = std::any_of(journal.begin(), journal.end(), [&](const QuestProgress& q) {
                return q.id == last && q.done;
            });
            if (!finished) {
                std::fprintf(stderr, "  the Legacy (%s, branch %d) stops after %s: nothing next\n", side, pick,
                             stopped.c_str());
            }
            CHECK(finished);
        }
    }
    // Everything on the Legacy is reached, but the side quests their own
    // givers offer (a quest that needs one before it and has a Giver who
    // isn't who that one ends with) and a battle's ground version (SkipTo).
    for (const QuestDef& def : book.quests()) {
        if (def.line != "legacy" || reached.contains(def.id)) continue;
        bool skip_to = false;
        for (const QuestDef& other : book.quests()) {
            for (const QuestStep& step : other.steps) skip_to = skip_to || step.skip_to == def.id;
        }
        bool other_branch = false;  // (both investigations start; the first report rules out the other)
        for (const std::string& id : def.excludes) other_branch = other_branch || reached.contains(id);
        if (!def.giver.empty() || skip_to || other_branch) continue;
        std::fprintf(stderr, "  %s: never reached from the Legacy's start\n", def.id.c_str());
        CHECK(false);
    }
}

// No chain starts the next quest for you when someone else gives it (the
// owner, 2026-12-26, after report 296: "i dont want it to start the next
// quest for you i want it to give you a breadcrumb to go to the next quest"):
// over every shipped quest, a Next starts a quest with a Giver only from the
// one it was turned in to (Trehla's Speeder, Huff's guard's test), or, with
// no one turned in to, from its own Giver handing on (Commander D'krn's comm
// at the Death Watch's door). Anyone else's, a breadcrumb goes to. And a
// breadcrumb is spent once the quest it leads to is taken (started for them
// before there were breadcrumbs, or taken from its giver without it).
void test_breadcrumbs_not_starts() {
    const auto hubs = repo_root() / "game" / "hubs";
    QuestBook book;
    for (const char* dir : {"legacy", "themeparks", "dungeons", "jedi"}) book.load(hubs / dir / "quests");
    book.load(hubs / "starter");
    for (const auto& entry : std::filesystem::directory_iterator(hubs)) {
        const std::string name = entry.path().filename().string();
        if (entry.is_regular_file() && name.ends_with("_quests.ini")) book.load(entry.path());
    }
    CHECK(book.find("coa_rebel_caravan") != nullptr && book.find("ks_niksel") != nullptr &&
          book.find("dwb_dkrn_hideout") != nullptr && book.find("legacy_2_darklighter_cache") != nullptr);
    int crumbs = 0;
    for (const QuestDef& def : book.quests()) {
        if (def.steps.empty()) continue;
        const QuestStep& end = def.steps.back();
        const bool to_someone = end.kind == QuestStepKind::talk_to || end.kind == QuestStepKind::deliver ||
                                (end.kind == QuestStepKind::apply && !end.npc.empty());
        const std::string by = to_someone ? end.npc : def.giver;
        for (const std::string& id : def.next) {
            const QuestDef* next = book.find(id);
            CHECK(next != nullptr);
            if (next == nullptr || next->giver.empty() || next->giver == by) continue;
            std::fprintf(stderr, "  %s's Next starts %s, which %s gives: a breadcrumb to them instead\n",
                         def.id.c_str(), id.c_str(), next->giver.c_str());
            CHECK(false);
        }
        // A breadcrumb (no Giver, one talk, a Next): its person offers a quest
        // that needs what it needs, and once that's taken it isn't offered.
        if (!def.giver.empty() || def.steps.size() != 1 || end.kind != QuestStepKind::talk_to) continue;
        const QuestDef* leads_to = nullptr;
        for (const QuestDef& to : book.quests()) {
            if (to.giver != end.npc) continue;
            for (const std::string& need : def.prerequisites) {
                if (std::find(to.prerequisites.begin(), to.prerequisites.end(), need) != to.prerequisites.end()) {
                    leads_to = leads_to ? leads_to : &to;
                }
            }
        }
        bool is_next = false;
        for (const QuestDef& before : book.quests()) {
            is_next = is_next || std::find(before.next.begin(), before.next.end(), def.id) != before.next.end();
        }
        if (!is_next || leads_to == nullptr) continue;
        ++crumbs;
        std::vector<QuestProgress> journal;
        for (const std::string& need : def.prerequisites) journal.push_back({need, 1, 0, true});
        QuestStandings standings;
        for (const QuestStanding& need : def.standing) standings[need.key] = 1'000'000'000;
        for (const QuestStanding& need : def.any_standing) standings[need.key] = 1'000'000'000;
        CHECK(book.open_to(def, journal, &standings));
        journal.push_back({leads_to->id, 0, 0, false});
        if (book.open_to(def, journal, &standings)) {
            std::fprintf(stderr, "  %s is still offered once %s is taken\n", def.id.c_str(), leads_to->id.c_str());
            CHECK(false);
        }
    }
    CHECK(crumbs >= 21);  // (the Legacy's 12, the themeparks' 7, Getting Started's 2 to Mendra)
}

// Admin report 317: Wings done at Vargan, and no fighter. The fighter is A
// Ship of Your Own's, which Mendra gives, and nothing said so: Wings hands
// on to a breadcrumb back to her (Vargan's comm), she offers the quest with
// the four starters to choose from, and A Ship of Your Own hands on alike to
// Shakedown Flight. Neither breadcrumb is offered once its quest is taken.
void test_wings_leads_to_ship() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "starter" / "mos_eisley.ini");
    const QuestDef* wings = book.find("gs_pilot");
    const QuestDef* ship = book.find("gs_starfighter");
    const QuestDef* shakedown = book.find("gs_shakedown_flight");
    CHECK(wings != nullptr && ship != nullptr && shakedown != nullptr);
    if (wings == nullptr || ship == nullptr || shakedown == nullptr) return;
    CHECK(wings->steps.back().npc == "Wing Leader Vargan" && ship->giver == "Mendra");
    CHECK(ship->reward.choices.size() == 4);
    for (const std::string& chassis : ship->reward.choices) CHECK(chassis.starts_with("chassis_neutral_"));
    const auto no_held = [](const std::string&) { return 0; };
    struct Leg {
        const QuestDef* before;
        const QuestDef* after;
    };
    for (const Leg& leg : {Leg{wings, ship}, Leg{ship, shakedown}}) {
        CHECK(leg.before->next.size() == 1);
        if (leg.before->next.size() != 1) continue;
        const QuestDef* crumb = book.find(leg.before->next[0]);
        CHECK(crumb != nullptr);
        if (crumb == nullptr) continue;
        CHECK(crumb->line == "starter" && crumb->giver.empty() && crumb->steps.size() == 1);
        CHECK(crumb->steps[0].kind == QuestStepKind::talk_to && crumb->steps[0].npc == leg.after->giver);
        CHECK(crumb->steps[0].comm_from == "Wing Leader Vargan" && !crumb->steps[0].comm.empty());
        CHECK(crumb->prerequisites == std::vector<std::string>{leg.before->id});
        // Turned in: the breadcrumb is taken (a Getting Started pool of five
        // with room), and the next quest isn't started for them.
        std::vector<QuestProgress> journal = {{"gs_first_battle", 4, 0, true}, {"gs_pilot", 5, 0, true}};
        if (leg.before == ship) journal.push_back({"gs_starfighter", 3, 0, true});
        for (const char* busy : {"gs_mission_board", "gs_junk_and_credits", "gs_choosing_sides"}) {
            journal.push_back({busy, 0, 0, false});  // (the reporter's: three under way)
        }
        CHECK(book.can_accept(*crumb, journal));
        book.accept(journal, *crumb);
        CHECK(std::none_of(journal.begin(), journal.end(),
                           [&](const QuestProgress& q) { return q.id == leg.after->id; }));
        // Dropped, Vargan offers it again.
        CHECK(book.regiver(crumb->id) == "Wing Leader Vargan");
        // Met: Mendra offers the quest, and once it's taken the breadcrumb is spent.
        const QuestEffects met = book.on_talk(journal, leg.after->giver, no_held);
        CHECK(met.completed == std::vector<std::string>{crumb->id});
        const auto offers = book.offered_by(leg.after->giver, journal);
        CHECK(std::any_of(offers.begin(), offers.end(), [&](const QuestDef* d) { return d->id == leg.after->id; }));
        std::vector<QuestProgress> taken = {{leg.before->id, int(leg.before->steps.size()), 0, true},
                                            {leg.after->id, 0, 0, false}};
        CHECK(!book.open_to(*crumb, taken));
    }
}

// Characters past a hand-off that wasn't there yet (report 296's: Darklighter
// Cache done, Jem Lavar never offered) pick it up: missed_hand_offs, and the
// server takes it when they join.
void test_missed_hand_offs() {
    const QuestBook book = shipped_legacy_book();
    const auto ids = [&](const std::vector<QuestProgress>& journal, int level = 0) {
        std::vector<std::string> out;
        for (const QuestDef* def : book.missed_hand_offs(journal, nullptr, level)) out.push_back(def->id);
        return out;
    };
    CHECK(book.on_legacy("legacy_2_darklighter_cache") && book.on_legacy("jabba_1_reelo_baruk"));
    CHECK(book.on_legacy("ml_first_time") && book.on_legacy("ml_find_the_king") &&
          book.on_legacy("ml_meet_the_meatlumps"));  // (on to part 18)
    CHECK(!book.on_legacy("ml_hideout_1") && !book.on_legacy("ml_map_maker_lunch"));
    // The reporter's journal, as saved: the Imperial side, the cache done.
    std::vector<QuestProgress> imperial = {{"legacy_1_starting_the_search_imperial", 1, 0, true},
                                           {"legacy_2_tosche_station", 5, 0, true},
                                           {"legacy_2_lars_homestead", 5, 0, true},
                                           {"legacy_2_flowers_for_shmi", 2, 0, true},
                                           {"legacy_2_jawa_tracks", 5, 0, true},
                                           {"legacy_2_valarian_haul", 1, 0, true},
                                           {"legacy_2_darklighter_cache", 4, 0, true}};
    // The breadcrumb to Jem Lavar, for their side (he offers the quest).
    CHECK(ids(imperial) == std::vector<std::string>{"legacy_2_find_jem_lavar_imperial"});
    CHECK(ids(imperial, 20) == std::vector<std::string>{"legacy_2_find_jem_lavar_imperial"});
    CHECK(ids(imperial, 5).empty());  // too far below it: when they're level 6
    CHECK(ids(imperial, 6) == std::vector<std::string>{"legacy_2_find_jem_lavar_imperial"});
    std::vector<QuestProgress> rebel = imperial;
    rebel[0].id = "legacy_1_starting_the_search_rebel";
    CHECK(ids(rebel) == std::vector<std::string>{"legacy_2_find_jem_lavar_rebel"});
    // The breadcrumb taken, or the quest after it (from Jem, without it): nothing missed.
    std::vector<QuestProgress> crumb = imperial;
    crumb.push_back({"legacy_2_find_jem_lavar_imperial", 1, 0, true});
    CHECK(ids(crumb).empty());
    imperial.push_back({"legacy_2_agent_of_the_empire", 0, 0, false});
    CHECK(ids(imperial).empty());
    imperial.back().done = true;
    imperial.push_back({"legacy_2_go_see_watto", 1, 0, true});
    CHECK(ids(imperial).empty());  // (Arlo offers the next himself)
    // Through the breadcrumb: Jem offers his quest for the side, and only it.
    {
        std::vector<QuestProgress> j = {{"legacy_1_starting_the_search_imperial", 1, 0, true},
                                        {"legacy_2_darklighter_cache", 4, 0, true}};
        book.accept(j, *book.find("legacy_2_find_jem_lavar_imperial"));
        CHECK(book.offered_by("Jem Lavar", j).size() == 1);  // (he gives his quest to anyone after the cache)
        const QuestEffects met = book.on_talk(j, "Jem Lavar", {});
        CHECK(met.completed == std::vector<std::string>{"legacy_2_find_jem_lavar_imperial"});
        const auto offers = book.offered_by("Jem Lavar", j);
        CHECK(offers.size() == 1 && offers[0]->id == "legacy_2_agent_of_the_empire");
        CHECK(std::none_of(j.begin(), j.end(), [](const QuestProgress& q) {
            return q.id == "legacy_2_agent_of_the_empire";  // offered, not taken for them
        }));
    }
    // Squill Diving done before it handed on: the Theme Park's first part,
    // or Tracking the Head once Jabba's park is done.
    std::vector<QuestProgress> diver = {{"legacy_2_squill_diving", 2, 0, true}};
    CHECK(ids(diver) == std::vector<std::string>{"legacy_2_the_palace_gate"});
    // (In Jabba's Theme Park already: its parts lead to Jabba, who offers Tracking the Head.)
    std::vector<QuestProgress> in_park = {{"legacy_2_squill_diving", 2, 0, true},
                                          {"jabba_1_reelo_baruk", 4, 0, true},
                                          {"jabba_2_see_ree_yees", 1, 0, true},
                                          {"jabba_2_ree_yees", 1, 0, false}};
    CHECK(ids(in_park).empty());
    std::vector<QuestProgress> friend_of_jabba = {{"legacy_2_squill_diving", 2, 0, true}, {"jabba_7_jabba", 4, 0, true}};
    for (const char* part : {"jabba_1_reelo_baruk", "jabba_2_ree_yees", "jabba_3_ephant_mon", "jabba_4_porcellus",
                             "jabba_5_barada", "jabba_6_bib_fortuna"}) {
        friend_of_jabba.push_back({part, 1, 0, true});
    }
    CHECK(ids(friend_of_jabba) == std::vector<std::string>{"legacy_2_jabbas_audience"});
    // A full journal waits for room.
    std::vector<QuestProgress> full = {{"legacy_1_starting_the_search_imperial", 1, 0, true},
                                       {"legacy_2_darklighter_cache", 4, 0, true}};
    for (int i = 0; i < max_active_quests; ++i) full.push_back({std::format("legacy_6_x{}", i), 0, 0, false});
    CHECK(ids(full).empty());

    // Through a server: saved journals, then joining (combat level 1 here,
    // with no professions: the cache's hand-off waits for level 6, Find
    // Dunir, level 10's, opens at 1).
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Gapper", {0, 0, 0}, 0);
    std::vector<QuestProgress> saved = {{"legacy_1_short_walk", 1, 0, true},
                                        {"legacy_1_respect", 2, 0, true},
                                        {"legacy_1_starting_the_search_imperial", 1, 0, true},
                                        {"legacy_2_darklighter_cache", 4, 0, true}};
    store.save_quests(rec.id, saved);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&book, {}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Gapper"});
    double now = 0;
    for (; now < 0.6; now += 1.0 / 60.0) {
        server.update(now);
        client.update(now);
    }
    const auto journal = server.quests_of(client.entity_id());
    const auto holds = [](const std::vector<QuestProgress>& in, const char* id) {
        return std::any_of(in.begin(), in.end(), [&](const QuestProgress& q) { return q.id == id && !q.done; });
    };
    CHECK(journal != nullptr && holds(*journal, "legacy_1_find_dunir"));
    CHECK(journal != nullptr && !holds(*journal, "legacy_2_agent_of_the_empire"));  // (level 1)
    CHECK(holds(store.list_quests(rec.id), "legacy_1_find_dunir"));  // saved
    client.disconnect();
    for (const double end = now + 0.1; now < end; now += 1.0 / 60.0) server.update(now);
}

void test_ambush_steps() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ambush_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        "[quest]\nId = statue\nTitle = Statue\n"
        "[step]\nKind = talk_to\nNpc = Tarc\nAmbush = gundark 2\n"
        "[step]\nKind = kill\nTarget = gundark\nCount = 9\nAmbush = gundark 3 3\n"
        "[quest]\nId = bomb\nTitle = Bomb\n"
        "[step]\nKind = kill\nTarget = droid\nTime = 60\nTimeoutAmbush = womp_rat 10\n");
    const QuestDef* statue = book.find("statue");
    const QuestDef* bomb = book.find("bomb");
    CHECK(statue != nullptr && statue->steps[1].ambush == (QuestAmbush{"gundark", 3, 3}) &&
          statue->steps[0].ambush == (QuestAmbush{"gundark", 2, 1}));
    CHECK(bomb != nullptr && bomb->steps[0].timeout_ambush == (QuestAmbush{"womp_rat", 10, 1}) &&
          bomb->steps[0].ambush.empty());
    if (statue == nullptr || bomb == nullptr) return;
    std::vector<QuestProgress> journal;
    QuestEffects taken = book.accept(journal, *statue);  // the first step's, on taking it
    CHECK(taken.ambushes.size() == 1 && taken.ambushes[0].quest_id == "statue" &&
          taken.ambushes[0].ambush.count == 2);
    QuestEffects next = book.on_talk(journal, "Tarc", {});
    CHECK(next.ambushes.size() == 1 && next.ambushes[0].ambush.waves == 3);
    book.accept(journal, *bomb);
    book.tick(journal, 10);
    QuestEffects late = book.tick(journal, 70);
    CHECK(late.ambushes.size() == 1 && late.ambushes[0].ambush.type == "womp_rat" && late.ambushes[0].ambush.count == 10 &&
          late.ambushes[0].timeout && !taken.ambushes[0].timeout);
    bool threw = false;
    try {
        load("[quest]\nId = a\n[step]\nKind = talk_to\nNpc = X\nAmbush = gundark\n");  // no count
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    std::filesystem::remove_all(dir);
}

// Dying on a quest's fight (bug report 120): back to the step that starts
// it, as Lar's Homestead's bomb clock goes back to talking to Zef.
// Bug reports 110 and 139: the foes guarding a go_to step's spot come at a
// player before they reach it; those kills reach it and count for the kill
// step right after it (QuestBook::guards). Not a later step's, nor far off.
void test_guarded_spots() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_guard_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "q.ini")
        << "[quest]\nId = ridge\nTitle = Ridge\n"
           "[step]\nKind = go_to\nPosition = 0 0\nRadius = 10\nText = Find the camp\n"
           "[step]\nKind = kill\nTarget = raider\nCount = 3\nAmbush = raider 2\nText = Kill the raiders\n"
           "[quest]\nId = later\nTitle = Later\n"
           "[step]\nKind = go_to\nPosition = 0 0\nRadius = 10\n"
           "[step]\nKind = talk_to\nNpc = Cale\n"
           "[step]\nKind = kill\nTarget = raider\nCount = 1\n"
           "[quest]\nId = camp\nTitle = Camp\n"
           "[step]\nKind = go_to\nPosition = 0 0\nRadius = 10\n"
           "[step]\nKind = kill\nTarget = raider\nCount = 2\nPosition = 0 0\nRadius = 40\n"
           "[step]\nKind = kill\nTarget = raider_boss\nCount = 1\n"
           "[quest]\nId = ledger\nTitle = Ledger\n"
           "[step]\nKind = go_to\nPosition = 0 0\nRadius = 10\n"
           "[step]\nKind = kill\nTarget = raider\nCount = 2\nArea = 0 0 40\n"
           "[step]\nKind = collect\nItem = ledger\nCount = 1\nDropFrom = raider_boss\n"
           "[quest]\nId = officers\nTitle = Officers\n"
           "[step]\nKind = go_to\nPosition = 0 0\nRadius = 10\n"
           "[step]\nKind = kill\nTarget = raider\nCount = 2\nArea = 0 0 40\n"
           "[step]\nKind = kill\nTarget = raider_boss\nCount = 1\nArea = 0 0 40\n"
           "[step]\nKind = collect\nItem = computer\nCount = 2\nDropFrom = raider\nArea = 0 0 40\n";
    QuestBook book;
    book.load(dir / "q.ini");
    const QuestDef* ridge = book.find("ridge");
    const QuestDef* later = book.find("later");
    if (ridge == nullptr || later == nullptr) {
        CHECK(false);
        return;
    }
    std::vector<QuestProgress> journal;
    book.accept(journal, *ridge);
    book.accept(journal, *later);
    const KillTags raider{"raider", "", true};
    // Far off: nothing.
    CHECK(!book.on_kill(journal, raider, {0, 0, 300}).changed && journal[0].step == 0);
    CHECK(!QuestBook::guards(*ridge, 0, {"womp_rat", "", false}, {0, 0, 20}));
    // Coming at the player 60 m out: the spot's reached, the kill counted.
    QuestEffects near = book.on_kill(journal, raider, {0, 0, 60});
    CHECK(near.changed && journal[0].step == 1 && journal[0].count == 1);
    CHECK(near.ambushes.size() == 1 && near.ambushes[0].quest_id == "ridge");
    // A later step's (a talk between): not its kill.
    CHECK(journal[1].step == 0 && !QuestBook::guards(*later, 0, raider, {0, 0, 5}));
    // Living there, felled farther off: its home counts.
    KillTags homed = raider;
    homed.home = Vec3{0, 0, 40};
    homed.home_radius = 10;
    CHECK(QuestBook::guards(*ridge, 0, homed, {0, 0, 200}));

    // A camp's boss felled first, on the way there or among his gang: kept
    // for his step, which is done as the gang's is.
    const QuestDef* camp = book.find("camp");
    if (camp == nullptr) {
        CHECK(false);
        return;
    }
    std::vector<QuestProgress> book2;
    book.accept(book2, *camp);
    const KillTags boss{"raider_boss", "", true};
    CHECK(book.on_kill(book2, boss, {0, 0, 30}).changed && book2[0].step == 1 && book2[0].count == 0 &&
          book2[0].ahead == 1);
    book.on_kill(book2, boss, {0, 0, 30});  // (a second: he's wanted once)
    CHECK(book2[0].ahead == 1);
    book.on_kill(book2, raider, {0, 0, 30});
    QuestEffects last = book.on_kill(book2, raider, {0, 0, 30});
    CHECK(book2[0].done && last.completed == (std::vector<std::string>{"camp"}));
    // There first, the same.
    std::vector<QuestProgress> book3;
    book.accept(book3, *camp);
    book.on_position(book3, {0, 0, 0});
    book.on_kill(book3, boss, {0, 0, 5});
    CHECK(book3[0].step == 1 && book3[0].ahead == 1);
    // Far off (his step has no area; the gang's is 40 m round): not his.
    std::vector<QuestProgress> book4;
    book.accept(book4, *camp);
    book.on_position(book4, {0, 0, 0});
    book.on_kill(book4, boss, {0, 0, 400});
    CHECK(book4[0].step == 1 && book4[0].ahead == 0);

    // The boss carrying the collect step's ledger, felled before it: his
    // ledger then (and only while it's still wanted).
    const QuestDef* ledger = book.find("ledger");
    if (ledger == nullptr) {
        CHECK(false);
        return;
    }
    std::vector<QuestProgress> book5;
    book.accept(book5, *ledger);
    QuestEffects dropped = book.on_kill(book5, boss, {0, 0, 20});
    CHECK(book5[0].step == 1 && dropped.grant == (std::vector<std::string>{"ledger"}));
    CHECK(book.on_kill(book5, boss, {0, 0, 20}, [](std::string_view) { return 1; }).grant.empty());
    book.on_kill(book5, raider, {0, 0, 20});
    book.on_kill(book5, raider, {0, 0, 20});
    CHECK(book5[0].step == 2);
    book.on_inventory(book5, [](const std::string& item) { return item == "ledger" ? 1 : 0; });
    CHECK(book5[0].done);
    // Past the officers' step: the gang's computers drop in the gang's.
    const QuestDef* officers = book.find("officers");
    CHECK(officers != nullptr && QuestBook::drops_early(*officers, 1, raider, {0, 0, 20}) == 3 &&
          QuestBook::drops_early(*officers, 2, raider, {0, 0, 20}) == 3 &&
          QuestBook::drops_early(*officers, 1, raider, {0, 0, 900}) == -1 &&
          QuestBook::drops_early(*ledger, 1, raider, {0, 0, 20}) == -1);
    std::filesystem::remove_all(dir);
}

void test_death_steps() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_death_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    QuestBook book = load(
        // The Frame's: an assassin, against the clock, back to the talk.
        "[quest]\nId = frame\nTitle = The Frame\n"
        "[step]\nKind = talk_to\nNpc = Lady Valarian\nText = Demand the credits\n"
        "[step]\nKind = kill\nTarget = titus\nAmbush = titus 1\nTime = 600\nTimeout = 1\n"
        "[step]\nKind = talk_to\nNpc = Cale\n"
        // An ambush with no clock: back to the place that springs it.
        "[quest]\nId = cave\nTitle = Cave\n"
        "[step]\nKind = go_to\nPosition = 0 0\nRadius = 10\nText = Go to the cave\n"
        "[step]\nKind = kill\nTarget = gundark\nCount = 3\nAmbush = gundark 3\n"
        // Against the clock, no Timeout: back to itself, nothing to start
        // again (no change); Death = no, whatever its Timeout: nothing.
        "[quest]\nId = hunt\nTitle = Hunt\n"
        "[step]\nKind = kill\nTarget = womp_rat\nCount = 5\nTime = 300\n"
        "[step]\nKind = kill\nTarget = womp_rat\nCount = 5\nTime = 300\nTimeout = 1\nDeath = no\n"
        // Named: Death = 1; and an ambush first, nothing before it to spring it again.
        "[quest]\nId = named\nTitle = Named\n"
        "[step]\nKind = kill\nTarget = gundark\nAmbush = gundark 1\n"
        "[step]\nKind = collect\nItem = hide\nCount = 1\nDeath = 1\n");
    const QuestDef* frame = book.find("frame");
    const QuestDef* cave = book.find("cave");
    const QuestDef* hunt = book.find("hunt");
    const QuestDef* named = book.find("named");
    if (frame == nullptr || cave == nullptr || hunt == nullptr || named == nullptr) {
        CHECK(false);
        return;
    }
    CHECK(QuestBook::death_step(*frame, 1) == 0 && QuestBook::death_step(*frame, 0) == -1 &&
          QuestBook::death_step(*frame, 2) == -1);
    CHECK(QuestBook::death_step(*cave, 1) == 0 && QuestBook::death_step(*cave, 0) == -1);
    CHECK(QuestBook::death_step(*hunt, 0) == -1 && QuestBook::death_step(*hunt, 1) == -1);
    CHECK(QuestBook::death_step(*named, 0) == -1 && QuestBook::death_step(*named, 1) == 0);

    std::vector<QuestProgress> journal;
    book.accept(journal, *frame);
    book.on_talk(journal, "Lady Valarian", {});
    book.tick(journal, 10);
    CHECK(journal[0].step == 1 && journal[0].deadline > 0);
    book.accept(journal, *cave);
    book.on_position(journal, {0, 0, 0});
    book.on_kill(journal, {"gundark", "", false}, {0, 0, 0});
    CHECK(journal[1].step == 1 && journal[1].count == 1);
    QuestEffects died = book.on_death(journal);
    CHECK(died.changed && died.rewound == (std::vector<std::string>{"frame", "cave"}));
    CHECK(journal[0].step == 0 && journal[0].deadline == 0 && journal[1].step == 0 && journal[1].count == 0);
    CHECK(died.notes.size() == 2 && died.notes[0].text == "The Frame: you died. Demand the credits");
    // Started again, the assassin comes again.
    QuestEffects again = book.on_talk(journal, "Lady Valarian", {});
    CHECK(journal[0].step == 1 && again.ambushes.size() == 1 && again.ambushes[0].ambush.type == "titus");
    // Nothing to send back: no change.
    std::vector<QuestProgress> calm = {{"frame", 2, 0, false}};
    CHECK(!book.on_death(calm).changed && calm[0].step == 2);

    bool threw = false;
    try {
        load("[quest]\nId = a\n[step]\nKind = talk_to\nNpc = X\nDeath = 2\n");  // after its own
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    std::filesystem::remove_all(dir);
}

// Through a server: an ambush's waves, one after the other as each falls;
// its dead taken away a minute later, and the rest when the player leaves.
void test_server_ambush() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    for (const auto& [id, waves] : {std::pair{"waves", 2}, std::pair{"single", 1}}) {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = "Vourk";
        QuestStep fight;
        fight.kind = QuestStepKind::kill;
        fight.target = "rat";
        fight.count = 10;
        fight.ambush = {"rat", 2, waves};
        def.steps = {fight};
        book.add(def);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    std::vector<std::vector<uint32_t>> waves;
    std::vector<uint32_t> retired;
    uint32_t target = 0;
    server.on_spawn_ambush = [&](const std::string& type, int count, Vec3 at, uint32_t player, bool) {
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 2;
        std::vector<uint32_t> out;
        for (int i = 0; i < count; ++i) {
            out.push_back(server.add_combat_npc(type == "rat" ? "Rat" : type, {at.x + 15 + i, 0, at.z}, 0, 0, spec));
        }
        target = player;
        waves.push_back(out);
        return out;
    };
    server.on_retire_mark = [&](const std::vector<uint32_t>& gone) {
        retired.insert(retired.end(), gone.begin(), gone.end());
    };
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Bait"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("waves");
    run(0.5);
    CHECK(waves.size() == 1 && waves[0].size() == 2 && target == client.entity_id());
    CHECK(client.player_status().notice.find("Ambush! (2 waves)") != std::string::npos);
    for (const uint32_t e : waves[0]) server.remove_npc(e);  // (as good as dead)
    run(0.5);
    CHECK(waves.size() == 2 && retired.empty());  // the second wave
    for (const uint32_t e : waves[1]) server.remove_npc(e);
    run(5);
    CHECK(waves.size() == 2 && retired.empty());  // no third; its dead lie a while
    run(60);
    CHECK(retired.size() == 4);
    // One under way when the player leaves: taken back.
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("single");
    run(0.5);
    CHECK(waves.size() == 3);
    client.disconnect();
    run(0.2);
    CHECK(retired.size() == 6);
}

// A person who turns on the player once talked to (the Legacy's Lucien:
// QuestStep::turns), and a foe who gives up instead of dying (Balfur, Ponda
// Baba: NpcCombatSpec::surrenders).
void test_server_turns() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    {
        QuestDef def;
        def.id = "bountied";
        def.title = "Bountied!";
        def.giver = "Vourk";
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Lucien";
        talk.turns = "lucien";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "lucien";
        def.steps = {talk, kill};
        book.add(def);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    const uint32_t lucien = server.add_npc("Lucien", {-3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}, {lucien, "Lucien", {-3, 0, 0}, false}}, {});
    std::vector<uint32_t> spawned;
    std::vector<Vec3> spots;
    bool on_spot = false;
    server.on_spawn_ambush = [&](const std::string& type, int count, Vec3 at, uint32_t, bool spot) {
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.surrenders = true;
        std::vector<uint32_t> out;
        for (int i = 0; i < count; ++i) out.push_back(server.add_combat_npc(type, at, 0, 0, spec));
        spawned.insert(spawned.end(), out.begin(), out.end());
        spots.push_back(at);
        on_spot = spot;
        return out;
    };
    server.on_retire_mark = [&](const std::vector<uint32_t>& gone) {
        for (const uint32_t e : gone) server.remove_npc(e);
    };
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Hunter"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto sees = [&](uint32_t entity) {
        const auto all = client.remotes();
        return std::any_of(all.begin(), all.end(), [&](const auto& r) { return r.id == entity; });
    };
    run(0.5);
    CHECK(sees(lucien));
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("bountied");
    run(0.3);
    client.talk_to(lucien);
    run(0.5);
    CHECK(spawned.size() == 1 && on_spot && spots[0].x == -3);  // where he stood
    CHECK(client.player_status().notice.find("Lucien turns on you!") != std::string::npos);
    CHECK(!sees(lucien) && sees(spawned[0]));  // the person gone, the foe in his place
    client.talk_to(lucien);  // (not there to talk to)
    run(0.3);
    CHECK(spawned.size() == 1);
    // Got away from him: the fight lapses, he's back, and turns again.
    server.remove_npc(spawned[0]);
    run(70);
    CHECK(sees(lucien));
    client.talk_to(lucien);
    run(0.5);
    CHECK(spawned.size() == 2 && !sees(lucien));
    // Beaten, he gives up: down, kneeling, and he counts.
    server.npc_melee(0, spawned[1], 1e6, DamageType::laser);
    run(0.3);
    const auto info = server.npc_info(spawned[1]);
    CHECK(info && info->life == Life::dead);
    const auto all = client.remotes();
    const auto shown = std::find_if(all.begin(), all.end(), [&](const auto& r) { return r.id == spawned[1]; });
    CHECK(shown != all.end() && shown->pose == GameServer::surrendered_pose);
    server.quest_kill(client.entity_id(), KillTags{"lucien"}, spots[1]);
    run(0.3);
    CHECK(client.quests().completed.size() == 1);
}

// Guild factions (Legacy phase 1e): the catalog's [group]s, quests'
// Reputation and Rank rewards (each naming a group, and a rank of its), and
// the blueprints their quartermasters sell.
void test_group_rewards() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const ReputationGroup* rsf = catalog.group("rsf");
    CHECK(catalog.group("jabba") && catalog.group("swoop") && catalog.group("corsec") && rsf &&
          rsf->ranks.size() == 7 && rsf->ranks.front() == "Private" && rsf->ranks.back() == "Lieutenant");
    CHECK(town_reputation_key("anchorhead") == "town:anchorhead" && town_reputation_key("group:jabba") == "group:jabba");
    const ItemDef* ee3 = catalog.find("bp_wp_carbine_ee3");
    // (Bounty Hunter Armor again since Chitin became the basic heavy set,
    // 2026-12-24. Marine Armor was Nashal's then; since 2026-12-26 it's the
    // Rebel quartermaster's light set, for Faction Points, 14e6b5cf.)
    const ItemDef* hunter = catalog.find("bp_armor_bounty_hunter");
    const ItemDef* marine = catalog.find("bp_armor_marine");
    // (x5 with every city blueprint, 2026-12-28: 4,000 and 18,000 before.)
    CHECK(ee3 && ee3->town == "group:jabba" && ee3->required_rank == RepTier::friendly && ee3->cost_credits == 20000);
    CHECK(hunter && hunter->town == "group:jabba" && hunter->required_rank == RepTier::honored &&
          hunter->cost_credits == 90000);
    CHECK(marine && marine->faction == "rebellion" && marine->town.empty() &&
          marine->required_rank == RepTier::honored && marine->cost_faction_points > 0);
    CHECK(catalog.find("bp_armor_chitin") == nullptr);
    CHECK(catalog.find("bp_wp_melee_rsf_sword") && catalog.find("bp_wp_melee_rsf_sword")->town == "group:rsf");

    // Every shipped Reputation and Rank names a group (and a rank of its).
    for (const char* file : {"tatooine.ini", "naboo.ini", "corellia.ini", "talus.ini"}) {
        QuestBook book;
        book.load(root / "game" / "hubs" / "legacy" / "quests" / file);
        for (const QuestDef& def : book.quests()) {
            for (const auto& [id, amount] : def.reward.reputation) {
                const std::string faction = normalize_faction(id);  // (or a playable faction's)
                CHECK((catalog.group(id) != nullptr || faction == "rebellion" || faction == "empire") && amount > 0);
            }
            for (const auto& [id, rank] : def.reward.ranks) {
                const ReputationGroup* g = catalog.group(id);
                CHECK(g != nullptr && std::find(g->ranks.begin(), g->ranks.end(), rank) != g->ranks.end());
            }
        }
        if (std::string(file) == "tatooine.ini") {
            const QuestDef* pods = book.find("legacy_2_pod_retrieval");
            CHECK(pods && pods->reward.reputation == (std::vector<std::pair<std::string, int64_t>>{{"swoop", 3000}}));
            int64_t jabba = 0;
            for (const QuestDef& def : book.quests()) {
                for (const auto& [id, amount] : def.reward.reputation) jabba += id == "jabba" ? amount : 0;
            }
            CHECK(jabba >= 9000);  // the Marine Armor's Honored is in reach
        } else if (std::string(file) == "naboo.ini") {
            const QuestDef* catch_him = book.find("legacy_3_catch_escaped_murderer");
            CHECK(catch_him && catch_him->reward.ranks == (std::vector<std::pair<std::string, std::string>>{
                                                             {"rsf", "Lieutenant"}}));
        } else if (std::string(file) == "corellia.ini") {
            int64_t corsec = 0;
            for (const QuestDef& def : book.quests()) {
                for (const auto& [id, amount] : def.reward.reputation) corsec += id == "corsec" ? amount : 0;
            }
            CHECK(corsec >= 12000);  // Part 6 alone: Jasper's cases
        }
    }
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_group_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto throws = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        try {
            QuestBook book;
            book.load(dir / "q.ini");
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    CHECK(throws("[quest]\nId = a\nReputation = jabba\n[step]\nKind = talk_to\nNpc = X\n"));      // no amount
    CHECK(throws("[quest]\nId = a\nReputation = jabba lots\n[step]\nKind = talk_to\nNpc = X\n"));
    CHECK(!throws("[quest]\nId = a\nRank = rsf Lance Corporal\n[step]\nKind = talk_to\nNpc = X\n"));
    std::filesystem::remove_all(dir);
}

// Through a server, with a store: a quest's guild faction standing and rank
// (never lowered), and a guild faction's quartermaster selling for it.
// Quests that need a standing (Standing =), or one of several things
// (RequiresAny =: Tracking the Head's theme park or a pilot's Jabba standing),
// and a quest's blessing (Buff =).
void test_standing_requirements() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_standing_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    const auto standing = parse_quest_standing("jabba honored");
    CHECK(standing && standing->key == "group:jabba" && standing->amount == 9000);
    const auto rebel = parse_quest_standing("rebel 1500");
    CHECK(rebel && rebel->key == "rebellion" && rebel->amount == 1500);
    CHECK(parse_quest_standing("town:theed friendly") && parse_quest_standing("town:theed friendly")->amount == 3000);
    CHECK(!parse_quest_standing("jabba") && !parse_quest_standing("jabba lots") && !parse_quest_standing("a b c"));

    QuestBook book = load(
        "[quest]\nId = park\nTitle = Theme Park\nGiver = Jabba\n[step]\nKind = talk_to\nNpc = Jabba\n"
        "[quest]\nId = head\nTitle = Tracking the Head\nGiver = Jabba\nRequiresAny = park, jabba honored\n"
        "[step]\nKind = talk_to\nNpc = Jabba\n"
        "[quest]\nId = imperial\nTitle = For the Empire\nGiver = Vox\nStanding = empire friendly\n"
        "Reputation = empire 500\nBuff = max_health * 1.05\nBuff = max_energy * 1.05\nBuffMinutes = 60\n"
        "BuffName = The Grace of Shmi\n[step]\nKind = talk_to\nNpc = Vox\n");
    const QuestDef* head = book.find("head");
    const QuestDef* imperial = book.find("imperial");
    CHECK(head && head->any_quests == std::vector<std::string>{"park"} && head->any_standing.size() == 1);
    CHECK(imperial && imperial->standing.size() == 1 && imperial->reward.buff.size() == 2 &&
          imperial->reward.buff_minutes == 60 && imperial->reward.buff_name == "The Grace of Shmi");
    if (!head || !imperial) return;
    book.set_standing_names({{"group:jabba", "Jabba the Hutt"}, {"empire", "the Galactic Empire"}});
    std::vector<QuestProgress> journal;
    QuestStandings standings;
    CHECK(book.offered_by("Jabba", journal, &standings).size() == 1);  // the park only
    CHECK(!book.can_accept(*head, journal, &standings) && !book.can_accept(*imperial, journal, &standings));
    CHECK(book.why_none("Vox", journal, &standings) ==
          "Vox has work for you once you have Friendly standing with the Galactic Empire.");
    standings["group:jabba"] = 9000;  // a pilot's way in
    CHECK(book.can_accept(*head, journal, &standings));
    standings.clear();
    journal.push_back({"park", 1, 0, true});  // the theme park's way
    CHECK(book.can_accept(*head, journal, &standings));
    CHECK(book.can_accept(*head, journal));  // (no standings: the park still counts)
    journal.clear();
    CHECK(book.why_none("Jabba", {{"park", 0, 0, false}}, &standings).find("already doing") != std::string::npos);
    standings["empire"] = 3000;
    CHECK(book.can_accept(*imperial, journal, &standings));

    bool threw = false;
    try {
        load("[quest]\nId = x\nStanding = jabba\n[step]\nKind = talk_to\nNpc = A\n");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    threw = false;
    try {
        load("[quest]\nId = x\nBuff = max_health * 1.1\n[step]\nKind = talk_to\nNpc = A\n");  // no BuffMinutes
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    std::filesystem::remove_all(dir);
}

void test_server_groups() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_group_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    SpecialistBook specialists;  // (effects reach the client with the specialist sync)
    specialists.load(root / "game" / "professions" / "specialists.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    const auto quest = [&](const std::string& id, std::vector<std::pair<std::string, int64_t>> rep,
                           std::vector<std::pair<std::string, std::string>> ranks) {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = "Bib";
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Bib";
        def.steps = {talk};
        def.reward.credits = 5000;
        def.reward.reputation = std::move(rep);
        def.reward.ranks = std::move(ranks);
        book.add(def);
    };
    quest("errand", {{"jabba", 3500}}, {{"rsf", "Corporal"}});
    quest("lesser", {{"rsf", 100}}, {{"rsf", "Private"}});
    quest("rebel", {{"rebel", 600}}, {});  // a playable faction's standing
    {
        QuestDef blessed = *book.find("rebel");
        blessed.id = "blessed";
        blessed.reward.reputation.clear();
        blessed.reward.buff = {"max_health * 1.05"};
        blessed.reward.buff_minutes = 60;
        blessed.reward.buff_name = "The Grace of Shmi";
        blessed.standing = {QuestStanding{"group:jabba", 3000}};  // after the errand's 3500
        book.add(blessed);
    }
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.specialists = &specialists;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        const uint32_t bib = server.add_npc("Bib", {3, 0, 0}, 0, 1);
        server.set_quests(&book, {{bib, "Bib", {3, 0, 0}, true}}, {});
        server.set_quartermasters({{"Jabba's Quartermaster", "neutral", {0, 0, -3}, 4, "group:jabba", "Jabba the Hutt"}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Hireling"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto rep = [&](const std::string& key) {
            const auto it = client.reputation().find(key);
            return it == client.reputation().end() ? int64_t(0) : it->second;
        };
        run(0.5);
        client.request_spawn(0, 0);  // (a blessing takes on the living)
        run(0.5);
        client.talk_to(bib);
        run(0.3);
        {
            // The offer says the standing and rank, and the blessed quest waits on Jabba's standing.
            bool said = false, blessed_offered = false;
            for (const net::QuestInfo& offer : client.quests().offers) {
                if (offer.id == "errand") {
                    said = offer.standing == std::vector<std::string>{"+3500 Jabba the Hutt standing",
                                                                      "Rank: Corporal (Royal Security Forces)"};
                }
                blessed_offered = blessed_offered || offer.id == "blessed";
            }
            CHECK(said && !blessed_offered);
        }
        for (const char* id : {"errand", "lesser", "rebel", "blessed"}) {
            client.talk_to(bib);
            run(0.3);
            client.accept_quest(id);
            run(0.3);
            client.talk_to(bib);  // done
            run(0.5);
        }
        CHECK(rep("group:jabba") == 3500 && rep("group:rsf") == 100 && rep("rebellion") == 600);
        {
            const std::vector<QuestProgress>* journal = server.quests_of(client.entity_id());
            CHECK(journal && std::any_of(journal->begin(), journal->end(), [](const QuestProgress& p) {
                      return p.id == "blessed" && p.done;
                  }));
            const auto& effects = client.specialist().effects;
            CHECK(std::any_of(effects.begin(), effects.end(), [](const net::EffectStatus& e) {
                      return e.name == "The Grace of Shmi" && e.remaining > 3500;
                  }));
        }
        CHECK(rep("rank:rsf") == 3);  // Corporal, not lowered to Private
        client.buy_item("bp_armor_bounty_hunter", false);  // needs Honored
        run(0.3);
        CHECK(client.player_status().notice.find("Requires Honored standing with Jabba the Hutt") != std::string::npos);
        client.buy_item("bp_wp_carbine_ee3", false);  // Friendly: 3500 will do
        run(0.3);
        CHECK(client.player_status().notice.find("Purchased") != std::string::npos);
        client.buy_item("bp_wp_pistol_dl44_metal", false);  // a town's: not Jabba's to sell
        run(0.3);
        const auto holds = [&](const std::string& id) {
            return std::any_of(client.items().begin(), client.items().end(),
                               [&](const ItemInstance& item) { return item.def_id == id; });
        };
        CHECK(holds("bp_wp_carbine_ee3") && !holds("bp_wp_pistol_dl44_metal") && !holds("bp_armor_bounty_hunter"));
        client.disconnect();
        run(0.1);
    }
    {
        SqliteCharacterStore store(db_path);  // saved
        const auto character = store.find_by_name("Hireling");
        CHECK(character.has_value());
        if (character) {
            const auto saved = store.list_reputation(character->id);
            CHECK(saved.contains("group:jabba") && saved.at("group:jabba") == 3500 && saved.at("rank:rsf") == 3);
        }
    }
    std::filesystem::remove(db_path);
}

} // namespace

// The Legacy's part 3 on Naboo: Theed's hub (with its towns) holds its people
// and enemies, and the chain runs on from Tatooine to the side's agent.
void test_naboo_quests() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "theed.ini");
    check_planet_quests(hub, catalog, "naboo");
    const QuestDef* droid = hub.quests.find("legacy_2_putting_it_together");
    const std::vector<std::string> both_sides = {"legacy_3_to_naboo_rebel", "legacy_3_to_naboo_imperial"};
    CHECK(droid != nullptr && droid->next == both_sides);
    // Only the side met in Starting the Search opens.
    std::vector<QuestProgress> imperial = {{"legacy_1_starting_the_search_imperial", 1, 0, true},
                                           {"legacy_2_putting_it_together", 1, 0, true}};
    const QuestDef* rebel_way = hub.quests.find("legacy_3_to_naboo_rebel");
    const QuestDef* imperial_way = hub.quests.find("legacy_3_to_naboo_imperial");
    CHECK(rebel_way != nullptr && imperial_way != nullptr);
    CHECK(!hub.quests.open_to(*rebel_way, imperial) && hub.quests.open_to(*imperial_way, imperial));
    // The Life and Death of Jonni Skaak starts with Typho's report, his
    // journal in hand; it ends at his mother's gravestone in Kaadara.
    const QuestDef* tipping = hub.quests.find("legacy_3_tipping_the_balance");
    CHECK(tipping != nullptr &&
          tipping->next == (std::vector<std::string>{"legacy_3_report_to_typho", "legacy_3_jonni_skaak"}));
    const QuestDef* jonni = hub.quests.find("legacy_3_jonni_skaak");
    CHECK(jonni != nullptr && jonni->grants == std::vector<std::string>{"quest_legacy_jonni_journal"} &&
          jonni->steps.size() == 8 && jonni->steps[4].spots.size() == 12 && jonni->steps.back().kind == QuestStepKind::use);
    for (const char* foe : {"noctur_lan"}) {
        CHECK(std::any_of(hub.spawns->creatures.begin(), hub.spawns->creatures.end(),
                          [&](const CreatureArchetype& c) { return c.id == foe; }));
    }
    for (const char* foe : {"beachcomber", "lonnley_bolgar", "borvo_thug"}) {
        CHECK(std::any_of(hub.spawns->camps.begin(), hub.spawns->camps.end(), [&](const CampSpawn& camp) {
            return std::find(camp.members.begin(), camp.members.end(), foe) != camp.members.end();
        }));
    }
    // Typho's three routes rule each other out; the patrol skips to the Stronghold.
    std::vector<QuestProgress> marine = {{"legacy_3_report_to_typho", 1, 0, true}};
    const auto routes = hub.quests.offered_by("Lt. Col. Typho", marine);
    CHECK(routes.size() == 3);
    const QuestDef* patrol = hub.quests.find("legacy_3_patrolling_for_typho");
    CHECK(patrol != nullptr && patrol->steps[0].kind == QuestStepKind::battle);
    hub.quests.accept(marine, *patrol);
    CHECK(hub.quests.offered_by("Lt. Col. Typho", marine).empty());
    CHECK(hub.quests.skip(marine, "legacy_3_patrolling_for_typho").changed &&
          marine.back().id == "legacy_3_typho_stronghold");
    for (const char* route : {"legacy_3_typho_stronghold", "legacy_3_typho_police_work", "legacy_3_naboo_pirates_attack"}) {
        const QuestDef* def = hub.quests.find(route);
        CHECK(def != nullptr && def->next == std::vector<std::string>{"legacy_3_report_to_pooja"});
    }
    // The RSF computer stands up in Theed Palace.
    const QuestDef* police = hub.quests.find("legacy_3_typho_police_work");
    CHECK(police != nullptr && police->steps[4].kind == QuestStepKind::use && police->steps[4].spot_heights);
    // Pooja's two tasks, the attack and Hugo's son, each a chain of hand-offs.
    std::vector<QuestProgress> theed = {{"legacy_3_report_to_pooja", 1, 0, true}};
    const auto pooja = hub.quests.offered_by("Pooja Naberrie", theed);
    CHECK(pooja.size() == 2);
    for (const char* id : {"legacy_3_aftermath", "legacy_3_tap_the_communication", "legacy_3_neural_boosters",
                           "legacy_3_skaak_dirty_work", "legacy_3_return_to_hugo", "legacy_3_darkwalker_deeds"}) {
        const QuestDef* def = hub.quests.find(id);
        CHECK(def != nullptr && def->next.size() == 1);
    }
    // Bragg's tap counts any of each gang; the Mummers' bombs are in the bunker's rooms.
    const QuestDef* tap = hub.quests.find("legacy_3_tap_the_communication");
    CHECK(tap != nullptr && tap->steps.size() == 9 && tap->steps[4].target == "Mummers");
    const QuestDef* terror = hub.quests.find("legacy_3_bring_terror");
    CHECK(terror != nullptr && terror->steps[3].spots.size() == 9 && terror->steps[3].spot_heights);
    const QuestDef* karl = hub.quests.find("legacy_3_rescue_karl");
    CHECK(karl != nullptr && karl->steps[1].target == "solon_gaw" && karl->steps[3].target == "marcus_gaw" &&
          karl->steps.back().npc == "Pooja Naberrie");
    // Khartoor waits for both of Pooja's tasks: each chain's end names her, and
    // she opens only once the other is done too.
    const QuestDef* khartoor = hub.quests.find("legacy_3_report_to_khartoor");
    CHECK(khartoor != nullptr && terror->next == std::vector<std::string>{"legacy_3_report_to_khartoor"} &&
          karl->next == terror->next);
    std::vector<QuestProgress> one_task = {{"legacy_3_bring_terror", 1, 0, true}};
    CHECK(!hub.quests.open_to(*khartoor, one_task));
    one_task.push_back({"legacy_3_rescue_karl", 1, 0, true});
    CHECK(hub.quests.open_to(*khartoor, one_task));
    // The hunt: six West Side stashes, ale from the cantina for Hunnos's father,
    // and Hunnos in the ranch house; Pooja closes it.
    const QuestDef* find = hub.quests.find("legacy_3_find_escaped_murderer");
    CHECK(find != nullptr && find->steps[1].spots.size() == 6 && !find->steps[1].spot_heights);
    CHECK(find->steps[4].gives == "quest_legacy_corellian_ale" && find->steps[4].spot_heights &&
          find->steps[5].kind == QuestStepKind::deliver && find->steps[5].npc == "Ados Jarkey");
    const QuestDef* chase = hub.quests.find("legacy_3_chase_escaped_murderer");
    CHECK(chase != nullptr && chase->steps[3].target == "dubbin_sharr" && chase->steps[4].target == "Skaak Tippers");
    const QuestDef* caught = hub.quests.find("legacy_3_catch_escaped_murderer");
    CHECK(caught != nullptr && caught->steps[3].target == "hunnos_jarkey" &&
          caught->steps.back().npc == "Pooja Naberrie");
    // Part 4: Pooja opens the RSF mainframe; the computer hands on module by
    // module (the mouse droid's chip, then Borvo's vault, eight terminals on
    // the floors you can walk to), and each ends back at the computer.
    CHECK(caught->next == std::vector<std::string>{"legacy_4_rsf_mainframe"});
    std::vector<QuestProgress> lieutenant = {{"legacy_3_catch_escaped_murderer", 1, 0, true}};
    const auto mainframe = hub.quests.offered_by("Pooja Naberrie", lieutenant);
    CHECK(mainframe.size() == 1 && mainframe[0]->id == "legacy_4_rsf_mainframe");
    const QuestDef* mouse = hub.quests.find("legacy_4_mouse_droid");
    CHECK(mouse != nullptr && mouse->steps[0].drop_from == "legacy_mouse_droid");
    const QuestDef* vault = hub.quests.find("legacy_4_borvos_battle_droid");
    CHECK(vault != nullptr && vault->steps[0].npc == "Borvo the Hutt" && vault->steps[1].spots.size() == 8 &&
          vault->steps[1].spot_heights && vault->steps.back().target == "RSF Computer");
    // Part 5: Borvo's vault hands on to the droideka. Vance Groten's chores win
    // the beacon (the mercenaries' crate gives it; it's delivered to Hudmasse),
    // Tanoa Vills's parts the sequencer; then the droideka's chip, and Boss
    // Nass's five artifact quests at once. Each names the passcode as Next and
    // it requires all five, so the last one done starts it. The modules end
    // with the side met in Starting the Search.
    CHECK(vault->next == std::vector<std::string>{"legacy_5_the_droideka"});
    const QuestDef* droideka = hub.quests.find("legacy_5_the_droideka");
    CHECK(droideka != nullptr && droideka->steps[0].npc == "Professor Hudmasse");
    const QuestDef* mercs = hub.quests.find("legacy_5_beacon_from_mercenaries");
    CHECK(mercs != nullptr && mercs->steps[4].gives == "quest_legacy_security_beacon" &&
          mercs->steps[5].kind == QuestStepKind::deliver && mercs->steps[5].npc == "Professor Hudmasse");
    const QuestDef* shuttle = hub.quests.find("legacy_5_crashed_shuttle");
    CHECK(shuttle != nullptr && shuttle->reward.choices.size() == 2 && shuttle->steps[3].spots.size() == 7);  // the wiki's crates
    const QuestDef* nass = hub.quests.find("legacy_5_gungan_battle_droid");
    CHECK(nass != nullptr && nass->steps[0].npc == "Boss Nass" && nass->next.size() == 5);
    const QuestDef* passcode = hub.quests.find("legacy_5_ultragungan_passcode");
    CHECK(passcode != nullptr && passcode->prerequisites.size() == 5 && passcode->steps[1].spots.size() == 9);
    for (const std::string& artifact : nass->next) {
        const QuestDef* def = hub.quests.find(artifact);
        CHECK(def != nullptr && def->next == std::vector<std::string>{"legacy_5_ultragungan_passcode"});
        CHECK(std::find(passcode->prerequisites.begin(), passcode->prerequisites.end(), artifact) !=
              passcode->prerequisites.end());
    }
    const QuestDef* pieces = hub.quests.find("legacy_5_scattered_artifact");
    CHECK(pieces != nullptr && pieces->steps[0].spots.size() == 6 && pieces->steps[0].spot_heights);
    std::vector<QuestProgress> four_of_five = {{"legacy_5_gungan_battle_droid", 1, 0, true},
                                               {"legacy_5_artifact_maulers", 5, 0, true},
                                               {"legacy_5_artifact_skaak", 5, 0, true},
                                               {"legacy_5_artifact_muskegs", 4, 0, true},
                                               {"legacy_5_artifact_darkwalkers", 3, 0, true}};
    CHECK(!hub.quests.open_to(*passcode, four_of_five));
    four_of_five.push_back({"legacy_5_scattered_artifact", 1, 0, true});
    CHECK(hub.quests.open_to(*passcode, four_of_five));
    const QuestDef* last = hub.quests.find("legacy_5_ultragungan_battle_droid");
    CHECK(last != nullptr && last->steps.back().target == "RSF Computer" &&
          last->next == std::vector<std::string>({"legacy_5_droid_modules_rebel", "legacy_5_droid_modules_imperial"}));
    std::vector<QuestProgress> imperial_side = {{"legacy_1_starting_the_search_imperial", 1, 0, true},
                                                {"legacy_5_ultragungan_battle_droid", 2, 0, true}};
    CHECK(!hub.quests.open_to(*hub.quests.find("legacy_5_droid_modules_rebel"), imperial_side));
    CHECK(hub.quests.open_to(*hub.quests.find("legacy_5_droid_modules_imperial"), imperial_side));
    // The Imperial Themepark (docs/THEMEPARKS.md, T4): fifteen quests, each
    // needing the Empire as the player's side and the one before it, the
    // camouflage armor a piece a quest.
    const std::vector<std::string> imperial_park = {
        "imp_imperial_spy", "imp_spy_handler", "imp_force_sensitive_twilek", "imp_missing_courier",
        "imp_thwarting_rebels", "imp_rebel_starships", "imp_downed_transport", "imp_death_star_destruction",
        "imp_informant_meetings", "imp_emperor_queen_1", "imp_emperor_queen_2", "imp_emperor_queen_3",
        "imp_vader_inquiries_1", "imp_vader_inquiries_2", "imp_vader_inquiries_3"};
    const std::vector<QuestStanding> empire_side = {{"empire", 3000}};
    int camo_pieces = 0;
    for (size_t i = 0; i < imperial_park.size(); ++i) {
        const QuestDef* q = hub.quests.find(imperial_park[i]);
        CHECK(q != nullptr && q->park == "imperial" &&
              q->standing == empire_side &&
              (i == 0 ? q->prerequisites.empty()
                      : q->prerequisites == std::vector<std::string>{imperial_park[i - 1]}));
        if (q == nullptr) continue;
        for (const std::string& item : q->reward.items) {
            CHECK(catalog.find(item) != nullptr);
            if (item.starts_with("armor_imperial_forest_camo_")) ++camo_pieces;
        }
    }
    CHECK(camo_pieces == 8);
    const QuestDef* spy = hub.quests.find("imp_imperial_spy");
    CHECK(spy != nullptr && spy->giver == "Kaja Or'Zee" && spy->steps[0].spots.size() == 8 &&
          !spy->steps[0].spot_heights && spy->steps[3].spot_heights && spy->steps.back().npc == "Kaja Or'Zee");
    const QuestDef* queen3 = hub.quests.find("imp_emperor_queen_3");
    CHECK(queen3 != nullptr && queen3->steps[1].turns == "vurrha_jantsk" && queen3->steps[2].planet == "endor" &&
          queen3->steps[2].ambush.type == "jantsk_mercenary");
    const QuestDef* vader3 = hub.quests.find("imp_vader_inquiries_3");
    CHECK(vader3 != nullptr && vader3->steps[0].planet == "dathomir" && vader3->steps[1].planet == "tatooine" &&
          vader3->steps.back().npc == "Darth Vader");
    // Only the Empire's side opens the park: no standing, or a Rebel's, doesn't.
    const QuestStandings imperial_standing = {{"empire", 3000}};
    const QuestStandings rebel_standing = {{"rebellion", 9000}};
    CHECK(!hub.quests.open_to(*spy, {}));
    CHECK(!hub.quests.open_to(*spy, {}, &rebel_standing));
    CHECK(hub.quests.open_to(*spy, {}, &imperial_standing));
}

// Bug report 147: every planet's hub knows the other planets' quests (Getting
// Started's, each planet's own file's), so a journal's quests from anywhere
// are in the quest log there, their steps on their planet, and in their own
// pool; never offered or advanced there. An instance's hub, with none of its
// own, knows them all.
void test_other_planets_quests() {
    const auto root = repo_root();
    HubConfig theed = load_hub(root / "game" / "hubs" / "theed.ini");
    theed.quests.set_planet("naboo");  // (as Hub has it)
    const QuestBook& book = theed.quests;
    const QuestDef* offworld = book.find("gs_offworld");
    CHECK(offworld != nullptr && offworld->line == "starter" && offworld->planet == "tatooine" && !book.local(*offworld));
    if (offworld != nullptr) {
        for (const QuestStep& step : offworld->steps) CHECK(step.planet == "tatooine" && !book.here(step));
    }
    const QuestDef* ledger = book.find("the_valarian_ledger");  // (tatooine_quests.ini's)
    CHECK(ledger != nullptr && ledger->planet == "tatooine");
    const QuestDef* arrival = book.find("theed_arrival");  // its own, as they were
    CHECK(arrival != nullptr && arrival->planet.empty() && book.local(*arrival));
    // Its "learn a perk" step is gone (admin report 273): four steps, the
    // last the report back. Progress is saved by step index, so one saved on
    // the perk step (3) is on the report back now, one saved on the report
    // back (4, past the end) goes back onto it (fit_saved, at login), and
    // earlier steps stay as they were.
    if (arrival != nullptr) {
        CHECK(arrival->steps.size() == 4 && arrival->steps[3].kind == QuestStepKind::talk_to &&
              arrival->steps[3].npc == "Steward Aren Velis");
        CHECK(std::none_of(arrival->steps.begin(), arrival->steps.end(),
                           [](const QuestStep& s) { return s.kind == QuestStepKind::event && s.target == "learn"; }));
        CHECK(arrival->summary.find("trainer") == std::string::npos);
        std::vector<QuestProgress> saved = {
            {"theed_arrival", 2, 0, false}, {"theed_arrival", 3, 0, false}, {"theed_arrival", 4, 0, false}};
        CHECK(book.fit_saved(saved));
        CHECK(saved[0].step == 2 && saved[1].step == 3 && saved[2].step == 3 && saved[2].count == 0 &&
              !saved[2].done);
        CHECK(!book.fit_saved(saved));
        std::vector<QuestProgress> moved = {saved[2]};
        const QuestEffects reported = book.on_talk(moved, "Steward Aren Velis", [](const std::string&) { return 0; });
        CHECK(reported.changed && moved.size() == 1 && moved[0].done);
    }
    // The other planets' welcome quests lost theirs too (the owner,
    // 2026-12-24: every planet's but Mos Eisley's Getting Started ones). Each
    // had the perk step second to last, so the report back is the last step
    // and a saved index past the new end is fitted onto it.
    {
        struct Welcome {
            const char* id;
            const char* npc;
            size_t steps;
        };
        const Welcome welcomes[] = {
            {"cor_arrival", "Sergeant Teva Ardane", 4},
            {"dantooine_arrival", "Lieutenant Odan Vessk", 4},
            {"dath_arrival", "Administrator Tevar Quill", 4},
            {"endor_arrival", "Quartermaster Dessa Rook", 4},
            {"lok_welcome", "Tobin Rask", 4},
            {"rori_arrival", "Dispatcher Orra Vell", 4},
            {"rori_restuss_arrival", "Marshal Ila Brandt", 4},
            {"dearic_arrival", "Marshal Teran Vale", 4},
            {"yavin4_mining_arrival", "Foreman Dessa Korr", 4},
        };
        for (const Welcome& w : welcomes) {
            const QuestDef* def = book.find(w.id);
            CHECK(def != nullptr);
            if (def == nullptr || def->steps.empty()) continue;
            CHECK(std::none_of(def->steps.begin(), def->steps.end(), [](const QuestStep& s) {
                return s.kind == QuestStepKind::event && s.target == "learn";
            }));
            CHECK(def->steps.back().kind == QuestStepKind::talk_to);
            CHECK(def->summary.find("trainer") == std::string::npos);
            CHECK(def->steps.size() == w.steps && def->steps.back().npc == w.npc);
            std::vector<QuestProgress> past = {{w.id, static_cast<int>(def->steps.size()), 0, false}};
            CHECK(book.fit_saved(past));
            CHECK(past[0].step == static_cast<int>(def->steps.size()) - 1 && !past[0].done);
        }
    }
    CHECK(std::none_of(book.quests().begin(), book.quests().end(),
                       [](const QuestDef& def) { return def.id == "gs_offworld"; }));
    const std::vector<std::string> givers = book.givers();
    CHECK(std::find(givers.begin(), givers.end(), "Ilsa Marn") == givers.end());
    CHECK(book.offered_by("Ilsa Marn", {}).empty());
    // Getting Started's under way count in their own pool here too, not
    // against the journal's twelve.
    std::vector<QuestProgress> journal;
    for (const char* id : {"gs_offworld", "gs_architect", "gs_chef", "gs_junk_and_credits", "gs_mission_board"}) {
        journal.push_back({id, 0, 0, false});
        CHECK(book.find(id) != nullptr && book.find(id)->line == "starter");
    }
    for (int i = 0; i + 1 < max_active_quests; ++i) journal.push_back({std::format("elsewhere_{}", i), 0, 0, false});
    CHECK(arrival != nullptr && book.can_accept(*arrival, journal));
    // Nothing here advances a step that's on Tatooine.
    std::vector<QuestProgress> going = {{"gs_offworld", 1, 0, false}};
    CHECK(!book.on_event(going, "travel", "offworld").changed && going[0].step == 1);
    // A copy knows them too (hub_audit's, the tests').
    const QuestBook copy = book;
    CHECK(copy.find("gs_offworld") != nullptr && copy.find("gs_offworld")->planet == "tatooine");

    // Its hints name places as the galaxy does: "(Yavin 4)", "(Tatooine)",
    // and a step aboard an instance by the instance's name.
    CHECK(book.place_name("yavin4") == "Yavin 4" && book.place_name("tatooine") == "Tatooine" &&
          book.place_name("Yavin 4") == "Yavin 4" && QuestBook().place_name("yavin4") == "Yavin 4");
    if (offworld != nullptr) CHECK(book.where_name(offworld->steps[0]) == "Tatooine");
    if (const QuestDef* corvette = book.find("corvette_rebel_destroy"); corvette != nullptr) {
        CHECK(book.where_name(corvette->steps[3]) == "Corellian Corvette");
    } else {
        CHECK(corvette != nullptr);
    }

    HubConfig ship = load_hub(root / "game" / "hubs" / "instances" / "corvette_rebel.ini");
    ship.quests.set_planet("dungeon1");
    CHECK(ship.quests.quests().empty());
    const QuestDef* first_step = ship.quests.find("legacy_1_the_first_step");
    CHECK(first_step != nullptr && first_step->planet == "tatooine");
    const QuestDef* theed_there = ship.quests.find("theed_arrival");
    CHECK(theed_there != nullptr && theed_there->planet == "naboo" && ship.quests.find("gs_offworld") != nullptr);
}

// Corellia's quests (Coronet's hub loads the planet's towns and every Legacy
// file): Part 6, Working for CorSec. The Naboo hand-over names it as Next;
// each space leg's Skip leads to its ground version, and both versions hand
// on alike; the drop boxes' thugs are ambushes.
void test_corellia_quests() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "coronet.ini");
    check_planet_quests(hub, catalog, "corellia");
    for (const char* side : {"legacy_5_droid_modules_rebel", "legacy_5_droid_modules_imperial"}) {
        const QuestDef* handover = hub.quests.find(side);
        CHECK(handover != nullptr && handover->next == std::vector<std::string>{"legacy_6_working_for_corsec"});
    }
    const QuestDef* start = hub.quests.find("legacy_6_working_for_corsec");
    CHECK(start != nullptr && start->planet == "corellia" && start->steps[0].npc == "Lt. Jasper" &&
          start->steps[0].comm_from == "Colonel Panaka");
    const QuestDef* shipment = hub.quests.find("legacy_6_missing_shipment");
    CHECK(shipment != nullptr && shipment->next == std::vector<std::string>{"legacy_6_reacquire_shipment_space"});
    for (const char* leg : {"legacy_6_reacquire_shipment", "legacy_6_vandalism"}) {
        const QuestDef* space = hub.quests.find(std::string(leg) + "_space");
        const QuestDef* ground = hub.quests.find(std::string(leg) + "_ground");
        CHECK(space != nullptr && ground != nullptr);
        CHECK(space->steps[0].kind == QuestStepKind::battle && space->steps[0].skip_to == ground->id);
        CHECK(space->next == ground->next && !space->next.empty());
        CHECK(space->excludes == std::vector<std::string>{ground->id});
    }
    std::vector<QuestProgress> flying = {{"legacy_6_missing_shipment", 4, 0, true},
                                         {"legacy_6_reacquire_shipment_space", 0, 0, false}};
    CHECK(hub.quests.skip(flying, "legacy_6_reacquire_shipment_space").changed &&
          flying.back().id == "legacy_6_reacquire_shipment_ground");
    const QuestDef* government = hub.quests.find("legacy_6_working_for_government");
    int ambushes = 0, boxes = 0;
    for (const QuestStep& step : government->steps) {
        ambushes += step.ambush.count > 0;
        if (step.kind == QuestStepKind::use && step.target == "Government Drop Box") boxes += int(step.spots.size());
    }
    CHECK(ambushes == 3 && boxes == 7);
    const QuestDef* informant = hub.quests.find("legacy_6_informant");
    CHECK(informant != nullptr && informant->steps[2].spot_heights && informant->steps[4].ambush.count == 5);
    const QuestDef* office = hub.quests.find("legacy_6_diktat_office");
    CHECK(office != nullptr && office->steps[0].gives == "quest_legacy_remote_device" &&
          office->steps.back().kind == QuestStepKind::deliver);
    const QuestDef* thanks = hub.quests.find("legacy_6_grateful_diktat");
    CHECK(thanks != nullptr && thanks->steps[0].npc == "Diktat Daclift Gallamby");
    // Part 7: Lt. Joth's murmurs lead to the illegal lab; the main line runs
    // by Next to Shut Them Down, and Jeridel's Missing Brother is optional.
    CHECK(thanks->next == std::vector<std::string>{"legacy_7_new_assignment"});
    int chain = 0;
    for (const QuestDef* q = hub.quests.find("legacy_7_new_assignment"); q != nullptr && q->id.starts_with("legacy_7");
         q = q->next.empty() ? nullptr : hub.quests.find(q->next[0])) {
        ++chain;
        if (q->next.empty() || !q->next[0].starts_with("legacy_7")) CHECK(q->id == "legacy_7_shut_them_down");
    }
    CHECK(chain == 8);
    const QuestDef* brother = hub.quests.find("legacy_7_missing_brother");
    CHECK(brother != nullptr && brother->giver == "Jeridel" && brother->next.empty());
    const QuestDef* rumors = hub.quests.find("legacy_7_tracking_rumors");
    CHECK(rumors != nullptr && rumors->steps[1].drop_from == "Rogue CorSec");
    const QuestDef* admin = hub.quests.find("legacy_7_administrative_secrets");
    CHECK(admin != nullptr && admin->steps[1].spots.size() == 4 && admin->steps[1].spot_heights);
    // Part 8: Shut Them Down hands on to Tyrena; nine quests by Next.
    CHECK(hub.quests.find("legacy_7_shut_them_down")->next == std::vector<std::string>{"legacy_8_talk_to_sinis"});
    int tyrena = 0;
    for (const QuestDef* q = hub.quests.find("legacy_8_talk_to_sinis"); q != nullptr && q->id.starts_with("legacy_8");
         q = q->next.empty() ? nullptr : hub.quests.find(q->next[0])) {
        ++tyrena;
        if (q->next.empty() || !q->next[0].starts_with("legacy_8")) CHECK(q->id == "legacy_8_ragtag_first_strike");
    }
    CHECK(tyrena == 9);
    const QuestDef* donovan = hub.quests.find("legacy_8_donovan");
    CHECK(donovan != nullptr && donovan->steps[0].kind == QuestStepKind::go_to && donovan->steps[2].drop_from == "vinros");
    // Part 9: Ragtag First Strike hands on to Doaba Guerfel; seven quests.
    CHECK(hub.quests.find("legacy_8_ragtag_first_strike")->next ==
          std::vector<std::string>{"legacy_9_new_assignment"});
    int doaba = 0;
    for (const QuestDef* q = hub.quests.find("legacy_9_new_assignment"); q != nullptr && q->id.starts_with("legacy_9");
         q = q->next.empty() ? nullptr : hub.quests.find(q->next[0])) {
        ++doaba;
        if (q->next.empty() || !q->next[0].starts_with("legacy_9")) CHECK(q->id == "legacy_9_final_reckoning");
    }
    CHECK(doaba == 7);
    const QuestDef* rescue = hub.quests.find("legacy_9_rescue");
    CHECK(rescue != nullptr && rescue->steps[0].count == 3 && rescue->steps[1].spots.size() == 3 &&
          rescue->steps[1].spot_heights && rescue->steps[2].npc == "Ilyamo");
    CHECK(hub.quests.find("legacy_9_final_reckoning")->reward.choices.size() == 3);
    // Part 10: Final Reckoning hands on to Tyrena's captives; the slave
    // bunker's main line, and four optional quests from the freed slaves'
    // camp, open once Kyran is found.
    CHECK(hub.quests.find("legacy_9_final_reckoning")->next ==
          std::vector<std::string>{"legacy_10_situation_resolved"});
    const QuestDef* evidence = hub.quests.find("legacy_10_incriminating_evidence");
    CHECK(evidence != nullptr && evidence->steps.size() == 15 && evidence->steps.back().npc == "Kyran Silene");
    for (const QuestStep& step : evidence->steps) {
        if (step.kind == QuestStepKind::use) CHECK(step.spot_heights);  // all indoors
    }
    std::vector<QuestProgress> found_kyran = {{"legacy_10_talk_to_bandor", 5, 0, true}};
    for (const char* side : {"legacy_10_lost_love", "legacy_10_petty_resolve", "legacy_10_forgotten_child",
                             "legacy_10_slavemaster"}) {
        const QuestDef* def = hub.quests.find(side);
        CHECK(def != nullptr && !def->giver.empty() && def->next.empty() && hub.quests.open_to(*def, found_kyran));
    }
    // Part 11: the case files, Tyrena then Kor Vella, on to Captain Baize;
    // six optional quests from people met along the way.
    CHECK(evidence->next == std::vector<std::string>{"legacy_11_speak_with_walden"});
    int cases = 0;
    for (const QuestDef* q = hub.quests.find("legacy_11_speak_with_walden"); q != nullptr && q->id.starts_with("legacy_11");
         q = q->next.empty() ? nullptr : hub.quests.find(q->next[0])) {
        ++cases;
        if (q->next.empty() || !q->next[0].starts_with("legacy_11")) CHECK(q->id == "legacy_11_speak_with_baize");
    }
    CHECK(cases == 7);
    for (const char* side : {"legacy_11_recovering_goods", "legacy_11_hrath_koo", "legacy_11_meatlump_quitting",
                             "legacy_11_vermin_bunker", "legacy_11_database_purge", "legacy_11_smuggle_civius"}) {
        const QuestDef* def = hub.quests.find(side);
        CHECK(def != nullptr && !def->giver.empty() && def->next.empty());
    }
    const QuestDef* battery = hub.quests.find("legacy_11_assault_and_battery");
    CHECK(battery != nullptr && battery->steps[2].spots.size() == 5 && battery->steps[3].spots.size() == 6 &&
          battery->steps[4].spots.size() == 4 && battery->steps[4].spot_heights);
    // Part 12: Captain Baize's Chirq Council case ends Corellia's Legacy; the
    // camera Lilith hands over is used on Ebala Puckett (an apply step).
    CHECK(hub.quests.find("legacy_11_speak_with_baize")->next == std::vector<std::string>{"legacy_12_seek_council"});
    int council = 0;
    for (const QuestDef* q = hub.quests.find("legacy_12_seek_council"); q != nullptr && q->id.starts_with("legacy_12");
         q = q->next.empty() ? nullptr : hub.quests.find(q->next[0])) {
        ++council;
        if (q->next.empty() || !q->next[0].starts_with("legacy_12")) CHECK(q->id == "legacy_12_elite_council");
    }
    CHECK(council == 6);
    const QuestDef* moving = hub.quests.find("legacy_12_moving_up_one");
    bool camera = false, photo = false;
    for (const QuestStep& step : moving->steps) {
        camera |= step.gives == "quest_legacy_camera";
        photo |= step.kind == QuestStepKind::apply && step.target == "quest_legacy_camera" && step.on == "ebala_puckett" &&
                 !step.defeats;
    }
    CHECK(camera && photo);
    const QuestDef* elite = hub.quests.find("legacy_12_elite_council");
    CHECK(elite != nullptr && elite->steps.size() == 10);
    for (const char* side : {"legacy_12_gather_intel", "legacy_12_power_cell_schematic", "legacy_12_racing_durni",
                             "legacy_12_find_vryim", "legacy_12_biological_warfare", "legacy_12_mechanical_guardians",
                             "legacy_12_sub_councilors", "legacy_12_heavy_weapons"}) {
        const QuestDef* def = hub.quests.find(side);
        CHECK(def != nullptr && !def->giver.empty() && def->next.empty());
    }

    // Part 17: the droid factory. The Queen (Talus) names Contact the
    // CorSec Agent as Next; the chain runs by Next to Disable the Droid
    // Factory, which hands on to Rori. Menev's four quests are optional.
    CHECK(hub.quests.find("legacy_16_the_queen")->next == std::vector<std::string>{"legacy_17_contact_agent"});
    int factory = 0;
    for (const QuestDef* q = hub.quests.find("legacy_17_contact_agent"); q != nullptr && q->planet == "corellia";
         q = q->next.empty() ? nullptr : hub.quests.find(q->next[0])) {
        ++factory;
        if (q->id == "legacy_17_disable_factory") {
            CHECK(q->next == std::vector<std::string>{"legacy_17_traveling_to_rori"});
        }
    }
    CHECK(factory == 6);
    for (const char* side : {"legacy_17_battle_droids", "legacy_17_super_battle_droids", "legacy_17_droidekas",
                             "legacy_17_prototype_droid"}) {
        const QuestDef* def = hub.quests.find(side);
        CHECK(def != nullptr && def->giver == "Sergeant Menev" && def->next.empty());
    }
    const QuestDef* terminals = hub.quests.find("legacy_17_control_terminals");
    CHECK(terminals != nullptr && terminals->steps[0].spots.size() == 4 && terminals->steps[0].spot_heights);

    // Part 18: Right Handless Man, Part 3 (Rori) names the Meatlump
    // Themepark's opening as Next: Merkie Howzat (an ambush once his stooges
    // fall), then Vani Korr's Corellian Times Investigations, which hands on
    // to Revenge at Last!; that to Bountied!, and Bountied! to Bounty by
    // Proxy on Lok. C-3PO's nine interface units are optional.
    CHECK(hub.quests.find("legacy_17_right_handless_man_3")->next ==
          std::vector<std::string>{"legacy_18_merkie_howzat"});
    const QuestDef* merkie = hub.quests.find("legacy_18_merkie_howzat");
    CHECK(merkie != nullptr && merkie->next == std::vector<std::string>{"legacy_18_corellian_times_investigations"} &&
          merkie->steps[1].ambush.type == "merkie_howzat");
    const QuestDef* times = hub.quests.find("legacy_18_corellian_times_investigations");
    // It opens the Meatlump Themepark (docs/THEMEPARKS.md, T3), whose Meet the
    // Meatlumps hands on to Revenge at Last!.
    CHECK(times != nullptr && times->next == std::vector<std::string>{"ml_hideout_1"} &&
          times->grants == std::vector<std::string>{"quest_legacy_ct_viewscreen"} &&
          times->steps[0].npc == "Finn Shallo" && times->steps[5].ambush.type == "meatlump_lieutenant");
    const QuestDef* king = hub.quests.find("ml_meet_the_meatlumps");
    CHECK(king != nullptr && king->park == "meatlump" && king->giver == "Meatlump King" &&
          king->next == std::vector<std::string>{"legacy_18_revenge_at_last"});
    // Muddle the Meatlumps: the hideout, then a planet a step, and back to Halden Wes.
    const QuestDef* muddle = hub.quests.find("ml_muddle");
    CHECK(muddle != nullptr && muddle->repeatable && muddle->steps.size() == 11 &&
          muddle->steps[0].spots.size() == 12 && muddle->steps[0].spot_heights &&
          muddle->steps[5].planet == "naboo" && muddle->steps[9].planet == "endor" &&
          muddle->steps[10].npc == "Halden Wes");
    CHECK(hub.quests.find("legacy_18_revenge_at_last")->next == std::vector<std::string>{"legacy_18_bountied"});
    const QuestDef* bountied = hub.quests.find("legacy_18_bountied");
    CHECK(bountied != nullptr && bountied->next == std::vector<std::string>{"legacy_18_bounty_by_proxy"});
    const QuestDef* forever = hub.quests.find("legacy_18_last_forever");
    CHECK(forever != nullptr && forever->giver == "C-3PO" && forever->steps[0].spots.size() == 9 &&
          forever->steps[0].spot_heights);
    // The Rebel Themepark (docs/THEMEPARKS.md, T5): nineteen quests over four
    // planets, each needing the Rebellion as the player's side and the one
    // before it; the camouflage armor's seven pieces along the way.
    const std::vector<std::string> rebel_park = {
        "reb_medical_supplies", "reb_spy_contact_list", "reb_ithorian_scientist", "reb_stolen_starships",
        "reb_officer_defection", "reb_security_codes", "reb_selonian_advocate", "reb_helping_nien_nunb",
        "reb_peace_with_nym", "reb_imperial_base_lok", "reb_meeting_sympathizer", "reb_transmission_yavin",
        "reb_dantooine_not_given_up", "reb_atst_destruction", "reb_bomb_squad", "reb_covering_xwing",
        "reb_force_crystal", "reb_altar_crystal", "reb_force_for_good"};
    const std::vector<QuestStanding> rebel_side = {{"rebellion", 3000}};
    int rebel_camo = 0;
    for (size_t i = 0; i < rebel_park.size(); ++i) {
        const QuestDef* q = hub.quests.find(rebel_park[i]);
        CHECK(q != nullptr && q->park == "rebel" && q->standing == rebel_side &&
              (i == 0 ? q->prerequisites.empty()
                      : q->prerequisites == std::vector<std::string>{rebel_park[i - 1]}));
        if (q == nullptr) continue;
        for (const std::string& item : q->reward.items) {
            CHECK(catalog.find(item) != nullptr);
            if (item.starts_with("armor_rebel_forest_camo_")) ++rebel_camo;
        }
    }
    CHECK(rebel_camo == 7);
    const QuestDef* supplies = hub.quests.find("reb_medical_supplies");
    CHECK(supplies != nullptr && supplies->giver == "C-3PO" && supplies->steps[0].spot_heights &&
          supplies->steps[1].spots.size() == 3 && !supplies->steps[1].spot_heights);
    const QuestDef* codes = hub.quests.find("reb_security_codes");
    CHECK(codes != nullptr && codes->done_from == "Princess Leia" && codes->steps[0].planet == "talus" &&
          codes->steps.back().kind == QuestStepKind::use);
    const QuestDef* nien = hub.quests.find("reb_helping_nien_nunb");
    CHECK(nien != nullptr && nien->planet == "lok" && nien->steps[0].count == 8 &&
          nien->steps[1].turns == "reb_vekis");
    const QuestDef* otto = hub.quests.find("reb_imperial_base_lok");
    CHECK(otto != nullptr && otto->steps[0].spots.size() == 8 && otto->steps[1].spots.size() == 4 &&
          otto->steps[2].turns == "reb_general_otto");
    const QuestDef* relay = hub.quests.find("reb_transmission_yavin");
    CHECK(relay != nullptr && relay->planet == "dantooine" && relay->steps[1].ambush.type == "reb_relay_trooper" &&
          relay->steps[2].ambush.type == "reb_relay_captain");
    const QuestDef* good = hub.quests.find("reb_force_for_good");
    CHECK(good != nullptr && good->planet == "yavin4" && good->giver == "Luke Skywalker" &&
          good->steps[0].spots.size() == 5);
    // Only the Rebellion's side opens it: no standing, or an Imperial's, doesn't.
    const QuestStandings rebels_standing = {{"rebellion", 3000}};
    const QuestStandings empire_standing = {{"empire", 9000}};
    CHECK(!hub.quests.open_to(*supplies, {}));
    CHECK(!hub.quests.open_to(*supplies, {}, &empire_standing));
    CHECK(hub.quests.open_to(*supplies, {}, &rebels_standing));
}

// Rori's quests (Narmle's hub): Part 17's second half. Vengeance visits
// Coronet's news archives (a Corellia step); Part 2 hands on to Orden Tarc's
// Right Handless Man case; Boba Fett's job is optional.
void test_rori_quests() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "narmle.ini");
    check_planet_quests(hub, catalog, "rori");
    const std::vector<std::string> chain = {"legacy_17_traveling_to_rori", "legacy_17_vengeance",
                                            "legacy_17_vengeance_2", "legacy_17_orden_tarc",
                                            "legacy_17_right_handless_man", "legacy_17_right_handless_man_2",
                                            "legacy_17_right_handless_man_3"};
    for (size_t i = 0; i < chain.size(); ++i) {
        const QuestDef* def = hub.quests.find(chain[i]);
        CHECK(def != nullptr && def->planet == "rori");
        if (i + 1 < chain.size()) CHECK(def->next == std::vector<std::string>{chain[i + 1]});
        else CHECK(def->next == std::vector<std::string>{"legacy_18_merkie_howzat"} &&
                   def->steps.back().npc == "Lieutenant Orden Tarc");
    }
    const QuestDef* vengeance = hub.quests.find("legacy_17_vengeance");
    CHECK(vengeance->steps[1].planet == "corellia");
    const QuestDef* second = hub.quests.find("legacy_17_vengeance_2");
    CHECK(second->steps[0].spots.size() == 9 && second->reward.credits == 33989);
    const QuestDef* fett = hub.quests.find("legacy_17_boba_fett");
    CHECK(fett != nullptr && fett->giver == "Boba Fett" && fett->next.empty());
    // The statue's ambush: the Gundark gang, three waves, on the step after it.
    const QuestDef* trail = hub.quests.find("legacy_17_right_handless_man_2");
    const QuestAmbush& ambush = trail->steps.back().ambush;
    CHECK(ambush.type == "gundark_ambusher" && ambush.waves == 3);
    CHECK(std::any_of(hub.spawns->bandits.begin(), hub.spawns->bandits.end(),
                      [&](const BanditArchetype& b) { return b.id == ambush.type; }));
}

// Lok's quest (Nym's Stronghold's hub): Part 18's Bounty by Proxy, the
// Legacy's last. Paying up, Balfur turns on you (Turns) with two of his
// guns (an ambush) and gives up when beaten (Surrenders); talked to again
// after a lapsed fight he turns again, so it can always be finished.
void test_lok_quests() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "lok_nyms_stronghold.ini");
    check_planet_quests(hub, catalog, "lok");
    const QuestDef* proxy = hub.quests.find("legacy_18_bounty_by_proxy");
    CHECK(proxy != nullptr && proxy->planet == "lok" && proxy->next.empty());
    CHECK(proxy->reward.choices.size() == 6 && proxy->reward.credits == 2567);
    const QuestStep& last = proxy->steps.back();
    const QuestStep& pay = proxy->steps[proxy->steps.size() - 2];
    CHECK(pay.kind == QuestStepKind::talk_to && pay.npc == "Balfur Jhcor" && pay.turns == "balfur_jhcor");
    CHECK(last.kind == QuestStepKind::kill && last.target == "balfur_jhcor" && last.ambush.type == "balfur_gun");
    const auto balfur = std::find_if(hub.spawns->bandits.begin(), hub.spawns->bandits.end(),
                                     [](const BanditArchetype& b) { return b.id == "balfur_jhcor"; });
    CHECK(balfur != hub.spawns->bandits.end() && balfur->surrenders);
    CHECK(std::any_of(hub.people.begin(), hub.people.end(), [](const auto& p) { return p.name == "Balfur Jhcor"; }));
}

// Talus's quests (Dearic's hub loads the planet's towns and every Legacy
// file): Part 13, the Selonians and the smuggler base. The Elite Council
// names Travel to Talus as Next; Finding a Weakness starts the den mates'
// three quests at once, and the Den Mother needs all three.
void test_talus_quests() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "dearic.ini");
    check_planet_quests(hub, catalog, "talus");
    CHECK(hub.quests.find("legacy_12_elite_council")->next == std::vector<std::string>{"legacy_13_travel_to_talus"});
    const QuestDef* weakness = hub.quests.find("legacy_13_finding_weakness");
    CHECK(weakness != nullptr && weakness->next.size() == 3);
    const QuestDef* mother = hub.quests.find("legacy_13_den_mother");
    CHECK(mother != nullptr && mother->prerequisites.size() == 3);
    std::vector<QuestProgress> den = {{"legacy_13_finding_weakness", 7, 0, true}};
    for (const std::string& mate : weakness->next) {
        const QuestDef* def = hub.quests.find(mate);
        CHECK(def != nullptr && def->next == std::vector<std::string>{"legacy_13_den_mother"});
        CHECK(!hub.quests.open_to(*mother, den));
        den.push_back({mate, 1, 0, true});
    }
    CHECK(hub.quests.open_to(*mother, den));
    const QuestDef* missing = hub.quests.find("legacy_13_gather_missing");
    CHECK(missing != nullptr && missing->steps[1].spots.size() == 3 && missing->steps[1].spot_heights);

    // Part 14: both sides' investigations start at once; the reports
    // exclude each other and both lead to Crisis of Allegiance; each side's
    // extra quest is for its own faction only.
    CHECK(mother->next == std::vector<std::string>{"legacy_14_fellow_agent"});
    const QuestDef* agent = hub.quests.find("legacy_14_fellow_agent");
    CHECK(agent != nullptr && agent->next.size() == 2);
    const QuestDef* to_rebels = hub.quests.find("legacy_14_report_to_rebels");
    const QuestDef* to_empire = hub.quests.find("legacy_14_report_to_imperials");
    CHECK(to_rebels != nullptr && to_empire != nullptr);
    CHECK(to_rebels->next == std::vector<std::string>{"legacy_14_crisis_of_allegiance"});
    CHECK(to_empire->next == std::vector<std::string>{"legacy_14_crisis_of_allegiance"});
    const std::vector<QuestProgress> reporting = {{"legacy_14_report_to_rebels", 0, 0, false}};
    CHECK(!hub.quests.open_to(*to_empire, reporting));
    const QuestDef* escort = hub.quests.find("legacy_14_prisoner_escort");
    CHECK(escort != nullptr);
    std::vector<QuestProgress> freed = {{"legacy_14_medical_officer", 6, 0, true}};
    freed.push_back({"legacy_1_starting_the_search_imperial", 1, 0, true});
    CHECK(!hub.quests.open_to(*escort, freed));
    freed.back().id = "legacy_1_starting_the_search_rebel";
    CHECK(hub.quests.open_to(*escort, freed));

    // Part 15: four quests by Next from Crisis of Allegiance, ending back
    // with Taarna; the caves' datapads stand on their rooms' floors.
    const QuestDef* crisis = hub.quests.find("legacy_14_crisis_of_allegiance");
    CHECK(crisis != nullptr && crisis->next == std::vector<std::string>{"legacy_15_rescue_operation"});
    const std::vector<std::string> genetic = {"legacy_15_rescue_operation", "legacy_15_tracking_the_crew",
                                              "legacy_15_evolution", "legacy_15_grim_discovery"};
    for (size_t i = 0; i + 1 < genetic.size(); ++i) {
        const QuestDef* def = hub.quests.find(genetic[i]);
        CHECK(def != nullptr && def->next == std::vector<std::string>{genetic[i + 1]});
    }
    const QuestDef* grim = hub.quests.find("legacy_15_grim_discovery");
    CHECK(grim != nullptr && grim->reward.credits == 6000 && grim->steps.back().npc == "Taarna");
    CHECK(grim->steps.front().spot_heights);
    const QuestDef* tracking = hub.quests.find("legacy_15_tracking_the_crew");
    CHECK(tracking != nullptr && tracking->steps.back().spot_heights);

    // Part 16: Genocide starts Plea for Pity and A Better Life (which leads
    // to Find the Source); both lines lead to The Queen, which needs both.
    // Jana's Adaptive Biology is optional. The lab's objects stand on its
    // rooms' floors; the cabinet gives the virus.
    CHECK(grim->next == std::vector<std::string>{"legacy_16_genocide"});
    const QuestDef* genocide = hub.quests.find("legacy_16_genocide");
    CHECK(genocide != nullptr && genocide->next.size() == 2);
    const QuestDef* queen = hub.quests.find("legacy_16_the_queen");
    CHECK(queen != nullptr && queen->prerequisites.size() == 2 && queen->steps.back().npc == "Taarna");
    CHECK(queen->reward.credits == 10000 && queen->steps[1].spots.size() == 6 && queen->steps[1].spot_heights);
    CHECK(hub.quests.find("legacy_16_better_life")->next == std::vector<std::string>{"legacy_16_find_the_source"});
    std::vector<QuestProgress> lab = {{"legacy_16_genocide", 2, 0, true}};
    for (const char* line : {"legacy_16_plea_for_pity", "legacy_16_find_the_source"}) {
        const QuestDef* def = hub.quests.find(line);
        CHECK(def != nullptr && def->next == std::vector<std::string>{"legacy_16_the_queen"});
        CHECK(!hub.quests.open_to(*queen, lab));
        lab.push_back({line, 1, 0, true});
    }
    CHECK(hub.quests.open_to(*queen, lab));
    const QuestDef* biology = hub.quests.find("legacy_16_adaptive_biology");
    CHECK(biology != nullptr && biology->giver == "Jana T'bayr" && biology->next.empty());
    const QuestDef* source = hub.quests.find("legacy_16_find_the_source");
    CHECK(source->steps[1].gives == "quest_legacy_intron_virus");
    int eggs = 0;
    for (const QuestStep& step : source->steps) {
        if (step.target == "Mature Egg" && step.spot_heights) eggs += int(step.spots.size());
    }
    CHECK(eggs == 16);
}

// Questlines (Line = legacy / starter): Getting Started's own journal pool,
// event steps narrowed by Detail, and every Legacy quest tagged.
void test_questlines() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_line_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::string text;
    for (int i = 0; i < 7; ++i) {
        text += std::format("[quest]\nId = s{}\nGiver = {}\nLine = Starter\n[step]\nKind = event\nTarget = learn\n"
                            "Detail = pistols\n", i, i < 5 ? "Guide" : "Guide2");
    }
    for (int i = 0; i < 13; ++i) {
        text += std::format("[quest]\nId = o{}\nGiver = {}\n[step]\nKind = event\nTarget = bank\n", i,
                            i < 12 ? "Other" : "Other2");
    }
    std::ofstream(dir / "q.ini") << text;
    QuestBook book;
    book.load(dir / "q.ini");
    CHECK(book.find("s0")->line == "starter" && book.find("o0")->line.empty());
    CHECK(book.find("s0")->steps[0].detail == "pistols");
    // Twelve others fill the journal; Getting Started's five still fit beside them.
    std::vector<QuestProgress> journal;
    for (int i = 0; i < 12; ++i) {
        CHECK(book.can_accept(*book.find(std::format("o{}", i)), journal));
        book.accept(journal, *book.find(std::format("o{}", i)));
    }
    CHECK(!book.can_accept(*book.find("o12"), journal));
    for (int i = 0; i < max_active_starter; ++i) {
        CHECK(book.can_accept(*book.find(std::format("s{}", i)), journal));
        book.accept(journal, *book.find(std::format("s{}", i)));
    }
    CHECK(!book.can_accept(*book.find("s5"), journal));
    CHECK(book.why_none("Guide2", journal).find("Getting Started") != std::string::npos);
    CHECK(book.why_none("Other2", journal).find("journal is full") != std::string::npos);
    CHECK(book.giver_line("Guide", journal) == "starter" && book.giver_line("Other", journal).empty());
    {
        // Bug report 257: faction work (a playable faction's standing) is
        // marked "faction" only when it's all a giver has; their Getting
        // Started, Legacy or town work comes first.
        QuestDef starter, town, legacy, war, jabba;
        starter.line = "starter";
        legacy.line = "legacy";
        war.standing.push_back(*parse_quest_standing("empire friendly"));
        jabba.standing.push_back(*parse_quest_standing("jabba honored"));
        CHECK(faction_work(war) && !faction_work(jabba) && !faction_work(starter));
        QuestDef any_war;
        any_war.any_standing.push_back(*parse_quest_standing("rebel 3000"));
        CHECK(faction_work(any_war));
        CHECK(giver_marker_line({&war, &starter}) == "starter");
        CHECK(giver_marker_line({&starter, &war}) == "starter");
        CHECK(giver_marker_line({&war, &town}).empty());
        CHECK(giver_marker_line({&town, &war, &legacy}) == "legacy");
        CHECK(giver_marker_line({&war}) == faction_giver_line);
        CHECK(giver_marker_line({&war, &any_war}) == faction_giver_line);
        CHECK(giver_marker_line({&jabba}).empty());
        CHECK(giver_marker_line({}).empty());
    }
    // Detail: another profession's perk doesn't count, a plain "learn" step's any does.
    CHECK(book.on_event(journal, "learn", "rifles").completed.empty());
    CHECK(book.on_event(journal, "learn", "Pistols").completed.size() == size_t(max_active_starter));
    CHECK(book.on_event(journal, "bank", "anything").completed.size() == 12);
    // A Line that's neither is refused.
    std::ofstream(dir / "bad.ini") << "[quest]\nId = b\nLine = sidequest\n[step]\nKind = event\nTarget = bank\n";
    bool threw = false;
    try {
        QuestBook bad;
        bad.load(dir / "bad.ini");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    std::filesystem::remove_all(dir);

    // The shipped quests: every Legacy quest is on its line, and no quest
    // outside Getting Started needs one of its quests (it's a parallel track).
    const auto root = repo_root();
    QuestBook shipped;
    shipped.load(root / "game" / "hubs" / "legacy" / "quests");
    CHECK(shipped.quests().size() >= 245);
    for (const QuestDef& def : shipped.quests()) CHECK(def.line == "legacy");
    const HubConfig hub = load_hub(root / "game" / "hubs" / "mos_eisley.ini");
    for (const QuestDef& def : hub.quests.quests()) {
        if (def.line == "starter") continue;
        for (const std::string& required : def.prerequisites) {
            const QuestDef* first = hub.quests.find(required);
            CHECK(first == nullptr || first->line != "starter");
            if (first != nullptr && first->line == "starter") std::printf("  %s needs %s\n", def.id.c_str(), required.c_str());
        }
    }

    // Getting Started covers every profession and every kind of terminal,
    // vendor, station and battle terminal the starting city has: a new one
    // fails here until a quest teaches it.
    std::vector<const QuestStep*> starter_steps;
    int starter_quests = 0;
    for (const QuestDef& def : hub.quests.quests()) {
        if (def.line != "starter") continue;
        ++starter_quests;
        for (const QuestStep& step : def.steps) starter_steps.push_back(&step);
    }
    CHECK(starter_quests >= 30);
    const auto has_event = [&](std::string_view target, std::string_view detail) {
        return std::any_of(starter_steps.begin(), starter_steps.end(), [&](const QuestStep* st) {
            return st->kind == QuestStepKind::event && st->target == target && (detail.empty() || st->detail == detail);
        });
    };
    const auto talks_to = [&](std::string_view npc) {
        return std::any_of(starter_steps.begin(), starter_steps.end(), [&](const QuestStep* st) {
            return st->kind == QuestStepKind::talk_to && st->npc == npc;
        });
    };
    ProfessionBook roster;
    roster.load(root / "game" / "professions" / "professions.ini");
    for (const ProfessionDef& prof : roster.all()) {
        // (Not one a quest opens late: the Force, at any two professions 100.)
        if (!prof.available || !prof.unlock.empty()) continue;
        const bool taught = std::any_of(starter_steps.begin(), starter_steps.end(), [&](const QuestStep* st) {
            return st->kind == QuestStepKind::event && st->detail == prof.id;
        });
        CHECK(taught);
        if (!taught) std::printf("  Getting Started teaches no %s\n", prof.id.c_str());
    }
    // What each kind of place asks of a quest (any one of these steps).
    using Need = std::vector<std::pair<std::string, std::string>>;  // (event target, detail); talk:<npc kind>
    const std::map<std::string, Need> places = {
        {"vendor:junk_dealer", {{"sell", ""}}},
        {"vendor:gear_vendor", {{"buy", "gear_vendor"}}},
        {"vendor:garage", {{"talk", "Mos Eisley Garage"}, {"buy", "garage"}}},
        {"service:bank", {{"bank", "deposit"}}},
        {"service:bazaar", {{"open", "bazaar"}}},
        {"service:newsnet", {{"open", "newsnet"}}},
        {"service:gambling", {{"sabacc", ""}}},
        {"service:data_terminal", {{"open", "data_terminal"}}},
        {"service:clinic", {{"heal", ""}}},
        {"service:cloning", {{"bind", ""}}},
        {"service:travel", {{"travel", "shuttle"}}},
        {"service:starport", {{"travel", "offworld"}}},
        {"service:trainer", {{"learn", ""}}},
        {"service:ship_dealer", {{"talk", "Wing Leader Vargan"}}},  // (his Starships, from A Ship of Your Own)
        {"workbench:weapon", {{"craft", "pistols"}}},
        {"workbench:clothing", {{"craft", "light_armor"}, {"craft", "tailor"}}},
        {"workbench:food", {{"craft", "chef"}}},
        {"workbench:structure", {{"craft", "architect"}}},
        {"terminal:general", {{"mission", "general"}}},
        {"terminal:artisan", {{"mission", "artisan"}}},
        {"terminal:scout", {{"mission", "scout"}}},
        {"terminal:entertainer", {{"mission", "entertainer"}}},
        {"terminal:bounty", {{"mission", "bounty"}}},
        {"terminal:imperial", {{"mission", "faction"}}},
        {"terminal:rebel", {{"mission", "faction"}}},
        {"terminal:republic", {{"mission", "faction"}}},  // (Choosing Sides: any side's, admin request 267)
        {"terminal:separatist", {{"mission", "faction"}}},
        {"recruiter:ground", {{"queue", "ground"}}},
        {"recruiter:space", {{"queue", "space"}}},
        {"quartermaster", {{"buy", "quartermaster"}, {"buy", "faction_quartermaster"}}},
        {"target", {{"range", ""}}},
    };
    const auto covered = [&](const std::string& kind) {
        const auto it = places.find(kind);
        const bool ok = it != places.end() && std::any_of(it->second.begin(), it->second.end(), [&](const auto& need) {
            return need.first == "talk" ? talks_to(need.second) : has_event(need.first, need.second);
        });
        CHECK(ok);
        if (!ok) std::printf("  Getting Started has nothing for %s\n", kind.c_str());
    };
    // Only the city's own places (its towns' are elsewhere on the planet).
    for (const net::Vendor& v : hub.vendors) {
        covered(std::string(v.kind == "junk_dealer" || v.kind == "gear_vendor" || v.kind == "garage" ? "vendor:" : "service:") +
                v.kind);
    }
    for (const net::Workbench& wb : hub.workbenches) covered("workbench:" + wb.kind);
    for (const net::MissionTerminal& t : hub.mission_terminals) {
        covered("terminal:" + (t.kind.empty() ? std::string("general") : t.kind));
    }
    for (const net::Recruiter& r : hub.recruiters) {
        if (r.kind != net::Recruiter::ground) covered("recruiter:space");
        if (r.kind != net::Recruiter::space) covered("recruiter:ground");
    }
    if (!hub.quartermasters.empty()) covered("quartermaster");
    if (!hub.range_targets.empty()) covered("target");
}


// Themeparks (docs/THEMEPARKS.md, T1): escort steps in a book (read from a
// file; met, arrived, killed, left; the ambush waits for them to follow),
// a repeatable quest's Cooldown, and a record keeper's reset of a park.
void test_escort_cooldown_reset() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_themepark_quests";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto load = [&](const std::string& text) {
        std::ofstream(dir / "q.ini") << text;
        QuestBook book;
        book.load(dir / "q.ini");
        return book;
    };
    int64_t clock = 1'000'000;
    QuestBook book = load(
        "[quest]\nId = governor\nTitle = The Governor\nGiver = Kaja\nPark = imperial\n"
        "[step]\nKind = escort\nNpc = The Governor\nFollower = object/mobile/shared_dressed_commoner_naboo_human_male_01.iff\n"
        "Start = 100 50\nPosition = -20 10\nHealth = 900\nAmbush = rebel_cell 3\nText = Bring the governor to the retreat\n"
        "[step]\nKind = talk_to\nNpc = Kaja\n"
        "[quest]\nId = droid\nTitle = The Droid\nGiver = Kaja\nPark = imperial\nRequires = governor\n"
        "[step]\nKind = escort\nNpc = R5\nStart = 10 10 -6.5\nPosition = 0 0\nRadius = 4\n"
        "[quest]\nId = daily\nTitle = Nym's Daily\nGiver = Nym\nRepeatable = 1\nCooldown = 20\n"
        "[step]\nKind = talk_to\nNpc = Nym\n"
        "[quest]\nId = reset\nTitle = Reset Your Service\nGiver = Wurson\nRepeatable = 1\nRequires = droid\nResets = imperial\n"
        "[step]\nKind = talk_to\nNpc = Wurson\n");
    book.set_clock([&] { return clock; });
    const QuestDef* governor = book.find("governor");
    CHECK(governor != nullptr && governor->park == "imperial" && governor->steps[0].kind == QuestStepKind::escort);
    if (governor == nullptr) return;
    const QuestStep& escort = governor->steps[0];
    CHECK(escort.npc == "The Governor" && escort.spots.size() == 1 && escort.spots[0].x == -100 &&
          escort.spots[0].z == 50 && !escort.spot_heights && escort.where && escort.where->x == 20 &&
          escort.radius == 8 && escort.health == 900 && escort.look.find("naboo") != std::string::npos);
    const QuestDef* droid = book.find("droid");
    CHECK(droid != nullptr && droid->steps[0].spot_heights && droid->steps[0].spots[0].y == -6.5 &&
          droid->steps[0].radius == 4);
    // Taken: the ambush waits for the governor to follow.
    std::vector<QuestProgress> journal;
    QuestEffects taken = book.accept(journal, *governor);
    CHECK(taken.ambushes.empty());
    CHECK(book.on_escort(journal, "governor", EscortEvent::arrived).notes.empty());  // not following yet
    QuestEffects met = book.on_escort(journal, "governor", EscortEvent::met);
    CHECK(met.changed && met.ambushes.size() == 1 && met.ambushes[0].ambush.type == "rebel_cell" &&
          QuestBook::escort_following(journal[0]));
    CHECK(book.on_escort(journal, "governor", EscortEvent::met).ambushes.empty());  // once
    QuestEffects killed = book.on_escort(journal, "governor", EscortEvent::killed);
    CHECK(killed.changed && !QuestBook::escort_following(journal[0]) && journal[0].step == 0 &&
          !killed.notes.empty() && killed.notes[0].text.find("was killed") != std::string::npos);
    book.on_escort(journal, "governor", EscortEvent::met);
    QuestEffects left = book.on_escort(journal, "governor", EscortEvent::left);
    CHECK(!left.notes.empty() && left.notes[0].text.find("You left The Governor behind") != std::string::npos);
    book.on_escort(journal, "governor", EscortEvent::met);
    book.on_escort(journal, "governor", EscortEvent::arrived);
    CHECK(journal[0].step == 1);
    book.on_talk(journal, "Kaja", {});
    CHECK(journal[0].done && journal[0].finished == clock);
    book.accept(journal, *droid);
    book.on_escort(journal, "droid", EscortEvent::met);
    book.on_escort(journal, "droid", EscortEvent::arrived);
    CHECK(journal.size() == 2 && journal[1].done);
    // A daily: done, it isn't offered again for 20 hours.
    const QuestDef* daily = book.find("daily");
    CHECK(daily != nullptr && daily->repeatable && daily->cooldown_hours == 20);
    book.accept(journal, *daily);
    book.on_talk(journal, "Nym", {});
    CHECK(book.offered_by("Nym", journal).empty());
    CHECK(book.why_none("Nym", journal).find("again in 20 h") != std::string::npos);
    clock += 19 * 3600;
    CHECK(book.offered_by("Nym", journal).empty() && book.cooldown_left(*daily, journal) == 3600);
    clock += 3600;
    CHECK(book.offered_by("Nym", journal).size() == 1);
    // The record keeper: after the park, its quests reset.
    const QuestDef* reset = book.find("reset");
    CHECK(reset != nullptr && reset->reward.resets == std::vector<std::string>{"imperial"});
    CHECK(book.offered_by("Wurson", journal).size() == 1);
    CHECK(book.reset_park(journal, "imperial") == 2);
    CHECK(std::none_of(journal.begin(), journal.end(),
                       [](const QuestProgress& p) { return p.id == "governor" || p.id == "droid"; }));
    CHECK(book.offered_by("Kaja", journal).size() == 1 && book.offered_by("Wurson", journal).empty());
    // A Cooldown on a quest that isn't repeatable, or an escort without where to go, is refused.
    for (const char* bad : {"[quest]\nId = a\nCooldown = 5\n[step]\nKind = talk_to\nNpc = X\n",
                            "[quest]\nId = a\n[step]\nKind = escort\nNpc = X\nStart = 1 1\n",
                            "[quest]\nId = a\n[step]\nKind = escort\nPosition = 1 1\nStart = 1 1\n"}) {
        bool threw = false;
        try {
            load(bad);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        CHECK(threw);
    }
    std::filesystem::remove_all(dir);
}

// Through a server: an escort's person put out at the step's start, following
// the player once reached, getting there (the step done, them gone), killed
// (back at the start a moment later), left behind; shot at by outlaws; and
// taken away when the player leaves. A daily's Cooldown and a reset kept in
// the saved journal.
void test_server_escort() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook book;
    const std::string look = "object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff";
    for (const char* id : {"first", "second"}) {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = "Vourk";
        def.park = "test";
        QuestStep escort;
        escort.kind = QuestStepKind::escort;
        escort.npc = "Taergle";
        escort.look = look;
        escort.spots = {Vec3{-20, 0, 0}};
        escort.where = Vec3{40, 0, 0};
        escort.radius = 5;
        escort.text = "Bring Taergle to the base";
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Vourk";
        def.steps = {escort, talk};
        book.add(def);
    }
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    config.respawn_delay = 15;  // down longer than an escort waits (escort_left_seconds)
    GameServer server(srv_link, world, config, nullptr);
    server.set_looks({look});
    const uint32_t vourk = server.add_npc("Vourk", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{vourk, "Vourk", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Escort"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto me = [&]() {
        const MoveState* st = server.state_of(client.entity_id());
        return st ? st->position : Vec3{};
    };
    // Runs to `to` (within 1.5 m), or for `seconds` at most.
    const auto walk = [&](Vec3 to, double seconds) {
        for (double t = 0; t < seconds; t += 0.1) {
            const Vec3 at = me();
            const double dx = to.x - at.x, dz = to.z - at.z;
            if (std::hypot(dx, dz) < 1.5) break;
            client.set_input({.forward = 1, .yaw = std::atan2(-dx, -dz)});
            run(0.1);
        }
        client.set_input({});
        run(0.1);
    };
    const auto journal = [&]() -> const QuestProgress* {
        const auto* quests = server.quests_of(client.entity_id());
        if (quests == nullptr) return nullptr;
        for (const QuestProgress& p : *quests) {
            if (!p.done) return &p;
        }
        return nullptr;
    };
    run(0.5);
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("first");
    run(0.5);
    // Out, waiting at the start.
    auto targets = server.escort_targets();
    CHECK(targets.size() == 1);
    if (targets.empty()) return;
    const uint32_t taergle = targets[0];
    const MoveState* st = server.state_of(taergle);
    CHECK(st != nullptr && std::hypot(st->position.x + 20, st->position.z) < 1.0 && server.alive(taergle));
    run(2);
    st = server.state_of(taergle);
    CHECK(st != nullptr && std::hypot(st->position.x + 20, st->position.z) < 1.0);  // stays put
    // Reached: they follow.
    walk({-17, 0, 0}, 10);
    run(0.3);
    CHECK(journal() != nullptr && journal()->count == 1);
    CHECK(client.player_status().notice.find("Taergle follows you") != std::string::npos);
    walk({20, 0, 0}, 15);
    run(1);
    st = server.state_of(taergle);
    CHECK(st != nullptr && std::hypot(st->position.x - me().x, st->position.z - me().z) < 6.0);  // kept up
    // Killed on the way: the step starts over, and they stand at the start again.
    server.npc_melee(vourk, taergle, 1e6, DamageType::melee);
    run(0.5);
    CHECK(journal() != nullptr && journal()->step == 0 && journal()->count == 0);
    CHECK(server.escort_targets().empty());
    run(9);
    targets = server.escort_targets();
    CHECK(targets.size() == 1);
    if (targets.empty()) return;
    const uint32_t again = targets[0];
    st = server.state_of(again);
    CHECK(st != nullptr && std::hypot(st->position.x + 20, st->position.z) < 1.0);
    // Left behind: the player falls (as good as gone) and stays down: after
    // a while, the step starts over.
    walk({-17, 0, 0}, 15);
    run(0.3);
    CHECK(journal() != nullptr && journal()->count == 1);
    server.npc_melee(vourk, client.entity_id(), 1e6, DamageType::melee);
    run(5);
    CHECK(journal() != nullptr && journal()->count == 1);  // not yet
    run(6);
    CHECK(journal() != nullptr && journal()->count == 0);
    CHECK(client.player_status().notice.find("You left Taergle behind") != std::string::npos ||
          journal()->count == 0);
    // Back up, to them again and on to the base.
    for (int i = 0; i < 40 && !server.alive(client.entity_id()); ++i) run(0.5);  // (back after respawn_delay)
    run(1);
    walk({-17, 0, 0}, 40);
    run(0.3);
    CHECK(journal() != nullptr && journal()->count == 1);
    walk({40, 0, 0}, 20);
    run(1.5);
    CHECK(journal() != nullptr && journal()->step == 1);
    CHECK(server.escort_targets().empty());
    walk({5, 0, 0}, 20);
    client.talk_to(vourk);
    run(0.5);
    CHECK(journal() == nullptr);  // done
    // One under way when the player leaves: taken away.
    client.talk_to(vourk);
    run(0.3);
    client.accept_quest("second");
    run(0.5);
    CHECK(server.escort_targets().size() == 1);
    client.disconnect();
    run(0.2);
    CHECK(server.escort_targets().empty());
}

// Collections (docs/THEMEPARKS.md, T6): slots joined once the collection's
// Requires are met, done in any order; pieces from used objects; a quest
// slot passed by its quest (or collection) done; the badge collection last.
void test_collections() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_collections";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "c.ini");
        f << "[quest]\nId = start\nGiver = X\n[step]\nKind = talk_to\nNpc = X\nText = Talk\n"
             "[quest]\nId = crates\nGiver = X\n[step]\nKind = use\nObject = Crate\nPosition = 0 0\nPosition = 10 0\nText = Crates\n"
             "[quest]\nId = col_pieces\nCollection = Test\nTitle = Pieces\nRequires = start\nPiecesFrom = Crate\n"
             "[step]\nKind = collect\nItem = p1\nText = Piece 1\n[step]\nKind = collect\nItem = p2\nText = Piece 2\n"
             "[quest]\nId = col_count\nCollection = Test\nTitle = Counts\nRequires = start\n"
             "[step]\nKind = event\nTarget = use\nDetail = Crate\nCount = 2\nText = Crates used\n"
             "[step]\nKind = kill\nTarget = thug\nText = A thug\n"
             "[quest]\nId = col_meta\nCollection = Test\nTitle = Everything\nRequires = start\nBadge = Big\nXp = 100\n"
             "[step]\nKind = quest\nTarget = col_pieces\nText = Pieces\n[step]\nKind = quest\nTarget = col_count\nText = Counts\n"
             "[step]\nKind = quest\nTarget = start\nText = Started\n";
    }
    QuestBook book;
    book.load(dir / "c.ini");
    const QuestDef* meta = book.find("col_meta");
    CHECK(meta != nullptr && meta->steps.empty() && meta->slots.size() == 3 && meta->badge == "Big" &&
          QuestBook::collection_part(*meta));
    CHECK(book.find("col_meta/3") != nullptr && book.find("col_meta/3")->slot_of == "col_meta");
    CHECK(book.givers() == std::vector<std::string>{"X"});
    std::vector<QuestProgress> journal;
    CHECK(!book.settle(journal, nullptr).changed && journal.empty());  // not open yet
    journal.push_back({"start", 1, 0, true});
    QuestEffects joined = book.settle(journal, nullptr);
    CHECK(joined.changed && journal.size() == 8);  // start + 7 slots
    CHECK(joined.completed == std::vector<std::string>{"col_meta/3"});  // start's done already
    // Slots aren't the journal's: the twelve quests' room is all still there.
    CHECK(book.can_accept(*book.find("crates"), journal));
    book.accept(journal, *book.find("crates"));
    std::map<std::string, int> carried;
    const auto held = [&](std::string_view item) {
        const auto it = carried.find(std::string(item));
        return it == carried.end() ? 0 : it->second;
    };
    QuestEffects used = book.on_use(journal, "crates", 0, {0, 0, 0}, held);
    CHECK(used.grant.size() == 1 && (used.grant[0] == "p1" || used.grant[0] == "p2"));
    const std::string first = used.grant.empty() ? "p1" : used.grant[0];
    carried[first] = 1;
    book.on_inventory(journal, [&](const std::string& item) { return held(item); });
    CHECK(book.slots_done(*book.find("col_pieces"), journal) == 1);
    used = book.on_use(journal, "crates", 1, {-10, 0, 0}, held);
    CHECK(used.grant == std::vector<std::string>{first == "p1" ? "p2" : "p1"});  // the one still needed
    CHECK(std::find(used.completed.begin(), used.completed.end(), "col_count/1") != used.completed.end());
    carried[used.grant.empty() ? "" : used.grant[0]] = 1;
    book.on_inventory(journal, [&](const std::string& item) { return held(item); });
    CHECK(book.missing_piece("col_pieces", journal, held, 1).empty());
    KillTags thug;
    thug.type_id = "thug";
    thug.bandit = true;
    book.on_kill(journal, thug, {0, 0, 0});
    QuestEffects settled = book.settle(journal, nullptr);
    const auto completed = [&](const char* id) {
        return std::find(settled.completed.begin(), settled.completed.end(), id) != settled.completed.end();
    };
    CHECK(completed("col_pieces") && completed("col_count") && completed("col_meta"));
    const auto done = [&](const char* id) {
        for (const QuestProgress& p : journal) {
            if (p.id == id) return p.done;
        }
        return false;
    };
    CHECK(done("col_meta") && done("col_meta/1") && done("col_meta/2"));
    CHECK(!book.settle(journal, nullptr).changed);  // nothing more
    // A collection's reward piece: none once it's done; else one still needed.
    std::vector<QuestProgress> fresh = {{"start", 1, 0, true}};
    book.settle(fresh, nullptr);
    const std::string piece = book.missing_piece("col_pieces", fresh, {}, 3);
    CHECK(piece == "p1" || piece == "p2");
    std::filesystem::remove_all(dir);
}

// A collection on the server: its slots join once it opens, a reward piece
// (Item = collection:<id>) goes into it and is taken, and the badge shows in
// the sync once the last slot's done.
void test_server_collections() {
    const auto root = repo_root();
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_server_collections";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "c.ini");
        f << "[quest]\nId = start\nTitle = Start\nGiver = Bib\n[step]\nKind = talk_to\nNpc = Bib\nText = Talk\n"
             "[quest]\nId = daily\nTitle = Daily\nGiver = Bib\nRequires = start\nRepeatable = 1\n"
             "Item = collection:col_w\n[step]\nKind = talk_to\nNpc = Bib\nText = Talk\n"
             "[quest]\nId = col_w\nCollection = Weeds\nTitle = Weeds\nRequires = start\nBadge = Weedy\nXp = 50\n"
             "[step]\nKind = collect\nItem = quest_nym_weed_1\nText = Weed I\n"
             "[step]\nKind = collect\nItem = quest_nym_weed_2\nText = Weed II\n";
    }
    QuestBook book;
    book.load(dir / "c.ini");
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    MemoryCharacterStore store;
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
    const uint32_t bib = server.add_npc("Bib", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{bib, "Bib", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Weeder"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto collection = [&]() -> const net::CollectionInfo* {
        for (const net::CollectionInfo& c : client.quests().collections) {
            if (c.quest.id == "col_w") return &c;
        }
        return nullptr;
    };
    run(0.5);
    client.request_spawn(0, 0);
    run(0.5);
    CHECK(collection() != nullptr && !collection()->open && collection()->quest.giver == "Weeds" &&
          collection()->quest.steps == (std::vector<std::string>{"Weed I", "Weed II"}));
    const auto finish = [&](const char* id) {
        client.talk_to(bib);
        run(0.3);
        client.accept_quest(id);
        run(0.3);
        client.talk_to(bib);
        run(0.5);
    };
    finish("start");
    CHECK(collection() != nullptr && collection()->open && !collection()->done &&
          collection()->counts == (std::vector<uint16_t>{0, 0}));
    CHECK(client.quests().active.empty());  // (slots aren't active quests)
    finish("daily");
    CHECK(collection() != nullptr && (collection()->counts == std::vector<uint16_t>{1, 0} ||
                                      collection()->counts == std::vector<uint16_t>{0, 1}));
    finish("daily");
    CHECK(collection() != nullptr && collection()->done && client.quests().badges == std::vector<std::string>{"Weedy"});
    const auto holds = [&](const char* id) {
        return std::any_of(client.items().begin(), client.items().end(),
                           [&](const ItemInstance& item) { return item.def_id == id; });
    };
    CHECK(!holds("quest_nym_weed_1") && !holds("quest_nym_weed_2"));  // into the collection
    finish("daily");  // done: no piece
    CHECK(!holds("quest_nym_weed_1") && !holds("quest_nym_weed_2"));
    client.disconnect();
    run(0.1);
    std::filesystem::remove_all(dir);
}

// Instances (docs/DUNGEONS.md, E1): a step with an Instance sends the player
// in, done; the steps after it, up to the escape, are inside, and go back to
// it when the player's anywhere else.
void test_instance_steps() {
    QuestBook book;
    QuestDef def;
    def.id = "corvette";
    def.title = "The Corvette";
    def.giver = "Pilot";
    const auto step = [](QuestStepKind kind, const char* target, const char* instance = "") {
        QuestStep s;
        s.kind = kind;
        s.target = target;
        if (kind == QuestStepKind::talk_to) s.npc = target;
        s.text = target;
        s.instance = instance;
        return s;
    };
    def.steps = {step(QuestStepKind::talk_to, "Pilot", "corvette_rebel"), step(QuestStepKind::event, "bridge"),
                 step(QuestStepKind::event, "escape"), step(QuestStepKind::talk_to, "Giver")};
    book.add(def);
    CHECK(QuestBook::instance_of(def, 0).empty() && QuestBook::instance_of(def, 1) == "corvette_rebel");
    CHECK(QuestBook::instance_of(def, 2) == "corvette_rebel" && QuestBook::instance_of(def, 3).empty());

    // Done, the pilot's step says where to.
    std::vector<QuestProgress> journal{{.id = "corvette"}};
    QuestEffects fx = book.on_talk(journal, "Pilot", [](const std::string&) { return 0; });
    CHECK(journal[0].step == 1 && fx.boarding.size() == 1 && fx.boarding[0].second == "corvette_rebel");
    // In that instance it stays; anywhere else it goes back.
    fx = book.on_event(journal, "bridge");
    CHECK(journal[0].step == 2 && fx.boarding.empty());
    CHECK(!book.rewind_instances(journal, "corvette_rebel") && journal[0].step == 2);
    std::vector<QuestProgress> elsewhere = journal;
    CHECK(book.rewind_instances(elsewhere) && elsewhere[0].step == 0);
    // Escaped, it's kept everywhere.
    book.on_event(journal, "escape");
    CHECK(journal[0].step == 3 && !book.rewind_instances(journal) && journal[0].step == 3);
}

// The Corellian Corvette's nine missions (docs/DUNGEONS.md, D3): each finds
// its document, trades it for a pass, boards at the pilot's step, does its
// job and escapes aboard, and reports back. Played through: the Rebel
// Destroy, the Imperial Assassinate and the Neutral Rescue.
// Axkva Min's heroic (H1): the Nightsister Headdress gives the Key of Exile;
// the run, repeatable once it's done, takes its group in at the Exile's word
// and pays its Token of Heroism when Axkva Min dies aboard.
void test_axkva_min_quests() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "axkva_min.ini");
    const QuestDef* headdress = book.find("axkva_min_headdress");
    const QuestDef* run = book.find("axkva_min_heroic");
    CHECK(headdress && run);
    if (headdress == nullptr || run == nullptr) return;
    CHECK(headdress->giver == "Rohak" && headdress->reward.items == std::vector<std::string>{"axkva_key_of_exile"});
    CHECK(headdress->steps.size() == 15 && headdress->steps.back().kind == QuestStepKind::talk_to);
    CHECK(run->repeatable && run->giver == "Nightsister Exile" &&
          run->prerequisites == std::vector<std::string>{"axkva_min_headdress"} &&
          run->reward.items == std::vector<std::string>{"heroic_token_axkva_min"});
    CHECK(run->steps.size() == 2 && run->steps[0].instance == "axkva_min");
    CHECK(QuestBook::instance_of(*run, 1) == "axkva_min");
    const auto none = [](const std::string&) { return 0; };
    std::vector<QuestProgress> journal{{.id = "axkva_min_heroic"}};
    QuestEffects fx = book.on_talk(journal, "Nightsister Exile", none);
    CHECK(journal[0].step == 1 && fx.boarding.size() == 1 && fx.boarding[0].second == "axkva_min");
    book.on_event(journal, "axkva_min_defeated", "corvette_rebel");  // (not here)
    CHECK(!journal[0].done);
    fx = book.on_event(journal, "axkva_min_defeated", "axkva_min");
    CHECK(journal[0].done);
}

// Exar Kun's heroic (H3): Controlling Spirit gives the Medallion of Exar Kun;
// the run, repeatable once it's done, takes its group down when the Ancient
// Brazier is lit (a use step that boards) and pays its token when the Spirit
// of Exar Kun falls in the temple.
void test_exar_kun_quests() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "exar_kun.ini");
    const QuestDef* spirit = book.find("exar_kun_controlling_spirit");
    const QuestDef* run = book.find("exar_kun_heroic");
    CHECK(spirit && run);
    if (spirit == nullptr || run == nullptr) return;
    CHECK(spirit->giver == "Professor Wagglehorn" && spirit->reward.items == std::vector<std::string>{"exar_kun_medallion"});
    CHECK(spirit->steps.size() == 10 && spirit->steps.back().kind == QuestStepKind::talk_to);
    CHECK(run->repeatable && run->giver == "Rebel Dig Site Guard" &&
          run->prerequisites == std::vector<std::string>{"exar_kun_controlling_spirit"} &&
          run->reward.items == std::vector<std::string>{"heroic_token_exar_kun"});
    CHECK(run->steps.size() == 2 && run->steps[0].kind == QuestStepKind::use && run->steps[0].instance == "exar_kun");
    CHECK(QuestBook::instance_of(*run, 1) == "exar_kun");
    if (run->steps[0].spots.empty()) return;
    std::vector<QuestProgress> journal{{.id = "exar_kun_heroic"}};
    QuestEffects fx = book.on_use(journal, "exar_kun_heroic", 0, run->steps[0].spots[0]);
    CHECK(journal[0].step == 1 && fx.boarding.size() == 1 && fx.boarding[0].second == "exar_kun");
    book.on_event(journal, "exar_kun_defeated", "axkva_min");  // (not here)
    CHECK(!journal[0].done);
    book.on_event(journal, "exar_kun_defeated", "exar_kun");
    CHECK(journal[0].done);
}

// The Tusken King's heroic (H2): Tusken Scholar sends you to Srimaur, Tusken
// Relics (after it) gives the Chieftain's Skull and ends at Kav Goldor; the
// run, repeatable, takes its group in at Kav's word and pays the Mos Espa
// Token when the King falls in his Mos Espa.
void test_tusken_king_quests() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "tusken_king.ini");
    const QuestDef* scholar = book.find("tusken_scholar");
    const QuestDef* relics = book.find("tusken_relics");
    const QuestDef* run = book.find("tusken_king_heroic");
    CHECK(scholar && relics && run);
    if (scholar == nullptr || relics == nullptr || run == nullptr) return;
    CHECK(scholar->giver == "Tusken Fanatic" && scholar->steps.size() == 1);
    CHECK(relics->giver == "Srimaur" && relics->prerequisites == std::vector<std::string>{"tusken_scholar"} &&
          relics->reward.items == std::vector<std::string>{"tusken_relic_skull"});
    CHECK(relics->steps.size() == 6 && relics->steps.back().npc == "Kav Goldor");
    CHECK(run->repeatable && run->giver == "Kav Goldor" &&
          run->prerequisites == std::vector<std::string>{"tusken_relics"} &&
          run->reward.items == std::vector<std::string>{"heroic_token_mos_espa"});
    CHECK(run->steps.size() == 2 && run->steps[0].instance == "tusken_king");
    const auto none = [](const std::string&) { return 0; };
    std::vector<QuestProgress> journal{{.id = "tusken_king_heroic"}};
    QuestEffects fx = book.on_talk(journal, "Kav Goldor", none);
    CHECK(journal[0].step == 1 && fx.boarding.size() == 1 && fx.boarding[0].second == "tusken_king");
    book.on_event(journal, "tusken_king_defeated", "exar_kun");  // (not here)
    CHECK(!journal[0].done);
    book.on_event(journal, "tusken_king_defeated", "tusken_king");
    CHECK(journal[0].done);
}

// IG-88's heroic (docs/DUNGEONS.md, H4): Nym's Slicer from Kaibe to Tupit and
// Galody on Endor, their two jobs at the Tao-Ni yard, both before the way
// back to Kaibe; then the run: the retinal scanner boards, IG-88's end
// finishes it.
void test_ig88_quests() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "ig88.ini");
    const QuestDef* slicer = book.find("nyms_slicer");
    const QuestDef* tupit = book.find("nyms_slicer_tupit");
    const QuestDef* galody = book.find("nyms_slicer_galody");
    const QuestDef* back = book.find("nyms_slicer_kaibe");
    const QuestDef* run = book.find("ig88_heroic");
    CHECK(slicer && tupit && galody && back && run);
    if (!slicer || !tupit || !galody || !back || !run) return;
    CHECK(slicer->giver == "Kaibe" && slicer->steps.size() == 1 && slicer->steps[0].planet == "endor");
    CHECK(tupit->giver == "Tupit" && tupit->steps.size() == 4 && galody->giver == "Galody" &&
          galody->steps.size() == 4 && galody->steps[0].kind == QuestStepKind::kill && galody->steps[0].count == 10);
    CHECK(back->prerequisites == (std::vector<std::string>{"nyms_slicer_tupit", "nyms_slicer_galody"}) &&
          back->steps.size() == 1 && back->steps[0].npc == "Kaibe" && back->steps[0].planet == "lok" &&
          back->reward.items == std::vector<std::string>{"ig88_retinal_loader"});
    CHECK(run->repeatable && run->giver == "Kaibe" &&
          run->prerequisites == std::vector<std::string>{"nyms_slicer_kaibe"} &&
          run->reward.items == std::vector<std::string>{"heroic_token_droid_factory"});
    CHECK(run->steps.size() == 2 && run->steps[0].instance == "ig88" && !run->steps[0].spots.empty());
    if (run->steps[0].spots.empty()) return;
    std::vector<QuestProgress> journal{{.id = "ig88_heroic"}};
    QuestEffects fx = book.on_use(journal, "ig88_heroic", 0, run->steps[0].spots[0]);
    CHECK(journal[0].step == 1 && fx.boarding.size() == 1 && fx.boarding[0].second == "ig88");
    book.on_event(journal, "ig88_defeated", "tusken_king");  // (not here)
    CHECK(!journal[0].done);
    book.on_event(journal, "ig88_defeated", "ig88");
    CHECK(journal[0].done);
}

// The Battle of Echo Base (docs/DUNGEONS.md, H6): a liaison a side, their
// side's standing, the group boarding that side's instance, its win.
void test_echo_base_quests() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "echo_base.ini");
    for (const auto& [id, giver, side] : {std::tuple{"echo_base_imperial", "Imperial Liaison Varrin", "empire"},
                                          std::tuple{"echo_base_rebel", "Rebel Liaison Daelo", "rebellion"}}) {
        const QuestDef* def = book.find(id);
        CHECK(def != nullptr);
        if (def == nullptr) continue;
        CHECK(def->repeatable && def->giver == giver && def->standing.size() == 1 && def->standing[0].key == side &&
              def->reward.items == std::vector<std::string>{"heroic_token_echo_base"});
        CHECK(def->steps.size() == 2 && def->steps[0].instance == id);
        std::vector<QuestProgress> journal{{.id = id}};
        const QuestEffects fx = book.on_talk(journal, giver, [](const std::string&) { return 0; });
        CHECK(journal[0].step == 1 && fx.boarding.size() == 1 && fx.boarding[0].second == id);
        book.on_event(journal, "echo_base_won", id == std::string("echo_base_imperial") ? "echo_base_rebel"
                                                                                         : "echo_base_imperial");
        CHECK(!journal[0].done);  // (the other side's)
        book.on_event(journal, "echo_base_won", id);
        CHECK(journal[0].done);
    }
}

// The Lost Star Destroyer (docs/DUNGEONS.md, H5): three investigators, each
// their side's (the neutral with no standing); the starport data step for
// all but the Imperial; the recorder from the pod; the Black Sun; then the
// repeatable heroic, its space battle skippable, the boarding, the win.
void test_lsd_quests() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "lsd.ini");
    for (const auto& [side, giver, standing] :
         {std::tuple{"imperial", "Major Appleton", "empire"}, std::tuple{"rebel", "Lieutenant Thulough", "rebellion"},
          std::tuple{"neutral", "Hirael Chindiaye", ""}}) {
        const QuestDef* pre = book.find(std::string("lsd_pre_") + side);
        const QuestDef* run = book.find(std::string("lsd_heroic_") + side);
        CHECK(pre && run);
        if (!pre || !run) continue;
        const bool imperial = std::string(side) == "imperial";
        CHECK(pre->giver == giver && pre->steps.size() == (imperial ? 4u : 5u));
        CHECK(std::string(standing).empty() ? pre->standing.empty()
                                            : pre->standing.size() == 1 && pre->standing[0].key == standing);
        const QuestStep& pod = pre->steps[imperial ? 0 : 1];
        CHECK(pod.kind == QuestStepKind::use && pod.gives == "lsd_flight_recorder");
        const QuestStep& sun = pre->steps[pre->steps.size() - 2];
        CHECK(sun.kind == QuestStepKind::kill && sun.target == "Black Sun (Endor Stronghold)" && sun.count == 10 &&
              sun.planet == "endor");
        CHECK(run->repeatable && run->giver == giver &&
              run->prerequisites == std::vector<std::string>{std::string("lsd_pre_") + side} &&
              run->reward.items == std::vector<std::string>{"heroic_token_black_sun"});
        CHECK(run->steps.size() == 3 && run->steps[0].kind == QuestStepKind::battle && run->steps[1].instance == "lsd");
        std::vector<QuestProgress> journal{{.id = run->id}};
        book.skip(journal, run->id);  // (the space battle, skipped)
        CHECK(journal[0].step == 1);
        const QuestEffects fx = book.on_talk(journal, giver, [](const std::string&) { return 0; });
        CHECK(journal[0].step == 2 && fx.boarding.size() == 1 && fx.boarding[0].second == "lsd");
        book.on_event(journal, "lsd_defeated", "lsd");
        CHECK(journal[0].done);
    }
}

void test_corvette_missions() {
    QuestBook book;
    book.load(repo_root() / "game" / "hubs" / "dungeons" / "quests" / "corellian_corvette.ini");
    int missions = 0;
    for (const char* faction : {"imperial", "neutral", "rebel"}) {
        for (const char* kind : {"destroy", "assassinate", "rescue"}) {
            const QuestDef* def = book.find(std::format("corvette_{}_{}", faction, kind));
            CHECK(def != nullptr);
            if (def == nullptr) continue;
            ++missions;
            const std::string instance = std::format("corvette_{}", faction);
            const int n = int(def->steps.size());
            CHECK(n >= 6 && def->steps[0].kind == QuestStepKind::collect && def->steps[1].kind == QuestStepKind::deliver);
            CHECK(def->steps[2].instance == instance && def->repeatable && !def->badge.empty());
            CHECK(QuestBook::instance_of(*def, 2).empty() && QuestBook::instance_of(*def, n - 1).empty());
            for (int s = 3; s < n - 1; ++s) CHECK(QuestBook::instance_of(*def, s) == instance);
            CHECK(def->steps[size_t(n - 2)].target == "escape" && def->steps[size_t(n - 2)].detail == instance);
        }
    }
    CHECK(missions == 9 && book.find("corvette_av21_rebel") != nullptr);

    std::map<std::string, int> held;
    const auto have = [&](const std::string& item) { return held.contains(item) ? held[item] : 0; };
    const auto have_sv = [&](std::string_view item) { return have(std::string(item)); };
    const auto play = [&](const std::string& id, const std::string& doc, const std::string& giver,
                          const std::string& pilot, const std::string& pass, const std::string& instance,
                          const std::function<void(std::vector<QuestProgress>&)>& job) {
        std::vector<QuestProgress> journal{{.id = id}};
        held = {};
        book.on_inventory(journal, have);
        CHECK(journal[0].step == 0);
        held[doc] = 1;
        book.on_inventory(journal, have);
        CHECK(journal[0].step == 1);
        QuestEffects fx = book.on_talk(journal, giver, have);
        CHECK(journal[0].step == 2);
        held.erase(doc);
        held[pass] = 1;
        // (The pilot first, without the pass: nothing.)
        fx = book.on_talk(journal, pilot, [](const std::string&) { return 0; });
        CHECK(journal[0].step == 2 && fx.boarding.empty());
        fx = book.on_talk(journal, pilot, have);
        CHECK(journal[0].step == 3 && fx.boarding.size() == 1 && fx.boarding[0].second == instance);
        job(journal);
        book.on_event(journal, "escape", "elsewhere");
        CHECK(!journal[0].done && QuestBook::instance_of(*book.find(id), journal[0].step) == instance);
        book.on_event(journal, "escape", instance);
        CHECK(QuestBook::instance_of(*book.find(id), journal[0].step).empty());
        book.on_talk(journal, giver, have);
        CHECK(journal[0].done);
    };
    play("corvette_rebel_destroy", "corvette_doc_reb_destroy", "Master Sergeant Crowley", "Lt. Lance",
         "corvette_pass_rebel", "corvette_rebel", [&](std::vector<QuestProgress>& journal) {
             book.on_event(journal, "corvette_engines", "corvette_imperial");  // (another ship's)
             CHECK(journal[0].step == 3);
             book.on_event(journal, "corvette_engines", "corvette_rebel");
             CHECK(journal[0].step == 4);
         });
    play("corvette_imperial_assassinate", "corvette_doc_imp_assassinate", "Lt. Sabol", "DS-297",
         "corvette_pass_imperial", "corvette_imperial", [&](std::vector<QuestProgress>& journal) {
             KillTags tags;
             tags.type_id = "cv_rebel_commodore";
             tags.bandit = true;
             book.on_kill(journal, tags, {}, have_sv);
             CHECK(journal[0].step == 3);
             tags.type_id = "cv_rebel_admiral";
             book.on_kill(journal, tags, {}, have_sv);
             CHECK(journal[0].step == 4);
         });
    play("corvette_neutral_rescue", "corvette_doc_neu_rescue", "Yondalla", "Klaatu", "corvette_pass_neutral",
         "corvette_neutral", [&](std::vector<QuestProgress>& journal) {
             book.on_talk(journal, "Imo Vledmo", have);
             book.on_talk(journal, "Prisoner", have);
             CHECK(journal[0].step == 5);
         });
}

// The Corvette as it really runs (bug report 147's follow-up): its giver's
// quest book on Naboo, the ship's on dungeon1 as galaxy.ini's instance
// (Galaxy::start), each with the quests its hub loads. The steps aboard are
// done aboard and only there, though their quest is on Naboo; a save aboard
// is as if out (docs/DUNGEONS.md, E1: leaving mid-run, they board again).
void test_corvette_aboard() {
    const auto root = repo_root();
    HubConfig naboo_hub = load_hub(root / "game" / "hubs" / "theed.ini");
    naboo_hub.quests.set_planet("naboo");
    HubConfig ship_hub = load_hub(root / "game" / "hubs" / "instances" / "corvette_imperial.ini");
    ship_hub.quests.set_planet("dungeon1");
    ship_hub.quests.set_instance("corvette_imperial");
    const QuestBook& naboo = naboo_hub.quests;
    const QuestBook& ship = ship_hub.quests;
    const QuestDef* def = naboo.find("corvette_imperial_destroy");
    CHECK(def != nullptr && def->planet == "naboo" && def->steps.size() == 6 && ship.find("corvette_imperial_destroy"));
    if (def == nullptr || def->steps.size() != 6) return;
    CHECK(def->steps[2].aboard.empty() && def->steps[3].aboard == "corvette_imperial" &&
          def->steps[4].aboard == "corvette_imperial" && def->steps[5].aboard.empty());
    CHECK(naboo.here(def->steps[2]) && !naboo.here(def->steps[3]) && !naboo.here(def->steps[4]) &&
          naboo.here(def->steps[5]));
    CHECK(!ship.here(def->steps[2]) && ship.here(def->steps[3]) && ship.here(def->steps[4]) && !ship.here(def->steps[5]));
    std::map<std::string, int> held{{"corvette_pass_imperial", 1}};
    const auto have = [&](const std::string& item) { return held.contains(item) ? held[item] : 0; };
    std::vector<QuestProgress> journal{{.id = "corvette_imperial_destroy", .step = 2}};
    QuestEffects fx = naboo.on_talk(journal, "DS-297", have);
    CHECK(journal[0].step == 3 && fx.boarding.size() == 1 && fx.boarding[0].second == "corvette_imperial");
    naboo.on_event(journal, "corvette_engines", "corvette_imperial");  // (not on Naboo)
    CHECK(journal[0].step == 3);
    std::vector<QuestProgress> saved = journal;  // saved aboard: back to the pilot
    CHECK(ship.rewind_instances(saved) && saved[0].step == 2);
    ship.on_event(journal, "corvette_engines", "corvette_rebel");  // (another ship's)
    CHECK(journal[0].step == 3);
    ship.on_event(journal, "corvette_engines", "corvette_imperial");
    CHECK(journal[0].step == 4);
    ship.on_talk(journal, "Lt. Velso", have);  // (he's on Naboo)
    CHECK(journal[0].step == 4);
    ship.on_event(journal, "escape", "corvette_imperial");
    CHECK(journal[0].step == 5);
    saved = journal;  // escaped: kept, aboard and back on Naboo
    CHECK(!ship.rewind_instances(saved) && !naboo.rewind_instances(saved) && saved[0].step == 5);
    naboo.on_talk(journal, "Lt. Velso", have);
    CHECK(journal[0].done);
}

// Bug report 44: a quest more than 10 levels above a character's combat
// level isn't open to them yet, as one whose prerequisites aren't done.
void test_level_gate() {
    QuestBook book;
    const auto add = [&](const std::string& id, const std::string& giver, int level,
                         std::vector<std::string> next = {}, std::string first_npc = "") {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = giver;
        def.level = level;
        def.next = std::move(next);
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = first_npc.empty() ? giver : first_npc;
        def.steps = {talk};
        book.add(def);
    };
    add("near", "Gav", 11);  // 10 above a level-1 character: offered
    add("far", "Gav", 12);   // 11 above: not yet
    add("faraway", "Hal", 30);
    add("chain_a", "Ana", 1, {"chain_b"});
    {  // (Ana's Next, its first step to Zef; Zef takes it up again)
        QuestDef def;
        def.id = def.title = "chain_b";
        def.level = 20;
        QuestStep talk, kill;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Zef";
        kill.kind = QuestStepKind::kill;
        kill.target = "droid";
        kill.count = 1;
        def.steps = {talk, kill};
        book.add(def);
    }
    std::vector<QuestProgress> journal;
    const auto ids = [&](const std::vector<const QuestDef*>& defs) {
        std::vector<std::string> out;
        for (const QuestDef* def : defs) out.push_back(def->id);
        return out;
    };
    CHECK(ids(book.offered_by("Gav", journal, nullptr, 1)) == std::vector<std::string>{"near"});
    CHECK(book.can_accept(*book.find("near"), journal, nullptr, 1));
    CHECK(!book.can_accept(*book.find("far"), journal, nullptr, 1) && !book.open_to(*book.find("far"), journal, nullptr, 1));
    CHECK(book.can_accept(*book.find("far"), journal, nullptr, 2));
    CHECK(book.offered_by("Gav", journal, nullptr, 0).size() == 2);  // (level not known: not held back)
    CHECK(book.offered_by("Hal", journal, nullptr, 19).empty() && book.offered_by("Hal", journal, nullptr, 20).size() == 1);
    CHECK(book.why_none("Hal", journal, nullptr, 1) == "Hal has work for you once you're combat level 20.");
    CHECK(book.why_none("Hal", journal, nullptr, 20).empty());
    CHECK(book.has_work_left("Hal", journal));  // its marker waits, as for a prerequisite
    CHECK(quest_open_level(*book.find("faraway")) == 20 && quest_open_level(*book.find("near")) == 1);
    // A prerequisite missing says so first.
    {
        QuestDef def;
        def.id = "after";
        def.title = "After";
        def.giver = "Ula";
        def.level = 50;
        def.prerequisites = {"near"};
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Ula";
        def.steps = {talk};
        book.add(def);
    }
    CHECK(book.why_none("Ula", journal, nullptr, 1) == "Ula has work for you after near (Gav).");
    // A chain's next quest too far above waits for its regiver.
    book.accept(journal, *book.find("chain_a"));
    book.on_talk(journal, "Ana", [](const std::string&) { return 0; });
    CHECK(journal.back().done);
    CHECK(book.offered_by("Zef", journal, nullptr, 1).empty() && book.offered_by("Zef", journal, nullptr, 10).size() == 1);
    CHECK(book.why_none("Zef", journal, nullptr, 9) == "Zef has work for you once you're combat level 10.");
    // A quest already taken stays: the gate is for taking one on.
    journal.push_back({"far", 0, 0, false});
    CHECK(book.why_none("Gav", journal, nullptr, 1).empty());  // ("near" still offered)
    // The comm's calls and collections aren't held back: their own needs are the gate.
    QuestDef called;
    called.level = 100;
    called.calls = {{"unarmored", 100}};
    CHECK(quest_level_met(called, 1));
    QuestDef collection;
    collection.level = 62;
    collection.collection = "Nym's Stronghold";
    CHECK(quest_level_met(collection, 1));

    // Getting Started, and the Legacy's first quests, are all open to a new character.
    const auto root = repo_root();
    QuestBook starter;
    starter.load(root / "game" / "hubs" / "starter" / "mos_eisley.ini");
    CHECK(!starter.quests().empty());
    for (const QuestDef& def : starter.quests()) {
        if (!quest_level_met(def, 1)) std::printf("  Getting Started's %s is held back at level 1\n", def.id.c_str());
        CHECK(quest_level_met(def, 1));
    }

    // Through a server (no professions: combat level 1): Gav offers only
    // "near", Hal none (and says why), and his marker waits; Ana's Next waits.
    const auto run_server = [&] {
        ItemCatalog catalog;
        catalog.load(root / "game" / "items" / "swg_catalog.ini");
        Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
        World world{ground};
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, nullptr);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        const uint32_t gav = server.add_npc("Gav", {3, 0, 0}, 0, 1);
        const uint32_t hal = server.add_npc("Hal", {-3, 0, 0}, 0, 1);
        const uint32_t ana = server.add_npc("Ana", {0, 0, 3}, 0, 1);
        server.set_quests(&book,
                          {{gav, "Gav", {3, 0, 0}, true}, {hal, "Hal", {-3, 0, 0}, true}, {ana, "Ana", {0, 0, 3}, true}},
                          {});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Newcomer"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto has = [](const std::vector<std::string>& list, const std::string& name) {
            return std::find(list.begin(), list.end(), name) != list.end();
        };
        run(0.6);
        client.talk_to(gav);
        run(0.3);
        CHECK(has(client.quests().ready_givers, "Gav") && !has(client.quests().ready_givers, "Hal"));
        CHECK(has(client.quests().waiting_givers, "Hal") && !has(client.quests().easy_givers, "Hal"));
        CHECK(client.quests().offers.size() == 1 && client.quests().offers[0].id == "near");
        client.accept_quest("far");  // (never offered)
        run(0.3);
        CHECK(client.quests().active.empty());
        client.talk_to(hal);
        run(0.3);
        CHECK(client.quests().offers.empty() &&
              client.quests().offer_note == "Hal has work for you once you're combat level 20.");
        client.talk_to(ana);
        run(0.3);
        CHECK(client.quests().offers.size() == 1 && client.quests().offers[0].id == "chain_a");
        client.accept_quest("chain_a");
        run(0.3);
        client.talk_to(ana);  // done: its Next, chain_b (level 20), waits
        run(0.3);
        CHECK(client.quests().active.empty() && client.quests().completed.size() == 1);
        CHECK(client.player_status().notice.find("chain_b waits until you're combat level 10: then see Zef") !=
              std::string::npos);
        client.disconnect();
        run(0.1);
    };
    run_server();
}

// Scoped armor questlines (Bounty Hunter on Tatooine, Katarn Avenging Mort on
// Talus <-> Naboo, R.I.S. Mol Ni'mai on Dantooine <-> Yavin 4 & Lok): every
// chain validates against its hubs, awards the full set as Standard pieces at
// the quest's Mk, and RequiredQuest gates the QM blueprint and finished gear.
void test_armor_questlines_and_blueprint_gates() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");

    // 1. Blueprint RequiredQuest bindings.
    const ItemDef* bp_bh = catalog.find("bp_armor_bounty_hunter");
    const ItemDef* bp_katarn = catalog.find("bp_armor_katarn");
    const ItemDef* bp_ris = catalog.find("bp_armor_ris");
    CHECK(bp_bh != nullptr && bp_bh->required_quest == "jabba_7_jabba");
    CHECK(bp_katarn != nullptr && bp_katarn->required_quest == "katarn_4_avenging_mort");
    CHECK(bp_ris != nullptr && bp_ris->required_quest == "ris_4_certification");

    // 2. All hubs participating in the cross-planet chains load cleanly and
    //    every piece of each armor set is awarded across its questline.
    const HubConfig tatooine = load_hub(root / "game" / "hubs" / "mos_eisley.ini");
    const HubConfig talus = load_hub(root / "game" / "hubs" / "dearic.ini");
    const HubConfig naboo = load_hub(root / "game" / "hubs" / "theed.ini");
    const HubConfig dantooine = load_hub(root / "game" / "hubs" / "dantooine_imperial_outpost.ini");
    const HubConfig lok = load_hub(root / "game" / "hubs" / "lok_nyms_stronghold.ini");
    const HubConfig yavin4 = load_hub(root / "game" / "hubs" / "yavin4_mining_outpost.ini");
    check_planet_quests(tatooine, catalog, "tatooine");
    check_planet_quests(talus, catalog, "talus");
    check_planet_quests(naboo, catalog, "naboo");
    check_planet_quests(dantooine, catalog, "dantooine");
    check_planet_quests(lok, catalog, "lok");
    check_planet_quests(yavin4, catalog, "yavin4");

    const auto collect_rewards = [](const QuestBook& book, const std::vector<std::string>& ids) {
        std::vector<std::string> out;
        for (const std::string& id : ids) {
            const QuestDef* q = book.find(id);
            CHECK(q != nullptr);
            if (!q) continue;
            out.insert(out.end(), q->reward.items.begin(), q->reward.items.end());
        }
        return out;
    };
    const auto has_all_slots = [](const std::vector<std::string>& got, const std::string& prefix,
                                  const std::vector<std::string>& slots) {
        for (const std::string& s : slots) {
            if (std::find(got.begin(), got.end(), prefix + s) == got.end()) return false;
        }
        return true;
    };
    const std::vector<std::string> slots8 = {"boots", "gloves", "bracers", "biceps", "belt", "leggings", "helmet", "chest"};
    const std::vector<std::string> slots7 = {"boots", "gloves", "bracers", "biceps", "leggings", "helmet", "chest"};
    CHECK(has_all_slots(
        collect_rewards(tatooine.quests, {"jabba_1_reelo_baruk", "jabba_2_ree_yees", "jabba_3_ephant_mon",
                                          "jabba_4_porcellus", "jabba_5_barada", "jabba_6_bib_fortuna",
                                          "jabba_7_jabba"}),
        "armor_bounty_hunter_", slots8));
    CHECK(has_all_slots(
        collect_rewards(talus.quests, {"katarn_1_drink_for_mort", "katarn_2_morkovs_trail", "katarn_3_uwo_poal",
                                       "katarn_4_avenging_mort"}),
        "armor_katarn_", slots8));
    CHECK(has_all_slots(
        collect_rewards(dantooine.quests, {"ris_1_harrower_bones", "ris_2_insulated_hides", "ris_3_feathered_sheath",
                                           "ris_4_certification"}),
        "armor_ris_", slots7));

    // 3. End-to-end server check: quest reward Mk scales with quest level, and
    //    RequiredQuest gates both the QM blueprint and finished QM gear even
    //    when standing is already met.
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_armor_gate_test.sqlite";
    std::filesystem::remove(db_path);
    QuestBook book;
    const auto add_talk = [&](const std::string& id, const std::string& title, int level,
                              std::vector<std::string> items, std::vector<std::pair<std::string, int64_t>> rep,
                              int64_t credits) {
        QuestDef q;
        q.id = id;
        q.title = title;
        q.giver = "Mort";
        q.level = level;
        QuestStep s;
        s.kind = QuestStepKind::talk_to;
        s.npc = "Mort";
        q.steps = {s};
        q.reward.items = std::move(items);
        q.reward.reputation = std::move(rep);
        q.reward.credits = credits;
        book.add(q);
    };
    // (150,000 Cr: the Bounty Hunter Armor blueprint is 90,000 since 2026-12-28.)
    add_talk("boost", "Standing Boost", 1, {}, {{"jabba", 10000}}, 150000);
    add_talk("jabba_7_jabba", "Jabba's Trust", 20, {"armor_bounty_hunter_helmet", "armor_bounty_hunter_chest"}, {}, 0);
    add_talk("katarn_4_avenging_mort", "Avenging Mort: The Last Plate", 45, {"armor_katarn_chest"}, {}, 0);
    add_talk("ris_4_certification", "R.I.S. Armor: Field Certification", 72, {"armor_ris_chest"}, {}, 0);

    {
        SqliteCharacterStore store(db_path);
        ProfessionBook professions;
        professions.load(root / "game" / "professions" / "professions.ini");
        // Seed Armorer at combat level 80 so lvl 20/45/72 quests pass the level gate.
        CharacterRecord ch;
        ch.name = "Armorer";
        const CharacterRecord created = store.create_character(ch);
        const int64_t xp80 = professions.xp_for_level(80);
        const std::vector<ProfessionProgress> seed_profs = {
            {"unarmored", xp80, {}}, {"melee", xp80, {}}, {"pistols", xp80, {}}, {"carbines", xp80, {}}, {"rifles", xp80, {}}};
        store.save_professions(created.id, seed_profs);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
        World world{ground};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_old_human_male_01.iff"});
        const uint32_t mort = server.add_npc("Mort", {3, 0, 0}, 0, 1);
        server.set_quests(&book, {{mort, "Mort", {3, 0, 0}, true}}, {});
        server.set_quartermasters({{"Jabba's Quartermaster", "neutral", {0, 0, -3}, 4, "group:jabba", "Jabba the Hutt"}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Armorer"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto do_quest = [&](const std::string& id) {
            client.talk_to(mort);
            run(0.3);
            client.accept_quest(id);
            run(0.3);
            client.talk_to(mort);
            run(0.4);
        };
        const auto find_item = [&](const std::string& id) -> const ItemInstance* {
            for (const ItemInstance& item : client.items()) {
                if (item.def_id == id) return &item;
            }
            return nullptr;
        };

        run(0.5);
        // Earn Honored with Jabba + 150,000 Cr, without finishing jabba_7_jabba yet.
        do_quest("boost");
        client.buy_item("bp_armor_bounty_hunter", false);
        run(0.3);
        CHECK(client.player_status().notice.find("Requires completing Jabba's Trust") != std::string::npos);
        CHECK(find_item("bp_armor_bounty_hunter") == nullptr);

        // Finished armor sold alongside the blueprint is gated by the same quest.
        client.buy_item("armor_bounty_hunter_boots", false);
        run(0.3);
        CHECK(client.player_status().notice.find("Requires completing Jabba's Trust") != std::string::npos);
        CHECK(find_item("armor_bounty_hunter_boots") == nullptr);

        // Complete the three armor finales: check Mk-appropriate Standard pieces.
        do_quest("jabba_7_jabba");
        do_quest("katarn_4_avenging_mort");
        do_quest("ris_4_certification");
        const ItemInstance* bh_chest = find_item("armor_bounty_hunter_chest");
        const ItemInstance* katarn_chest = find_item("armor_katarn_chest");
        const ItemInstance* ris_chest = find_item("armor_ris_chest");
        CHECK(bh_chest != nullptr && bh_chest->grade == ItemGrade::standard && bh_chest->mark == 2);
        CHECK(katarn_chest != nullptr && katarn_chest->grade == ItemGrade::standard && katarn_chest->mark == 4);
        CHECK(ris_chest != nullptr && ris_chest->grade == ItemGrade::standard && ris_chest->mark == 7);

        // With jabba_7_jabba done, both the blueprint and finished armor can be bought.
        client.buy_item("bp_armor_bounty_hunter", false);
        run(0.3);
        CHECK(find_item("bp_armor_bounty_hunter") != nullptr);
        client.buy_item("armor_bounty_hunter_boots", false);
        run(0.3);
        CHECK(find_item("armor_bounty_hunter_boots") != nullptr);

        client.disconnect();
        run(0.1);
    }
    std::filesystem::remove(db_path);
}

int main() {
    test_level_gate();
    test_book_steps();
    test_instance_steps();
    test_corvette_missions();
    test_corvette_aboard();
    test_axkva_min_quests();
    test_exar_kun_quests();
    test_tusken_king_quests();
    test_ig88_quests();
    test_echo_base_quests();
    test_lsd_quests();
    test_missions();
    test_targets_and_waiting_givers();
    test_clearing_is_enough();
    test_collect_counts_what_is_held();
    test_tatooine_quests();
    test_naboo_quests();
    test_other_planets_quests();
    test_corellia_quests();
    test_talus_quests();
    test_rori_quests();
    test_lok_quests();
    test_server_quest();
    test_legacy_book();
    test_server_chain();
    test_use_steps();
    test_quest_object_floor();
    test_quest_object_against_wall();
    test_server_use();
    test_reward_choice();
    test_server_choice();
    test_battle_steps();
    test_server_battle();
    test_war_terminal_queue();
    test_server_event_places();
    test_each_place_events();
    test_server_each_place();
    test_each_place_steps_have_places();
    test_timers_and_races();
    test_race_rings_on_ground();
    test_sand_splitter_cave();
    test_timeouts_spring_again();
    test_server_timers();
    test_apply_steps();
    test_emote_steps();
    test_server_apply();
    test_server_quest_prey();
    test_server_place_on_floor();
    test_ambush_steps();
    test_death_steps();
    test_guarded_spots();
    test_chain_regivers();
    test_legacy_no_gaps();
    test_breadcrumbs_not_starts();
    test_wings_leads_to_ship();
    test_missed_hand_offs();
    test_server_ambush();
    test_server_turns();
    test_escort_cooldown_reset();
    test_server_escort();
    test_group_rewards();
    test_standing_requirements();
    test_server_groups();
    test_questlines();
    test_collections();
    test_server_collections();
    test_people_give();
    test_force_call();
    test_armor_questlines_and_blueprint_gates();
    return swbfo::test::finish("quest_test");
}
