// City battles and PvP flags (docs/CITY_BATTLES.md). The flag's rules: a
// quartermaster's flag at once, its unflag 5 minutes later, a battle's flag
// over it and back to it 5 minutes after the battle. The battle's rules: a
// post taken by one side alone, contested by two, reinforcements bled and
// spent, a side out, the last side left the winner, a battle nobody fights
// in abandoned. Posts placed on open ground. On a server: flagged players of
// different sides may hurt each other and no one else; in a battle's area
// a player is asked for a side and put on the one they have the most
// reputation with (all alike: the one with the fewest players), a flagged
// one joins their own; a death costs a reinforcement and no credits; a
// fighter respawns at their side's staging point, a pilot shot down past
// the area too (out to city_flight_margin, bug report 29); after the
// battle the flag runs out and the quartermaster's comes back.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <cmath>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <set>
#include <vector>

#include "swbfo/core/bot.h"
#include "swbfo/core/city_battle.h"
#include "swbfo/core/city_quests.h"
#include "swbfo/core/city_ships.h"
#include "swbfo/core/client.h"
#include "swbfo/core/fall_damage.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/pvp.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

void test_flag_rules() {
    CHECK(pvp_side_of("Rebellion") == 0 && pvp_side_of("empire") == 1 && pvp_side_of("rep") == 2 &&
          pvp_side_of("separatists") == 3 && pvp_side_of("neutral") == -1);
    PvpFlag f;
    CHECK(!f.flagged() && encode_pvp_flag(f).empty());
    // A quartermaster's flag: at once.
    CHECK(pvp_request_flag(f, 1, 1000) == PvpChange::flagged && f.side == 1 && f.kind == PvpFlagKind::quartermaster);
    CHECK(pvp_request_flag(f, 1, 1000) == PvpChange::nothing);
    // Its unflag: 5 minutes later, called off by flagging again.
    CHECK(pvp_request_unflag(f, 1000) == PvpChange::unflag_started && f.unflag_at == 1000 + pvp_unflag_seconds);
    CHECK(pvp_update(f, 1299) == PvpChange::nothing && f.flagged());
    CHECK(pvp_request_flag(f, 1, 1100) == PvpChange::unflag_stopped && f.unflag_at == 0);
    // Changing sides: the old flag holds for the 5 minutes, then the new one.
    CHECK(pvp_request_flag(f, 0, 2000) == PvpChange::unflag_started && f.side == 1 && f.next_side == 0);
    CHECK(pvp_update(f, 2000 + pvp_unflag_seconds) == PvpChange::flagged && f.side == 0 && f.unflag_at == 0);
    // Saved and read back.
    CHECK(decode_pvp_flag(encode_pvp_flag(f)) == f);
    CHECK(!decode_pvp_flag("garbage").flagged() && !decode_pvp_flag("9 1 0 -1 0 -1").flagged());
    // A battle's flag over it: the quartermaster's back 5 minutes after the battle.
    CHECK(pvp_battle_flag(f, 3) == PvpChange::flagged && f.kind == PvpFlagKind::battle && f.prior_side == 0);
    CHECK(pvp_update(f, 99999) == PvpChange::nothing);  // (its battle goes on)
    pvp_battle_over(f, 5000);
    CHECK(f.battle_ends_at == 5000 + pvp_battle_flag_seconds);
    CHECK(pvp_update(f, 5000 + pvp_battle_flag_seconds) == PvpChange::returned && f.side == 0 &&
          f.kind == PvpFlagKind::quartermaster);
    // Unflagging under a battle's flag: nothing to go back to.
    PvpFlag g;
    pvp_request_flag(g, 2, 0);
    pvp_battle_flag(g, 2);
    CHECK(pvp_request_unflag(g, 10) == PvpChange::later && g.prior_side == -1);
    pvp_battle_over(g, 10);
    CHECK(pvp_update(g, 10 + pvp_battle_flag_seconds) == PvpChange::unflagged && !g.flagged());
    // A battle's flag with no flag before it ends in none.
    PvpFlag h;
    pvp_battle_flag(h, 1);
    pvp_battle_over(h, 0);
    CHECK(pvp_update(h, pvp_battle_flag_seconds) == PvpChange::unflagged && !h.flagged());
}

CommandPost post_at(double x, double z) {
    CommandPost p;
    p.name = "cp";
    p.label = "Post";
    p.position = {x, 0, z};
    p.radius = 8;
    return p;
}

CityBattleSetup small_setup() {
    CityBattleSetup s;
    s.town_name = "Testville";
    s.center = {0, 0, 0};
    s.area_radius = 100;
    s.posts = {post_at(20, 0), post_at(-20, 0)};
    s.staging = {Vec3{0, 0, 90}, Vec3{90, 0, 0}, Vec3{0, 0, -90}, Vec3{-90, 0, 0}};
    s.tickets = 3;
    s.bleed = 0.5;
    s.warning = 1;
    s.results = 2;
    s.abandon_after = 30;
    return s;
}

bool has(const std::vector<CityBattleEvent>& events, CityBattleEvent::Kind kind, int side = -2) {
    return std::any_of(events.begin(), events.end(),
                       [&](const CityBattleEvent& e) { return e.kind == kind && (side == -2 || e.side == side); });
}

void test_battle_rules() {
    CityBattle b{small_setup()};
    CHECK(b.state().phase == CityPhase::forming && b.state().posts.size() == 2);
    CHECK(has(b.step(1.0, {}), CityBattleEvent::went_live) && b.state().phase == CityPhase::live);
    // One side alone in a post takes it (10 s from neutral for one soldier).
    const std::vector<CityBattle::Unit> taking{{0, {20, 0, 0}}};
    std::vector<CityBattleEvent> events;
    for (int i = 0; i < 101 && b.state().posts[0].owner < 0; ++i) {
        const auto e = b.step(0.1, taking);
        events.insert(events.end(), e.begin(), e.end());
    }
    CHECK(has(events, CityBattleEvent::captured, 0) && b.state().posts[0].owner == 0);
    CHECK(b.can_spawn(0, 0) && !b.can_spawn(1, 0));
    // Two sides in one: contested, nothing changes.
    const std::vector<CityBattle::Unit> both{{1, {-20, 0, 0}}, {2, {-21, 0, 0}}, {0, {20, 0, 0}}};
    b.step(5.0, both);
    CHECK(b.state().posts[1].contested && b.state().posts[1].charge == 0);
    // Bled: the three without a post lose `bleed` a second; the leader nothing.
    CHECK(near(b.state().tickets[0], 3) && b.state().tickets[1] < 3 && b.state().tickets[3] < 3);
    // Respawning: at its post for the side holding one, at its staging point otherwise.
    const Vec3 at_post = b.respawn_point(0, {30, 0, 30});
    CHECK(std::hypot(at_post.x - 20, at_post.z) <= 6.01);
    const Vec3 staged = b.respawn_point(3, {});
    CHECK(std::hypot(staged.x + 90, staged.z) <= 4.01);
    // Out of reinforcements: out, and the last side left wins.
    CHECK(b.killed(1).size() + b.killed(1).size() + b.killed(1).size() >= 1);
    CHECK(!b.fighting(1));
    for (int i = 0; i < 40 && b.state().phase == CityPhase::live; ++i) b.step(0.5, taking);
    CHECK(b.state().phase == CityPhase::ended && b.state().winner == 0 && !b.fighting(0));
    CHECK(!b.finished());
    b.step(2.0, {});
    CHECK(b.finished());

    // Nobody fighting for abandon_after: over, no winner.
    CityBattle quiet{small_setup()};
    quiet.step(1.0, {});
    events.clear();
    for (int i = 0; i < 31 && quiet.state().phase == CityPhase::live; ++i) {
        const auto e = quiet.step(1.0, {});
        events.insert(events.end(), e.begin(), e.end());
    }
    CHECK(has(events, CityBattleEvent::ended, -1) && quiet.state().winner == -1);
}

// Bug report 195: only fighters on foot count at a city battle's post. A
// rider (any seat of any vehicle) takes none, holds none and contests none;
// the same fighter on foot does all three. A battle whose only fighters ride
// is still fought (not abandoned).
// (Plenty of reinforcements: nobody bleeds out while a side holds a post.)
CityBattleSetup many_tickets() {
    CityBattleSetup s = small_setup();
    s.tickets = 10000;
    return s;
}

// Part 7: a player city's battle. A side not taking part has no
// reinforcements and no place (the setup allows it; the hub has all four
// in); the city's posts start its defenders'; and with no attacker (player
// or bot) ever in the area, its defenders win it uncontested after
// uncontested_after s (placement 0 for all: 100 points). An attacker once
// there, it runs on as any other.
void test_player_city_rules() {
    CityBattleSetup setup = small_setup();
    setup.city = 42;
    setup.defender = 1;
    setup.taking_part = {true, true, false, false};
    setup.tickets = 100;
    setup.bleed = 0;
    setup.abandon_after = 1000;
    setup.uncontested_after = 50;
    {
        CityBattle b{setup};
        CHECK(b.state().tickets[0] == 100 && b.state().tickets[1] == 100 && b.state().tickets[2] == 0 &&
              b.state().tickets[3] == 0);
        CHECK(!b.fighting(2) && !b.fighting(3) && b.fighting(0) && b.fighting(1));
        for (const CityPostState& p : b.state().posts) CHECK(p.owner == 1 && p.holder == 1 && p.charge == 1);
    }
    {
        // A Stronghold's defenders: their own reinforcements (half again), the rest as set.
        CityBattleSetup strong = setup;
        strong.defender_tickets = 150;
        CityBattle b{strong};
        CHECK(b.state().tickets[1] == 150 && b.state().tickets[0] == 100 && b.state().tickets[2] == 0);
    }
    {
        CityBattle b{setup};
        CHECK(b.can_spawn(1, 0) && !b.can_spawn(0, 0));
        b.step(1.0, {});
        CHECK(b.state().phase == CityPhase::live);
        // Its villagers alone: uncontested.
        const std::vector<CityBattle::Unit> villagers{{1, {20, 0, 0}, true, false}, {1, {-20, 0, 0}, true, false}};
        for (int i = 0; i < 49; ++i) b.step(1.0, villagers);
        CHECK(b.state().phase == CityPhase::live);
        const auto events = b.step(1.0, villagers);
        CHECK(has(events, CityBattleEvent::ended, 1) && b.state().winner == 1 && b.uncontested());
        CHECK(b.placement(1) == 0 && b.placement(0) == 0 && city_placement_reward(b.placement(1)) == 100);
    }
    {
        // An attacker came (a bot counts): no longer uncontested; it's fought out.
        CityBattle b{setup};
        b.step(1.0, {});
        const std::vector<CityBattle::Unit> raid{{0, {-60, 0, 0}, true, false}};
        b.step(1.0, raid);
        for (int i = 0; i < 80; ++i) b.step(1.0, {});
        CHECK(b.state().phase == CityPhase::live && !b.uncontested());
        // The Rebellion out: the Empire wins, 1st (the two left out never placed).
        b.lose(0, 100);
        CHECK(b.state().phase == CityPhase::ended && b.state().winner == 1);
        CHECK(b.placement(1) == 1 && b.placement(0) == 4 && b.placement(2) == 0 && b.placement(3) == 0);
    }
    {
        // A defending player alone keeps it uncontested too.
        CityBattle b{setup};
        b.step(1.0, {});
        const std::vector<CityBattle::Unit> keeper{{1, {20, 0, 0}, true, true}};
        for (int i = 0; i < 50; ++i) b.step(1.0, keeper);
        CHECK(b.state().phase == CityPhase::ended && b.uncontested());
    }
    CHECK(player_city_area_radius(100) == 150 && player_city_area_radius(400) == 500);
}

void test_post_needs_soldiers_on_foot() {
    CityBattle b{many_tickets()};
    b.step(1.0, {});
    CHECK(b.state().phase == CityPhase::live);

    CityBattle::Unit rider{0, {20, 0, 0}};
    rider.on_foot = false;
    // In a vehicle in the neutral post: nothing, however long (past the 10 s a soldier takes).
    std::vector<CityBattleEvent> events;
    for (int i = 0; i < 150; ++i) {
        const auto e = b.step(0.1, std::vector<CityBattle::Unit>{rider});
        events.insert(events.end(), e.begin(), e.end());
    }
    CHECK(!has(events, CityBattleEvent::captured) && b.state().posts[0].owner == -1);
    CHECK(b.state().posts[0].holder == -1 && b.state().posts[0].charge == 0 && !b.state().posts[0].contested);
    CHECK(b.state().phase == CityPhase::live);  // (a rider is still a fighter: not abandoned)

    // The same fighter on foot takes it.
    CityBattle::Unit walker = rider;
    walker.on_foot = true;
    events.clear();
    for (int i = 0; i < 101 && b.state().posts[0].owner < 0; ++i) {
        const auto e = b.step(0.1, std::vector<CityBattle::Unit>{walker});
        events.insert(events.end(), e.begin(), e.end());
    }
    CHECK(has(events, CityBattleEvent::captured, 0) && b.state().posts[0].owner == 0 && b.state().posts[0].charge == 1.0f);

    // Another side's rider doesn't neutralize it.
    CityBattle::Unit empire_rider{1, {21, 0, 0}};
    empire_rider.on_foot = false;
    events.clear();
    for (int i = 0; i < 150; ++i) {
        const auto e = b.step(0.1, std::vector<CityBattle::Unit>{empire_rider});
        events.insert(events.end(), e.begin(), e.end());
    }
    CHECK(!has(events, CityBattleEvent::neutralized) && b.state().posts[0].owner == 0 && b.state().posts[0].charge == 1.0f);

    // Nor does it contest: a rider of another side beside a fighter on foot leaves the post
    // charging as if it weren't there; two on foot do contest.
    CityBattle c{many_tickets()};
    c.step(1.0, {});
    const std::vector<CityBattle::Unit> with_rider{walker, empire_rider};
    events.clear();
    for (int i = 0; i < 101 && c.state().posts[0].owner < 0; ++i) {
        const auto e = c.step(0.1, with_rider);
        events.insert(events.end(), e.begin(), e.end());
        CHECK(!c.state().posts[0].contested);
    }
    CHECK(has(events, CityBattleEvent::captured, 0) && c.state().posts[0].owner == 0);
    CityBattle::Unit empire_walker = empire_rider;
    empire_walker.on_foot = true;
    c.step(1.0, std::vector<CityBattle::Unit>{walker, empire_walker});
    CHECK(c.state().posts[0].contested);
    // A rider on its own side's post (a guard in a tank) doesn't repair it either.
    CityBattle d{many_tickets()};
    d.step(1.0, {});
    for (int i = 0; i < 101 && d.state().posts[0].owner < 0; ++i) d.step(0.1, std::vector<CityBattle::Unit>{walker});
    CHECK(d.state().posts[0].owner == 0);
    // (Neutralized part way by a fighter on foot, then only a rider of its owner's in it: stays put.)
    for (int i = 0; i < 40; ++i) d.step(0.1, std::vector<CityBattle::Unit>{empire_walker});
    const float eroded = d.state().posts[0].charge;
    CHECK(eroded < 1.0f);
    for (int i = 0; i < 40; ++i) d.step(0.1, std::vector<CityBattle::Unit>{rider});
    CHECK(d.state().posts[0].charge == eroded);
}

// Fighters come back on ground at their post's level (city_spawn_spot): a
// post 3 m from a 6 m bank down to a channel's bed (Theed's) sends none of
// them over it, each on the ring where it stays level, and a post with no
// level ground round it keeps them on itself.
void test_spawn_spots() {
    std::vector<float> heights(101 * 101, 6.0f);
    for (int row = 0; row < 101; ++row) {
        for (int col = 0; col < 101; ++col) {
            // Galaxies x >= 3 (game x <= -3: the columns run the other way): the bed.
            if (-50 + col * 1.0 >= 3) heights[size_t(row * 101 + col)] = 0.0f;
        }
    }
    Heightfield ground{101, 1.0, -50, -50, heights};
    World world{ground};
    int moved = 0;
    for (uint32_t salt = 0; salt < 16; ++salt) {
        const double angle = double(salt) * (std::numbers::pi / 8);
        const Vec3 p = city_spawn_spot(world, {0, 6, 0}, 6.0, salt, 0.5);
        CHECK(std::abs(p.y - 6) < 0.01 && p.x > -2);
        CHECK(std::abs(std::hypot(p.x, p.z) - 6.0) < 0.01);  // (on its ring)
        const bool own = std::abs(p.x - std::cos(angle) * 6) < 0.01 && std::abs(p.z - std::sin(angle) * 6) < 0.01;
        CHECK(own == (std::cos(angle) * 6 > -2));  // its own spot when that's level ground
        moved += !own;
    }
    CHECK(moved > 0);
    // A pillar: 6 m up, 2 m round, the ground 0 all round it.
    std::vector<float> low(101 * 101, 0.0f);
    for (int row = 48; row <= 52; ++row) {
        for (int col = 48; col <= 52; ++col) low[size_t(row * 101 + col)] = 6.0f;
    }
    Heightfield pillar_ground{101, 1.0, -50, -50, low};
    World pillar{pillar_ground};
    const Vec3 kept = city_spawn_spot(pillar, {0, 6, 0}, 6.0, 3, 0.5);
    CHECK(std::abs(kept.x) < 0.01 && std::abs(kept.z) < 0.01 && std::abs(kept.y - 6) < 0.01);
}

void test_post_placement() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    const CityPostPlan plan = plan_city_posts(world, "Testville", {0, 0, 0}, 200, 0.3);
    CHECK(plan.posts.size() == 8);
    int inner = 0, outer = 0;
    for (size_t i = 0; i < plan.posts.size(); ++i) {
        const double d = std::hypot(plan.posts[i].position.x, plan.posts[i].position.z);
        inner += d < 120;
        outer += d > 160;
        for (size_t j = i + 1; j < plan.posts.size(); ++j) {
            CHECK(plan.posts[i].label != plan.posts[j].label);
        }
    }
    CHECK(inner == 4 && outer == 4);
    CHECK(plan.posts[0].label.starts_with("Testville "));
    CHECK(std::any_of(plan.posts.begin(), plan.posts.end(),
                      [](const CommandPost& p) { return p.label.ends_with("Outskirts"); }));
    // (Outside the town, within city_staging_post_reach of a post: 230 m out.)
    for (const Vec3& s : plan.staging) CHECK(std::hypot(s.x, s.z) > 200 && std::hypot(s.x, s.z) < 300);
    // A ring of cliffs 250 m out, no way in from past it (as on Bela
    // Vistal's hills): each side's staging point pulled in where one walks
    // in to the posts; inside the battle's area (300 m) either way.
    const auto inside_cliffs = [](Vec3 from, Vec3 to) {
        return std::hypot(from.x, from.z) < 250 && std::hypot(to.x, to.z) < 250;
    };
    const CityPostPlan walled = plan_city_posts(world, "Testville", {0, 0, 0}, 200, 0.3, inside_cliffs);
    for (const Vec3& s : walled.staging) CHECK(std::hypot(s.x, s.z) > 150 && std::hypot(s.x, s.z) < 250);
    CHECK(std::hypot(walled.hub.x, walled.hub.z) < 120);  // (an inner post)
    // A big town (a 400 m radius, a 600 m area): staging not past the area,
    // and a short walk from a post (not 1.35 times its radius out: 320 m from
    // the nearest, its inner posts standing at 160 m).
    Heightfield wide_ground{701, 2.0, -700, -700, std::vector<float>(701 * 701, 0.0f)};
    World wide{wide_ground};
    const CityPostPlan big = plan_city_posts(wide, "Bigville", {0, 0, 0}, 400, 0.3);
    const auto nearest_post = [&](const CityPostPlan& p, Vec3 at) {
        double best = 1e300;
        for (const CommandPost& post : p.posts) best = std::min(best, std::hypot(post.position.x - at.x, post.position.z - at.z));
        return best;
    };
    for (const Vec3& s : big.staging) {
        CHECK(std::hypot(s.x, s.z) < city_area_radius(400) - 10);
        CHECK(nearest_post(big, s) <= city_staging_post_reach + 1 && nearest_post(big, s) > city_staging_post_reach - 15);
    }
    // A town file's own posts (BattlePost), all of them west of the middle:
    // they're the posts, on the ground (the heightfield's 0, whatever their
    // y), the hub the nearest the middle, and the staging points planned
    // round them (within reach of one, not of where the planner's would be).
    std::vector<CommandPost> placed(3);
    for (size_t i = 0; i < placed.size(); ++i) {
        placed[i].label = std::format("Placed {}", i);
        placed[i].position = {30.0 + 40.0 * double(i), 25, 10};
    }
    const CityPostPlan by_hand = plan_city_posts(world, "Testville", {0, 0, 0}, 200, 0.3, {}, placed);
    CHECK(by_hand.posts.size() == 3 && by_hand.posts[2].label == "Placed 2");
    for (const CommandPost& p : by_hand.posts) CHECK(std::abs(p.position.y) < 0.01 && std::abs(p.low + 4) < 0.01);
    CHECK(std::abs(by_hand.hub.x - 30) < 0.01);
    for (const Vec3& s : by_hand.staging) {
        CHECK(nearest_post(by_hand, s) <= city_staging_post_reach + 1);
        CHECK(nearest_post(by_hand, s) >= city_staging_post_clear);
    }
    // A town file's staging points (BattleStaging): a side each, on the
    // ground, handed round by the turn (a quarter turn on, the next one).
    const std::vector<Vec3> staging_spots{{-100, 9, 0}, {0, 9, -100}, {190, 9, 0}, {0, 9, 100}};
    const CityPostPlan staged = plan_city_posts(world, "Testville", {0, 0, 0}, 200, 0.3, {}, placed, staging_spots);
    const CityPostPlan turned = plan_city_posts(world, "Testville", {0, 0, 0}, 200, 0.3 + std::numbers::pi / 2, {}, placed, staging_spots);
    for (int s = 0; s < city_battle_sides; ++s) {
        const Vec3 at = staged.staging[size_t(s)];
        CHECK(std::abs(at.x - staging_spots[size_t(s)].x) < 0.01 && std::abs(at.z - staging_spots[size_t(s)].z) < 0.01);
        CHECK(std::abs(at.y) < 0.01);
        const Vec3 next = staging_spots[size_t(s + 1) % staging_spots.size()];
        CHECK(std::abs(turned.staging[size_t(s)].x - next.x) < 0.01 && std::abs(turned.staging[size_t(s)].z - next.z) < 0.01);
    }
    // The hub's way (bug report 41): planned at turn 0, the points handed on
    // a quarter turn as the turn would, and back round after four.
    const auto same = [](Vec3 a, Vec3 b) { return std::abs(a.x - b.x) < 0.01 && std::abs(a.z - b.z) < 0.01; };
    CityPostPlan handed = staged;
    turn_city_staging(handed, 1);
    for (int s = 0; s < city_battle_sides; ++s) CHECK(same(handed.staging[size_t(s)], turned.staging[size_t(s)]));
    turn_city_staging(handed, 3);
    for (int s = 0; s < city_battle_sides; ++s) CHECK(same(handed.staging[size_t(s)], staged.staging[size_t(s)]));
    // One of them in a post's fight (admin report 277: Bestine's north point,
    // 38 m from Bestine North): that side's is the planner's instead, clear
    // of every post; the others stay the file's.
    std::vector<Vec3> near_spots = staging_spots;
    near_spots[2] = {80, 9, 40};  // (30 m from Placed 1)
    const CityPostPlan kept = plan_city_posts(world, "Testville", {0, 0, 0}, 200, 0.3, {}, placed, near_spots);
    for (int s = 0; s < city_battle_sides; ++s) {
        CHECK(city_staging_post_gap(kept.posts, kept.staging[size_t(s)]) >= city_staging_post_clear);
        CHECK(same(kept.staging[size_t(s)], near_spots[size_t(s)]) == (s != 2));
    }
    // Every staging point clear of the posts (none on one), the planner's too.
    for (const CityPostPlan* p : {&plan, &walled, &big}) {
        for (const Vec3& s : p->staging) CHECK(nearest_post(*p, s) >= city_staging_post_clear);
    }
    // A vehicle spawn beside every post (Part 4): its own, clear of its
    // ring, facing away from it; light in a 200 m town, medium at a big
    // town's outskirts posts only.
    CHECK(plan.vehicle_spawns.size() == plan.posts.size());
    for (const CityVehicleSpawn& v : plan.vehicle_spawns) {
        const Vec3 at = plan.posts[size_t(v.post)].position;
        const double d = std::hypot(v.position.x - at.x, v.position.z - at.z);
        CHECK(d >= city_vehicle_spawn_near - 0.01 && d <= city_vehicle_spawn_far + 0.01 && !v.medium);
        const Vec3 facing{-std::sin(v.yaw), 0, -std::cos(v.yaw)};
        CHECK(facing.x * (v.position.x - at.x) + facing.z * (v.position.z - at.z) > 0);
    }
    int medium = 0;
    for (const CityVehicleSpawn& v : big.vehicle_spawns) {
        const Vec3 at = big.posts[size_t(v.post)].position;
        CHECK(v.medium == (std::hypot(at.x, at.z) > 300));
        medium += v.medium;
    }
    CHECK(big.vehicle_spawns.size() == 8 && medium == 4);
    // Every side's classes are there, light and medium.
    for (int side = 0; side < city_battle_sides; ++side) {
        CHECK(!city_vehicle_classes(side, false).empty() && !city_vehicle_classes(side, true).empty());
    }
    CHECK(compass_name(0, 10) == "North" && compass_name(-10, 0) == "East" && compass_name(10, -10) == "South-West");
}

// A city battle's vehicles (Part 4): a post's spawn gives its holder one
// once it's taken; only its side gets in; all gone with the battle.
// Every town's staging points (its file's BattleStaging lines) at least
// city_staging_post_clear from each of its posts (admin report 277: Bestine's
// north point stood 38 m from Bestine North, a side coming back in the
// post's fight), and its nearest within city_staging_post_reach (Theed's
// east point stood 431 m from Theed East, Kor Vella's east 342 m: a side
// with no posts walked back from the country). Read off the files alone: no
// terrain needed.
void test_town_staging_clear() {
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    int towns = 0, near = 0, far = 0;
    for (const PlanetConfig& planet : galaxy.planets) {
        const HubConfig hub = load_hub(planet.hub);
        for (const HubTown& town : hub.towns) {
            if (town.battle_staging.empty()) continue;
            ++towns;
            CHECK(town.battle_staging.size() == size_t(city_battle_sides) && !town.battle_posts.empty());
            for (size_t s = 0; s < town.battle_staging.size(); ++s) {
                const double gap = city_staging_post_gap(town.battle_posts, town.battle_staging[s]);
                if (gap > city_staging_post_reach) {
                    ++far;
                    std::printf("  %s (%s): staging %zu is %.0f m from its nearest post, over %.0f\n", town.name.c_str(),
                                planet.name.c_str(), s + 1, gap, city_staging_post_reach);
                }
                if (gap >= city_staging_post_clear) continue;
                ++near;
                std::printf("  %s (%s): staging %zu is %.0f m from a post, under %.0f\n", town.name.c_str(),
                            planet.name.c_str(), s + 1, gap, city_staging_post_clear);
            }
        }
    }
    std::printf("test_town_staging_clear: %d towns, %d staging points too near a post, %d too far from one\n", towns,
                near, far);
    CHECK(near == 0);
    CHECK(far == 0);
    CHECK(towns >= 44);
}

void test_city_vehicles() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    for (const std::string_view name : world_ground_classes) {
        VehicleClass v;
        v.name = std::string(name);
        v.label = std::string(name);
        v.max_health = 300;
        v.altitude = 0.8;
        v.bounds_min = {-0.6, 0, -1.6};
        v.bounds_max = {0.6, 1.2, 1.6};
        VehicleSeat gunner;  // (one to stay shut to another side, bug report 47)
        gunner.name = "Gunner";
        v.seats.push_back(gunner);
        config.world_vehicles.push_back(v);
    }
    GameServer server{server_link, world, config, &store};
    server.bot_ticket = 77;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    const auto press_use = [&](GameClient& who) {
        GameClient::Controls use;
        use.use = true;
        who.set_input(use);
        run(0.15);
        who.set_input(GameClient::Controls{});
        run(0.3);
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = 120;
    setup.posts = {post_at(40, 0), post_at(-40, 0)};
    setup.vehicle_spawns = {CityVehicleSpawn{{40, 0, 20}, 0, 0, false}};
    server.start_city_battle(setup);
    // An Empire bot, as a hub drafts one (bug report 141).
    server.add_city_bot("EB-1", 1);
    links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
    clients.push_back(std::make_unique<GameClient>(*links.back(), world,
                                                   ClientConfig{.server = server_at, .name = "EB-1", .ticket = 77}));
    GameClient& eb = *clients.back();
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    run(0.5);
    CHECK(ann.player_status().pvp_side == 1 && bob.player_status().pvp_side == 3);
    // Bug report 48: into the battle by the spawn screen, as into a queued
    // one: waiting there (in no one's world) till they pick, here their
    // sides' staging points, the index past the posts.
    CHECK(!server.alive(ann.entity_id()) && ann.self().life == Life::waiting && bob.self().life == Life::waiting);
    run(2.0);
    CHECK(!server.alive(ann.entity_id()));  // (no pick, no spawn)
    ann.request_spawn(0, int(setup.posts.size()));
    bob.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bob.entity_id()));
    const auto from = [&](const GameClient& who, Vec3 at) {
        const MoveState* s = server.state_of(who.entity_id());
        return s != nullptr && std::hypot(s->position.x - at.x, s->position.z - at.z) < 6;
    };
    CHECK(from(ann, setup.staging[1]) && from(bob, setup.staging[3]));
    // Neutral: no vehicle.
    CHECK(server.vehicles().empty());
    // Ann takes the post: the Empire's speeder bike at its spawn.
    put(ann, {40, 0, 0});
    run(setup.posts[0].capture_time + 2);
    CHECK(server.city_battle()->state().posts[0].owner == 1);
    run(0.5);
    const auto vehicles = server.vehicles();
    CHECK(vehicles.size() == 1);
    if (vehicles.size() == 1) {
        const net::VehicleState& v = vehicles[0];
        CHECK(v.team == 1 && v.owner == 0 && std::hypot(v.position.x - 40, v.position.z - 20) < 0.5);
        CHECK(server.world_vehicle_classes()[v.vehicle].name == "imp_hover_speederbike");
    }
    // Bug report 47: empty, it's any side's fighter's to take, as in
    // Battlefront (Bob, the Separatists', was refused though offered it),
    // and it's their side's while they drive it.
    const auto driven_by = [&](const GameClient& who) -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.alive && v.driver == who.entity_id()) return v;
        }
        return std::nullopt;
    };
    put(bob, {41.5, 0, 20});
    run(0.2);
    press_use(bob);
    CHECK(server.state_of(bob.entity_id())->vehicle >= 0);
    CHECK(driven_by(bob) && driven_by(bob)->team == 3);
    // Driven by another side, its free gunner's seat stays shut to Ann.
    put(ann, {41.5, 0, 20});
    run(0.2);
    press_use(ann);
    CHECK(server.state_of(ann.entity_id())->vehicle < 0);
    const auto bobs = driven_by(bob);
    CHECK(bobs && std::find(bobs->gunners.begin(), bobs->gunners.end(), ann.entity_id()) == bobs->gunners.end());
    // Out again: empty, and Ann's to take, the Empire's again.
    put(ann, {-60, 0, 60});
    press_use(bob);
    CHECK(server.state_of(bob.entity_id())->vehicle < 0 && !driven_by(bob));
    put(bob, {-60, 0, 60});
    // Bug report 141: the Empire's bot in it, Ann takes its seat from it as
    // in a queued battle (the bot out on foot); Bob, of another side, can't.
    CHECK(server.alive(eb.entity_id()));
    put(eb, {41.5, 0, 20});
    run(0.2);
    press_use(eb);
    CHECK(driven_by(eb) && driven_by(eb)->team == 1);
    put(bob, {41.5, 0, 20});
    run(0.2);
    press_use(bob);
    CHECK(server.state_of(bob.entity_id())->vehicle < 0 && driven_by(eb));
    put(bob, {-60, 0, 60});
    put(ann, {41.5, 0, 20});
    run(0.2);
    press_use(ann);
    CHECK(server.state_of(ann.entity_id())->vehicle >= 0);
    CHECK(driven_by(ann) && driven_by(ann)->team == 1);
    CHECK(server.state_of(eb.entity_id()) && server.state_of(eb.entity_id())->vehicle < 0 && !driven_by(eb));
    eb.disconnect();
    run(0.5);
    // Riding out past the area (bug report 29): still the Empire's fighter;
    // killed there, back at the post it holds, not a cloning bay.
    put(ann, {200, 0, 20});
    run(2.0);
    CHECK(server.state_of(ann.entity_id())->vehicle >= 0 && !setup.in_area(server.state_of(ann.entity_id())->position));
    CHECK(server.city_battle()->state().fighters[1] == 1);
    server.npc_melee(bob.entity_id(), ann.entity_id(), 1e6, DamageType::ballistic);
    run(0.5);
    CHECK(!server.alive(ann.entity_id()) && near(server.city_battle()->state().tickets[1], 149));
    run(ServerConfig{}.respawn_delay + 0.5);
    // The spawn screen again (bug report 48): a post her side doesn't hold
    // is no spawn; the one it holds, with her loadout picked, is.
    CHECK(!server.alive(ann.entity_id()) && ann.self().life == Life::waiting);
    ann.request_spawn(0, 1);
    run(1.0);
    CHECK(!server.alive(ann.entity_id()));
    ann.request_spawn(0, 0);
    run(0.5);
    const MoveState* back = server.state_of(ann.entity_id());
    CHECK(back && server.alive(ann.entity_id()) && std::hypot(back->position.x - 40, back->position.z) < 10);
    CHECK(near(server.city_battle()->state().tickets[1], 149));  // (the death's, no more)
    // Over: Ann's set down, the vehicle's gone.
    server.end_city_battle();
    run(0.5);
    CHECK(server.vehicles().empty() && server.state_of(ann.entity_id())->vehicle < 0);
}

// A side out of reinforcements (bug report 33): its players sit the rest of
// the battle out, flagged for it still, and walking back in they're asked
// for no side and put on none (a Rebel came back as the Empire's).
void test_side_out() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.tickets = 1;
    setup.area_radius = 120;
    setup.posts = {post_at(40, 0), post_at(-40, 0)};
    server.start_city_battle(setup);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 0, 0);  // the Rebellion
    run(0.5);
    CHECK(ann.player_status().pvp_side == 1 && bob.player_status().pvp_side == 0);
    ann.request_spawn(0, int(setup.posts.size()));  // (the spawn screen: bug report 48)
    bob.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bob.entity_id()));
    // Bob dies: the Rebellion's last reinforcement; out.
    server.npc_melee(ann.entity_id(), bob.entity_id(), 1e6, DamageType::ballistic);
    run(0.5);
    CHECK(!server.city_battle()->fighting(0) && server.city_battle()->fighting(1));
    run(ServerConfig{}.respawn_delay + 0.5);
    CHECK(server.alive(bob.entity_id()));
    // Back in the area: no pick, no side; flagged the Rebellion's still.
    put(bob, {-30, 0, 30});
    run(12.0);
    CHECK(bob.player_status().pvp_side == 0 && bob.player_status().pick_in < 0);
    const auto& fighters = server.city_battle()->state().fighters;
    CHECK(fighters[0] == 0 && fighters[1] == 1 && fighters[2] == 0 && fighters[3] == 0);
    server.end_city_battle();
}

// Bug report 48: an out side's bots leave the field (they came back at the
// area's edge, killable, again and again, with no reinforcements left), and
// no side spawns past the reinforcements it has left. The battle ends, and
// its players' snapshots say so, the moment one side is left. Bug report
// 94: a player whose side has none to spare is told so and watches as a
// spectator at once (they waited on "Spawning..." till it went out).
void test_out_side_bots() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    GameServer server{server_link, world, config, &store};
    server.bot_ticket = 77;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob", "Cy", "Dee"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    GameClient& cy = *clients[2];
    GameClient& dee = *clients[3];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(who.entity_id(), s);
    };
    const auto sees = [](const GameClient& viewer, uint32_t entity) {
        const auto remotes = viewer.remotes();
        return std::any_of(remotes.begin(), remotes.end(), [&](const auto& r) { return r.id == entity && r.alive(); });
    };
    const auto kill = [&](GameClient& who) {
        server.npc_melee(ann.entity_id(), who.entity_id(), 1e6, DamageType::ballistic);
        run(0.5);
    };
    const double respawn = ServerConfig{}.respawn_delay;
    run(1.0);
    // One reinforcement a side, and the Rebellion (holding no post) bleeding.
    CityBattleSetup setup = small_setup();
    setup.tickets = 1;
    setup.bleed = 0.5;
    setup.area_radius = 120;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(40, 0), post_at(-40, 0), post_at(0, 40), post_at(0, -40)};
    // Players waiting on the spawn screen (bug report 48) deployed at their
    // sides' staging points, then put back where the test wants them.
    const std::map<const GameClient*, Vec3> home{
        {&ann, {60, 0, 60}}, {&bob, {-60, 0, 60}}, {&cy, {60, 0, -60}}, {&dee, {-60, 0, -60}}};
    const auto deploy = [&](std::initializer_list<GameClient*> who) {
        for (GameClient* c : who) c->request_spawn(0, int(setup.posts.size()));
        run(0.5);
        for (GameClient* c : who) {
            CHECK(server.alive(c->entity_id()));
            put(*c, home.at(c));
        }
        run(0.5);
    };
    server.start_city_battle(setup);
    // A Rebel bot, as a hub drafts one (Hub::start_city_bots).
    server.add_city_bot("RB-7", 0);
    links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
    clients.push_back(std::make_unique<GameClient>(*links.back(), world,
                                                   ClientConfig{.server = server_at, .name = "RB-7", .ticket = 77}));
    GameClient& bot = *clients.back();
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(cy, {60, 0, -60});
    put(dee, {-60, 0, -60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 0, 0);  // the Rebellion
    cy.service(net::ServiceRequest::battle_side, "", 2, 0);   // the Republic
    dee.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    run(0.5);
    deploy({&ann, &cy, &dee});
    CHECK(bot.status() == GameClient::Status::connected && server.alive(bot.entity_id()));
    // Bob can't deploy: the bot's in the field, the Rebellion's one
    // reinforcement. He's told so (the knock-out's banner), and is back at
    // once at its staging point, a spectator, on no side; the Rebellion
    // still fights.
    bob.request_spawn(0, int(setup.posts.size()));
    run(1.0);
    CHECK(bob.player_status().notice.find("no reinforcements left to send in") != std::string::npos);
    CHECK(bob.player_status().notice.starts_with("Out of the battle for"));
    CHECK(server.alive(bob.entity_id()) && server.spectating(bob.entity_id()));
    CHECK(setup.in_area(server.state_of(bob.entity_id())->position));
    CHECK(server.city_battle()->fighting(0));
    put(bot, {-50, 0, 50});
    run(1.0);
    CHECK(server.city_battle()->state().fighters[0] == 1);  // (the bot; Bob sat out)
    CHECK(sees(ann, bot.entity_id()) && !sees(ann, bob.entity_id()));
    // He can't pick a side again, nor be put on one.
    bob.service(net::ServiceRequest::battle_side, "", 0, 0);
    bob.service(net::ServiceRequest::battle_side, "", 1, 0);
    run(11.0);  // (past a pick's 10 s)
    CHECK(server.city_battle()->state().fighters[0] == 1 && server.city_battle()->state().fighters[1] == 1);
    CHECK(server.spectating(bob.entity_id()));
    // The others take a post each; the Rebellion, none, bleeds out, its bot
    // alive. It leaves the field at once: not moved to the edge, unseen, and
    // never back while the battle runs.
    put(ann, {40, 0, 0});
    put(cy, {0, 0, 40});
    put(dee, {0, 0, -40});
    for (int i = 0; i < 300 && server.city_battle()->fighting(0); ++i) run(0.1);
    CHECK(!server.city_battle()->fighting(0));
    CHECK(!server.alive(bot.entity_id()) && !sees(ann, bot.entity_id()));
    run(respawn * 3 + 2);
    CHECK(!server.alive(bot.entity_id()) && !sees(ann, bot.entity_id()) && !sees(cy, bot.entity_id()));
    CHECK(server.city_battle()->state().fighters[0] == 0);
    // Bob, sat out already, watches on where he is.
    CHECK(server.alive(bob.entity_id()) && server.spectating(bob.entity_id()));
    // 48.3: the Republic out, then the Separatists: the Empire's left, and
    // the battle's over that tick, its players told so in their snapshots.
    kill(cy);
    CHECK(server.city_battle()->state().phase == CityPhase::live);
    server.npc_melee(ann.entity_id(), dee.entity_id(), 1e6, DamageType::ballistic);
    server.update(now);
    CHECK(server.city_battle()->state().phase == CityPhase::ended && server.city_battle()->state().winner == 1);
    run(0.2);
    CHECK(ann.city_battle() && ann.city_battle()->phase == CityPhase::ended && ann.city_battle()->winner == 1);
    CHECK(dee.city_battle() && dee.city_battle()->phase == CityPhase::ended && dee.city_battle()->tickets[2] <= 0);
    server.end_city_battle();
    run(respawn + 1);
    CHECK(server.alive(bot.entity_id()));  // (the battle over, nothing holds it)

    // No spawn past what a side has left: two reinforcements, the bot and
    // Bob in the field. The bot falls (one left, Bob still up): it stays
    // down. Bob falls: out, and the bot never comes back.
    setup.tickets = 2;
    setup.bleed = 0;
    server.start_city_battle(setup);
    server.add_city_bot("RB-7", 0);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(cy, {60, 0, -60});
    put(dee, {-60, 0, -60});
    put(bot, {-50, 0, 50});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);
    bob.service(net::ServiceRequest::battle_side, "", 0, 0);
    cy.service(net::ServiceRequest::battle_side, "", 2, 0);
    dee.service(net::ServiceRequest::battle_side, "", 3, 0);
    run(0.5);
    deploy({&ann, &bob, &cy, &dee});
    put(bot, {-50, 0, 50});
    run(0.5);
    CHECK(server.city_battle()->state().fighters[0] == 2);
    kill(bot);
    CHECK(near(server.city_battle()->state().tickets[0], 1));
    run(respawn + 2);
    CHECK(!server.alive(bot.entity_id()) && near(server.city_battle()->state().tickets[0], 1));
    kill(bob);
    CHECK(!server.city_battle()->fighting(0));
    run(respawn * 3 + 2);
    CHECK(!server.alive(bot.entity_id()) && !sees(ann, bot.entity_id()));
    server.end_city_battle();
}

// Bug report 326, the owner (2026-12-28, Landon Gorepaw in the battle for
// Mos Entha, a Wrist Blaster in hand): "i dont seem to be getting any weapon
// exp". A city battle's kills taught nothing (only a queued match's did),
// though docs/CITY_BATTLES.md says they earn as a match's do. Now a player's
// kill of another side's fighter, a bot's or a player's, teaches the held
// weapon's profession 3 u at its level and an assist half of that, as in a
// match; out in the open world the same Wrist Blaster teaches Rifles what
// the hub's award_xp hands it for an NPC's kill, as before.
void test_city_battle_kill_xp() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    ProfessionBook book;
    book.load(std::filesystem::path("game") / "professions" / "professions.ini");
    // The Wrist Blaster (game/items/bf2_weapons.ini's: rifle_auto, Rifles).
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_city_kill_xp_catalog.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = wp_bf2_cis_wrist_blaster\nName = Wrist Blaster\nKind = weapon\nArchetype = rifle_auto\n"
            << "Slot = primary\nAnimSet = rifle\nFaction = separatists\nCostFactionPoints = 0\nCostCredits = 450\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    std::filesystem::remove(ini);
    MemoryCharacterStore store;
    const int64_t his_rifles = 117509;  // (the owner's Rifles at the report)
    for (const char* name : {"Ann", "Bob", "Cy"}) {
        const CharacterRecord c = store.create(name, {0, 0, 0}, 0.0f);
        store.save_professions(c.id, std::vector<ProfessionProgress>{{.id = "rifles", .xp = his_rifles}});
        const ItemInstance wrist = store.grant_item({0, c.id, "wp_bf2_cis_wrist_blaster", ItemGrade::standard, "", "{}"});
        store.save_loadout(c.id, CharacterLoadout{.slot_index = 0, .name = "Wrist", .primary_id = wrist.id});
    }
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    config.professions = &book;
    config.catalog = &catalog;
    GameServer server{server_link, world, config, &store};
    server.bot_ticket = 77;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob", "Cy"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    GameClient& cy = *clients[2];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(who.entity_id(), s);
    };
    const auto rifles = [&](const GameClient& who) -> int64_t {
        const std::vector<ProfessionProgress>* p = server.professions_of(who.entity_id());
        return p != nullptr ? profession_xp(*p, "rifles") : -1;
    };
    // A battle's units at a Rifles experience's level (battle_units_xp).
    const auto units = [&](int64_t xp, double u) { return int64_t(std::llround(u * double(level_unit_xp(book.level_for(xp))))); };
    run(1.0);
    for (auto& c : clients) CHECK(c->status() == GameClient::Status::connected);
    CHECK(rifles(ann) == his_rifles);

    CityBattleSetup setup = small_setup();
    setup.tickets = 50;
    setup.bleed = 0;
    setup.area_radius = 120;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(40, 0), post_at(-40, 0), post_at(0, 40), post_at(0, -40)};
    server.start_city_battle(setup);
    server.add_city_bot("TK-1329", 1);  // an Empire bot, as a hub drafts one
    links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
    clients.push_back(std::make_unique<GameClient>(*links.back(), world,
                                                   ClientConfig{.server = server_at, .name = "TK-1329", .ticket = 77}));
    GameClient& bot = *clients.back();
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(cy, {60, 0, -60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    bob.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    cy.service(net::ServiceRequest::battle_side, "", 2, 0);   // the Republic
    run(0.5);
    for (GameClient* c : {&ann, &bob, &cy}) c->request_spawn(0, int(setup.posts.size()));
    run(0.5);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(cy, {60, 0, -60});
    put(bot, {-60, 0, -60});
    run(0.5);
    CHECK(server.city_battle() && server.city_battle()->state().phase == CityPhase::live);
    CHECK(bot.status() == GameClient::Status::connected);
    for (GameClient* c : {&ann, &bob, &cy, &bot}) CHECK(server.alive(c->entity_id()));

    // Ann kills the Empire's bot: a match's kill, 3 u at her Rifles level.
    int64_t before = rifles(ann);
    server.npc_melee(ann.entity_id(), bot.entity_id(), 1e6, DamageType::ballistic);
    CHECK(!server.alive(bot.entity_id()));
    std::printf("city battle kill (Rifles %lld): +%lld, a match's %lld\n", (long long)before,
                (long long)(rifles(ann) - before), (long long)units(before, 3));
    CHECK(units(before, 3) > 0 && rifles(ann) == before + units(before, 3));

    // Ann hurts Cy (a Republic player) by 30%, Bob finishes him: Bob's kill,
    // Ann's assist (half a kill's).
    before = rifles(ann);
    const int64_t bob_before = rifles(bob);
    const double cy_full = server.health_of(cy.entity_id()) + server.shield_of(cy.entity_id());
    server.npc_melee(ann.entity_id(), cy.entity_id(), 0.3 * cy_full, DamageType::ballistic);
    CHECK(server.alive(cy.entity_id()));
    server.npc_melee(bob.entity_id(), cy.entity_id(), 1e6, DamageType::ballistic);
    CHECK(!server.alive(cy.entity_id()));
    CHECK(rifles(bob) == bob_before + units(bob_before, 3));
    CHECK(rifles(ann) == before + units(before, 3 * 0.5));
    run(0.3);
    server.end_city_battle();
    run(ServerConfig{}.respawn_delay + 1);

    // The open world: the hub's award_xp for an NPC's kill (its Xp), with
    // the Wrist Blaster in hand, goes to Rifles.
    CHECK(server.alive(ann.entity_id()));
    before = rifles(ann);
    CHECK(server.award_xp(ann.entity_id(), 500) == 500);
    CHECK(rifles(ann) == before + 500);
}

// Bug report 326's follow-up: Heavy Weapons' experience for hurting another
// side's vehicle (6 u for a vehicle's worth of hull) was a queued match's
// only. In a city battle a player's launcher on the other side's empty
// speeder bike teaches it as a match's does.
void test_city_battle_vehicle_xp() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    ProfessionBook book;
    book.load(std::filesystem::path("game") / "professions" / "professions.ini");
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    config.professions = &book;
    for (const std::string_view name : world_ground_classes) {
        VehicleClass v;
        v.name = std::string(name);
        v.label = std::string(name);
        v.max_health = 300;
        v.altitude = 0.8;
        v.bounds_min = {-0.6, 0, -1.6};
        v.bounds_max = {0.6, 1.2, 1.6};
        config.world_vehicles.push_back(v);
    }
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    double now = 0;
    GameClient::Controls bob_controls;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            bob.set_input(bob_controls);
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(who.entity_id(), s);
    };
    const auto heavy = [&] {
        const std::vector<ProfessionProgress>* p = server.professions_of(bob.entity_id());
        return p != nullptr ? profession_xp(*p, "heavy_weapons") : -1;
    };
    run(1.0);
    // Bob's launcher (heavy_launcher: Heavy Weapons).
    WeaponDef launcher;
    launcher.name = "launcher";
    launcher.archetype = "heavy_launcher";
    launcher.ammo_class = AmmoClass::none;
    launcher.rounds_per_clip = 0;
    launcher.heat_per_shot = 0;
    launcher.shot_delay = 0.2;
    Loadout carried;
    carried.name = "Launcher";
    carried.weapons = {launcher, std::nullopt, std::nullopt};
    server.set_player_loadouts(bob.entity_id(), {carried});
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = 120;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(40, 0), post_at(-40, 0)};
    setup.vehicle_spawns = {CityVehicleSpawn{{40, 0, 20}, 0, 0, false}};
    server.start_city_battle(setup);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    run(0.5);
    ann.request_spawn(0, int(setup.posts.size()));
    bob.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bob.entity_id()));
    // Ann takes the post: the Empire's speeder bike, empty, at its spawn.
    put(ann, {40, 0, 0});
    put(bob, {-60, 0, 60});
    run(setup.posts[0].capture_time + 2.5);
    CHECK(server.city_battle()->state().posts[0].owner == 1);
    put(ann, {-60, 0, -60});
    const auto vehicles = server.vehicles();
    CHECK(vehicles.size() == 1 && vehicles[0].team == 1);
    if (vehicles.size() != 1) return;
    const uint32_t bike = vehicles[0].id;
    const auto hull = [&] {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.id == bike) return double(v.health);
        }
        return 0.0;
    };
    // Bob fires on it from 12 m off, a second and a half.
    put(bob, {52, 0, 20});
    run(0.3);
    const double hull_before = hull();
    const int64_t before = heavy();
    const Vec3 at = vehicles[0].position + Vec3{0, 0.6, 0};
    const Vec3 to = at - (server.state_of(bob.entity_id())->position + Vec3{0, eye_height, 0});
    bob_controls = GameClient::Controls{.yaw = std::atan2(-to.x, -to.z), .pitch = std::atan2(to.y, std::hypot(to.x, to.z)),
                                        .fire = true};
    run(1.5);
    bob_controls = {};
    run(0.5);
    const double lost = hull_before - hull();
    const double expected = 6 * double(level_unit_xp(book.level_for(before))) * lost / 300;
    std::printf("city battle vehicle hurt: %.0f of 300 hull, Heavy Weapons +%lld (a match's %.1f)\n", lost,
                (long long)(heavy() - before), expected);
    CHECK(lost > 0);
    CHECK(heavy() > before && std::abs(double(heavy() - before) - expected) <= 8);
    server.end_city_battle();
}

// The owner, 2026-12-29: "give starfighters the same assist wherever, but
// make sure that assist doesnt apply to anything on the ground, otherwise
// everyone on the ground will get shredded". In a city battle, a
// starfighter's guns hold (aim assist), its Lock Target key takes and its
// torpedoes lock on an enemy starfighter in the air, and its bent bolts hit
// one they'd have missed; with the enemy's ship landed, a speeder they
// drive or the enemy on foot right under the reticle, none of them.
void test_city_battle_starfighter_assist() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    VehicleClass fighter;
    fighter.name = "test_fighter";
    fighter.label = "Starfighter";
    fighter.kind = VehicleKind::flyer;
    fighter.max_health = 3000;
    fighter.max_speed = 80;
    fighter.min_speed = 25;
    fighter.boost_speed = 110;
    fighter.turn_rate = 2.5;
    fighter.pitch_rate = 2.5;
    fighter.takeoff_time = 0.5;
    fighter.takeoff_height = 4;
    fighter.landing_speed = 12;
    fighter.landed_height = 0.5;
    fighter.bounds_min = {-2, -1, -3};
    fighter.bounds_max = {2, 1, 3};
    WeaponDef laser;
    laser.name = "laser";
    laser.projectile = Projectile::bolt;
    laser.damage = 100;
    laser.bolt_speed = 400;
    laser.bolt_life = 2.0;
    laser.bolt_gravity = 0;
    laser.shot_delay = 0.2;
    laser.auto_aim_size = 1.0;
    WeaponDef torpedo;
    torpedo.name = "torpedo";
    torpedo.projectile = Projectile::missile;
    torpedo.damage = 300;
    torpedo.bolt_speed = 200;
    torpedo.bolt_life = 4;
    torpedo.shot_delay = 0.5;
    torpedo.lock_on_range = 550;
    torpedo.turn_rate = 3;
    torpedo.lock_on_angle = 6;
    torpedo.lock_off_angle = 10;
    torpedo.lock_time = 1.0;
    torpedo.target_lock_distance = 2500;
    torpedo.target_lock_lose = 3500;
    fighter.loadout.weapons[0] = laser;
    fighter.loadout.weapons[1] = torpedo;
    VehicleClass speeder;
    speeder.name = "test_speeder";
    speeder.label = "Speeder";
    speeder.kind = VehicleKind::hover;
    speeder.max_health = 300;
    speeder.altitude = 0.8;
    speeder.bounds_min = {-0.6, 0, -1.6};
    speeder.bounds_max = {0.6, 1.2, 1.6};
    config.world_vehicles = {fighter, speeder};
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        ClientConfig cc{.server = server_at, .name = name};
        cc.world_vehicles = config.world_vehicles;
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    double now = 0;
    GameClient::Controls ann_controls, bob_controls;
    std::optional<MoveState> ann_pinned;  // held there each tick (server and all)
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            if (ann_pinned) {
                MoveState s = *server.state_of(ann.entity_id());
                s.position = ann_pinned->position;
                s.velocity = ann_pinned->velocity;
                s.yaw = ann_pinned->yaw;
                s.pitch = ann_pinned->pitch;
                s.roll = 0;
                s.grounded = false;
                server.set_state(ann.entity_id(), s);
            }
            ann.set_input(ann_controls);
            bob.set_input(bob_controls);
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at, std::optional<bool> grounded = std::nullopt, Vec3 velocity = {}) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = velocity;
        s.yaw = 0;
        s.pitch = 0;
        s.roll = 0;
        if (grounded) s.grounded = *grounded;
        server.set_state(who.entity_id(), s);
    };
    const auto press_use = [&](GameClient::Controls& controls) {
        controls = GameClient::Controls{.use = true};
        run(0.15);
        controls = {};
        run(0.5);
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = 200;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(40, 0), post_at(-40, 0)};
    setup.vehicle_spawns = {CityVehicleSpawn{.position = {40, 0, 15}, .post = 0, .cls = "test_fighter"},
                            CityVehicleSpawn{.position = {-40, 0, 15}, .post = 1, .cls = "test_fighter"},
                            CityVehicleSpawn{.position = {-40, 0, -15}, .post = 1, .cls = "test_speeder"}};
    server.start_city_battle(setup);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    run(0.5);
    ann.request_spawn(0, int(setup.posts.size()));
    bob.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bob.entity_id()));
    put(ann, {40, 0, 0});
    put(bob, {-40, 0, 0});
    run(setup.posts[0].capture_time + 2.5);
    CHECK(server.city_battle()->state().posts[0].owner == 1 && server.city_battle()->state().posts[1].owner == 3);
    uint32_t ann_ship = 0, bob_ship = 0, bob_speeder = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (v.vehicle == 0 && v.team == 1) ann_ship = v.id;
        if (v.vehicle == 0 && v.team == 3) bob_ship = v.id;
        if (v.vehicle == 1 && v.team == 3) bob_speeder = v.id;
    }
    CHECK(ann_ship != 0 && bob_ship != 0 && bob_speeder != 0);
    if (ann_ship == 0 || bob_ship == 0 || bob_speeder == 0) return;
    const auto vehicle = [&](uint32_t id) {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.id == id) return v;
        }
        return net::VehicleState{};
    };
    put(ann, vehicle(ann_ship).position + Vec3{3.5, 0, 0});
    put(bob, vehicle(bob_ship).position + Vec3{3.5, 0, 0});
    run(0.3);
    press_use(ann_controls);
    press_use(bob_controls);
    CHECK(vehicle(ann_ship).driver == ann.entity_id() && vehicle(bob_ship).driver == bob.entity_id());
    CHECK(ann.player_status().pvp_side == 1 && bob.player_status().pvp_side == 3);

    // In the air: Ann's guns 60 m up, straight ahead (-z); Bob's ship
    // flying away ahead of her, 5 m beside her guns' line.
    MoveState pose;
    pose.position = {0, 60, 100};
    pose.velocity = {0, 0, -25};
    ann_pinned = pose;
    ann_controls = GameClient::Controls{.yaw = 0, .pitch = 0};
    put(bob, {5, 61, -40}, false, {0, 0, -25});
    run(1.5);
    CHECK(!vehicle(bob_ship).flags);  // (flying: not grounded)
    CHECK(ann.assist_target() == bob_ship);
    CHECK(ann.player_status().missile_target == bob_ship && ann.player_status().missile_lock >= 1.0f);
    ann.send_target_request(net::TargetRequest::next);
    run(0.2);
    CHECK(ann.player_status().target == bob_ship);
    // Her bolts, aimed 5 m off it, are bent onto it.
    const double hull = vehicle(bob_ship).health;
    ann_controls.fire = true;
    run(1.0);
    ann_controls.fire = false;
    run(0.6);
    CHECK(vehicle(bob_ship).health < hull);
    std::printf("city battle starfighter assist: Bob's ship %.0f -> %.0f\n", hull, double(vehicle(bob_ship).health));
    ann.send_target_request(net::TargetRequest::clear);
    run(0.2);
    CHECK(ann.player_status().target == 0);

    // On the ground right under her reticle (her guns pitched down onto it,
    // 160 m off): nothing held, locked or targeted.
    const auto nothing_held = [&](const char* what, Vec3 at) {
        const Vec3 muzzle = pose.position + fighter.eye;
        const Vec3 to = at + Vec3{0, 0.5, 0} - muzzle;
        const float down = float(std::atan2(to.y, std::hypot(to.x, to.z)));
        MoveState aimed = pose;
        aimed.pitch = down;
        ann_pinned = aimed;
        ann_controls = GameClient::Controls{.yaw = 0, .pitch = down};
        bool held = false, locked = false, targeted = false;
        for (int i = 0; i < 6; ++i) {
            run(0.25);
            held = held || ann.assist_target() != 0;
            locked = locked || ann.player_status().missile_target != 0;
            ann.send_target_request(net::TargetRequest::next);
            run(0.05);
            targeted = targeted || ann.player_status().target != 0;
        }
        std::printf("  %s under the reticle: held %d, locked %d, targeted %d\n", what, held, locked, targeted);
        CHECK(!held);
        CHECK(!locked);
        CHECK(!targeted);
    };
    // Bob's ship landed, Bob at its controls.
    const Vec3 spot{0, 0, -60};
    put(bob, spot + Vec3{0, fighter.landed_height, 0}, true);
    bob_controls = {};
    run(0.5);
    CHECK(vehicle(bob_ship).driver == bob.entity_id() && (vehicle(bob_ship).flags & net::VehicleState::flag_grounded));
    nothing_held("his landed starfighter", spot);
    // Bob driving his side's speeder there.
    press_use(bob_controls);
    put(bob, vehicle(bob_speeder).position + Vec3{2.5, 0, 0});
    run(0.3);
    press_use(bob_controls);
    CHECK(vehicle(bob_speeder).driver == bob.entity_id());
    put(bob, spot + Vec3{6, speeder.altitude, 0});
    run(0.3);
    nothing_held("his speeder", spot + Vec3{6, 0, 0});
    // Bob on foot.
    press_use(bob_controls);
    CHECK(server.state_of(bob.entity_id())->vehicle < 0);
    put(bob, spot + Vec3{-6, 0, 0});
    run(0.3);
    nothing_held("Bob on foot", spot + Vec3{-6, 0, 0});
    server.end_city_battle();
}

// Bug report 43: where the sides finished, in the order they went out (the
// winner 1st, the last out 2nd, the first out 4th), and its Faction Points:
// 500, 300, 200, 100 (bug report 225); a battle with no winner, 100 for having fought.
void test_placements() {
    CityBattleSetup setup = small_setup();
    setup.bleed = 0;
    setup.tickets = 1;
    CityBattle b{setup};
    b.step(1.0, {});
    CHECK(b.state().phase == CityPhase::live && b.placement(0) == 0);
    b.killed(3);
    CHECK(!b.fighting(3) && b.placement(3) == 0);  // (not until it's over)
    b.killed(1);
    b.killed(2);
    CHECK(b.state().phase == CityPhase::ended && b.state().winner == 0);
    CHECK(b.placement(0) == 1 && b.placement(2) == 2 && b.placement(1) == 3 && b.placement(3) == 4);
    CHECK(city_placement_reward(1) == 500 && city_placement_reward(2) == 300 && city_placement_reward(3) == 200 &&
          city_placement_reward(4) == 100 && city_placement_reward(0) == 100);
    CityBattle quiet{setup};
    quiet.step(1.0, {});
    quiet.killed(3);
    std::vector<CityBattleEvent> events;
    quiet.abandon(events);
    CHECK(quiet.placement(0) == 0 && quiet.placement(3) == 0);
}

// Bug report 56: a spectator is drawn a ghost and their shots faint, so
// everyone's told who spectates (the spectator too, and a fighter, who
// doesn't see them but sees their shots). Their shots are only drawn: their
// bolts fly (and reach a fighter's snapshots), but a fighter's mine they
// hit is untouched (another fighter's shots, from where they stood, break
// it); their own mine lies down as nothing; they can't disarm one. Out of
// the area, they're no ghost.
void test_spectator_ghosts() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_ghost_test_catalog.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = mine\nKind = weapon\nArchetype = placed\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    std::filesystem::remove(ini);
    Loadout carried;
    carried.weapons[primary_slot] = WeaponDef{};  // a rifle
    carried.weapons[secondary_slot] = catalog.resolve_weapon(*catalog.find("mine"));
    CHECK(carried.weapons[secondary_slot] && carried.weapons[secondary_slot]->trigger_radius > 0);

    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    config.loadout = carried;
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob", "Eve"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(
            *links.back(), world, ClientConfig{.server = server_at, .name = name, .loadout = carried}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    GameClient& eve = *clients[2];
    double now = 0;
    std::vector<GameClient::Controls> controls(clients.size());
    const auto run = [&](double seconds, const std::function<void()>& steer = {}) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            if (steer) steer();
            for (size_t i = 0; i < clients.size(); ++i) clients[i]->set_input(controls[i]);
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at, double yaw = 0) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        s.yaw = float(yaw);
        server.set_state(who.entity_id(), s);
    };
    const auto ghosts = [](const GameClient& viewer, uint32_t entity) {
        const auto& s = viewer.field().spectators;
        return std::find(s.begin(), s.end(), entity) != s.end();
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.tickets = 1;
    setup.bleed = 0;
    setup.area_radius = 120;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(40, 0), post_at(-40, 0), post_at(0, 40), post_at(0, -40)};
    server.start_city_battle(setup);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(eve, {-50, 0, -60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 0, 0);
    bob.service(net::ServiceRequest::battle_side, "", 1, 0);
    eve.service(net::ServiceRequest::battle_side, "", 3, 0);
    run(0.5);
    for (auto& c : clients) c->request_spawn(0, int(setup.posts.size()));
    run(0.5);
    for (auto& c : clients) CHECK(server.alive(c->entity_id()));
    CHECK(!ghosts(ann, eve.entity_id()) && !ghosts(eve, eve.entity_id()));

    // Ann sets a mine down before her, facing +X, and backs off.
    put(ann, {30, 0, 30}, -std::numbers::pi / 2);
    put(bob, {-60, 0, 60});
    put(eve, {-50, 0, -60});
    int ticks = 0;
    run(3.0, [&] {
        ++ticks;
        controls[0] = {.forward = ticks > 30 && ticks < 120 ? -1.0 : 0.0, .yaw = -std::numbers::pi / 2,
                       .pitch = -0.6, .secondary = ticks < 3};
    });
    controls[0] = {.yaw = -std::numbers::pi / 2};
    CHECK(server.mine_count() == 1);
    Vec3 lies;
    for (const net::BoltState& bolt : ann.bolts(now)) {
        if (bolt.kind == Projectile::grenade) lies = bolt.position;
    }
    CHECK(lies.x > 30.5);

    // The Separatists out (Eve, their one reinforcement, falls); back on
    // her feet in the area, she spectates: a ghost, to herself and to Ann.
    server.npc_melee(ann.entity_id(), eve.entity_id(), 1e6, DamageType::ballistic);
    run(0.5);
    CHECK(!server.city_battle()->fighting(3) && server.city_battle()->fighting(0));
    for (int i = 0; i < 40 && !server.alive(eve.entity_id()); ++i) run(0.5);
    CHECK(server.alive(eve.entity_id()));
    const Vec3 stand = lies + Vec3{-8, 0, 0};
    put(eve, {stand.x, 0, stand.z}, -std::numbers::pi / 2);
    run(0.5);
    CHECK(server.spectating(eve.entity_id()));
    CHECK(ghosts(eve, eve.entity_id()) && ghosts(ann, eve.entity_id()) && ghosts(bob, eve.entity_id()));
    CHECK(!ghosts(ann, ann.entity_id()) && !ghosts(eve, ann.entity_id()));

    // Eve shoots at Ann's mine: her bolts fly and strike the ground beyond it
    // (Ann's snapshots carry them), and the mine lies on.
    const auto aim_at = [&](GameClient& who, Vec3 at) {
        const Vec3 to = at - (who.predicted().position + Vec3{0, eye_height, 0});
        return GameClient::Controls{.yaw = std::atan2(-to.x, -to.z), .pitch = std::atan2(to.y, std::hypot(to.x, to.z)),
                                    .fire = true};
    };
    bool ann_saw = false;
    const double ann_health = server.health_of(ann.entity_id());
    run(2.0, [&] {
        controls[2] = aim_at(eve, lies);
        for (const net::BoltState& bolt : ann.bolts(now)) ann_saw = ann_saw || bolt.owner == eve.entity_id();
        for (const net::Impact& hit : ann.take_impacts()) ann_saw = ann_saw || hit.owner == eve.entity_id();
    });
    controls[2] = {};
    CHECK(ann_saw);
    CHECK(server.mine_count() == 1 && near(server.health_of(ann.entity_id()), ann_health));
    // Her own mine, tossed down: it lies down as nothing.
    ticks = 0;
    run(3.0, [&] {
        ++ticks;
        controls[2] = {.yaw = std::numbers::pi / 2, .pitch = -0.6, .secondary = ticks < 3};
    });
    controls[2] = {};
    CHECK(server.mine_count() == 1);
    // Up to Ann's mine (in its trigger, which waits for no spectator), the
    // use button held: it's still there.
    put(eve, {lies.x - 2.0, 0, lies.z}, -std::numbers::pi / 2);
    ticks = 0;
    run(1.0, [&] {
        ++ticks;
        controls[2] = {.yaw = -std::numbers::pi / 2, .use = ticks > 2 && ticks < 20};
    });
    controls[2] = {};
    CHECK(server.mine_count() == 1 && server.alive(eve.entity_id()));

    // Bob, a fighter, from where Eve shot: it's gone.
    put(eve, {-200, 0, 0});
    put(bob, {stand.x, 0, stand.z}, -std::numbers::pi / 2);
    run(0.5);
    run(2.0, [&] { controls[1] = aim_at(bob, lies); });
    controls[1] = {};
    CHECK(server.mine_count() == 0);
    // Eve out of the area: no ghost.
    CHECK(!server.spectating(eve.entity_id()) && !ghosts(eve, eve.entity_id()) && !ghosts(ann, eve.entity_id()));
    server.end_city_battle();
}

// Bug report 43 on a server: the sides' players earn 500, 300, 200 and 100
// Faction Points by where their side finished. A side out: its living
// players in the area are moved out of it and told why; none of them can
// rejoin (no pick, another side's pick refused); back in the area they're
// spectators, told so: unseen by the fighters, hurting no one and hurt by
// nothing, taking no post, counted as no fighter; out again, told that too.
void test_spectators() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob", "Cy", "Dee", "Eve"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    GameClient& cy = *clients[2];
    GameClient& dee = *clients[3];
    GameClient& eve = *clients[4];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(who.entity_id(), s);
    };
    const auto sees = [](const GameClient& viewer, uint32_t entity) {
        const auto remotes = viewer.remotes();
        return std::any_of(remotes.begin(), remotes.end(), [&](const auto& r) { return r.id == entity; });
    };
    const auto told = [](const GameClient& who, std::string_view start) {
        return who.player_status().notice.find(start) != std::string::npos;
    };
    run(1.0);
    // Two reinforcements a side (no side fields more than it has left: bug
    // report 48, so the Separatists' two can both be up), and a slow bleed.
    CityBattleSetup setup = small_setup();
    setup.tickets = 2;
    setup.bleed = 1.0 / 60;
    setup.area_radius = 120;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(40, 0), post_at(-40, 0), post_at(0, 40), post_at(0, -40)};
    // (Testville, a town: its reputation earned too.)
    setup.town_id = "testville";
    server.set_towns({{"testville", "Testville", {0, 0, 0}, 100}});
    // Killed till its side's out, deployed again in between.
    const auto knock_out = [&](GameClient& who, int side) {
        for (int i = 0; i < 4 && server.city_battle()->fighting(side); ++i) {
            if (!server.alive(who.entity_id())) {
                run(ServerConfig{}.respawn_delay + 0.5);
                who.request_spawn(0, int(setup.posts.size()));
                run(0.5);
            }
            server.npc_melee(ann.entity_id(), who.entity_id(), 1e6, DamageType::ballistic);
            run(0.5);
        }
    };
    server.start_city_battle(setup);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(cy, {60, 0, -60});
    put(dee, {-60, 0, -60});
    put(eve, {-50, 0, -60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 0, 0);
    bob.service(net::ServiceRequest::battle_side, "", 1, 0);
    cy.service(net::ServiceRequest::battle_side, "", 2, 0);
    dee.service(net::ServiceRequest::battle_side, "", 3, 0);
    eve.service(net::ServiceRequest::battle_side, "", 3, 0);
    run(0.5);
    for (auto& c : clients) c->request_spawn(0, int(setup.posts.size()));  // (the spawn screen: bug report 48)
    run(0.5);
    for (auto& c : clients) CHECK(server.alive(c->entity_id()));
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    put(cy, {60, 0, -60});
    put(dee, {-60, 0, -60});
    put(eve, {-50, 0, -60});
    run(0.5);
    CHECK(ann.player_status().pvp_side == 0 && eve.player_status().pvp_side == 3);
    CHECK(sees(ann, eve.entity_id()) && server.may_hurt(ann.entity_id(), eve.entity_id()));
    // The Rebellion, the Empire and the Republic take a post each (not the
    // first); the Separatists, none, bleed.
    put(ann, {-40, 0, 0});
    put(bob, {0, 0, 40});
    put(cy, {0, 0, -40});
    run(setup.posts[1].capture_time + 1);
    CHECK(server.city_battle()->state().posts[1].owner == 0 && server.city_battle()->state().posts[2].owner == 1 &&
          server.city_battle()->state().posts[3].owner == 2);

    // The Separatists bled out (long enough in to earn a share): Dee and
    // Eve, alive in the area, are moved out of it and told why.
    for (int i = 0; i < 2000 && server.city_battle()->fighting(3); ++i) run(0.1);
    CHECK(!server.city_battle()->fighting(3) && now > 120);
    const MoveState* eve_at = server.state_of(eve.entity_id());
    CHECK(eve_at && std::hypot(eve_at->position.x, eve_at->position.z) > setup.area_radius);
    CHECK(told(eve, "Out of the battle for Testville") && told(eve, "moved outside"));
    CHECK(!server.spectating(eve.entity_id()));

    // Back in: a spectator, told so; no pick, and no other side's.
    put(eve, {-30, 0, 30});
    run(0.5);
    CHECK(server.spectating(eve.entity_id()) && told(eve, "Spectating the battle for Testville"));
    eve.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(12.0);
    CHECK(eve.player_status().pick_in < 0 && server.spectating(eve.entity_id()));
    CHECK(server.city_battle()->state().fighters[0] == 1 && server.city_battle()->state().fighters[3] == 0);
    // Unseen by the fighters; no harm either way, by anything.
    CHECK(!sees(ann, eve.entity_id()) && !sees(bob, eve.entity_id()));
    CHECK(!server.may_hurt(ann.entity_id(), eve.entity_id()) && !server.may_hurt(eve.entity_id(), ann.entity_id()));
    server.npc_melee(ann.entity_id(), eve.entity_id(), 1e6, DamageType::ballistic);
    server.npc_melee(0, eve.entity_id(), 1e6, DamageType::ballistic);
    const double ann_health = server.health_of(ann.entity_id());
    server.npc_melee(eve.entity_id(), ann.entity_id(), 50, DamageType::ballistic);
    run(0.5);
    CHECK(server.alive(eve.entity_id()) && near(server.health_of(ann.entity_id()), ann_health));
    // Standing alone in a post takes nothing.
    put(eve, {40, 0, 0});
    run(12.0);
    CHECK(server.city_battle()->state().posts[0].owner == -1 && server.city_battle()->state().posts[0].charge == 0);
    // Out of the area: no longer a spectator, told so.
    put(eve, {-200, 0, 0});
    run(0.5);
    CHECK(!server.spectating(eve.entity_id()) && told(eve, "No longer spectating"));

    // The Republic out (3rd), then the Empire (2nd): the Rebellion wins.
    knock_out(cy, 2);
    knock_out(bob, 1);
    CHECK(server.city_battle()->state().phase == CityPhase::ended && server.city_battle()->state().winner == 0);
    run(1.0);
    const auto rep = [](const GameClient& c, const char* side) {
        const auto it = c.reputation().find(side);
        return it == c.reputation().end() ? int64_t(0) : it->second;
    };
    // Reputation, the same as the Faction Points by place (bug reports 127,
    // 225): 500, 300, 200, 100, and half that off the side's enemy (the
    // Empire's, the Rebellion's...).
    CHECK(rep(ann, "rebellion") == 500 && rep(ann, "empire") == -500 / 2);
    CHECK(rep(bob, "empire") == 300 && rep(bob, "rebellion") == -300 / 2);
    CHECK(rep(cy, "republic") == 200);
    CHECK(rep(dee, "separatists") == 100 && rep(eve, "separatists") == 100);
    CHECK(told(bob, "finished 2nd") && told(ann, "1st place"));
    // Each post a player took themselves earns a queued battle's 25 Faction
    // Points more (battle_capture_points, admin requests 381 and 382): Ann,
    // Bob and Cy took one each; Dee and Eve, none, get their place's alone.
    // The reputation stays the place's.
    const auto captures_of = [&](const char* name) {
        const auto record = store.find_by_name(name);
        return record ? server.city_captures(record->id) : uint16_t(0xFFFF);
    };
    CHECK(captures_of("Ann") == 1 && captures_of("Bob") == 1 && captures_of("Cy") == 1 && captures_of("Dee") == 0 &&
          captures_of("Eve") == 0);
    static_assert(battle_capture_points == 25);
    CHECK(told(ann, "525 Faction Points (+25 FP for 1 capture) and 500 reputation with the Rebellion") &&
          told(cy, "225 Faction Points (+25 FP for 1 capture) and 200 reputation with the Republic") &&
          told(dee, "100 Faction Points and 100 reputation with the Separatists") &&
          told(eve, "100 Faction Points and 100 reputation with the Separatists"));
    // As much with the town fought over (the user, 2026-12-24), whichever side.
    const std::string town = town_reputation_key("testville");
    CHECK(rep(ann, town.c_str()) == 500 && rep(bob, town.c_str()) == 300 && rep(cy, town.c_str()) == 200 &&
          rep(dee, town.c_str()) == 100);
    CHECK(told(cy, "200 with Testville"));
    server.end_city_battle();
}

// A city battle's pilots' ships (Part 5): a side's of the world's ship
// classes, by role; none of the role, any of its side's.
void test_world_stock_ships() {
    std::vector<VehicleClass> classes;
    const auto add = [&](const char* name, double speed, bool troops) {
        VehicleClass v;
        v.name = name;
        v.kind = VehicleKind::flyer;
        v.max_speed = speed;
        v.is_transport = troops;
        classes.push_back(v);
    };
    VehicleClass bike;
    bike.name = "imp_hover_speederbike";  // (not a ship)
    classes.push_back(bike);
    add("imp_fly_tiefighter_sc", 50, false);
    add("imp_fly_tieinterceptor", 70, false);
    add("imp_fly_trooptrans", 30, true);
    add("all_fly_xwing_sc", 50, false);
    add("imp_fly_custom", 90, false);  // (not one of world_ship_classes)
    CHECK(world_stock_ship_class(classes, 1, "fighter") == 1);
    CHECK(world_stock_ship_class(classes, 1, "interceptor") == 2);
    CHECK(world_stock_ship_class(classes, 1, "transport") == 3);
    CHECK(world_stock_ship_class(classes, 1, "bomber") == 1);  // none: its first
    CHECK(world_stock_ship_class(classes, 0, "interceptor") == 4);  // a lone one
    CHECK(!world_stock_ship_class(classes, 2, "fighter") && !world_stock_ship_class(classes, 7, "fighter"));
}

void test_wire() {
    net::Snapshot snap;
    CityBattleState b;
    b.phase = CityPhase::live;
    b.town = "Theed";
    b.center = {1, 2, 3};
    b.area_radius = 300;
    b.tickets = {150, 140.5f, 0, 12};
    b.fighters = {3, 4, 0, 9};
    b.posts.push_back({"Theed North", {5, 6, 7}, 8, 2, 2, 1.0f, true});
    b.ships.push_back({1, {1200.5, 650.25, -40}, 2.5f});
    b.ships.push_back({3, {-900, 700, 1500}, -1.25f});
    b.winner = -1;
    snap.city_battle = b;
    net::EntityState e;
    e.id = 7;
    e.pvp_side = 3;
    e.gm = true;
    snap.entities.push_back(e);
    snap.you.pvp_side = 1;
    snap.you.pvp_kind = 2;
    snap.you.unflag_in = 250;
    snap.you.battle_flag_in = 120;
    snap.you.pick_in = 7.5f;
    snap.you.city_fighter = true;
    snap.next_city_sent = true;
    snap.next_city = {"Mos Espa", {10.5, 20, -30}, 450, 1234};
    snap.city_fleet_sent = true;
    snap.city_fleet_health = {255, 0, 17, 1};
    snap.city_fleet_shields = {128};
    const auto decoded = std::get<net::Snapshot>(net::decode(net::encode(snap)));
    CHECK(decoded.city_battle && *decoded.city_battle == b);
    CHECK(decoded.next_city_sent && decoded.next_city == snap.next_city);
    CHECK(decoded.city_fleet_sent && decoded.city_fleet_health == snap.city_fleet_health &&
          decoded.city_fleet_shields == snap.city_fleet_shields);
    CHECK(decoded.entities.size() == 1 && decoded.entities[0].pvp_side == 3 && decoded.entities[0].gm);
    CHECK(decoded.you.pvp_side == 1 && decoded.you.pvp_kind == 2 && decoded.you.unflag_in == 250 &&
          decoded.you.battle_flag_in == 120 && near(decoded.you.pick_in, 7.5) && decoded.you.city_fighter &&
          !decoded.you.admin && !decoded.you.gm);
    net::Snapshot none;
    none.entities.push_back(net::EntityState{});
    const auto plain = std::get<net::Snapshot>(net::decode(net::encode(none)));
    CHECK(!plain.city_battle && plain.entities[0].pvp_side == -1 && plain.you.pick_in < 0 && !plain.next_city_sent);
    CHECK(!plain.you.city_fighter);
    CHECK(!plain.city_fleet_sent && plain.city_fleet_health.empty());
}

// C9: a battle's ships' parts. Two ships made up here: the Empire's (a
// hull, a shield generator, two systems behind its shield) and the
// Rebellion's (one system), numbered one after the other.
void test_city_fleet() {
    const auto part = [](const std::string& name, double health) {
        Destructible d;
        d.name = name;
        d.max_health = health;
        return d;
    };
    CityShip empire;
    empire.side = 1;
    empire.first = 0;
    empire.parts = {part("hull", 999999), part("shield", 1000), part("engines", 1000), part("bridge", 1000)};
    empire.systems = {{1, 1, "shields", 10, "Shield Generator"}, {2, 1, "engines", 10, "Engines"},
                      {3, 1, "bridge", 20, "Bridge"}};
    empire.shields = {ShieldLink{1, {0, 2, 3}, 100, 10, 0}};
    empire.destroy_links = {DestroyLink{3, {2}}};
    CityShip rebels;
    rebels.side = 0;
    rebels.first = 4;
    rebels.parts = {part("reactor", 500)};
    rebels.systems = {{4, 0, "reactor", 5, "Reactor"}};
    const std::vector<CityShip> ships{empire, rebels};
    CityFleet fleet(ships, 150);
    CHECK(fleet.field().destructibles.size() == 5 && fleet.side_of(2) == 1 && fleet.side_of(4) == 0 && fleet.side_of(5) == -1);
    // Each scored system costs its side 10 reinforcements (bug report 222), whatever its points (10 10 20 here).
    CHECK(near(fleet.field().space_systems[0].tickets, city_system_tickets) &&
          near(fleet.field().space_systems[2].tickets, 10) && near(fleet.field().space_systems[3].tickets, 10) &&
          near(city_system_tickets, 10));
    // The shield takes hits first; emptied, its generator goes (the caller's doing).
    CHECK(fleet.shielded(2) && !fleet.shielded(1) && !fleet.damage(2, 50));
    auto hit = fleet.hit_shield(2, 60);
    CHECK(near(hit.through, 0) && hit.broken == -1 && near(fleet.shields()[0], 40));
    fleet.mend(1.0);  // (10 a second, shared by its 3 targets)
    CHECK(near(fleet.shields()[0], 40 + 10.0 / 3, 1e-3));
    hit = fleet.hit_shield(2, 60);
    CHECK(hit.broken == 1 && hit.through > 16 && hit.through < 17);
    CHECK(fleet.damage(1, 1e12) && !fleet.alive(1) && !fleet.shielded(2));
    auto loss = fleet.destroyed(1);
    CHECK(loss && loss->side == 1 && near(loss->tickets, 10) && !loss->ship && !fleet.lost(1));
    CHECK(!fleet.damage(0, 1e9) && fleet.alive(0));  // the hull: never
    CHECK(fleet.damage(2, 1000));
    loss = fleet.destroyed(2);
    CHECK(loss && near(loss->tickets, 10) && !loss->ship);
    // The last of its systems: the ship's lost too (15 more), its hangar with it.
    CHECK(fleet.damage(3, 2000));
    loss = fleet.destroyed(3);
    CHECK(loss && loss->side == 1 && near(loss->tickets, 10 + 15) && loss->ship);
    CHECK(fleet.lost(1) && !fleet.lost(0) && !fleet.lost(2));
    CHECK(!city_hangar_of(ships, &fleet, 1) && city_hangar_of(ships, &fleet, 0) == size_t(1) &&
          city_hangar_of(ships, nullptr, 1) == size_t(0));
    CHECK(!fleet.destroyed(0));  // (not a system)
    // The wire: shares of full, 0 destroyed; a client's fleet set from it.
    CHECK(!fleet.damage(4, 100) && fleet.alive(4));  // (400 left)
    std::vector<uint8_t> health, shields;
    fleet.wire(health, shields);
    CHECK((health == std::vector<uint8_t>{255, 0, 0, 0, 204}) && (shields == std::vector<uint8_t>{0}));
    CityFleet seen(ships, 150);
    CHECK(seen.set_wire(health, shields) && seen.lost(1) && !seen.alive(2) && seen.alive(4) &&
          near(seen.health()[4], 400, 2) && !seen.set_wire(health, shields));
    CHECK(!seen.set_wire(std::vector<uint8_t>{1, 2}, shields));  // (another battle's: ignored)
    // A battle's reinforcements: a side out when they're gone.
    CityBattle battle(small_setup());
    battle.step(1.5, {});
    CHECK(battle.state().phase == CityPhase::live);
    CHECK(battle.lose(1, 2.5).empty() && near(battle.state().tickets[1], 0.5));
    CHECK(has(battle.lose(1, 1), CityBattleEvent::side_out, 1));
}

void test_server() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    int64_t wall = 1'000'000;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    config.wall_clock = [&] { return wall; };
    GameServer server{server_link, world, config, &store};
    // The Empire's quartermaster at the spawn, the Rebellion's and the Separatists' farther off.
    server.set_quartermasters({{"Imperial Quartermaster", "empire", {0, 0, 0}, 6, "", ""},
                               {"Rebel Quartermaster", "rebellion", {200, 0, 0}, 6, "", ""},
                               {"Separatist Quartermaster", "separatists", {-200, 0, 0}, 6, "", ""}});
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob", "Cy", "Dee"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    GameClient& cy = *clients[2];
    GameClient& dee = *clients[3];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    const auto side_seen = [](const GameClient& viewer, uint32_t entity) {
        for (const auto& r : viewer.remotes()) {
            if (r.id == entity) return int(r.pvp_side);
        }
        return -9;
    };
    run(1.0);
    for (auto& c : clients) CHECK(c->status() == GameClient::Status::connected);
    // Everyone away from the quartermasters but Ann, at the Empire's.
    put(bob, {100, 0, 100});
    put(cy, {100, 0, -100});
    put(dee, {-100, 0, 100});
    run(0.2);

    // Flagged at a quartermaster: at once, worn over the head, saved.
    ann.service(net::ServiceRequest::pvp_flag, "", 0, 0);
    run(0.5);
    CHECK(ann.player_status().pvp_side == 1 && ann.player_status().pvp_kind == uint8_t(PvpFlagKind::quartermaster));
    CHECK(side_seen(bob, ann.entity_id()) == 1 && side_seen(ann, bob.entity_id()) == -1);
    CHECK(!store.get_extra(ann.character_id(), "pvp_flag").empty());
    // Only a faction quartermaster flags you.
    bob.service(net::ServiceRequest::pvp_flag, "", 0, 0);
    run(0.3);
    CHECK(bob.player_status().pvp_side == -1);
    // A flagged player and an unflagged one: no harm either way.
    CHECK(!server.may_hurt(ann.entity_id(), bob.entity_id()) && !server.may_hurt(bob.entity_id(), ann.entity_id()));
    // Bob flags for the Rebellion: they may fight, both ways.
    put(bob, {200, 0, 0});
    run(0.2);
    bob.service(net::ServiceRequest::pvp_flag, "", 0, 0);
    run(0.3);
    CHECK(bob.player_status().pvp_side == 0);
    CHECK(server.may_hurt(ann.entity_id(), bob.entity_id()) && server.may_hurt(bob.entity_id(), ann.entity_id()));
    // Bob unflags: still flagged for the 5 minutes, then not.
    bob.service(net::ServiceRequest::pvp_unflag, "", 0, 0);
    run(0.3);
    CHECK(bob.player_status().pvp_side == 0 && bob.player_status().unflag_in > 290);
    wall += pvp_unflag_seconds;
    run(1.5);
    CHECK(bob.player_status().pvp_side == -1 && !server.may_hurt(ann.entity_id(), bob.entity_id()));
    CHECK(store.get_extra(bob.character_id(), "pvp_flag").empty());

    // A city battle round the spawn: Ann (the Empire's) joins her side; Bob
    // picks the Separatists; Cy picks nothing and gets the side they have
    // the most reputation with (the Republic, though the Rebellion has
    // fewer fighters: none); Dee stays out.
    server.award_battle_rewards("Cy", "republic", BattleReward{.faction_points = 50});
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = 120;
    setup.posts = {post_at(40, 0), post_at(-40, 0)};
    server.start_city_battle(setup);
    put(bob, {30, 0, 30});
    put(cy, {-30, 0, -30});
    put(dee, {-250, 0, 0});
    run(1.5);
    CHECK(server.city_battle() && server.city_battle()->state().phase == CityPhase::live);
    CHECK(ann.city_battle() && ann.city_battle()->town == "Testville" && dee.city_battle());
    run(0.5);
    CHECK(ann.player_status().pvp_kind == uint8_t(PvpFlagKind::battle) && ann.player_status().pvp_side == 1);
    CHECK(bob.player_status().pick_in > 8 && cy.player_status().pick_in > 8 && dee.player_status().pick_in < 0);
    // The town's services are closed (a quartermaster's flag still changes).
    bob.service(net::ServiceRequest::battle_side, "", 3, 0);
    run(0.5);
    CHECK(bob.player_status().pvp_side == 3 && bob.player_status().pick_in < 0);
    run(10.0);
    CHECK(cy.player_status().pvp_side == 2 && cy.player_status().pvp_kind == uint8_t(PvpFlagKind::battle));
    // On the spawn screen till they deploy (bug report 48): their staging points.
    for (GameClient* c : {&ann, &bob, &cy}) c->request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bob.entity_id()) && server.alive(cy.entity_id()));
    CHECK(server.may_hurt(cy.entity_id(), bob.entity_id()) && !server.may_hurt(cy.entity_id(), dee.entity_id()));
    CHECK(ann.city_battle()->fighters[2] == 1 && ann.city_battle()->fighters[1] == 1 &&
          ann.city_battle()->fighters[3] == 1);
    // Bob dies: a reinforcement, no credits; back at the Separatists' staging point.
    server.award_credits(bob.entity_id(), 1000);
    run(0.3);
    const int64_t credits = bob.player_status().credits;
    server.npc_melee(ann.entity_id(), bob.entity_id(), 1e6, DamageType::ballistic);
    run(0.5);
    CHECK(near(server.city_battle()->state().tickets[3], 149));
    CHECK(bob.player_status().credits == credits);
    run(config.respawn_delay + 0.5);
    // ... with the loadout picked on the spawn screen, and its stats (bug
    // report 65: they kept the last one's).
    {
        Loadout plain, sturdy;
        sturdy.name = "Sturdy";
        sturdy.gear.push_back({"padding", "chest", {{.stat = Stat::max_health, .add = 100}}});
        server.set_player_loadouts(bob.entity_id(), {plain, sturdy});
    }
    bob.request_spawn(1, int(setup.posts.size()));
    run(0.5);
    const MoveState* back = server.state_of(bob.entity_id());
    CHECK(back && std::hypot(back->position.x - setup.staging[3].x, back->position.z - setup.staging[3].z) < 5);
    const auto bob_now = server.describe(bob.entity_id());
    // (400, the padding's 100, and a human's own 15.)
    CHECK(bob_now && bob_now->loadout == 1 && near(bob_now->max_health, 515) && near(bob_now->health, 515));
    // Over: the battle's flags run out 5 minutes later; Ann's quartermaster flag comes back.
    server.end_city_battle();
    run(0.5);
    CHECK(!ann.city_battle() && ann.player_status().pvp_kind == uint8_t(PvpFlagKind::battle) &&
          ann.player_status().battle_flag_in > 290);
    wall += pvp_battle_flag_seconds;
    run(1.5);
    CHECK(ann.player_status().pvp_side == 1 && ann.player_status().pvp_kind == uint8_t(PvpFlagKind::quartermaster));
    CHECK(bob.player_status().pvp_side == -1 && cy.player_status().pvp_side == -1);
}

// Bug report 209: in a live city battle a fighter's loadout changes as in a
// queued battle, only on the spawn screen when they respawn. The open
// world's switch works with no battle on and for anyone not fighting in
// one (outside its area, out past its reach); a fighter's is refused, with
// a notice, and the status says they're a fighter (so the client doesn't
// hold still for a switch that won't come). One begun outside is cancelled
// on walking back into the battle. Dead, the loadout picked on the spawn
// screen is the one they come back with.
void test_loadout_switch_in_battle() {
    // (Wide enough to leave the battle's reach: its area and city_flight_margin.)
    Heightfield ground{1201, 2.0, -1200, -1200, std::vector<float>(1201 * 1201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    int64_t wall = 1'000'000;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    config.wall_clock = [&] { return wall; };
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Dee"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
    }
    GameClient& ann = *clients[0];
    GameClient& dee = *clients[1];
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    const auto worn = [&](const GameClient& who) {
        const auto d = server.describe(who.entity_id());
        return d ? int(d->loadout) : -1;
    };
    const auto told = [](const GameClient& who, const char* start) {
        return who.player_status().notice.starts_with(start);
    };
    run(1.0);
    for (auto& c : clients) CHECK(c->status() == GameClient::Status::connected);
    for (auto& c : clients) {
        Loadout plain, sturdy;
        plain.name = "Plain";
        sturdy.name = "Sturdy";
        sturdy.gear.push_back({"padding", "chest", {{.stat = Stat::max_health, .add = 100}}});
        server.set_player_loadouts(c->entity_id(), {plain, sturdy});
    }
    put(dee, {-250, 0, 0});
    run(0.3);

    // No battle on: the switch works (3 s).
    ann.switch_loadout(1);
    run(loadout_switch_time + 0.3);
    CHECK(worn(ann) == 1 && ann.player_status().active_loadout == 1 && !ann.player_status().city_fighter);

    // A live battle round Ann: she fights for the Empire, deploying from
    // the spawn screen in Plain (the spawn screen's pick); Dee stays out.
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = 120;
    setup.posts = {post_at(40, 0), post_at(-40, 0)};
    server.start_city_battle(setup);
    put(ann, {30, 0, 30});
    run(1.5);
    CHECK(server.city_battle() && server.city_battle()->state().phase == CityPhase::live);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);
    run(0.5);
    CHECK(ann.player_status().pvp_side == 1);
    ann.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && worn(ann) == 0);
    CHECK(ann.player_status().city_fighter && !dee.player_status().city_fighter);

    // A fighter's switch: refused, said so, nothing under way.
    ann.switch_loadout(1);
    run(0.3);
    CHECK(ann.player_status().switching_loadout == -1);
    CHECK(told(ann, "No loadout switching in the battle for Testville"));
    run(loadout_switch_time + 0.3);
    CHECK(worn(ann) == 0 && ann.player_status().active_loadout == 0);
    // Dee, out of the area while it's live: hers works.
    dee.switch_loadout(1);
    run(loadout_switch_time + 0.3);
    CHECK(worn(dee) == 1);

    // Ann leaves, out past the battle's reach: no fighter (still flagged),
    // so her switch begins; back into the area she fights again (her side,
    // where she stands), and the switch is cancelled.
    put(ann, {1100, 0, 0});
    run(0.5);
    CHECK(!ann.player_status().city_fighter && ann.player_status().pvp_side == 1);
    ann.switch_loadout(1);
    run(1.0);
    CHECK(ann.player_status().switching_loadout == 1);
    put(ann, {30, 0, 30});
    run(0.5);
    CHECK(ann.player_status().city_fighter && server.alive(ann.entity_id()));
    CHECK(ann.player_status().switching_loadout == -1);
    CHECK(told(ann, "Loadout switch cancelled: in the battle for Testville"));
    run(loadout_switch_time);
    CHECK(worn(ann) == 0);

    // Dead: she comes back in the loadout she picks on the spawn screen,
    // its stats with it.
    server.npc_melee(0, ann.entity_id(), 1e6, DamageType::ballistic);
    run(config.respawn_delay + 0.5);
    ann.request_spawn(1, int(setup.posts.size()));
    run(0.5);
    const auto back = server.describe(ann.entity_id());
    CHECK(server.alive(ann.entity_id()) && back && back->loadout == 1 && near(back->max_health, 515));

    // Over: the open world's switch again.
    server.end_city_battle();
    run(0.5);
    CHECK(!ann.player_status().city_fighter);
    ann.switch_loadout(0);
    run(loadout_switch_time + 0.3);
    CHECK(worn(ann) == 0);
}

// Capital ships over a big town (docs/CITY_BATTLES.md, Part 6), from the
// game's own space maps (skipped without them): in a square, one a side on
// its staging point's side, hangars facing the town (check_square), the
// square the same as the sides go round it; lifted alike twice (the server
// and each client);
// solid in the world while set (one stands on a hangar pad), gone after.
// On a server: a fighter who asks for their side's hangar respawns in it
// and stands on its floor (the client lifts the same ships, so predicts the
// same); the ships go with the battle, and anyone aboard is set down.
bool space_maps() {
    return std::filesystem::exists("game/battlefields/space_yavin.ini") &&
           std::filesystem::exists("game/battlefields/space_kashyyyk.ini") &&
           std::filesystem::exists("game/imported_assets/maps/spa1/spa1.collision") &&
           std::filesystem::exists("game/imported_assets/maps/spa3/spa3.collision");
}

// The flat outline of a ship's box where it hangs.
std::array<Vec3, 4> outline(const CapitalShip& g) {
    return {g.place({g.box_min.x, g.box_min.y, g.box_min.z}), g.place({g.box_max.x, g.box_min.y, g.box_min.z}),
            g.place({g.box_max.x, g.box_min.y, g.box_max.z}), g.place({g.box_min.x, g.box_min.y, g.box_max.z})};
}

double flat_to_segment(Vec3 p, Vec3 a, Vec3 b) {
    const double dx = b.x - a.x, dz = b.z - a.z, len2 = dx * dx + dz * dz;
    const double t = len2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / len2, 0.0, 1.0) : 0.0;
    return std::hypot(p.x - (a.x + t * dx), p.z - (a.z + t * dz));
}

// How far apart two outlines are, flat (0 if they cross): their edges sampled every 5 m.
double outlines_apart(const std::array<Vec3, 4>& a, const std::array<Vec3, 4>& b) {
    const auto inside = [](const std::array<Vec3, 4>& r, Vec3 p) {
        bool pos = false, neg = false;
        for (size_t i = 0; i < 4; ++i) {
            const Vec3 o = r[i], e = r[(i + 1) % 4];
            const double c = (e.x - o.x) * (p.z - o.z) - (e.z - o.z) * (p.x - o.x);
            pos = pos || c > 0;
            neg = neg || c < 0;
        }
        return !(pos && neg);
    };
    double best = 1e300;
    for (const auto* pair : {&a, &b}) {
        const auto& from = *pair;
        const auto& to = pair == &a ? b : a;
        for (size_t i = 0; i < 4; ++i) {
            const Vec3 p0 = from[i], p1 = from[(i + 1) % 4];
            const double len = std::hypot(p1.x - p0.x, p1.z - p0.z);
            for (double t = 0; t <= len; t += 5) {
                const Vec3 p = p0 + (p1 - p0) * (len > 0 ? t / len : 0);
                if (inside(to, p)) return 0;
                for (size_t j = 0; j < 4; ++j) best = std::min(best, flat_to_segment(p, to[j], to[(j + 1) % 4]));
            }
        }
    }
    return best;
}

// A battle's capital ships in a square round `center` (bug report 79): each
// hull's middle on a side's middle (all one distance from the middle, a
// quarter turn apart) at one keel, its length along its side, its hangar's
// side of the hull (city_ship_mouth) facing the middle square on, its pads
// (the way its ships launch) and the way straight out of its hangar's mouth
// toward the town, clear; every hull clear of the area, of the others and
// of the ground. Returns each side's hull middle; `off_staging`, the most a
// ship's side is off its own side's staging point's bearing (radians).
std::map<int, Vec3> check_square(const std::string& where, const World& world, Vec3 center, double area,
                                 const std::array<Vec3, city_battle_sides>& staging, const std::vector<CityShip>& ships,
                                 const CityShipSpace& space, double* most_off = nullptr) {
    std::map<int, Vec3> middles;
    CHECK(ships.size() == 4);
    if (ships.empty()) return middles;
    constexpr double pi = std::numbers::pi;
    const auto turned = [](const CapitalShip& g, double lx, double lz) {
        const double c = std::cos(g.yaw), s = std::sin(g.yaw);
        return Vec3{c * lx + s * lz, 0, -s * lx + c * lz};
    };
    // (Solid, for the way out of each hangar.)
    world.set_battle_collision(city_ships_collision(ships));
    const CapitalShip& first = ships.front().ship;
    const Vec3 first_mid = first.place((first.box_min + first.box_max) * 0.5);
    const double distance0 = std::hypot(first_mid.x - center.x, first_mid.z - center.z);
    const double bearing0 = std::atan2(first_mid.z - center.z, first_mid.x - center.x);
    const double keel0 = first.place(first.box_min).y;
    for (const CityShip& ship : ships) {
        const CapitalShip& g = ship.ship;
        const Vec3 mid = g.place((g.box_min + g.box_max) * 0.5);
        middles[ship.side] = mid;
        const double distance = std::hypot(mid.x - center.x, mid.z - center.z);
        const double bearing = std::atan2(mid.z - center.z, mid.x - center.x);
        const Vec3 in{(center.x - mid.x) / distance, 0, (center.z - mid.z) / distance};
        const double quarters = std::remainder(bearing - bearing0, 2 * pi) / (pi / 2);
        const double staged = std::atan2(staging[size_t(ship.side)].z - center.z, staging[size_t(ship.side)].x - center.x);
        const double off_staging = std::abs(std::remainder(bearing - staged, 2 * pi));
        // Its length along the side; its hangar's side toward the middle.
        const bool long_x = g.box_max.x - g.box_min.x > g.box_max.z - g.box_min.z;
        const Vec3 length = turned(g, long_x ? 1 : 0, long_x ? 0 : 1);
        const std::optional<Vec3> m = city_ship_mouth(*space(ship.side), ship.side);
        const Vec3 mouth = m ? turned(g, m->x, m->z) : Vec3{};
        Vec3 facing;
        for (const ShipPad& pad : ship.pads) facing += Vec3{-std::sin(pad.yaw), 0, -std::cos(pad.yaw)};
        const double pads_in = facing.dot(in) / std::max(1e-9, facing.length());
        // The way out of its hangar toward the town: clear of every hull.
        const Vec3 deck = ship.ship.at;
        const Vec3 out = city_hangar_out(g, center);
        bool way_out = false;
        for (const double h : {-10.0, -5.0, 0.0, 5.0, 10.0}) {
            const Vec3 from = deck + Vec3{0, h, 0};
            way_out = way_out || !world.raycast_hit(from, from + out * 1500.0, blocks_vehicles);
        }
        // Every point of its hull clear of the area and of the ground.
        double nearest = 1e300, over_ground = 1e300;
        for (const MapCollision::Triangle& t : ship.collision) {
            for (const Vec3& v : {t.a, t.b, t.c}) {
                nearest = std::min(nearest, std::hypot(v.x - center.x, v.z - center.z));
                over_ground = std::min(over_ground, v.y - world.terrain().height_at(v.x, v.z));
            }
        }
        std::printf("  %s: ship %d %.0f m out at %.1f deg (%.1f off its staging point's), hull %.0f m from the "
                    "middle, %.0f m over the ground, pads %.2f in, mouth %.4f in, way out %s\n",
                    where.c_str(), ship.side, distance, bearing * 180 / pi, off_staging * 180 / pi, nearest, over_ground,
                    pads_in, mouth.dot(in), way_out ? "clear" : "BLOCKED");
        CHECK(std::abs(distance - distance0) < 1.0);
        CHECK(std::abs(quarters - std::round(quarters)) < 0.002);
        CHECK(std::abs(g.place(g.box_min).y - keel0) < 0.01);
        CHECK(std::abs(length.dot(in)) < 1e-3);
        CHECK(m.has_value() && mouth.dot(in) > 0.9999);
        CHECK(out.dot(in) > 0.9999);
        CHECK(pads_in > 0.7);
        CHECK(way_out);
        if (most_off != nullptr) *most_off = std::max(*most_off, off_staging);
        CHECK(nearest >= area + city_ship_clear - 1);
        CHECK(over_ground >= city_ship_ground_clear * 0.5);
    }
    // No two hulls within city_ship_clear (their boxes' outlines).
    for (size_t i = 0; i < ships.size(); ++i) {
        for (size_t j = 0; j < i; ++j) CHECK(outlines_apart(outline(ships[i].ship), outline(ships[j].ship)) >= city_ship_clear - 1);
    }
    world.set_battle_collision({});
    return middles;
}

void test_city_ships() {
    if (!space_maps()) {
        std::printf("test_city_ships: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    // An 8 km plain, a town of 500 m in its middle.
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    const World world{ground};
    const double area = city_area_radius(500);
    const std::array<Vec3, city_battle_sides> staging{Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900},
                                                      Vec3{-900, 0, 0}};
    const auto placed = plan_city_ships(world, {0, 0, 0}, area, staging, space);
    CHECK(placed.size() == 4);
    const auto ships = lift_city_ships(placed, space);
    CHECK(ships.size() == 4);
    // A square (bug report 79), each ship on its own staging point's side.
    double off = 0;
    const std::map<int, Vec3> square = check_square("plain", world, {0, 0, 0}, area, staging, ships, space, &off);
    CHECK(off < 1e-3);
    for (const auto& [side, mid] : square) {
        CHECK(std::abs(std::remainder(std::atan2(mid.z, mid.x) - std::atan2(staging[size_t(side)].z, staging[size_t(side)].x),
                                      2 * std::numbers::pi)) < 1e-3);
    }
    // The sides go round the staging points between battles (turn_city_staging):
    // the square stays, each ship on the side its new staging point's on.
    for (int quarters = 1; quarters < city_battle_sides; ++quarters) {
        CityPostPlan turned;
        turned.staging = staging;
        turn_city_staging(turned, quarters);
        const auto again = lift_city_ships(plan_city_ships(world, {0, 0, 0}, area, turned.staging, space), space);
        const std::map<int, Vec3> moved = check_square(std::format("plain, turn {}", quarters), world, {0, 0, 0}, area,
                                                       turned.staging, again, space);
        for (const auto& [side, mid] : moved) {
            const Vec3 was = square.at((side + quarters) % city_battle_sides);
            CHECK(std::hypot(mid.x - was.x, mid.z - was.z) < 1.0);
        }
    }
    // Staging points at other bearings: the square turned to them.
    std::array<Vec3, city_battle_sides> askew{};
    for (int side = 0; side < city_battle_sides; ++side) {
        const double a = 0.35 + side * std::numbers::pi / 2;
        askew[size_t(side)] = {900 * std::cos(a), 0, 900 * std::sin(a)};
    }
    const auto askew_ships = lift_city_ships(plan_city_ships(world, {0, 0, 0}, area, askew, space), space);
    for (const auto& [side, mid] : check_square("plain, askew", world, {0, 0, 0}, area, askew, askew_ships, space)) {
        CHECK(std::abs(std::remainder(std::atan2(mid.z, mid.x) - (0.35 + side * std::numbers::pi / 2), 2 * std::numbers::pi)) < 1e-3);
    }
    for (size_t i = 0; i < ships.size(); ++i) {
        const CityShip& ship = ships[i];
        CHECK(ship.side == int(i) && !ship.collision.empty() && !ship.pads.empty() && ship.ship.team == 0);
        double lowest = 1e300, nearest = 1e300, farthest = 0;
        for (const MapCollision::Triangle& t : ship.collision) {
            for (const Vec3& v : {t.a, t.b, t.c}) {
                lowest = std::min(lowest, v.y);
                nearest = std::min(nearest, std::hypot(v.x, v.z));
                farthest = std::max(farthest, std::hypot(v.x, v.z));
            }
        }
        std::printf("  city ship %d: %zu triangles, %zu pads, hangar %.0f m out at %.0f m up, hull %.0f..%.0f m out, "
                    "keel %.0f m\n",
                    ship.side, ship.collision.size(), ship.pads.size(), std::hypot(ship.hangar.position.x, ship.hangar.position.z),
                    ship.hangar.position.y, nearest, farthest, lowest);
        CHECK(lowest >= city_ship_keel - 1);
        CHECK(nearest >= area + city_ship_clear - 1);
        // Its pads its side's, aboard, in its hangar (nearer the town than the hull's middle).
        for (const ShipPad& pad : ship.pads) CHECK(pad.team == ship.side && ship.ship.contains(pad.position + Vec3{0, 1, 0}));
        // Its hangar's spawn points aboard.
        CHECK(ship.ship.contains(ship.hangar.position));
        // Its guns on its hull (bug report 36): the Empire's Star Destroyer
        // keeps none of the frigate's guns that float off it.
        CHECK(!ship.turrets.empty());
        for (const CityTurret& t : ship.turrets) CHECK(ship.side != 1 || t.cls != "imp_bldg_frigateturret");
    }
    // Lifted alike again (as a client does).
    const auto again = lift_city_ships(placed, space);
    CHECK(again.size() == 4 && again[2].collision.size() == ships[2].collision.size() && again[2].pads == ships[2].pads);
    // Solid while set: standing on each hangar's first pad; gone after.
    world.set_battle_collision(city_ships_collision(ships));
    CHECK(world.battle_collision_count() > 0);
    for (const CityShip& ship : ships) {
        const ShipPad& pad = ship.pads.front();
        const double floor = world.ground_at(pad.position.x, pad.position.z, pad.position.y + 1.5, 2.0).height;
        CHECK(std::abs(floor - pad.position.y) < 1.0);
    }
    world.set_battle_collision({});
    const ShipPad& pad = ships[0].pads.front();
    CHECK(world.battle_collision_count() == 0);
    CHECK(world.ground_at(pad.position.x, pad.position.z, pad.position.y + 1.5, 2.0).height < 1.0);
    // A side whose ship has no room (the plain too small) has none.
    constexpr int m = 161;
    const Heightfield small{m, 10.0, -800, -800, std::vector<float>(size_t(m) * m, 0.0f)};
    const World small_world{small};
    CHECK(plan_city_ships(small_world, {0, 0, 0}, area, staging, space).empty());
}

// How far a ship's hull bottom hangs over the highest thing the world has
// (terrain, buildings, props) under its hull's outline grown `reach` each
// way, up to `enough`: rays straight down every 5 m, from over the hull's
// top (or everything) to `enough` under the hull (none if nothing in the
// world is that high). Where the rays meet it (`where`).
double structure_clearance(const World& world, const CapitalShip& g, double reach, double enough,
                           Vec3* where = nullptr) {
    const double bottom = g.place(g.box_min).y;
    const double to = bottom - enough;
    if (world.top() < to) return enough;
    const double from = std::min(world.top(), bottom + (g.box_max.y - g.box_min.y)) + 1;
    double least = enough;
    const double lx = g.box_max.x - g.box_min.x + 2 * reach, lz = g.box_max.z - g.box_min.z + 2 * reach;
    for (double u = 0; u <= lx; u += 5) {
        for (double w = 0; w <= lz; w += 5) {
            const Vec3 p = g.place({g.box_min.x - reach + u, 0, g.box_min.z - reach + w});
            const auto hit = world.raycast_hit({p.x, from, p.z}, {p.x, to, p.z},
                                               blocks_characters | blocks_shots | blocks_vehicles);
            if (!hit) continue;
            const double y = from + (to - from) * hit->t;
            if (bottom - y < least) {
                least = bottom - y;
                if (where != nullptr) *where = {p.x, y, p.z};
            }
        }
    }
    return least;
}

// The ships' keel clears a town's buildings as well as its ground (Tyrena's
// towers stood through a Venator's hull): a tower 600 m tall (over the
// 400 m keel the plain gives) under one hull, another just past a hull's
// outline; every hull then hangs city_ship_structure_clear over both.
void test_city_ships_clear_towers() {
    if (!space_maps()) {
        std::printf("test_city_ships_clear_towers: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    const double area = city_area_radius(500);
    const std::array<Vec3, city_battle_sides> staging{Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900},
                                                      Vec3{-900, 0, 0}};
    // Where they hang on the bare plain.
    const World bare{ground};
    const auto plain = lift_city_ships(plan_city_ships(bare, {0, 0, 0}, area, staging, space), space);
    CHECK(plain.size() == 4);
    if (plain.size() != 4) return;
    const double plain_keel = plain[0].ship.place(plain[0].ship.box_min).y;
    MapCollision towers;
    const auto box = [&](Vec3 low, Vec3 high) {
        const auto corner = [&](int i) {
            return Vec3{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        };
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
        for (const auto& f : faces) {
            towers.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1])});
            towers.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2])});
        }
    };
    // One under the first hull's middle, 600 m tall.
    const CapitalShip& first = plain[0].ship;
    const Vec3 mid = first.place((first.box_min + first.box_max) * 0.5);
    box({mid.x - 10, 0, mid.z - 10}, {mid.x + 10, 600, mid.z + 10});
    // One 500 m tall just past the second hull's outline (20 m out from its
    // nearest corner, flat), clear of its box but not of a margin round it.
    const CapitalShip& second = plain[1].ship;
    const Vec3 corner = second.place({second.box_max.x, 0, second.box_max.z});
    const Vec3 mid2 = second.place((second.box_min + second.box_max) * 0.5);
    const double away = std::hypot(corner.x - mid2.x, corner.z - mid2.z);
    const Vec3 past{corner.x + (corner.x - mid2.x) / away * 20, 0, corner.z + (corner.z - mid2.z) / away * 20};
    box({past.x - 3, 0, past.z - 3}, {past.x + 3, 500, past.z + 3});
    World world{ground};
    world.add_map_collision(towers);
    const auto ships = lift_city_ships(plan_city_ships(world, {0, 0, 0}, area, staging, space), space);
    CHECK(ships.size() == 4);
    std::printf("test_city_ships_clear_towers: keel %.0f m on the plain, %.0f m by the towers\n", plain_keel,
                ships.empty() ? 0.0 : ships[0].ship.place(ships[0].ship.box_min).y);
    std::fflush(stdout);
    for (const CityShip& ship : ships) {
        const double bottom = ship.ship.place(ship.ship.box_min).y;
        CHECK(bottom >= 600 + city_ship_structure_clear - 1);
        CHECK(structure_clearance(world, ship.ship, city_ship_structure_reach - 1, city_ship_structure_clear) >=
              city_ship_structure_clear - 1);
    }
    // (Where they hang flat is as on the plain: only the keel's higher.)
    for (size_t i = 0; i < ships.size() && i < plain.size(); ++i) {
        CHECK(std::abs(ships[i].ship.at.x - plain[i].ship.at.x) < 0.01 &&
              std::abs(ships[i].ship.at.z - plain[i].ship.at.z) < 0.01);
    }
}

// Every big town's capital ships on its own planet (bug report 79), placed
// as its hub places them (its file's posts and staging points, through each
// turn of the sides round them): in a square with their hangars facing the
// town (check_square). Skipped without the planets' terrain.
void test_town_city_ships() {
    if (!space_maps() || !std::filesystem::exists("game/hubs/galaxy.ini")) {
        std::printf("test_town_city_ships: no space maps or galaxy here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    int towns = 0;
    for (const PlanetConfig& planet : galaxy.planets) {
        const HubConfig hub = load_hub(planet.hub);
        std::vector<const HubTown*> big;
        for (const HubTown& town : hub.towns) {
            if (town.radius >= city_ship_town) big.push_back(&town);
        }
        if (big.empty()) continue;
        if (!std::filesystem::exists(planet.bake.string() + ".r32")) {
            std::printf("test_town_city_ships: no %s terrain here, skipped\n", planet.name.c_str());
            continue;
        }
        const std::shared_ptr<const World> world = load_world(planet.bake);
        for (const HubTown* town : big) {
            ++towns;
            const Vec3 center{town->center.x, world->terrain().height_at(town->center.x, town->center.z), town->center.z};
            const double area = city_area_radius(town->radius);
            const CityPostPlan plan = plan_city_posts(*world, town->name, center, town->radius, 0, {}, town->battle_posts,
                                                      town->battle_staging);
            // Each ship on the side nearest its staging point (within 45
            // degrees, the staging points being about a quarter turn apart),
            // but at Vreni Island: by Corellia's edge only the narrower ships
            // fit on its south side, so some battles hand the sides round
            // otherwise, all four still in the square.
            double off = 0;
            for (int quarters = 0; quarters < city_battle_sides; ++quarters) {
                CityPostPlan turned = plan;
                turn_city_staging(turned, quarters);
                const auto ships = lift_city_ships(plan_city_ships(*world, center, area, turned.staging, space), space);
                check_square(std::format("{}, turn {}", town->name, quarters), *world, center, area, turned.staging, ships,
                             space, &off);
                // Clear of the town's buildings too, not only of the ground
                // (Tyrena's towers through a Venator's hull).
                for (const CityShip& ship : ships) {
                    Vec3 at;
                    const double clear =
                        structure_clearance(*world, ship.ship, city_ship_structure_reach - 1, city_ship_structure_clear, &at);
                    if (clear < city_ship_structure_clear - 1) {
                        std::printf("  %s, turn %d: ship %d's hull %.0f m over what's under it (at %.0f %.0f %.0f)\n",
                                    town->name.c_str(), quarters, ship.side, clear, at.x, at.y, at.z);
                    }
                    CHECK(clear >= city_ship_structure_clear - 1);
                }
                if (quarters == 0 && !ships.empty()) {
                    // (What stands highest near the hulls, flat boxes round them grown 40 m: for the record.)
                    double tallest = -1e300;
                    for (const CityShip& ship : ships) {
                        double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
                        for (const Vec3& p : outline(ship.ship)) {
                            x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), z0 = std::min(z0, p.z), z1 = std::max(z1, p.z);
                        }
                        tallest = std::max(tallest, world->static_top(x0 - 40, x1 + 40, z0 - 40, z1 + 40));
                    }
                    std::printf("  %s: keel %.0f m, the tallest thing near the hulls %.0f m, the planet's %.0f m\n",
                                town->name.c_str(), ships[0].ship.place(ships[0].ship.box_min).y, tallest, world->top());
                    std::fflush(stdout);
                }
            }
            if (off > std::numbers::pi / 4) std::printf("  %s: a ship %.0f degrees off its staging point\n", town->name.c_str(), off * 180 / std::numbers::pi);
            CHECK(off <= std::numbers::pi / 4 || town->name == "Vreni Island");
        }
    }
    std::printf("test_town_city_ships: %d towns\n", towns);
    CHECK(towns >= 13);
}

void test_city_ship_server() {
    if (!space_maps()) return;
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    // The ships' guns' classes (C9, step 2), as the world has them after its own.
    config.world_vehicles = load_world_turrets("game/imported_assets/vehicles");
    CHECK(config.world_vehicles.size() == world_turret_classes.size());
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    ClientConfig cc{.server = server_at, .name = "Ann"};
    int finds = 0;
    cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
        ++finds;
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    GameClient ann{link, world, cc};
    net::LoopbackLink bo_link{hub, net::Endpoint{3, 1}};
    ClientConfig bc{.server = server_at, .name = "Bo"};
    bc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    GameClient bo{bo_link, world, bc};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            ann.update(now);
            bo.update(now);
        }
    };
    run(1.0);
    CHECK(ann.status() == GameClient::Status::connected);
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    const CapitalShip empire = ships[1].ship;
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    CHECK(server.city_ships().size() == 4 && world.battle_collision_count() > 0);
    // The client lifted the same four (each space map found once).
    CHECK(ann.city_ships().size() == 4 && finds == 2);
    CHECK(ann.hangar_plan() != nullptr && ann.hangar_plan()->pads.size() >= 4);
    // Ann fights for the Empire; on the spawn screen (bug report 48), asks
    // for its hangar.
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);
    run(0.5);
    CHECK(ann.player_status().pvp_side == 1 && !server.alive(ann.entity_id()));
    ann.request_spawn(0, city_hangar_spawn);
    run(0.5);
    const MoveState* back = server.state_of(ann.entity_id());
    CHECK(back && empire.contains(back->position));
    const double floor_y = back ? back->position.y : 0;
    run(2.0);  // standing on its floor, not falling through
    back = server.state_of(ann.entity_id());
    CHECK(back && std::abs(back->position.y - floor_y) < 1.0 && back->position.y > city_ship_keel);
    CHECK(std::abs(ann.predicted().position.y - back->position.y) < 1.0);
    // C9: their parts, numbered across the four, the client's alike.
    const CityFleet* fleet = server.city_fleet();
    CHECK(fleet != nullptr && ann.city_fleet() != nullptr &&
          ann.city_fleet()->field().destructibles.size() == fleet->field().destructibles.size());
    for (const CityShip& s : server.city_ships()) {
        size_t systems = 0;
        for (const SpaceSystem& sys : fleet->field().space_systems) systems += sys.owner_team == s.side;
        std::printf("  city ship %d: parts %zu..%zu, %zu systems, %zu shields\n", s.side, s.first,
                    s.first + s.parts.size(), systems, s.shields.size());
        CHECK(systems > 0);
        CHECK(!s.turrets.empty());
    }
    // C9 step 2: each ship's guns, standing for its side; Ann near, sent them.
    const auto guns_of = [&](int side) {
        int n = 0;
        for (const net::VehicleState& v : server.vehicles()) n += v.alive && v.team == side;
        return n;
    };
    std::printf("  city guns: %d %d %d %d\n", guns_of(0), guns_of(1), guns_of(2), guns_of(3));
    for (int side = 0; side < 4; ++side) CHECK(guns_of(side) >= 15);
    // Ann, aboard the Empire's, is sent those near her (the town's people, none).
    std::printf("  Ann aboard is sent %zu guns\n", ann.vehicles().size());
    CHECK(!ann.vehicles().empty() && ann.vehicles().size() < size_t(guns_of(0) + guns_of(1) + guns_of(2) + guns_of(3)));
    CHECK(bo.vehicles().empty());
    // Bo, for the Rebellion, beside Ann in the Empire's hangar: its guns go
    // for him, not her.
    bo.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    CHECK(bo.player_status().pvp_side == 0);
    bo.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(bo.entity_id()));
    {
        MoveState beside = *server.state_of(ann.entity_id());
        beside.position.x += 1.5;
        server.set_state(bo.entity_id(), beside);
    }
    // (Health and shield: deployed from the spawn screen, Bo has his full.)
    const auto vitals = [&](uint32_t id) { return server.health_of(id) + server.shield_of(id); };
    const double ann_health = vitals(ann.entity_id());
    const double bo_health = vitals(bo.entity_id());
    {
        // (The gun that sees him does so through a doorway: its door,
        // shut, stops its shots, bug report 96. Ann holds it open.)
        const Vec3 at = server.state_of(bo.entity_id())->position + Vec3{0, 1, 0};
        std::optional<Vec3> hold;
        for (const net::VehicleState& v : server.vehicles()) {
            if (!v.alive || v.team != 1 || world.raycast_hit(v.position + Vec3{0, 1, 0}, at)) continue;
            for (const CityShip& s : server.city_ships()) {
                for (const Door& d : s.doors) {
                    if (!hold && d.hit(v.position + Vec3{0, 1, 0}, at)) hold = d.trigger + Vec3{0, 0.1, 0};
                }
            }
        }
        if (hold) {
            MoveState s = *server.state_of(ann.entity_id());
            s.position = *hold;
            s.velocity = {};
            server.set_state(ann.entity_id(), s);
        }
    }
    // (Their scatter: one gun sees him, 70 m off; up to two minutes for a hit.)
    for (int i = 0; i < 240 && vitals(bo.entity_id()) >= bo_health; ++i) run(0.5);
    std::printf("  in the Empire's hangar: Ann %.0f of %.0f, Bo %.0f of %.0f\n", vitals(ann.entity_id()),
                ann_health, vitals(bo.entity_id()), bo_health);
    CHECK(vitals(ann.entity_id()) >= ann_health);
    CHECK(vitals(bo.entity_id()) < bo_health);
    // Ann's own side's systems: unharmed by her.
    const float empire_tickets = server.city_battle()->state().tickets[1];
    for (const SpaceSystem& sys : fleet->field().space_systems) {
        if (sys.owner_team == 1) server.city_part_hit(size_t(sys.destructible), 1e9, ann.entity_id());
    }
    CHECK(!fleet->lost(1));
    // C9 step 3: a bot pilot's mark. Every shield up: none (what's outside is
    // under them, what's inside is boarders'). The Rebellion's shield
    // generator gone: one of its ship's outside systems.
    const Vec3 ann_at = server.state_of(ann.entity_id())->position;
    CHECK(!city_ship_mark(ann, ann_at, 1e9));
    for (int round = 0; round < 5; ++round) {
        for (const ShieldLink& shield : fleet->field().shield_links) {
            if (fleet->side_of(size_t(shield.controller)) == 0) server.city_part_hit(size_t(shield.controller), 1e9, ann.entity_id());
        }
    }
    run(1.5);
    const auto mark = city_ship_mark(ann, ann_at, 1e9);
    CHECK(mark && fleet->side_of(size_t(mark->first)) == 0 && !fleet->shielded(size_t(mark->first)));
    CHECK(mark && std::any_of(fleet->field().shield_links.begin(), fleet->field().shield_links.end(), [&](const ShieldLink& s) {
              return std::find(s.targets.begin(), s.targets.end(), mark->first) != s.targets.end();
          }));
    if (mark) std::printf("  Ann's mark with the Rebellion's shield down: part %d\n", mark->first);
    // The Rebellion's: every one destroyed (its shields first), 10 each + 15 of its 150.
    for (int round = 0; round < 20; ++round) {
        for (const SpaceSystem& sys : fleet->field().space_systems) {
            if (sys.owner_team == 0) server.city_part_hit(size_t(sys.destructible), 1e9, ann.entity_id());
        }
    }
    run(1.5);
    CHECK(fleet->lost(0) && !fleet->lost(1) && !fleet->lost(2));
    int rebel_systems = 0;
    for (const SpaceSystem& sys : fleet->field().space_systems) rebel_systems += sys.owner_team == 0 && sys.tickets > 0;
    CHECK(rebel_systems > 0 && server.city_battle() &&
          near(server.city_battle()->state().tickets[0], 150 - 10 * rebel_systems - 15, 0.01));
    CHECK(server.city_battle()->state().tickets[1] == empire_tickets);
    // The client has it too: the parts gone from its world, the hangar's pads.
    CHECK(ann.city_fleet()->lost(0));
    const ShipPad* rebel_pad = nullptr;
    for (const ShipPad& p : ann.hangar_plan()->pads) {
        if (p.team == 0) rebel_pad = &p;
    }
    CHECK(rebel_pad == nullptr);
    for (const SpaceSystem& sys : fleet->field().space_systems) {
        if (sys.owner_team == 0) CHECK(world.destroyed(size_t(sys.destructible)));
    }
    // Its guns went with it; the others' stand.
    CHECK(guns_of(0) == 0 && guns_of(1) >= 15);
    // The Empire's turret mainframe destroyed (Bo's doing): its box turrets stand down.
    CHECK(!fleet->turret_disabled("mpit1"));
    for (int round = 0; round < 20; ++round) {
        for (const SpaceSystem& sys : fleet->field().space_systems) {
            if (sys.owner_team == 1 && sys.kind == "autodefense") server.city_part_hit(size_t(sys.destructible), 1e9, bo.entity_id());
        }
    }
    CHECK(fleet->turret_disabled("mpit1"));
    // Far from the ships, Bo is sent none of their guns; Ann, near, all.
    {
        MoveState far = *server.state_of(bo.entity_id());
        far.position = {3800, 0, 3800};
        server.set_state(bo.entity_id(), far);
    }
    run(1.0);
    CHECK(bo.vehicles().empty() && !ann.vehicles().empty());
    // Over: the ships go, from the world and the client's; Ann's set down.
    server.end_city_battle();
    run(0.5);
    CHECK(server.city_ships().empty() && world.battle_collision_count() == 0 && ann.city_ships().empty());
    back = server.state_of(ann.entity_id());
    CHECK(back && back->position.y < 1.0);
}

// Bug report 86: a player calls their own starship on any capital ship's
// hangar pad, whichever side's: a Separatist aboard the Empire's Star
// Destroyer summons their Vulture droid there (its small pads are sized for
// TIEs: put on the nearest one it fits), and flies it out.
void test_enemy_hangar_summon() {
    if (!space_maps()) return;
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_enemy_hangar_summon_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_separatists_vulture\nName = Vulture Droid Chassis\nKind = ship_chassis\n"
             "Vehicle = cis_fly_droidfighter_sc\nFaction = separatists\nRole = fighter\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    MemoryCharacterStore store;
    const CharacterRecord pilot = store.create("Pip", {0, 0, 0}, 0.0f);
    const ItemInstance chassis = store.grant_item({0, pilot.id, "chassis_separatists_vulture"});
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.catalog = &catalog;
    // The world's ships, then the capital ships' guns, as the hub has them.
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    CHECK(config.world_vehicles.size() == world_ship_classes.size());
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    ClientConfig cc{.server = server_at, .name = "Pip"};
    cc.world_vehicles = config.world_vehicles;
    cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    GameClient pip{link, world, cc};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            pip.update(now);
        }
    };
    run(1.0);
    CHECK(pip.status() == GameClient::Status::connected);
    ShipLoadout lo;
    lo.slot_index = 0;
    lo.name = "Pip's Vulture";
    lo.chassis_id = chassis.id;
    pip.save_ship_loadout(lo);
    run(0.5);
    CHECK(pip.ship_loadouts().size() == 1);

    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    const CapitalShip empire = ships[1].ship;
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    // Pip fights for the Separatists, from their own hangar.
    pip.service(net::ServiceRequest::battle_side, "", 3, 0);
    run(0.5);
    CHECK(pip.player_status().pvp_side == 3);
    pip.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(server.alive(pip.entity_id()));
    // Which of the world's ships fit the Empire's largest hangar pad (each
    // side's small pads take its own fighters).
    const VehicleClass* vulture = nullptr;
    for (const VehicleClass& c : config.world_vehicles) {
        if (c.name == "cis_fly_droidfighter_sc") vulture = &c;
    }
    CHECK(vulture != nullptr);
    if (vulture == nullptr) return;
    const ShipPad* small = nullptr;  // an Empire pad the Vulture doesn't fit, if any
    const ShipPad* fits = nullptr;
    int empire_pads = 0;
    for (const ShipPad& p : server.world_pads()) {
        if (p.team != 1) continue;
        ++empire_pads;
        if (!ship_fits_pad(*vulture, p) && small == nullptr) small = &p;
        if (ship_fits_pad(*vulture, p) && fits == nullptr) fits = &p;
    }
    std::printf("  enemy hangar summon: %d Empire pads, the Vulture fits %s, one too small %s\n", empire_pads,
                fits ? "one" : "none", small ? "yes" : "no");
    // Every chassis has a pad in every side's hangar it fits (each one's
    // large pad takes the ships of its space map's two sides; the other
    // map's must fit too, or a pilot couldn't call theirs there).
    for (int side = 0; side < city_battle_sides; ++side) {
        std::string none;
        for (size_t c = 0; c < world_ship_classes.size(); ++c) {
            const VehicleClass& cls = config.world_vehicles[c];
            const bool any = std::any_of(server.world_pads().begin(), server.world_pads().end(),
                                         [&](const ShipPad& p) { return p.team == side && ship_fits_pad(cls, p); });
            if (!any) none += " " + cls.name;
        }
        std::printf("  enemy hangar summon: side %d's hangar fits every chassis but:%s\n", side, none.empty() ? " none" : none.c_str());
        CHECK(none.empty());
    }
    CHECK(empire_pads >= 4 && fits != nullptr);
    if (fits == nullptr) return;
    // Onto an Empire pad (one too small for the Vulture where there is one),
    // in the Star Destroyer's hangar.
    const ShipPad stand = small != nullptr ? *small : *fits;
    {
        MoveState s = *server.state_of(pip.entity_id());
        s.position = stand.position + Vec3{0, 0.1, 0};
        s.velocity = {};
        server.set_state(pip.entity_id(), s);
    }
    run(1.0);
    const Vec3 feet = server.state_of(pip.entity_id())->position;
    CHECK(empire.contains(feet + Vec3{0, 1, 0}));
    // The old gate: the pad isn't the Separatists'. The new: it's Pip's to
    // summon on all the same, and the client knows (the Mount key picks a
    // starship there, not the speeder).
    CHECK(!pad_at(*pip.hangar_plan(), feet, 3).has_value());
    CHECK(summon_pad_at(*pip.hangar_plan(), feet, -1).has_value());
    CHECK(summon_pad_at(*pip.hangar_plan(), pip.predicted().position, -1).has_value());

    pip.summon_ship(0);
    run(1.5);
    const uint32_t me = pip.entity_id();
    const auto mine = [&]() -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.alive && v.driver == me) return v;
        }
        return std::nullopt;
    };
    const auto ship = mine();
    CHECK(ship.has_value() && pip.predicted().vehicle >= 0);
    if (!ship) return;
    CHECK(ship->owner == me);
    // On an Empire pad it fits, aboard the Star Destroyer.
    const auto on = std::find_if(server.world_pads().begin(), server.world_pads().end(), [&](const ShipPad& p) {
        return p.team == 1 && std::hypot(p.position.x - ship->position.x, p.position.z - ship->position.z) < 1.0;
    });
    CHECK(on != server.world_pads().end() && ship_fits_pad(*vulture, *on));
    CHECK(empire.contains(ship->position));
    std::printf("  enemy hangar summon: the Vulture on an Empire pad %.0f m from where Pip stood\n",
                std::hypot(ship->position.x - stand.position.x, ship->position.z - stand.position.z));
    // Flown out of the hangar, out of its mouth (toward the town).
    const Vec3 from = ship->position;
    const Vec3 way = city_hangar_out(empire, setup.center);
    GameClient::Controls fly;
    fly.forward = 1;
    fly.jump = true;
    fly.yaw = std::atan2(-way.x, -way.z);
    double gone = 0;
    for (int i = 0; i < 30 * 20; ++i) {
        pip.set_input(fly);
        run(1.0 / 30.0);
        if (i >= 30) fly.jump = false;  // (held a second: up off the deck)
        const auto v = mine();
        if (!v) break;
        gone = std::max(gone, (v->position - from).length());
        if (!empire.contains(v->position) && gone > 100) break;
    }
    const auto out = mine();
    CHECK(out.has_value());
    if (out) {
        std::printf("  enemy hangar summon: flown %.0f m, out of the Star Destroyer %d\n", gone, int(!empire.contains(out->position)));
        CHECK(gone > 100 && !empire.contains(out->position));
    }
    server.end_city_battle();
    run(0.5);
    std::filesystem::remove_all(dir);
}

// Bug report 208: each side's capital ship's hangar has its default ships,
// its side's stock (the space map's hangar loaners: one of each of its
// flyer classes), on the deck inside its hangar, clear of the walls and the
// pads. The server stands them there while the battle's live, the next
// after its SpawnTime once one's flown out, and none in a lost ship's hangar.
void test_city_hangar_loaners() {
    if (!space_maps()) {
        std::printf("test_city_hangar_loaners: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    CHECK(config.world_vehicles.size() == world_ship_classes.size());
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    const auto class_named = [&](const std::string& name) -> const VehicleClass* {
        for (const VehicleClass& c : config.world_vehicles) {
            if (c.name == name) return &c;
        }
        return nullptr;
    };
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    // Each ship's: four, its side's own classes (all_, imp_, rep_, cis_), one
    // of each; inside its hangar (its box and its landing region), on its
    // deck, clear of its walls and its pads.
    constexpr std::array<std::string_view, city_battle_sides> prefix{"all_", "imp_", "rep_", "cis_"};
    world.set_battle_collision(city_ships_collision(ships));
    for (const CityShip& ship : ships) {
        std::string names;
        CHECK(ship.loaners.size() == 4);
        for (const CityVehicleSpawn& l : ship.loaners) {
            names += " " + l.cls;
            CHECK(l.hangar == ship.side && l.post < 0 && l.respawn > 0);
            CHECK(l.cls.starts_with(prefix[size_t(ship.side)]) && starship_class(l.cls));
            CHECK(std::count_if(ship.loaners.begin(), ship.loaners.end(),
                                [&](const CityVehicleSpawn& o) { return o.cls == l.cls; }) == 1);
            const VehicleClass* cls = class_named(l.cls);
            CHECK(cls != nullptr);
            if (cls == nullptr) continue;
            const Vec3 up = l.position + Vec3{0, 1, 0};
            CHECK(ship.ship.contains(up));
            CHECK(std::any_of(ship.landing.begin(), ship.landing.end(), [&](const DeathRegion& r) { return r.contains(up); }));
            const double floor = world.ground_at(l.position.x, l.position.z, l.position.y + 2, 3).height;
            CHECK(std::abs(floor - l.position.y) < 1.0);
            // Its box clear of the hangar's walls: its footprint, every metre
            // across and along it, on the deck with nothing standing there.
            const Vec3 fwd{-std::sin(l.yaw), 0, -std::cos(l.yaw)};
            const Vec3 right{-fwd.z, 0, fwd.x};
            const double hw = ship_half_width(*cls), hl = ship_half_length(*cls);
            int walled = 0;
            for (double a = -hw; a <= hw + 1e-9; a += hw / std::ceil(hw)) {
                for (double b = -hl; b <= hl + 1e-9; b += hl / std::ceil(hl)) {
                    const Vec3 p = l.position + right * a + fwd * b;
                    if (world.overlaps_walls(Vec3{p.x, floor + 0.3, p.z}, 0.3, 4.0, 0.6)) {
                        std::printf("  city hangar loaners: the %s meets a wall %.1f m across, %.1f m along\n", l.cls.c_str(), a, b);
                        ++walled;
                    }
                }
            }
            CHECK(walled == 0);
            for (const ShipPad& pad : ship.pads) CHECK(!pad_blocked(pad, *cls, l.position));
        }
        std::printf("  city hangar loaners: side %d's:%s\n", ship.side, names.c_str());
    }
    world.set_battle_collision({});
    // Lifted alike again (as a client would).
    const auto again = lift_city_ships(setup.ships, space);
    CHECK(again.size() == 4 && again[3].loaners.size() == ships[3].loaners.size() &&
          again[3].loaners.front().position == ships[3].loaners.front().position);

    std::vector<CityShip> lifted = ships;  // (kept for checking: the server takes its own)
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    ClientConfig cc{.server = server_at, .name = "Pip"};
    cc.world_vehicles = config.world_vehicles;
    cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    GameClient pip{link, world, cc};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            pip.update(now);
        }
    };
    run(1.0);
    CHECK(pip.status() == GameClient::Status::connected);
    server.start_city_battle(setup, std::move(ships));
    // At the spot: the vehicle a loaner's spot has, if any.
    const auto at_spot = [&](const CityVehicleSpawn& l) -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (!v.alive || v.owner != 0 || size_t(v.vehicle) >= config.world_vehicles.size()) continue;
            if (config.world_vehicles[v.vehicle].name != l.cls) continue;
            if (std::hypot(v.position.x - l.position.x, v.position.z - l.position.z) < 1.0) return v;
        }
        return std::nullopt;
    };
    // Not while it forms (its warning); every one once it's live.
    CHECK(!at_spot(lifted[0].loaners.front()).has_value());
    run(1.5);
    for (const CityShip& ship : lifted) {
        for (const CityVehicleSpawn& l : ship.loaners) {
            const auto v = at_spot(l);
            CHECK(v.has_value());
            if (!v) continue;
            CHECK(v->team == ship.side && v->driver == 0);
            // On its deck: its lowest point there, landed.
            const VehicleClass* cls = class_named(l.cls);
            CHECK(cls != nullptr && std::abs(v->position.y - (l.position.y + cls->landed_height)) < 1.0);
        }
    }
    // Pip, a Rebel, takes the Rebel cruiser's first and flies it out of the
    // hangar: the hangar has the next after its SpawnTime, Pip keeps theirs.
    pip.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    CHECK(pip.player_status().pvp_side == 0);
    pip.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(server.alive(pip.entity_id()));
    const CityVehicleSpawn& first = lifted[0].loaners.front();
    const auto loaner = at_spot(first);
    CHECK(loaner.has_value());
    if (!loaner) return;
    {
        const VehicleClass* cls = class_named(first.cls);
        const Vec3 side_of = vehicle_to_world(loaner->position, loaner->yaw, {cls->bounds_max.x + 0.8, 0, 0});
        MoveState s = *server.state_of(pip.entity_id());
        s.position = {side_of.x, first.position.y + 0.1, side_of.z};
        s.velocity = {};
        server.set_state(pip.entity_id(), s);
    }
    run(0.5);
    GameClient::Controls in;
    in.use = true;
    pip.set_input(in);
    run(1.0 / 30.0);
    pip.set_input({});
    run(0.5);
    const auto mine = [&]() -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.alive && v.driver == pip.entity_id()) return v;
        }
        return std::nullopt;
    };
    CHECK(mine().has_value() && mine()->id == loaner->id);
    const Vec3 way = city_hangar_out(lifted[0].ship, setup.center);
    GameClient::Controls fly;
    fly.forward = 1;
    fly.jump = true;
    fly.yaw = std::atan2(-way.x, -way.z);
    double flown = 0;
    for (int i = 0; i < 30 * 20; ++i) {
        pip.set_input(fly);
        run(1.0 / 30.0);
        if (i >= 30) fly.jump = false;  // (held a second: up off the deck)
        const auto v = mine();
        if (!v) break;
        flown = std::max(flown, std::hypot(v->position.x - first.position.x, v->position.z - first.position.z));
        if (flown > 60) break;
    }
    std::printf("  city hangar loaners: Pip flew the %s %.0f m off its spot\n", first.cls.c_str(), flown);
    CHECK(flown > 60 && mine().has_value());
    // Not back at once; back after its SpawnTime, a new one, Pip's still flying.
    const auto next = at_spot(first);
    CHECK(!next.has_value() || next->id == loaner->id);
    run(first.respawn + 1.0);
    const auto refilled = at_spot(first);
    CHECK(refilled.has_value() && refilled->id != loaner->id && refilled->team == 0);
    CHECK(mine().has_value() && mine()->id == loaner->id);
    // A lost ship's hangar (its systems down): its loaners go, none come back.
    server.sink_city_ship("Republic", 0);
    run(first.respawn + 20.0);
    for (const CityVehicleSpawn& l : lifted[2].loaners) CHECK(!at_spot(l).has_value());
    for (const CityVehicleSpawn& l : lifted[3].loaners) CHECK(at_spot(l).has_value());
    // The battle over: every one gone, Pip's too.
    server.end_city_battle();
    run(0.5);
    for (const net::VehicleState& v : server.vehicles()) CHECK(!v.alive || v.owner != 0);
    CHECK(!mine().has_value());
}

// Admin report 356 (the owner, 2026-12-29: "the lasers justs seem to pass
// through they dont seem to collide", in an X-wing over the Battle for Mos
// Eisley): a starfighter's lasers stop at a city battle's capital ship, as
// at a space battle's (space_test's test_capital_ship_lasers). Pip, a Rebel
// in his hangar's X-wing, held 80 m off the Republic's ship, fires at its
// hull (his bolts strike where his guns point, none beyond), at each of its
// systems he can see (struck: its shield takes them while it holds) and at
// its deck turrets (they're harmed).
void test_city_ship_lasers() {
    if (!space_maps()) {
        std::printf("test_city_ship_lasers: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    // (Its guns shoot back: his X-wing outlasts them for the test.)
    for (VehicleClass& c : config.world_vehicles) {
        if (c.kind == VehicleKind::flyer) c.max_health = 1e9;
    }
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    const CapitalShip republic = ships[2].ship;
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    ClientConfig cc{.server = server_at, .name = "Pip"};
    cc.world_vehicles = config.world_vehicles;
    cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    GameClient pip{link, world, cc};
    double now = 0;
    std::optional<MoveState> pinned;
    std::vector<net::Impact> impacts;
    std::vector<net::CombatEvent> events;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            if (pinned && server.state_of(pip.entity_id())) {
                MoveState s = *server.state_of(pip.entity_id());
                s.position = pinned->position;
                s.velocity = {};
                s.yaw = pinned->yaw;
                s.pitch = pinned->pitch;
                s.roll = 0;
                s.grounded = false;
                server.set_state(pip.entity_id(), s);
            }
            server.update(now);
            pip.update(now);
            for (const net::Impact& i : pip.take_impacts()) {
                if (i.owner == pip.entity_id()) impacts.push_back(i);
            }
            for (const net::CombatEvent& e : pip.take_events()) {
                if (e.attacker == pip.entity_id()) events.push_back(e);
            }
        }
    };
    run(1.0);
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    pip.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    pip.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(server.alive(pip.entity_id()));
    // His hangar's X-wing.
    const VehicleClass* xwing = nullptr;
    net::VehicleState loaner{};
    for (const net::VehicleState& v : server.vehicles()) {
        if (!v.alive || v.team != 0 || v.owner != 0 || size_t(v.vehicle) >= config.world_vehicles.size()) continue;
        const VehicleClass& c = config.world_vehicles[v.vehicle];
        if (c.kind == VehicleKind::flyer && c.name.find("xwing") != std::string::npos) {
            xwing = &c;
            loaner = v;
        }
    }
    CHECK(xwing != nullptr);
    if (xwing == nullptr) return;
    {
        const Vec3 beside = vehicle_to_world(loaner.position, loaner.yaw, {xwing->bounds_max.x + 0.8, 0, 0});
        MoveState s = *server.state_of(pip.entity_id());
        s.position = {beside.x, loaner.position.y + 0.1, beside.z};
        s.velocity = {};
        server.set_state(pip.entity_id(), s);
    }
    run(0.5);
    pip.set_input(GameClient::Controls{.use = true});
    run(1.0 / 30.0);
    pip.set_input({});
    run(0.5);
    const auto mine = [&]() -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.alive && v.driver == pip.entity_id()) return v;
        }
        return std::nullopt;
    };
    CHECK(mine().has_value());
    if (!mine()) return;
    const CityFleet& fleet = *server.city_fleet();
    // Fires for a second and a half from `muzzle` at `at`: his impacts.
    const auto fire_at = [&](Vec3 muzzle, Vec3 at) {
        const Vec3 d = (at - muzzle) * (1.0 / (at - muzzle).length());
        MoveState pose;
        pose.yaw = float(std::atan2(-d.x, -d.z));
        pose.pitch = float(std::asin(std::clamp(d.y, -1.0, 1.0)));
        pose.position = muzzle - vehicle_to_world({}, pose.yaw, xwing->eye);
        pinned = pose;
        pip.set_input(GameClient::Controls{.yaw = pose.yaw, .pitch = pose.pitch});
        run(0.4);
        impacts.clear();
        events.clear();
        pip.set_input(GameClient::Controls{.yaw = pose.yaw, .pitch = pose.pitch, .fire = true});
        run(1.5);
        pip.set_input(GameClient::Controls{.yaw = pose.yaw, .pitch = pose.pitch});
        run(1.0);
        return impacts;
    };
    // 26 ways round a point, 80 m out (k 13 none).
    const auto around = [](Vec3 at, int k) {
        const Vec3 dir{double(k % 3 - 1), double(k / 3 % 3 - 1), double(k / 9 - 1)};
        return at + dir * (80.0 / std::max(1e-9, dir.length()));
    };
    // Its hull: from 400 m out each way, what's first toward its middle.
    const Vec3 middle = republic.place((republic.box_min + republic.box_max) * 0.5);
    int hull_tried = 0;
    for (int k = 0; k < 48 && hull_tried < 3; ++k) {
        const double a = k * std::numbers::pi / 8;
        const Vec3 far = middle + Vec3{std::cos(a), 0.6 * (k / 16) - 0.3, std::sin(a)} * 400.0;
        const auto first = world.raycast_hit(far, middle);
        if (!first) continue;
        const Vec3 hit = far + (middle - far) * first->t;
        const Vec3 back = (far - hit) * (1.0 / (far - hit).length());
        const Vec3 from = hit + back * 80.0;
        const auto again = world.raycast_hit(from, hit - back * 0.5);
        if (!again || std::abs(again->t * 80.5 - 80.0) > 0.5) continue;
        ++hull_tried;
        const std::vector<net::Impact> got = fire_at(from, hit);
        int on = 0, beyond = 0;
        for (const net::Impact& i : got) {
            const double along = (i.position - from).dot(back * -1.0);
            on += std::abs(along - 80.0) < 2.0;
            beyond += along > 82.0;
        }
        std::printf("  city ship lasers: the Republic's hull: %zu impacts, %d on it, %d beyond\n", got.size(), on, beyond);
        CHECK(on > 0 && beyond == 0);
    }
    CHECK(hull_tried >= 2);
    // Its systems, each seen clear from 80 m some way.
    int systems_tried = 0;
    for (const SpaceSystem& sys : fleet.field().space_systems) {
        if (!mine()) break;
        if (sys.owner_team != 2 || sys.destructible < 0 || !fleet.alive(size_t(sys.destructible))) continue;
        const Destructible& part = fleet.field().destructibles[size_t(sys.destructible)];
        std::optional<Vec3> seen;
        for (int k = 0; k < 27 && !seen; ++k) {
            if (k == 10 || k == 13 || k == 16) continue;  // (not straight up or down: a flyer's nose stops short)
            const Vec3 from = around(part.center, k);
            const auto first = world.raycast_hit(from, part.center);
            if (first && first->destructible == sys.destructible) seen = from;
        }
        if (!seen) continue;
        ++systems_tried;
        fire_at(*seen, part.center);
        int struck = 0;
        for (const net::CombatEvent& e : events) {
            struck += (e.kind == net::CombatEvent::shielded && e.victim == uint32_t(sys.destructible)) ||
                      e.kind == net::CombatEvent::hit;
        }
        std::printf("  city ship lasers: the Republic's %s: %zu impacts, %d struck\n", sys.label.c_str(), impacts.size(),
                    struck);
        CHECK(!impacts.empty() && struck > 0);
    }
    CHECK(systems_tried >= 2);
    // Its deck turrets.
    int turrets_tried = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (turrets_tried >= 2 || !mine()) break;
        if (!v.alive || v.team != 2 || size_t(v.vehicle) >= config.world_vehicles.size()) continue;
        const VehicleClass& c = config.world_vehicles[v.vehicle];
        if (c.kind != VehicleKind::turret) continue;
        const Vec3 at = vehicle_to_world(v.position, v.yaw, (c.bounds_min + c.bounds_max) * 0.5);
        std::optional<Vec3> seen;
        for (int k = 0; k < 27 && !seen; ++k) {
            if (k == 10 || k == 13 || k == 16) continue;  // (not straight up or down: a flyer's nose stops short)
            const Vec3 from = around(at, k);
            const auto first = world.raycast_hit(from, at);
            if (!first || first->t * 80.0 > 80.0 - 2.0) seen = from;
        }
        if (!seen) continue;
        ++turrets_tried;
        const uint32_t id = v.id;
        const double health = double(v.health);
        fire_at(*seen, at);
        double after = 0;
        for (const net::VehicleState& w : server.vehicles()) {
            if (w.id == id) after = w.alive ? double(w.health) : 0;
        }
        std::printf("  city ship lasers: the Republic's %s: %zu impacts, health %.0f -> %.0f\n", c.name.c_str(),
                    impacts.size(), health, after);
        CHECK(after < health);
    }
    CHECK(turrets_tried >= 1);
    server.end_city_battle();
    run(0.5);
}

// Bug report 219: a bot pilot sat in a ship on its own capital ship's hangar
// deck flies it out of the ship, from every one of each side's hangar
// spots (its loaners'; its pads' take-off is the same, and a test client
// can't summon a bot's stock). (Bots' TIEs in the Star Destroyer's hangar
// over Mos Eisley climbed into its ceiling and hung there: flown as over the
// town, the ground under them read off the ship's top deck, their clearance
// above the hangar's roof.)
void test_city_hangar_bots_take_off() {
    if (!space_maps()) {
        std::printf("test_city_hangar_bots_take_off: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    const auto class_named = [&](const std::string& name) -> const VehicleClass* {
        for (const VehicleClass& c : config.world_vehicles) {
            if (c.name == name) return &c;
        }
        return nullptr;
    };
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.bleed = 0;
    setup.abandon_after = 1e9;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    const std::vector<CityShip> lifted = ships;
    GameServer server{server_link, world, config, &store};
    double now = 0;
    const auto tick = [&](GameClient* c, Bot* bot) {
        server.update(now);
        if (c != nullptr && bot != nullptr) bot->update(*c, world, now);
        if (c != nullptr) c->update(now);
        now += 1.0 / 30.0;
    };
    const auto run = [&](GameClient* c, double seconds) {
        for (const double end = now + seconds; now < end;) tick(c, nullptr);
    };
    run(nullptr, 1.0);
    server.start_city_battle(setup, std::move(ships));
    run(nullptr, 1.5);
    const auto at_spot = [&](const CityVehicleSpawn& l) -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (!v.alive || v.owner != 0 || v.driver != 0 || size_t(v.vehicle) >= config.world_vehicles.size()) continue;
            if (config.world_vehicles[v.vehicle].name != l.cls) continue;
            if (std::hypot(v.position.x - l.position.x, v.position.z - l.position.z) < 1.0) return v;
        }
        return std::nullopt;
    };
    // (A pilot in its ship walks nowhere: a small grid spares it building the
    // town's, kilometres across with the ships.)
    Battlefield patch;
    patch.min_x = patch.min_z = -20;
    patch.max_x = patch.max_z = 20;
    const auto grid = std::make_shared<const NavGrid>(world, patch);
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> pilots;
    uint32_t next_address = 10;
    int flown_out = 0, tried = 0;
    for (const CityShip& ship : lifted) {
        for (const CityVehicleSpawn& l : ship.loaners) {
            ++tried;
            links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{next_address++, 1}));
            ClientConfig cc{.server = server_at, .name = std::format("Pilot {}", char('a' + tried))};
            cc.world_vehicles = config.world_vehicles;
            cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
                if (id == "space_yavin") return yavin;
                if (id == "space_kashyyyk") return kashyyyk;
                return std::nullopt;
            };
            pilots.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
            GameClient& pilot = *pilots.back();
            run(&pilot, 1.0);
            CHECK(pilot.status() == GameClient::Status::connected);
            pilot.service(net::ServiceRequest::battle_side, "", ship.side, 0);
            run(&pilot, 0.5);
            CHECK(pilot.player_status().pvp_side == ship.side);
            pilot.request_spawn(0, city_hangar_spawn);
            run(&pilot, 0.5);
            CHECK(server.alive(pilot.entity_id()));
            // In the ship standing on that spot, as a bot that walked up to it.
            const auto loaner = at_spot(l);
            const VehicleClass* cls = class_named(l.cls);
            CHECK(loaner.has_value() && cls != nullptr);
            if (!loaner || cls == nullptr) continue;
            const Vec3 beside = vehicle_to_world(loaner->position, loaner->yaw, {cls->bounds_max.x + 0.8, 0, 0});
            MoveState s = *server.state_of(pilot.entity_id());
            s.position = {beside.x, l.position.y + 0.1, beside.z};
            s.velocity = {};
            server.set_state(pilot.entity_id(), s);
            run(&pilot, 0.5);
            GameClient::Controls in;
            in.use = true;
            pilot.set_input(in);
            run(&pilot, 1.0 / 30.0);
            pilot.set_input({});
            run(&pilot, 0.5);
            const auto flying = [&]() -> std::optional<net::VehicleState> {
                for (const net::VehicleState& v : server.vehicles()) {
                    if (v.alive && v.driver == pilot.entity_id()) return v;
                }
                return std::nullopt;
            };
            CHECK(flying().has_value() && flying()->id == loaner->id);
            if (!flying()) continue;
            // The bot flies: out of the ship's box (and kept out a couple of
            // seconds), well within 40 s, still in its seat.
            Bot bot(1000 + uint64_t(tried));
            bot.set_navigation(grid);
            const double start = now;
            double out_since = -1;
            bool out = false;
            Vec3 last = loaner->position;
            while (now - start < 40 && !out) {
                tick(&pilot, &bot);
                const auto v = flying();
                if (!v) break;
                last = v->position;
                if (ship.ship.contains(v->position)) {
                    out_since = -1;
                } else if (out_since < 0) {
                    out_since = now;
                } else {
                    out = now - out_since > 2;
                }
            }
            std::printf("  hangar bots take off: side %d's %s %s after %.1f s (at %.0f %.0f %.0f, %.0f m up off its spot)\n",
                        ship.side, l.cls.c_str(), out ? "flew out" : flying() ? "stuck inside" : "lost its ship",
                        now - start, last.x, last.y, last.z, last.y - l.position.y);
            CHECK(out);
            flown_out += out;
            pilot.disconnect();
            run(nullptr, 0.5);
        }
    }
    std::printf("  hangar bots take off: %d of %d flown out of their ships\n", flown_out, tried);
    CHECK(tried == 16);
    server.end_city_battle();
    run(nullptr, 0.5);
}

// Bug report 219's boarder: a bot on foot aboard another side's capital ship,
// done there (two minutes aboard, boarder_patience), leaves it off its edge
// out of its hangar's mouth, back to the battle below. (A Republic boarder
// walked about the Star Destroyer's hangar over Mos Eisley for six minutes and
// more: sent for a post on the ground, its route ended on the deck.)
void test_city_boarder_leaves_ship() {
    if (!space_maps()) {
        std::printf("test_city_boarder_leaves_ship: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.bleed = 0;
    setup.abandon_after = 1e9;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    const auto empire = std::find_if(ships.begin(), ships.end(), [](const CityShip& s) { return s.side == 1; });
    CHECK(empire != ships.end());
    if (empire == ships.end()) return;
    const CapitalShip star_destroyer = empire->ship;
    const Vec3 deck = empire->hangar.position;
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    ClientConfig cc{.server = server_at, .name = "Bo"};
    cc.world_vehicles = config.world_vehicles;
    cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    GameClient bo{link, world, cc};
    double now = 0;
    std::optional<Bot> bot;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            if (bot) bot->update(bo, world, now);
            bo.update(now);
        }
    };
    run(1.0);
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    // Bo, for the Rebellion, on the Star Destroyer's hangar deck, as a
    // boarder that landed there and got out.
    bo.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    bo.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(bo.player_status().pvp_side == 0 && server.alive(bo.entity_id()));
    MoveState s = *server.state_of(bo.entity_id());
    s.position = deck;
    s.velocity = {};
    server.set_state(bo.entity_id(), s);
    run(0.5);
    CHECK(star_destroyer.contains(bo.predicted().position + Vec3{0, 1, 0}));
    bot.emplace(7);  // (its own grid of the town, out over the ships: own_city_grid)
    const double start = now;
    double left = -1;
    int deaths = 0;
    bool was_alive = true;
    Vec3 last = deck;
    while (now - start < 240 && left < 0) {
        run(0.5);
        const bool alive = server.alive(bo.entity_id());
        deaths += was_alive && !alive;
        was_alive = alive;
        if (!alive) continue;
        last = bo.predicted().position;
        if (!star_destroyer.contains(last + Vec3{0, 1, 0})) left = now - start;
    }
    std::printf("  city boarder leaves ship: %s after %.0f s (at %.0f %.0f %.0f), %d death(s)\n",
                left >= 0 ? "off the Star Destroyer" : "still aboard", now - start, last.x, last.y, last.z, deaths);
    CHECK(left >= 0);
    // Not before its two minutes aboard (it had systems to go for).
    CHECK(left < 0 || deaths > 0 || left > 100);
    // Down on the ground under the ship, alive: a fall takes at most 30% of
    // its most health, so only one hurt aboard past that may die of it.
    const auto bo_was = server.describe(bo.entity_id());
    const bool fall_may_kill = bo_was && bo_was->health <= fall_most_damage * bo_was->max_health + 1e-6;
    for (int i = 0; i < 120 && left >= 0 && server.alive(bo.entity_id()) && bo.predicted().position.y > 1; ++i) run(0.5);
    std::printf("  city boarder leaves ship: landed at %.0f m, %s\n", bo.predicted().position.y,
                server.alive(bo.entity_id()) ? "alive" : "dead");
    CHECK(left < 0 || ((server.alive(bo.entity_id()) || fall_may_kill) && bo.predicted().position.y < 1));
    server.end_city_battle();
    run(0.5);
}

// Bug report 264: a bot pilot hung up in its own capital ship's hangar
// comes down to the deck and gets out on foot, and one flown back into its
// hangar goes out again; for each side's hangar. (Over Mos Espa, Republic,
// Imperial and Separatist pilots hung under their hangars' roofs for up to
// 12 minutes, their gunners with them: 219's way out pressed the use button
// up there, and a pilot is let out only landed or just off the floor.)
void test_city_hangar_bots_unhang() {
    if (!space_maps()) {
        std::printf("test_city_hangar_bots_unhang: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    const auto class_named = [&](const std::string& name) -> const VehicleClass* {
        for (const VehicleClass& c : config.world_vehicles) {
            if (c.name == name) return &c;
        }
        return nullptr;
    };
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.bleed = 0;
    setup.abandon_after = 1e9;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    const std::vector<CityShip> lifted = ships;
    GameServer server{server_link, world, config, &store};
    double now = 0;
    const auto tick = [&](GameClient* c, Bot* bot) {
        server.update(now);
        if (c != nullptr && bot != nullptr) bot->update(*c, world, now);
        if (c != nullptr) c->update(now);
        now += 1.0 / 30.0;
    };
    const auto run = [&](GameClient* c, double seconds) {
        for (const double end = now + seconds; now < end;) tick(c, nullptr);
    };
    run(nullptr, 1.0);
    server.start_city_battle(setup, std::move(ships));
    run(nullptr, 1.5);
    const auto at_spot = [&](const CityVehicleSpawn& l) -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (!v.alive || v.owner != 0 || v.driver != 0 || size_t(v.vehicle) >= config.world_vehicles.size()) continue;
            if (config.world_vehicles[v.vehicle].name != l.cls) continue;
            if (std::hypot(v.position.x - l.position.x, v.position.z - l.position.z) < 1.0) return v;
        }
        return std::nullopt;
    };
    Battlefield patch;
    patch.min_x = patch.min_z = -20;
    patch.max_x = patch.max_z = 20;
    const auto grid = std::make_shared<const NavGrid>(world, patch);
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> pilots;
    uint32_t next_address = 10;
    int tried = 0;
    // A pilot of `ship`'s side in the loaner `l`, as a bot that walked up to it.
    const auto board = [&](const CityShip& ship, const CityVehicleSpawn& l) -> GameClient* {
        ++tried;
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{next_address++, 1}));
        ClientConfig cc{.server = server_at, .name = std::format("Hung {}", char('a' + tried))};
        cc.world_vehicles = config.world_vehicles;
        cc.find_battlefield = [&](const std::string& id) -> std::optional<Battlefield> {
            if (id == "space_yavin") return yavin;
            if (id == "space_kashyyyk") return kashyyyk;
            return std::nullopt;
        };
        pilots.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
        GameClient& pilot = *pilots.back();
        run(&pilot, 1.0);
        pilot.service(net::ServiceRequest::battle_side, "", ship.side, 0);
        run(&pilot, 0.5);
        pilot.request_spawn(0, city_hangar_spawn);
        run(&pilot, 0.5);
        const auto loaner = at_spot(l);
        const VehicleClass* cls = class_named(l.cls);
        CHECK(loaner.has_value() && cls != nullptr);
        if (!loaner || cls == nullptr || !server.alive(pilot.entity_id())) return nullptr;
        const Vec3 beside = vehicle_to_world(loaner->position, loaner->yaw, {cls->bounds_max.x + 0.8, 0, 0});
        MoveState s = *server.state_of(pilot.entity_id());
        s.position = {beside.x, l.position.y + 0.1, beside.z};
        s.velocity = {};
        server.set_state(pilot.entity_id(), s);
        run(&pilot, 0.5);
        GameClient::Controls in;
        in.use = true;
        pilot.set_input(in);
        run(&pilot, 1.0 / 30.0);
        pilot.set_input({});
        run(&pilot, 0.5);
        const auto state = server.state_of(pilot.entity_id());
        CHECK(state && state->vehicle >= 0);
        return state && state->vehicle >= 0 ? &pilot : nullptr;
    };
    for (const CityShip& ship : lifted) {
        if (ship.loaners.size() < 2) continue;
        const VehicleClass* cls = class_named(ship.loaners[0].cls);
        if (cls == nullptr) continue;
        // Its hangar's roof over the first loaner's spot, and the deck there.
        const CityVehicleSpawn& l = ship.loaners[0];
        const double deck = l.position.y;
        const Vec3 from{l.position.x, deck + 1.0, l.position.z};
        const auto roof = world.raycast_hit(from, from + Vec3{0, 80, 0}, blocks_vehicles);
        CHECK(roof.has_value());
        if (!roof) continue;
        const double roof_y = from.y + 80 * roof->t;

        // Hung: held up under the roof 12 s (as stuck there), then let go.
        // Down to the deck, landed and out on foot, in its own hangar.
        if (GameClient* pilot = board(ship, l)) {
            Bot bot(2000 + uint64_t(tried));
            bot.set_navigation(grid);
            const uint32_t id = pilot->entity_id();
            const Vec3 pin{l.position.x, roof_y - std::max(2.0, cls->height() + 1.0), l.position.z};
            for (const double end = now + 12; now < end;) {
                MoveState s = *server.state_of(id);
                if (s.vehicle < 0) break;
                s.position = pin;
                s.velocity = {};
                s.grounded = false;
                s.pitch = 0;
                server.set_state(id, s);
                tick(pilot, &bot);
            }
            const double start = now;
            while (now - start < 30 && server.alive(id) && server.state_of(id)->vehicle >= 0) tick(pilot, &bot);
            const MoveState s = *server.state_of(id);
            std::printf("  hung bots: side %d's %s %s after %.1f s (at %.0f %.0f %.0f, %.1f m over the deck)\n", ship.side,
                        l.cls.c_str(), s.vehicle < 0 ? "landed and got out" : "still in it", now - start, s.position.x,
                        s.position.y, s.position.z, s.position.y - deck);
            CHECK(server.alive(id));
            CHECK(s.vehicle < 0);
            CHECK(std::abs(s.position.y - deck) < 3.0);
            CHECK(ship.ship.contains(s.position));
            pilot->disconnect();
            run(nullptr, 0.5);
        }

        // Out, then flown back into its hangar (8 m over the deck, headed in):
        // out again (or, hung, down and out on foot), not left flying round
        // inside it.
        const CityVehicleSpawn& l2 = ship.loaners[1];
        const VehicleClass* cls2 = class_named(l2.cls);
        if (cls2 == nullptr) continue;
        if (GameClient* pilot = board(ship, l2)) {
            Bot bot(3000 + uint64_t(tried));
            bot.set_navigation(grid);
            const uint32_t id = pilot->entity_id();
            const auto flying = [&]() { return server.alive(id) && server.state_of(id)->vehicle >= 0; };
            const auto settled = [&](double seconds) {
                // Out of the ship's box (and kept out 2 s), or on foot.
                double out_since = -1;
                for (const double end = now + seconds; now < end;) {
                    tick(pilot, &bot);
                    if (!flying()) return true;
                    if (ship.ship.contains(server.state_of(id)->position)) {
                        out_since = -1;
                    } else if (out_since < 0) {
                        out_since = now;
                    } else if (now - out_since > 2) {
                        return true;
                    }
                }
                return false;
            };
            CHECK(settled(40) && flying());
            // Over the hangar's middle (its landing region's: open deck),
            // headed along the hull, across the way out (headed straight in,
            // a fighter met the back wall head on before it could turn).
            const Vec3 out = city_hangar_out(ship.ship, setup.center);
            const Vec3 mid = ship.ship.at;
            const double mid_deck = world.ground_at(mid.x, mid.z, mid.y, 0.0).height;
            MoveState s = *server.state_of(id);
            s.position = {mid.x, mid_deck + 8.0, mid.z};
            s.yaw = float(std::atan2(out.z, -out.x));  // (along the hull: square to the way out)
            s.pitch = 0;
            s.grounded = false;
            // (Its speed kept to a third and more: a flyer that loses more
            // than that at a stroke was stopped dead, and the server hurts it
            // for the stop; a TIE bomber's boost's worth killed it.)
            const double speed = std::max(0.35 * s.velocity.length(), cls2->min_speed);
            s.velocity = Vec3{-std::sin(double(s.yaw)), 0, -std::cos(double(s.yaw))} * speed;
            server.set_state(id, s);
            const double start = now;
            const bool done = settled(40);
            const MoveState e = *server.state_of(id);
            std::printf("  hung bots: side %d's %s flown back in: %s after %.1f s (at %.0f %.0f %.0f)\n", ship.side,
                        l2.cls.c_str(),
                        !server.alive(id) ? "died"
                        : !done           ? "still inside"
                        : e.vehicle >= 0  ? "out again"
                                          : "landed and got out",
                        now - start, e.position.x, e.position.y, e.position.z);
            CHECK(done);
            CHECK(server.alive(id));
            pilot->disconnect();
            run(nullptr, 0.5);
        }
    }
    CHECK(tried == 8);
    server.end_city_battle();
    run(nullptr, 0.5);
}

// Bug report 87: the health and ammo droids aboard a city battle's capital
// ships resupply whoever stands by them, any side's, as in a queued battle.
void test_city_ship_droids() {
    if (!space_maps()) return;
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    // A rifle with so many clips and grenades: ammunition a droid gives back.
    Loadout kit;
    kit.name = "trooper";
    WeaponDef rifle;
    rifle.ammo = 5;
    rifle.rounds_per_clip = 50;
    WeaponDef grenade;
    grenade.projectile = Projectile::grenade;
    grenade.ammo = 3;
    grenade.rounds_per_clip = 1;
    kit.weapons[primary_slot] = rifle;
    kit.weapons[secondary_slot] = grenade;
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.loadout = kit;
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    ClientConfig cc{.server = server_at, .name = "Pip"};
    cc.loadout = kit;
    GameClient pip{link, world, cc};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            pip.update(now);
        }
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    // Their droids, aboard each (Battlefront's space maps put them in the hangars).
    std::optional<PowerupStation> ammo, health;
    int ammo_side = -1;
    for (const CityShip& ship : ships) {
        int a = 0, h = 0;
        for (const PowerupStation& d : ship.powerups) {
            CHECK(ship.ship.contains(d.position + Vec3{0, 1, 0}));
            a += d.ammo > 0;
            h += d.health > 0;
            if (d.ammo > 0 && !ammo && ship.side != 3) {
                ammo = d;
                ammo_side = ship.side;
            }
            if (d.health > 0 && !health) health = d;
        }
        std::printf("  city ship %d: %zu droids (%d ammo, %d health)\n", ship.side, ship.powerups.size(), a, h);
    }
    CHECK(ammo.has_value() && health.has_value());
    if (!ammo) return;
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    // Pip fights for the Separatists; by another side's ammo droid, spent.
    pip.service(net::ServiceRequest::battle_side, "", 3, 0);
    run(0.5);
    pip.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(server.alive(pip.entity_id()));
    MoveState spent = *server.state_of(pip.entity_id());
    spent.position = ammo->position + Vec3{0.8, 0.2, 0};
    spent.velocity = {};
    spent.combat.weapons[primary_slot].reserve = 0;
    spent.combat.weapons[secondary_slot].rounds = 0;
    spent.combat.weapons[secondary_slot].reserve = 0;
    server.set_state(pip.entity_id(), spent);
    run(0.1);
    const int start = server.state_of(pip.entity_id())->combat.weapons[primary_slot].reserve;
    run(ammo->delay * 2 + 0.5);
    const MoveState* topped = server.state_of(pip.entity_id());
    CHECK(topped != nullptr);
    if (topped == nullptr) return;
    std::printf("  by side %d's ammo droid (every %.1f s): reserve %d -> %d, grenades %d\n", ammo_side, ammo->delay, start,
                topped->combat.weapons[primary_slot].reserve,
                topped->combat.weapons[secondary_slot].rounds + topped->combat.weapons[secondary_slot].reserve);
    CHECK(topped->combat.weapons[primary_slot].reserve > start);
    CHECK(topped->combat.weapons[secondary_slot].rounds + topped->combat.weapons[secondary_slot].reserve > 0);
    // Away from it: nothing more.
    MoveState away = *topped;
    away.position = ammo->position + Vec3{40, 0.2, 0};
    away.combat.weapons[primary_slot].reserve = 0;
    server.set_state(pip.entity_id(), away);
    run(ammo->delay * 2 + 0.5);
    {
        const Vec3 at = server.state_of(pip.entity_id())->position;
        bool reached = false;
        for (const CityShip& ship : server.city_ships()) {
            for (const PowerupStation& d : ship.powerups) reached = reached || (d.ammo > 0 && d.reaches(at));
        }
        if (!reached) CHECK(server.state_of(pip.entity_id())->combat.weapons[primary_slot].reserve == 0);
    }
    server.end_city_battle();
    run(0.5);
}

// Bug report 96: the doors aboard a city battle's capital ships open for
// whoever walks up to them, as a match's (they stayed shut). Every ship has
// its space map's, numbered one ship after another; one opens for someone at
// its trigger and shuts when they've gone (move_city_doors), and stops shots
// while shut, not open (city_door_hit); the server opens it for Pip.
void test_city_ship_doors() {
    if (!space_maps()) return;
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    GameServer server{server_link, world, config, &store};
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    GameClient pip{link, world, ClientConfig{.server = server_at, .name = "Pip"}};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            pip.update(now);
        }
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    size_t next = 0;
    for (const CityShip& ship : ships) {
        std::printf("  city ship %d: %zu doors, numbered from %zu\n", ship.side, ship.doors.size(), ship.first_door);
        CHECK(!ship.doors.empty());
        CHECK(ship.first_door == next);
        size_t mapped = 0;
        for (const int i : ship.ship.doors) {
            if (i < 0) continue;
            ++mapped;
            CHECK(size_t(i) >= ship.first_door && size_t(i) < ship.first_door + ship.doors.size());
        }
        CHECK(mapped == ship.doors.size());
        next += ship.doors.size();
    }
    // One alone: open in its open_time with someone at its trigger, shut again
    // once they've gone.
    const CityShip& on = ships[3];
    const size_t k = on.first_door;
    const Door door = on.doors[0];
    const Vec3 feet = door.trigger + Vec3{0, 0.1, 0};
    std::vector<float> open;
    const std::vector<Vec3> at{feet};
    for (double t = 0; t < door.open_time + 0.1; t += 1.0 / 30.0) move_city_doors(ships, open, 1.0 / 30.0, at);
    CHECK(open.size() == next);
    CHECK(k < open.size() && open[k] == 1.0f);
    // A shot through it, across its thinnest side: on through it open,
    // stopped shut.
    const auto& m = door.box.basis;
    const double half[3] = {door.box.size.x, door.box.size.y, door.box.size.z};
    const size_t thin = half[0] <= half[1] && half[0] <= half[2] ? 0 : half[1] <= half[2] ? 1 : 2;
    const Vec3 across{m[thin], m[3 + thin], m[6 + thin]};
    const Vec3 a = door.box.center - across * (half[thin] + 1.0), b = door.box.center + across * (half[thin] + 1.0);
    const std::vector<float> shut(open.size(), 0.0f);
    CHECK(city_door_hit(ships, shut, a, b).has_value());
    std::vector<float> only = shut;
    for (size_t i = 0; i < only.size(); ++i) only[i] = open[i];
    const auto through = city_door_hit(ships, only, a, b);
    std::printf("  door %zu (open in %.2f s): a shot across it shut stopped, open %s\n", k, door.open_time,
                through ? "stopped (another door)" : "on through");
    for (double t = 0; t < door.open_time + 0.1; t += 1.0 / 30.0) move_city_doors(ships, open, 1.0 / 30.0, {});
    CHECK(open[k] == 0.0f);
    // On the server: it opens for Pip standing at it, any side's, and shuts
    // once she's gone.
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    pip.service(net::ServiceRequest::battle_side, "", 1, 0);
    run(0.5);
    pip.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(server.alive(pip.entity_id()));
    const auto hold = [&](Vec3 p, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            MoveState s = *server.state_of(pip.entity_id());
            s.position = p;
            s.velocity = {};
            server.set_state(pip.entity_id(), s);
            server.update(now);
            pip.update(now);
        }
    };
    hold(feet, door.open_time + 0.5);
    const std::span<const float> served = server.city_doors();
    CHECK(served.size() == next);
    CHECK(k < served.size() && served[k] > 0.99f);
    std::printf("  on the server: door %zu %.2f open with Pip at it\n", k, k < served.size() ? served[k] : -1.0f);
    hold(feet + Vec3{0, 0, 60}, door.open_time + 0.5);
    CHECK(server.city_doors()[k] < 0.01f);
    server.end_city_battle();
    run(0.5);
    CHECK(server.city_doors().empty());
}

// Bug report 88: a side knocked out of a city battle, its capital ship blows
// up and goes. An Empire pilot sitting in her TIE on the Rebels' hangar pad
// dies with it (her ship destroyed), a Rebel aboard is sent out of the
// battle (alive, on the ground), and nothing of the ship is left: collision,
// pads, guns, systems, droids; her client has it gone too.
void test_knocked_out_ship_goes() {
    if (!space_maps()) return;
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_knocked_out_ship_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = chassis_empire_tiefighter\nName = TIE Fighter Chassis\nKind = ship_chassis\n"
             "Vehicle = imp_fly_tiefighter_sc\nFaction = empire\nRole = fighter\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    MemoryCharacterStore store;
    const CharacterRecord pilot = store.create("Ann", {0, 0, 0}, 0.0f);
    const ItemInstance chassis = store.grant_item({0, pilot.id, "chassis_empire_tiefighter"});
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    config.catalog = &catalog;
    config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    for (VehicleClass& t : load_world_turrets("game/imported_assets/vehicles")) config.world_vehicles.push_back(std::move(t));
    GameServer server{server_link, world, config, &store};
    const auto find = [&](const std::string& id) -> std::optional<Battlefield> {
        if (id == "space_yavin") return yavin;
        if (id == "space_kashyyyk") return kashyyyk;
        return std::nullopt;
    };
    net::LoopbackLink ann_link{hub, net::Endpoint{2, 1}};
    ClientConfig ac{.server = server_at, .name = "Ann"};
    ac.world_vehicles = config.world_vehicles;
    ac.find_battlefield = find;
    GameClient ann{ann_link, world, ac};
    net::LoopbackLink bo_link{hub, net::Endpoint{3, 1}};
    ClientConfig bc{.server = server_at, .name = "Bo"};
    bc.world_vehicles = config.world_vehicles;
    bc.find_battlefield = find;
    GameClient bo{bo_link, world, bc};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            ann.update(now);
            bo.update(now);
        }
    };
    run(1.0);
    ShipLoadout lo;
    lo.slot_index = 0;
    lo.name = "Ann's TIE";
    lo.chassis_id = chassis.id;
    ann.save_ship_loadout(lo);
    run(0.5);
    CityBattleSetup setup = small_setup();
    setup.tickets = 150;
    setup.area_radius = city_area_radius(500);
    setup.staging = {Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900}, Vec3{-900, 0, 0}};
    setup.ships = plan_city_ships(world, setup.center, setup.area_radius, setup.staging, space);
    std::vector<CityShip> ships = lift_city_ships(setup.ships, space);
    CHECK(ships.size() == 4);
    if (ships.size() != 4) return;
    const CapitalShip rebel = ships[0].ship;
    const size_t rebel_triangles = ships[0].collision.size();
    server.start_city_battle(setup, std::move(ships));
    run(1.5);
    const size_t all_triangles = world.battle_collision_count();
    // Ann for the Empire, Bo for the Rebellion, both from their hangars.
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);
    bo.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    ann.request_spawn(0, city_hangar_spawn);
    bo.request_spawn(0, city_hangar_spawn);
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bo.entity_id()));
    CHECK(rebel.contains(server.state_of(bo.entity_id())->position + Vec3{0, 1, 0}));
    const auto guns_of = [&](int side) {
        int k = 0;
        for (const net::VehicleState& v : server.vehicles()) k += v.alive && v.team == side && v.driver == 0;
        return k;
    };
    CHECK(guns_of(0) > 0);
    // Ann onto one of the Rebels' pads, into her TIE there.
    const ShipPad* pad = nullptr;
    for (const ShipPad& p : server.world_pads()) {
        if (p.team == 0 && !pad) pad = &p;
    }
    CHECK(pad != nullptr);
    if (pad == nullptr) return;
    {
        MoveState s = *server.state_of(ann.entity_id());
        s.position = pad->position + Vec3{0, 0.1, 0};
        s.velocity = {};
        server.set_state(ann.entity_id(), s);
    }
    run(0.5);
    ann.summon_ship(0);
    run(1.0);
    uint32_t tie = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (v.alive && v.driver == ann.entity_id()) tie = v.id;
    }
    CHECK(tie != 0 && ann.predicted().vehicle >= 0);
    const float empire_tickets = server.city_battle()->state().tickets[1];

    // The Rebellion knocked out (an admin's /citybattle out).
    CHECK(server.knock_out_city_side("rebel").find("out of reinforcements") != std::string::npos);
    run(1.0);
    CHECK(!server.city_battle()->fighting(0));
    const CityShip& gone = server.city_ships()[0];
    CHECK(gone.side == 0 && gone.gone);
    // Ann died with it, her TIE destroyed, the Empire a reinforcement down;
    // she's on the spawn screen.
    CHECK(!server.alive(ann.entity_id()));
    {
        const std::vector<net::VehicleState> left = server.vehicles();
        CHECK(std::none_of(left.begin(), left.end(), [&](const net::VehicleState& v) { return v.id == tie && v.alive; }));
    }
    CHECK(server.city_battle()->state().tickets[1] < empire_tickets);
    // Bo, of the side out, was sent out of the battle, alive, on the ground.
    const MoveState* bo_at = server.state_of(bo.entity_id());
    CHECK(server.alive(bo.entity_id()) && bo_at != nullptr && !rebel.contains(bo_at->position) && bo_at->position.y < 5);
    // Nothing of the ship left: its collision, pads, guns, systems.
    // (Solids: its triangles but the degenerate.)
    std::printf("  knocked out: battle collision %zu -> %zu solids (the Rebel ship's %zu triangles)\n", all_triangles,
                world.battle_collision_count(), rebel_triangles);
    const size_t dropped = all_triangles - world.battle_collision_count();
    CHECK(dropped <= rebel_triangles && dropped >= rebel_triangles * 99 / 100);
    CHECK(std::none_of(server.world_pads().begin(), server.world_pads().end(), [](const ShipPad& p) { return p.team == 0; }));
    CHECK(guns_of(0) == 0 && guns_of(1) > 0);
    const CityFleet* fleet = server.city_fleet();
    CHECK(fleet != nullptr && fleet->lost(0) && !fleet->lost(1));
    for (size_t i = gone.first; i < gone.first + gone.parts.size(); ++i) CHECK(!fleet->alive(i));
    // Ann's client: the ship gone, its pads too; the others stand.
    CHECK(ann.city_ships().size() == 4 && ann.city_ships()[0].gone && !ann.city_ships()[1].gone);
    CHECK(ann.hangar_plan() != nullptr &&
          std::none_of(ann.hangar_plan()->pads.begin(), ann.hangar_plan()->pads.end(), [](const ShipPad& p) { return p.team == 0; }));
    // Ann back in the fight, in her own hangar.
    for (int i = 0; i < 40 && !server.alive(ann.entity_id()); ++i) {
        ann.request_spawn(0, city_hangar_spawn);
        run(0.5);
    }
    CHECK(server.alive(ann.entity_id()));
    server.end_city_battle();
    run(0.5);
    CHECK(world.battle_collision_count() == 0);
    std::filesystem::remove_all(dir);
}

class TestNetwork : public HubNetwork {
public:
    explicit TestNetwork(net::LoopbackHub& hub) : hub_(hub) {}
    std::unique_ptr<net::Link> open_server(uint16_t& port) override {
        port = next_port_++;
        return std::make_unique<net::LoopbackLink>(hub_, net::Endpoint{1, port});
    }
    std::unique_ptr<net::Link> open_client() override {
        return std::make_unique<net::LoopbackLink>(hub_, net::Endpoint{next_client_++, 1});
    }
    net::Endpoint local(uint16_t port) const override { return {1, port}; }

private:
    net::LoopbackHub& hub_;
    uint16_t next_port_ = 100;
    uint32_t next_client_ = 1000;
};

// The hub's schedule (every half hour again, 2026-12-20, after bug report
// 63's back-to-back ones): none at start-up or on a planet without players,
// one on the next half hour with a player on (a minute's warning), the
// town's people gone for it and back after, a battle going holding the next
// slot, and none between slots once it's over. An admin's cancel ends it
// with no winner, and the next waits for its slot.
void test_hub_schedule() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    int64_t wall = 1800 * 1000 + 100;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    server_config.wall_clock = [&] { return wall; };
    GameServer server(hub_link, world, server_config, &store);
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.posts = {post_at(0, 0)};
    HubConfig config;
    config.name = "Alpha";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Rebellion", "Empire"};
    config.battlefields = {{"test_field", field, {0, 1}}};
    HubTown alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.radius = 80;
    config.towns = {alpha};
    config.looks = {"object/mobile/shared_dressed_commoner_tatooine_human_male_01.iff"};
    config.people = {HubPerson{.name = "Vendor", .look = 0, .position = {6, 0, 6}}};
    config.city_battle_interval = 1800;
    Hub hub(server, 1, world, config, network);
    double now = 0;
    std::optional<GameClient> player;
    net::LoopbackLink player_link{links, {10, 1}};
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            if (player) player->update(now);
        }
    };
    const auto wait_for_battle = [&] {
        // (Real time: the planning thread doesn't run on the test's clock.)
        for (int i = 0; i < 600 && server.city_battle() == nullptr; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            run(0.1);
        }
    };
    // At start-up: none. No players: the half hour passes with none.
    run(0.5);
    CHECK(server.city_battle() == nullptr);
    wall += 1800;
    run(0.5);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    run(0.5);
    CHECK(server.city_battle() == nullptr);
    player.emplace(player_link, world, ClientConfig{.server = {1, 1}, .name = "Pat"});
    run(1.0);
    CHECK(player->status() == GameClient::Status::connected);
    const auto sees_vendor = [&] {
        const auto remotes = player->remotes();  // (a copy: one, not two, to walk)
        return std::any_of(remotes.begin(), remotes.end(), [](const net::EntityState& r) { return r.look > 0; });
    };
    CHECK(sees_vendor());
    // The next half hour: a battle for Alpha (once its posts are worked
    // out, on a thread of their own), a minute's warning, its people gone.
    wall += 1800;
    run(0.2);
    wait_for_battle();
    CHECK(server.city_battle() && server.city_battle()->setup().town_name == "Alpha");
    if (!server.city_battle()) return;
    CHECK(server.city_battle()->setup().posts.size() == 8);
    CHECK(near(server.city_battle()->setup().warning, 60));
    CHECK(server.war_zone({0, 0, 0}) && !server.war_zone({190, 0, 190}));
    run(0.5);
    CHECK(!sees_vendor() && player->city_battle() && player->city_battle()->phase == CityPhase::forming);
    // Still going at the next half hour, and hours on: none other starts,
    // and an admin can't start one.
    const CityBattle* first = server.city_battle();
    wall += 3 * 1800;
    run(0.5);
    CHECK(server.city_battle() == first);
    CHECK(server.on_city_battle_request && server.on_city_battle_request("").starts_with("A battle is on"));
    // Over: its people come back, and no other starts till the next slot.
    const CityBattleSetup first_setup = first->setup();
    server.end_city_battle();
    run(0.5);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    run(0.5);
    CHECK(server.city_battle() == nullptr && !server.war_zone({0, 0, 0}));
    CHECK(sees_vendor() && !player->city_battle());
    wall += 1800;
    wait_for_battle();
    CHECK(server.city_battle() && server.city_battle()->setup().town_name == "Alpha");
    // An admin's cancel: ended at once with no winner (its results shown,
    // then taken down); the next not till the slot after.
    CHECK(server.cancel_city_battle().starts_with("The battle for Alpha is called off"));
    CHECK(server.city_battle() && server.city_battle()->state().phase == CityPhase::ended &&
          server.city_battle()->state().winner == -1);
    CHECK(server.cancel_city_battle().starts_with("That battle is over"));
    for (int i = 0; i < 40 && server.city_battle() != nullptr; ++i) run(1.0);
    CHECK(server.city_battle() == nullptr);
    CHECK(server.cancel_city_battle().starts_with("There's no city battle"));
    run(1.0);
    CHECK(server.city_battle() == nullptr && sees_vendor());
    // An admin starts one by name; a name that isn't a town's, none.
    CHECK(server.on_city_battle_request("nowhere").starts_with("No town"));
    CHECK(server.on_city_battle_request("alp").starts_with("A battle for Alpha"));
    CHECK(server.on_city_battle_request("").starts_with("A battle for Alpha is being set up"));
    wait_for_battle();
    CHECK(server.city_battle() && server.city_battle()->setup().town_name == "Alpha");
    // Bug report 41: every battle for a town has the same posts, where they
    // were, named the same, and the same four staging points (only which
    // side starts from which may change). Alpha's file places none: both
    // are planned at turn 0. (Random turns put the second's elsewhere.)
    const auto same_spot = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z) < 0.01; };
    for (int battle = 0; battle < 3 && server.city_battle() != nullptr; ++battle) {
        const CityBattleSetup& again = server.city_battle()->setup();
        CHECK(again.posts.size() == first_setup.posts.size());
        for (size_t i = 0; i < std::min(again.posts.size(), first_setup.posts.size()); ++i) {
            CHECK(same_spot(again.posts[i].position, first_setup.posts[i].position));
            CHECK(again.posts[i].label == first_setup.posts[i].label);
        }
        for (const Vec3& point : again.staging) {
            CHECK(std::any_of(first_setup.staging.begin(), first_setup.staging.end(),
                              [&](const Vec3& was) { return same_spot(point, was); }));
        }
        server.end_city_battle();
        run(0.5);
        CHECK(server.on_city_battle_request("alp").starts_with("A battle for Alpha"));
        wait_for_battle();
        CHECK(server.city_battle() && server.city_battle()->setup().town_name == "Alpha");
    }
}

// Part 7: player city battles at :15 and :45 (half way between the towns'),
// for a faction city with command posts while a faction city of another
// side stands on the planet. The defenders hold its posts; all four sides
// fight, the city's villagers for it (P3), out of their houses, their
// figures there hidden till it's over, and one roster bot for each other
// side (the user's: at smallest a 3v1v1v1). Won, its players earn Faction
// Points, as much reputation with their side and as much with the city.
// With nobody ever near, its defenders win uncontested after 10 minutes.
void test_hub_player_city() {
    Heightfield ground{1025, 1.0, -512, -512, std::vector<float>(1025 * 1025, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    auto book = std::make_shared<StructureBook>();
    const auto civic = [](const char* id, const char* function, double half) {
        StructureType t;
        t.id = id;
        t.name = id;
        t.kind = StructureKind::civic;
        t.template_name = "t.iff";
        t.exported = true;
        t.min_x = -half, t.max_x = half, t.min_z = -half, t.max_z = half;
        t.function = function;
        t.city_rank = 0;
        t.maintenance = 0;
        return t;
    };
    book->add(civic("civic_cityhall_tatooine", "city_hall", 6));
    StructureType post_type = civic("civic_command_post", "command_post", 0.85);
    post_type.template_name.clear();
    post_type.model = "com_bldg_controlzone";
    book->add(post_type);
    StructureType house_type = civic("house_generic_small_1", "", 4);
    house_type.kind = StructureKind::house;
    house_type.lots = 2;
    book->add(house_type);
    const auto put = [&](const char* type, Vec3 at, uint64_t owner, const std::string& villager = {}) {
        StructureRecord r;
        r.planet = "tatooine";
        r.type = type;
        r.placed.type = book->index_of(type);
        r.placed.placement.position = at;
        r.placed.owner = owner;
        r.placed.owner_name = "Mayor";
        r.placed.villager = villager;
        return store.structures()->create_structure(r).placed.id;
    };
    // Two of the Empire's roster bots live in Dune Rest.
    const std::vector<BotProfileEntry> stock = build_stock_bot_roster();
    const std::vector<const BotProfileEntry*> imperials = roster_for_faction(stock, "empire");
    CHECK(imperials.size() >= 2);
    if (imperials.size() < 2) return;
    const std::string vil_a = imperials[0]->name, vil_b = imperials[1]->name;
    const auto found = [&](const char* name, const char* faction, uint64_t hall, Vec3 at, uint64_t mayor) {
        City c;
        c.planet = "tatooine";
        c.name = name;
        c.faction = faction;
        c.hall = hall;
        c.center = at;
        c.mayor = mayor;
        c.rank = 1;
        return store.structures()->create_city(c).id;
    };
    // Dune Rest (the Empire's) with two posts; Echo (the Rebellion's) with
    // none; Haven, a sanctuary, whose post never counts.
    const uint64_t dune_hall = put("civic_cityhall_tatooine", {-250, 0, 0}, 7);
    put("civic_command_post", {-250, 0, 40}, 7);
    put("civic_command_post", {-210, 0, 0}, 7);
    put("house_generic_small_1", {-280, 0, -30}, 7, vil_a);
    put("house_generic_small_1", {-220, 0, -40}, 7, vil_b);
    const uint64_t echo_hall = put("civic_cityhall_tatooine", {250, 0, 0}, 8);
    const uint64_t haven_hall = put("civic_cityhall_tatooine", {0, 0, 400}, 9);
    put("civic_command_post", {20, 0, 400}, 9);
    const uint64_t dune = found("Dune Rest", "empire", dune_hall, {-250, 0, 0}, 7);
    found("Echo", "rebellion", echo_hall, {250, 0, 0}, 8);
    found("Haven", "sanctuary", haven_hall, {0, 0, 400}, 9);

    int64_t wall = 1800 * 1000 + 100;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    server_config.planet = "tatooine";
    server_config.wall_clock = [&] { return wall; };
    GameServer server(hub_link, world, server_config, &store);
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.posts = {post_at(0, 0)};
    HubConfig config;
    config.name = "Alpha";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Rebellion", "Empire"};
    config.battlefields = {{"test_field", field, {0, 1}}};
    HubTown alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.radius = 80;
    alpha.center = {0, 0, 0};
    config.towns = {alpha};
    config.city_battle_interval = 1800;
    Hub hub(server, 1, world, config, network);
    server.set_structure_book(book);
    CHECK(server.cities().size() == 3);
    {
        const auto sites = server.player_city_battle_sites();
        CHECK(sites.size() == 2);
        if (sites.size() == 2) {
            CHECK(sites[0].city == dune && sites[0].side == 1 && sites[0].posts.size() == 2);
            CHECK(sites[1].name == "Echo" && sites[1].side == 0 && sites[1].posts.empty());
        }
    }
    double now = 0;
    std::optional<GameClient> player;
    net::LoopbackLink player_link{links, {10, 1}};
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            if (player) player->update(now);
        }
    };
    run(0.5);
    player.emplace(player_link, world, ClientConfig{.server = {1, 1}, .name = "Pat"});
    run(1.0);
    CHECK(player->status() == GameClient::Status::connected);
    CHECK(server.city_battle() == nullptr);
    // On the map: Dune Rest's, at :15, before Alpha's at :30.
    run(5.0);
    {
        const auto next = player->next_city_battle();
        CHECK(next && next->town == "Dune Rest" && next->starts_in >= 790 && next->starts_in <= 800);
        CHECK(next && near(next->center.x, -250));
    }
    // :15: Dune Rest's battle, at once (its posts are its command posts).
    wall += 900;
    run(0.5);
    const CityBattle* battle = server.city_battle();
    CHECK(battle != nullptr);
    if (battle == nullptr) return;
    {
        const CityBattleSetup& s = battle->setup();
        CHECK(s.city == dune && s.town_name == "Dune Rest" && s.defender == 1);
        CHECK(s.taking_part[0] && s.taking_part[1] && s.taking_part[2] && s.taking_part[3]);
        CHECK(s.posts.size() == 2 && near(s.tickets, player_city_tickets) &&
              near(s.uncontested_after, player_city_uncontested_after));
        CHECK(near(s.area_radius, player_city_area_radius(server.city_rules().radius(1))));
        if (s.posts.size() == 2) CHECK(s.posts[0].label == "Dune Rest North" && s.posts[1].label == "Dune Rest West");
        CHECK(near(s.staging[1].x, -250) && near(s.staging[1].z, 0));
        CHECK(std::hypot(s.staging[0].x + 250, s.staging[0].z) > s.area_radius - 20);
        const CityBattleState& st = battle->state();
        CHECK(st.tickets[0] == 100 && st.tickets[1] == 100 && st.tickets[2] == 100 && st.tickets[3] == 100);
        CHECK(st.posts.size() == 2 && st.posts[0].owner == 1 && st.posts[1].owner == 1);
    }
    // Then, on the map, Alpha's at :30.
    run(5.0);
    {
        const auto next = player->next_city_battle();
        CHECK(next && next->town == "Alpha" && next->starts_in >= 790 && next->starts_in <= 800);
    }
    // :30: the town's slot passes with it still on; an admin can't start another.
    wall += 900;
    run(0.5);
    CHECK(server.city_battle() == battle && battle->setup().city == dune);
    CHECK(server.on_city_battle_request("city").starts_with("A battle is on"));
    // Its villagers stand in their houses till it's live.
    run(1.0);
    CHECK(player->structures().villagers.size() == 2);
    // Live: Pat comes in and fights for the Empire.
    run(61.0);
    CHECK(battle->state().phase == CityPhase::live);
    {
        MoveState st = *server.state_of(player->entity_id());
        st.position = {-250, 0, -60};
        server.set_state(player->entity_id(), st);
    }
    run(1.0);
    player->service(net::ServiceRequest::battle_side, "", 1, 0);
    run(0.5);
    player->request_spawn(0, 0);  // (at the city's own post)
    run(3.0);
    // The villagers fight for it (Pat near), out of their houses; one
    // roster bot came for each other side.
    {
        const auto& f = battle->state().fighters;
        CHECK(f[1] == 3 && f[0] == 1 && f[2] == 1 && f[3] == 1);
    }
    CHECK(player->structures().villagers.empty());
    {
        // Each comes in just outside its own house, toward the city's middle.
        const auto defenders = server.city_defenders(dune);
        CHECK(defenders.size() == 2);
        for (const GameServer::CityDefender& d : defenders) {
            CHECK(d.bot != nullptr && (d.name == vil_a || d.name == vil_b));
            const Vec3 house = d.name == vil_a ? Vec3{-280, 0, -30} : Vec3{-220, 0, -40};
            const double out = std::hypot(d.home.x - house.x, d.home.z - house.z);
            CHECK(out > 6 && out < 12);
            CHECK(std::hypot(d.home.x + 250, d.home.z) < std::hypot(house.x + 250, house.z));
        }
    }
    // Two minutes and more of fighting alive (back in each time they fall:
    // the attackers' bots kill Pat now and then, more on some machines),
    // then the other three out: the Empire wins it, and Pat earns 500,
    // with the Empire and with Dune Rest.
    for (int i = 0; i < 600 && server.city_fought_seconds(player->entity_id()) < 125; ++i) {
        player->request_spawn(0, 0);
        run(1.0);
    }
    CHECK(server.city_fought_seconds(player->entity_id()) >= 125);
    CHECK(battle->state().phase == CityPhase::live && !battle->uncontested());
    for (const char* side : {"rebellion", "republic", "separatists"}) (void)server.knock_out_city_side(side);
    CHECK(battle->state().phase == CityPhase::ended && battle->state().winner == 1 && !battle->uncontested());
    run(0.5);
    CHECK(player->reputation().contains(city_reputation_key(dune)) &&
          player->reputation().at(city_reputation_key(dune)) == 500);
    CHECK(player->reputation().contains("empire") && player->reputation().at("empire") >= 500);
    // Over and taken down; an admin's, by name (the one city it can be).
    for (int i = 0; i < 30 && server.city_battle() != nullptr; ++i) run(1.0);
    CHECK(server.city_battle() == nullptr);
    run(1.0);
    CHECK(player->structures().villagers.size() == 2);  // (home again)
    CHECK(server.on_city_battle_request("city nowhere").starts_with("No player city here called nowhere"));
    CHECK(server.on_city_battle_request("city echo").starts_with("No player city here called echo"));
    // Pat gone this time: nobody near, no bots; ten minutes live, and the
    // Empire keeps it uncontested. (A bot counts anyone within 800 m of the
    // area near: farther than this little map reaches.)
    player->disconnect();
    player.reset();
    run(2.0);
    CHECK(server.on_city_battle_request("city dune").starts_with("A battle for Dune Rest"));
    CHECK(server.city_battle() && server.city_battle()->setup().city == dune);
    if (server.city_battle() == nullptr) return;
    battle = server.city_battle();
    run(61.0 + 600.0);
    CHECK(battle->state().phase == CityPhase::ended && battle->state().winner == 1 && battle->uncontested());
    CHECK(battle->state().fighters[0] == 0 && battle->state().fighters[1] == 0);
}

// Bug report 24: the next slot's town picked ahead and sent for the map;
// the slot's battle is for it, and the one after for another, a half hour
// on.
void test_hub_next_battle() {
    Heightfield ground{1201, 1.0, -600, -600, std::vector<float>(1201 * 1201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    int64_t wall = 1800 * 1000 + 100;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {550, 0, -550};  // (over 500 m from either area: no bots)
    server_config.wall_clock = [&] { return wall; };
    GameServer server(hub_link, world, server_config, &store);
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.posts = {post_at(0, 0)};
    HubConfig config;
    config.name = "Alpha";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Rebellion", "Empire"};
    config.battlefields = {{"test_field", field, {0, 1}}};
    HubTown alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.radius = 60;
    alpha.center = {-150, 0, -150};
    HubTown beta = alpha;
    beta.id = "beta";
    beta.name = "Beta";
    beta.center = {150, 0, 150};
    config.towns = {alpha, beta};
    config.city_battle_interval = 1800;
    Hub hub(server, 1, world, config, network);
    double now = 0;
    std::optional<GameClient> player;
    net::LoopbackLink player_link{links, {10, 1}};
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            if (player) player->update(now);
        }
    };
    player.emplace(player_link, world, ClientConfig{.server = {1, 1}, .name = "Pat"});
    run(6.0);  // (sent every 5 s)
    CHECK(player->status() == GameClient::Status::connected);
    CHECK(server.city_battle() == nullptr);
    const auto first = player->next_city_battle();
    CHECK(first && (first->town == "Alpha" || first->town == "Beta"));
    if (!first) return;
    const bool is_alpha = first->town == "Alpha";
    CHECK(near(first->center.x, is_alpha ? -150 : 150) && first->area_radius >= 200);
    CHECK(first->starts_in >= 1690 && first->starts_in <= 1700);  // (to the next half hour)
    // The half hour: its battle is there, and the next is elsewhere, in a half hour.
    wall += 1700;
    for (int i = 0; i < 600 && server.city_battle() == nullptr; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        run(0.1);
    }
    CHECK(server.city_battle() && server.city_battle()->setup().town_name == first->town);
    run(0.5);
    const auto second = player->next_city_battle();
    CHECK(second && second->town == (is_alpha ? "Beta" : "Alpha"));
    CHECK(second && second->starts_in >= 1790 && second->starts_in <= 1800);
}

// C4, the bots: eight a side join once a battle's live with a player near,
// with no characters, fight over its posts, and leave two minutes after the
// last player goes.
void test_hub_bots() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    int64_t wall = 1800 * 1000 + 100;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    server_config.wall_clock = [&] { return wall; };
    for (const std::string_view name : world_ground_classes) {  // the posts' vehicles (Part 4)
        VehicleClass v;
        v.name = std::string(name);
        v.label = std::string(name);
        v.max_health = 300;
        v.altitude = 0.8;
        v.bounds_min = {-0.6, 0, -1.6};
        v.bounds_max = {0.6, 1.2, 1.6};
        server_config.world_vehicles.push_back(v);
    }
    for (const char* name : {"all_fly_xwing_sc", "imp_fly_tiefighter_sc", "rep_fly_arc170fighter_sc",
                             "cis_fly_droidfighter_sc"}) {  // each side's ship (Part 5)
        VehicleClass v;
        v.name = name;
        v.label = name;
        v.kind = VehicleKind::flyer;
        v.max_health = 600;
        v.bounds_min = {-4, -1, -5};
        v.bounds_max = {4, 2, 5};
        server_config.world_vehicles.push_back(v);
    }
    GameServer server(hub_link, world, server_config, &store);
    HubConfig config;
    config.name = "Alpha";
    HubTown alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.radius = 80;
    config.towns = {alpha};
    config.vendors = {{"Alpha Starport", "starport", {0, 0, 150}, 2, ""}};  // its pads, 150 m out
    Hub hub(server, 1, world, config, network);
    double now = 0;
    std::optional<GameClient> player;
    net::LoopbackLink player_link{links, {10, 1}};
    bool bot_drove = false;  // a bot at a post's vehicle's controls, ever
    bool bot_flew = false;   // ...at its side's ship's, from the starport's pads
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            if (player) player->update(now);
            for (const net::VehicleState& v : server.vehicles()) {
                if (v.driver == 0 || (player && v.driver == player->entity_id())) continue;
                (server.world_vehicle_classes()[v.vehicle].kind == VehicleKind::flyer ? bot_flew : bot_drove) = true;
            }
        }
    };
    player.emplace(player_link, world, ClientConfig{.server = {1, 1}, .name = "Pat"});
    run(1.0);
    CHECK(player->status() == GameClient::Status::connected);
    CHECK(server.on_city_battle_request("alpha").starts_with("A battle for Alpha"));
    for (int i = 0; i < 600 && server.city_battle() == nullptr; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        run(0.1);
    }
    CHECK(server.city_battle() != nullptr);
    if (server.city_battle() == nullptr) return;
    CHECK(!server.city_battle()->state().posts.empty());
    const auto fighters = [&] {
        int n = 0;
        for (const uint16_t f : server.city_battle()->state().fighters) n += f;
        return n;
    };
    // Forming: no bots yet, but their ground worked out for them, on
    // threads of its own: each staging point's route to each post (in a
    // real town, the minute's warning is about what that takes).
    CHECK(hub.city_warmup() != nullptr);
    if (hub.city_warmup() == nullptr) return;
    for (int i = 0; i < 3000 && !hub.city_warmup()->done(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(server.city_battle()->state().phase == CityPhase::forming);
    CHECK(hub.city_warmup()->done());
    CHECK(hub.city_warmup()->routes_done() ==
          server.city_battle()->setup().staging.size() * server.city_battle()->setup().posts.size());
    run(5);
    CHECK(fighters() == 0);
    // Live: eight a side, fighting (Pat on a side too, picked for them).
    run(60);
    CHECK(server.city_battle()->state().phase == CityPhase::live);
    run(5);
    CHECK(fighters() >= 4 * 8);
    for (const uint16_t f : server.city_battle()->state().fighters) CHECK(f >= 8);
    CHECK(store.find_by_name(std::format("{} 1", pvp_side_name(0))) == std::nullopt);  // no characters
    // They go for the posts: some taken within a minute.
    run(60);
    const auto& posts = server.city_battle()->state().posts;
    CHECK(std::any_of(posts.begin(), posts.end(), [](const CityPostState& p) { return p.owner >= 0; }));
    // Pat gone: the bots stay two minutes, then leave.
    player.reset();
    run(60);
    CHECK(fighters() >= 8);
    run(75);
    CHECK(server.city_battle() != nullptr && fighters() == 0);
    // Taken posts' vehicles, bots driving them, and pilots flying from the
    // starport (Parts 4 and 5).
    CHECK(!server.world_pads().empty());
    CHECK(bot_drove);
    CHECK(bot_flew);
}

// Bug report 332 (the owner, 2026-12-28: "got kicked back to main menu at
// the end of city battle for some reason"): as Mos Espa's battle was won,
// letting its 32 bots go held up the loop every planet shares 8.3 s (their
// thread, their route planner's threads finishing the routes they were on,
// their grids), and every client there gave up meanwhile. On real sockets,
// as the live server's: the bots on a thread of their own, and taken down
// on one when the battle ends, no pass of the server's loop over 200 ms
// from its ending to the town's people back; the player still connected
// all through, and the bots gone from the server.
void test_hub_battle_end_no_stall() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    UdpHubNetwork network;
    uint16_t port = 0;
    const std::unique_ptr<net::Link> server_link = network.open_server(port);
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    for (const std::string_view name : world_ground_classes) {  // the posts' vehicles (Part 4)
        VehicleClass v;
        v.name = std::string(name);
        v.label = std::string(name);
        v.max_health = 300;
        v.altitude = 0.8;
        v.bounds_min = {-0.6, 0, -1.6};
        v.bounds_max = {0.6, 1.2, 1.6};
        server_config.world_vehicles.push_back(v);
    }
    GameServer server(*server_link, world, server_config, &store);
    std::vector<std::string> said;
    server.log = [&](const std::string& line) { said.push_back(line); };
    HubConfig config;
    config.name = "Alpha";
    config.city_battle_warning = 3;
    HubTown alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.radius = 80;
    config.towns = {alpha};
    Hub hub(server, port, world, config, network);
    hub.log = [&](const std::string& line) { said.push_back(line); };
    const std::unique_ptr<net::Link> player_link = network.open_client();
    GameClient player(*player_link, world, ClientConfig{.server = network.local(port), .name = "Pat"});
    using clock = std::chrono::steady_clock;
    const auto began = clock::now();
    const auto seconds = [&] { return std::chrono::duration<double>(clock::now() - began).count(); };
    double worst = 0;  // the longest pass of the server and the hub
    bool dropped = false;
    const auto run = [&](double most, const std::function<bool()>& done) {
        for (const double end = seconds() + most; seconds() < end && !(done && done());) {
            const double now = seconds();
            server.update(now);
            hub.update(now);
            worst = std::max(worst, seconds() - now);
            player.update(seconds());
            dropped = dropped || player.status() != GameClient::Status::connected;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    run(2, [&] { return player.status() == GameClient::Status::connected && player.spawned(); });
    CHECK(player.status() == GameClient::Status::connected);
    dropped = false;
    CHECK(server.on_city_battle_request("alpha").starts_with("A battle for Alpha"));
    run(30, [&] { return server.city_battle() != nullptr; });
    CHECK(server.city_battle() != nullptr);
    if (server.city_battle() == nullptr) return;
    const auto fighters = [&] {
        int n = 0;
        for (const uint16_t f : server.city_battle()->state().fighters) n += f;
        return n;
    };
    // Live in 3 s, its bots in (eight a side), then a while of fighting.
    run(30, [&] { return server.city_battle()->state().phase == CityPhase::live && fighters() >= 4 * 8; });
    CHECK(server.city_battle()->state().phase == CityPhase::live);
    CHECK(fighters() >= 4 * 8);
    CHECK(server.client_count() > 30);
    run(8, {});
    // Ended (an admin's cancel ends it as a win does: no longer live, its
    // bots go at once), then its result shown 20 s, then over.
    worst = 0;
    CHECK(server.cancel_city_battle().starts_with("The battle for Alpha"));
    const double ended = seconds();
    // Let go in the next pass, and taken down apart from it (here, on flat
    // ground, in some 50 ms; in a real town, with routes being worked out
    // across it, seconds).
    server.update(seconds());
    hub.update(seconds());
    CHECK(std::count(said.begin(), said.end(), std::string("city battle: bots gone, the battle over")) == 1);
    CHECK(hub.city_bots_leaving() == 1);
    double taken_down = -1;  // seconds from its end until its bots were all taken down
    run(40, [&] {
        if (taken_down < 0 && hub.city_bots_leaving() == 0 &&
            std::any_of(said.begin(), said.end(), [](const std::string& s) { return s.starts_with("city battle: bots gone"); })) {
            taken_down = seconds() - ended;
        }
        return server.city_battle() == nullptr;
    });
    std::printf("battle end: worst pass %.0f ms, bots taken down in %.0f ms (apart)\n", 1000 * worst, 1000 * taken_down);
    CHECK(server.city_battle() == nullptr);
    CHECK(worst < 0.2);
    CHECK(taken_down >= 0 && hub.city_bots_leaving() == 0);
    CHECK(!dropped && player.status() == GameClient::Status::connected);
    CHECK(server.client_count() == 1);  // Pat alone: every bot gone
    // Why they went, said as it was (not "no players near", with Pat there).
    CHECK(std::count(said.begin(), said.end(), std::string("city battle: bots gone, the battle over")) == 1);
    CHECK(std::none_of(said.begin(), said.end(), [](const std::string& s) { return s.ends_with("no players near"); }));
    // Each said goodbye as it went, none timed out.
    const auto count = [&](std::string_view end) {
        return std::count_if(said.begin(), said.end(), [&](const std::string& s) { return s.ends_with(end); });
    };
    std::printf("battle end: %d bot(s) left, %d timed out\n", int(count(") left")), int(count(") timed out")));
    CHECK(count(") timed out") == 0);
}

// A big town's battle on a hub (Part 6): its four capital ships placed and
// lifted with its posts, in the world while it runs; bot pilots come back
// in their side's hangar and take off from its pads.
void test_hub_city_ships() {
    if (!space_maps()) return;
    constexpr int n = 801;
    Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    int64_t wall = 1800 * 1000 + 100;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    server_config.wall_clock = [&] { return wall; };
    // The world's ships, with their guns (C9 step 3: their pilots fire on ships' systems).
    server_config.world_vehicles = load_world_ships("game/imported_assets/vehicles");
    CHECK(server_config.world_vehicles.size() == world_ship_classes.size());
    GameServer server(hub_link, world, server_config, &store);
    HubConfig config;
    config.name = "Bigtown";
    HubTown town;
    town.id = "bigtown";
    town.name = "Bigtown";
    town.radius = city_ship_town;
    config.towns = {town};
    for (const char* id : {"space_yavin", "space_kashyyyk"}) {
        HubBattlefield bf;
        bf.id = id;
        bf.path = std::filesystem::path("game/battlefields") / (std::string(id) + ".ini");
        bf.field = load_battlefield(bf.path);
        config.battlefields.push_back(std::move(bf));
    }
    Hub hub(server, 1, world, config, network);
    double now = 0;
    std::optional<GameClient> player;
    net::LoopbackLink player_link{links, {10, 1}};
    bool aboard = false;     // a bot alive in its side's hangar, ever
    bool took_off = false;   // a bot at a ship's controls in a hangar
    bool came_down = false;  // ...and that ship over the town later
    bool generator_hurt = false;  // C9: a ship's shield generator hurt (bot boarders)
    bool boarded = false;         // ...a bot on foot aboard another side's ship
    std::set<uint32_t> launched;
    const auto in_ship = [&](Vec3 p) {
        return std::any_of(server.city_ships().begin(), server.city_ships().end(),
                           [&](const CityShip& s) { return s.ship.contains(p); });
    };
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            if (player) player->update(now);
            if (server.city_ships().empty()) continue;
            if (const CityFleet* f = server.city_fleet(); f != nullptr && !generator_hurt) {
                for (const ShieldLink& link : f->field().shield_links) {
                    const size_t c = size_t(link.controller);
                    generator_hurt = generator_hurt || f->health()[c] < f->field().destructibles[c].max_health;
                }
            }
            for (const net::VehicleState& v : server.vehicles()) {
                if (v.driver == 0 || (player && v.driver == player->entity_id())) continue;
                if (in_ship(v.position)) {
                    took_off = true;
                    launched.insert(v.id);
                } else if (launched.contains(v.id) && server.city_battle() && server.city_battle()->setup().in_area(v.position)) {
                    came_down = true;
                }
            }
        }
        for (const uint32_t id : server.entities()) {
            const MoveState* s = server.state_of(id);
            if (s == nullptr || (player && id == player->entity_id()) || s->vehicle >= 0) continue;
            for (const CityShip& ship : server.city_ships()) {
                if (!ship.ship.contains(s->position)) continue;
                aboard = true;
                const PvpFlag* flag = server.pvp_flag_of(id);
                boarded = boarded || (flag != nullptr && flag->side != ship.side);
            }
        }
    };
    player.emplace(player_link, world, ClientConfig{.server = {1, 1}, .name = "Pat"});
    run(1.0);
    CHECK(server.on_city_battle_request("bigtown").starts_with("A battle for Bigtown"));
    for (int i = 0; i < 1200 && server.city_battle() == nullptr; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        run(0.1);
    }
    CHECK(server.city_battle() != nullptr);
    if (server.city_battle() == nullptr) return;
    CHECK(server.city_ships().size() == 4 && server.city_battle()->state().ships.size() == 4);
    CHECK(world.battle_collision_count() > 0);
    run(1.0);
    CHECK(player->city_ships().empty());  // (Pat's client finds no battlefields: none lifted, none drawn)
    // (A few pilots a side: four in ten boarders, three strikers; which ones, by chance.)
    for (int i = 0; i < 48 && !(aboard && took_off && came_down && boarded && generator_hurt); ++i) run(10);
    std::printf("  hub city ships: a bot in a hangar %d, took off from one %d, over the town after %d, boarded another side's %d, "
                "a shield generator hurt %d (%.0f s)\n",
                int(aboard), int(took_off), int(came_down), int(boarded), int(generator_hurt), now);
    CHECK(boarded);
    CHECK(generator_hurt);
    CHECK(aboard);
    CHECK(took_off);
    CHECK(came_down);
    // C9 step 3: the other ships' shield generators gone (Pat's doing, for
    // the Republic): bot pilots go for their outside systems.
    player->service(net::ServiceRequest::battle_side, "", 2, 0);
    run(0.5);
    const CityFleet* fleet = server.city_fleet();
    CHECK(fleet != nullptr);
    if (fleet == nullptr) return;
    for (int round = 0; round < 5; ++round) {
        for (const ShieldLink& link : fleet->field().shield_links) {
            if (fleet->side_of(size_t(link.controller)) != 2) server.city_part_hit(size_t(link.controller), 1e9, player->entity_id());
        }
    }
    std::vector<size_t> outside;  // the systems under those shields, now uncovered, still standing
    for (const ShieldLink& link : fleet->field().shield_links) {
        if (fleet->side_of(size_t(link.controller)) == 2) continue;
        for (const int t : link.targets) {
            if (t >= 0 && fleet->alive(size_t(t)) && !fleet->shielded(size_t(t))) outside.push_back(size_t(t));
        }
    }
    std::printf("  hub city ships: ships lost %d%d%d%d, %zu outside systems uncovered\n", int(fleet->lost(0)), int(fleet->lost(1)),
                int(fleet->lost(2)), int(fleet->lost(3)), outside.size());
    CHECK(!outside.empty());
    const std::vector<float> before(fleet->health().begin(), fleet->health().end());
    const auto hurt = [&] {
        return std::any_of(outside.begin(), outside.end(), [&](size_t i) { return fleet->health()[i] < before[i]; });
    };
    double waited = 0;
    for (; waited < 300 && !hurt(); waited += 10) run(10);
    std::printf("  hub city ships: their outside systems hurt by bot pilots %d (after %.0f s)\n", int(hurt()), waited);
    CHECK(hurt());
    server.end_city_battle();
    run(0.5);
    CHECK(world.battle_collision_count() == 0 && server.world_pads().empty());
}

}  // namespace

// The starports' landing pads (Part 3): a town's file places its own
// (LandingPad = x z yaw large|small, Galaxies), and a starport in it gets
// those; one in a town that places none gets the hub's plan.
void test_hub_landing_pads() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_landing_pads_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "items");
    {
        // (A hub needs a battlefield.)
        std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
        std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
        std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                       "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                       "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                       "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                       "[post]\nPosition = 50 0\nOwner = Rebellion\n";
        std::ofstream f(dir / "alpha.ini");
        f << "[hub]\nName = Alpha\nCenter = 100 -100\nRadius = 60\nBattlefield = fields/dunes.ini\n"
             "LandingPad = 120 -90 90 large\nLandingPad = 80.5 -120 180 small\n"
             "Town = beta.ini\n[recruiter]\nPosition = 100 -80\n";
        std::ofstream b(dir / "beta.ini");
        b << "[town]\nName = Beta\nCenter = -100 100\nRadius = 60\n";
        std::ofstream bad(dir / "bad.ini");
        bad << "[hub]\nName = Bad\nBattlefield = fields/dunes.ini\nLandingPad = 1 2 3 huge\n[recruiter]\nPosition = 0 0\n";
    }
    HubConfig config = load_hub(dir / "alpha.ini");
    CHECK(config.towns.size() == 2);
    if (config.towns.size() != 2) return;
    const HubTown& alpha = config.towns[0];
    CHECK(alpha.landing_pads.size() == 2 && config.towns[1].landing_pads.empty());
    if (alpha.landing_pads.size() == 2) {
        // Galaxies to game: x negated, yaw pi minus its radians.
        CHECK(std::abs(alpha.landing_pads[0].position.x + 120) < 1e-9 && std::abs(alpha.landing_pads[0].position.z + 90) < 1e-9);
        CHECK(std::abs(alpha.landing_pads[0].yaw - std::numbers::pi / 2) < 1e-9 && alpha.landing_pads[0].large);
        CHECK(std::abs(alpha.landing_pads[1].position.x + 80.5) < 1e-9 && std::abs(alpha.landing_pads[1].yaw) < 1e-9);
        CHECK(!alpha.landing_pads[1].large);
    }
    bool refused = false;
    try {
        (void)load_hub(dir / "bad.ini");
    } catch (const std::exception&) {
        refused = true;
    }
    CHECK(refused);

    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    const auto ship = [](const char* name, double half_width, double half_length) {
        VehicleClass v;
        v.name = name;
        v.label = name;
        v.kind = VehicleKind::flyer;
        v.max_health = 1000;
        v.bounds_min = {-half_width, -1, -half_length};
        v.bounds_max = {half_width, 2, half_length};
        return v;
    };
    server_config.world_vehicles = {ship("all_fly_xwing_sc", 5, 8), ship("all_fly_gunship_sc", 10, 12)};
    GameServer server(hub_link, world, server_config, &store);
    // A starport in each town (its terminals' middle; Galaxies x negated).
    config.vendors = {{"Alpha Starport", "starport", {-100, 0, -95}, 2, ""},
                      {"Alpha Starport", "starport", {-100, 0, -105}, 2, ""},
                      {"Beta Starport", "starport", {100, 0, 100}, 2, ""}};
    Hub hub(server, 1, world, config, network);
    const auto pads = server.world_pads();
    CHECK(pads.size() == 6);  // Alpha's two, Beta's four planned
    double large_hw = 0, large_hl = 0, small_hw = 0, small_hl = 0;
    starport_pad_size(server_config.world_vehicles, true, large_hw, large_hl);
    starport_pad_size(server_config.world_vehicles, false, small_hw, small_hl);
    int alphas = 0, betas = 0;
    for (const ShipPad& p : pads) {
        if (std::hypot(p.position.x + 100, p.position.z + 100) < 60) {
            ++alphas;
            const bool large = std::abs(p.position.x + 120) < 1e-6;
            CHECK(std::abs(p.half_width - (large ? large_hw : small_hw)) < 1e-9);
            CHECK(std::abs(p.half_length - (large ? large_hl : small_hl)) < 1e-9);
            CHECK(std::abs(p.position.y) < 0.01);  // on the ground
        } else {
            ++betas;
            CHECK(std::hypot(p.position.x - 100, p.position.z - 100) >= 39);
        }
        CHECK(p.team == -1);
    }
    CHECK(alphas == 2 && betas == 4);
    std::filesystem::remove_all(dir);
}

// Every town holds city battles, so each gets on the shuttle network: a
// town with no travel terminal (Wayfar) gets a civic shuttleport, on open
// ground nearest its middle (clear of its people), or where its file says
// (Shuttleport = x z quarter); a town with one gets none. Each is a town's
// own structure (public, never saved or packed up) with its travel terminal
// among the towns' services, named for the town.
void test_hub_shuttleports() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_shuttleports_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "items");
    {
        std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
        std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
        std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                       "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                       "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                       "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                       "[post]\nPosition = 50 0\nOwner = Rebellion\n";
        std::ofstream(dir / "alpha.ini") << "[hub]\nName = Alpha\nCenter = 100 -100\nRadius = 60\nBattlefield = fields/dunes.ini\n"
                                            "Town = beta.ini\nTown = gamma.ini\n[recruiter]\nPosition = 100 -80\n";
        std::ofstream(dir / "beta.ini") << "[town]\nName = Beta\nCenter = -100 100\nRadius = 60\n";
        std::ofstream(dir / "gamma.ini") << "[town]\nName = Gamma\nCenter = 100 100\nRadius = 60\nShuttleport = 110 95 1\n";
    }
    HubConfig config = load_hub(dir / "alpha.ini");
    CHECK(config.towns.size() == 3);
    if (config.towns.size() != 3) return;
    CHECK(!config.towns[1].shuttleport && config.towns[2].shuttleport && config.towns[2].shuttleport->quarter == 1);
    auto book = std::make_shared<StructureBook>();
    StructureType port;
    port.id = "civic_shuttleport_corellia";
    port.name = "Corellia Shuttleport";
    port.kind = StructureKind::civic;
    port.template_name = "t.iff";
    port.exported = true;
    port.min_x = -8, port.max_x = 8, port.min_z = -10, port.max_z = 10;
    port.function = "shuttleport";
    port.arrival = Vec3{7, 0, -6};  // off its (walled) pad
    book->add(port);
    config.structures = book;
    // Alpha has a shuttleport already (Galaxies x negated).
    config.vendors = {{"Alpha Shuttleport", "travel", {-100, 0, -100}, 4, "Alpha"}};
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    GameServer server(hub_link, world, ServerConfig{}, &store);
    Hub hub(server, 1, world, config, network);
    int ports = 0;
    for (const PlacedStructure& s : server.structures()) {
        CHECK(s.town && s.is_public && s.owner == 0);
        ++ports;
    }
    CHECK(ports == 2);  // Beta's and Gamma's
    const auto vendor = [&](const std::string& name) -> const net::Vendor* {
        for (const net::Vendor& v : server.vendors()) {
            if (v.name == name) return &v;
        }
        return nullptr;
    };
    const net::Vendor* beta = vendor("Beta Shuttleport");
    const net::Vendor* gamma = vendor("Gamma Shuttleport");
    CHECK(beta && gamma && !vendor("Alpha Shuttleport 2"));
    if (beta && gamma) {
        CHECK(beta->kind == "travel" && beta->detail == "Beta" && gamma->detail == "Gamma");
        CHECK(std::hypot(beta->position.x - 100, beta->position.z - 100) < 60);    // in Beta (game x negated)
        CHECK(std::hypot(gamma->position.x + 110, gamma->position.z - 95) < 15);  // by where Gamma's file put it
        // A shuttle sets travellers down at its Arrival, not its middle (the
        // terminal, on the pad Galaxies walls round): Gamma's turned a quarter.
        for (const PlacedStructure& s : server.structures()) {
            if (std::hypot(s.placement.position.x + 110, s.placement.position.z - 95) > 1) continue;
            const Vec3 want = place_point(s.placement, *port.arrival);
            const Vec3 down = server.travel_set_down(*gamma, MoveParams{}, 0);
            CHECK(std::hypot(down.x - want.x, down.z - want.z) < 4);  // (spread out round it, 1.5 m apart)
            CHECK(std::hypot(down.x - gamma->position.x, down.z - gamma->position.z) > 5);
            CHECK(std::abs(down.y) < 0.01);
        }
        // A travel point that's no structure's: at its stop.
        if (const net::Vendor* alpha = vendor("Alpha Shuttleport")) {
            const Vec3 at_alpha = server.travel_set_down(*alpha, MoveParams{}, 0);
            CHECK(std::hypot(at_alpha.x - alpha->position.x, at_alpha.z - alpha->position.z) < 4);
        } else {
            CHECK(false);
        }
    }
    // Never packed up.
    if (!server.structures().empty()) CHECK(!server.remove_structure(server.structures().front().id));

    // On a slope too steep for a player's (0.25: 5 m across its 20 m), the
    // evenest spot, at the height halfway up its ground.
    {
        std::vector<float> slope(401 * 401);
        for (int j = 0; j < 401; ++j) {
            for (int i = 0; i < 401; ++i) slope[size_t(j) * 401 + size_t(i)] = float(0.25 * i);
        }
        const Heightfield slope_ground{401, 1.0, -200, -200, slope};
        World steep{slope_ground};
        net::LoopbackLink steep_link{links, {1, 2}};
        GameServer on_slope(steep_link, steep, ServerConfig{}, &store);
        on_slope.set_structure_book(book);
        const auto spot = on_slope.town_structure_spot("civic_shuttleport_corellia", {0, 0, 0}, 60);
        CHECK(spot.has_value());
        if (spot) {
            const StructureBox box = structure_box(port, *spot);
            const double a = steep.terrain().height_at(box.min_x, box.min_z), b = steep.terrain().height_at(box.max_x, box.max_z);
            const double low = std::min(a, b), high = std::max(a, b);
            CHECK(high - low > 3 && high - low <= GameServer::town_structure_max_rise);
            CHECK(std::abs(spot->position.y - (low + high) * 0.5) < 0.6);
        }
    }
    std::filesystem::remove_all(dir);
}

// A player's client's bot in a city battle (game/tools/site_screens.gd's
// captures drive one), given no grid: where it ends up after `seconds`
// from `start`, the nearest it came to `watch`, and whether it flew.
struct CityBotRun {
    Vec3 end;
    double nearest = 1e9;  // to `watch`
    bool pilot = false;
    bool flew = false;
};
CityBotRun run_city_bot(const World& world, std::vector<CommandPost> posts, std::vector<ShipPad> pads, Vec3 start,
                        Vec3 watch, double seconds, bool pilot) {
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    for (const char* name : {"all_fly_xwing_sc", "imp_fly_tiefighter_sc", "rep_fly_arc170fighter_sc",
                             "cis_fly_droidfighter_sc"}) {  // each side's ship (Part 5)
        VehicleClass v;
        v.name = name;
        v.label = name;
        v.kind = VehicleKind::flyer;
        v.max_health = 600;
        v.bounds_min = {-4, -1, -5};
        v.bounds_max = {4, 2, 5};
        config.world_vehicles.push_back(v);
    }
    GameServer server{server_link, world, config, &store};
    server.set_world_pads(std::move(pads));
    net::LoopbackLink link{hub, net::Endpoint{2, 1}};
    GameClient ann{link, world, ClientConfig{.server = server_at, .name = "Ann", .world_vehicles = config.world_vehicles}};
    double now = 0;
    std::optional<Bot> bot;
    CityBotRun out;
    const auto run = [&](double s) {
        for (const double end = now + s; now < end; now += 1.0 / 30.0) {
            server.update(now);
            if (bot) bot->update(ann, world, now);
            ann.update(now);
            if (bot) {
                const Vec3 at = ann.predicted().position;
                out.nearest = std::min(out.nearest, std::hypot(at.x - watch.x, at.z - watch.z));
            }
            out.flew = out.flew || ann.predicted().vehicle >= 0;
        }
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.area_radius = 150;
    setup.tickets = 50;
    setup.bleed = 0;
    setup.abandon_after = 1e9;
    setup.posts = std::move(posts);
    server.start_city_battle(setup);
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    ann.request_spawn(0, int(setup.posts.size()));  // (its staging point)
    run(0.5);
    MoveState s = *server.state_of(ann.entity_id());
    s.position = start;
    s.velocity = {};
    server.set_state(ann.entity_id(), s);
    run(0.5);
    CHECK(ann.player_status().pvp_side == 0 && server.alive(ann.entity_id()));
    // A bot that flies this life, or not, as asked (a quarter of them fly).
    for (uint64_t seed = 1; seed < 200; ++seed) {
        bot.emplace(seed);
        bot->update(ann, world, now);
        if (bot->pilot() == pilot) break;
    }
    out.pilot = bot->pilot();
    run(seconds);
    out.end = ann.predicted().position;
    return out;
}

void test_client_bot_city_routes() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    MapCollision walls;
    const auto box = [&](Vec3 low, Vec3 high) {
        const auto corner = [&](int i) {
            return Vec3{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        };
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
        for (const auto& f : faces) {
            walls.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1])});
            walls.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2])});
        }
    };
    // A wall across the way from where Ann stands to the post past it.
    box({10, 0, -25}, {12, 5, 25});
    // A yard walled all round, no way in (Theed's starport's, by the pad
    // planned in it), its middle at (-60, 60).
    box({-76, 0, 44}, {-44, 5, 46});
    box({-76, 0, 74}, {-44, 5, 76});
    box({-76, 0, 44}, {-74, 5, 76});
    box({-46, 0, 44}, {-44, 5, 76});
    World world{ground};
    world.add_map_collision(walls);
    const Vec3 start{-10, 0, 0};

    // Its post past the wall: round it, into the post's ring (it ran
    // straight at the wall and stood against it, jumping).
    const CityBotRun fighter = run_city_bot(world, {post_at(40, 0)}, {}, start, {40, 0, 0}, 40, false);
    std::printf("  client bot: to a post past a wall, came within %.1f m (ended at %.1f %.1f)\n", fighter.nearest,
                fighter.end.x, fighter.end.z);
    CHECK(!fighter.pilot && fighter.nearest < 8);

    // Its post in the yard (nearest), another out in the open: there, not
    // standing at the yard's wall for good.
    const CityBotRun walled = run_city_bot(world, {post_at(-60, 60), post_at(-10, -100)}, {}, start, {-10, 0, -100}, 90, false);
    std::printf("  client bot: its post walled in, came within %.1f m of the other\n", walled.nearest);
    CHECK(walled.nearest < 8);

    // A pilot: the nearest pad in the yard, another out in the open. To that
    // one (and up in its ship there), not standing at the yard's wall.
    ShipPad yard;
    yard.position = {-60, 0, 60};
    yard.half_width = 10;
    yard.half_length = 10.5;
    yard.radius = std::hypot(10, 10.5);
    ShipPad open = yard;
    open.position = {-10, 0, -90};
    const CityBotRun pilot = run_city_bot(world, {post_at(40, 0)}, {yard, open}, start, open.position, 120, true);
    std::printf("  client bot: a pilot, its nearest pad walled in: came within %.1f m of the other, %s\n", pilot.nearest,
                pilot.flew ? "and flew" : "never flew");
    CHECK(pilot.pilot && (pilot.nearest < 5 || pilot.flew));
    CHECK(std::hypot(pilot.end.x + 60, pilot.end.z - 60) > 25 || pilot.flew);
}

// Bots of a side that would stop at one spot in a post (soldiers don't
// collide): they stand apart, not drawn through each other (two clones at
// Dearic's post, drc_21; two super battle droids and a B1 at Nym's
// Stronghold, lok_09). The three think alike here (one seed, one start), so
// without make_room they stood on the very same spot.
void test_bots_keep_apart() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    const World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    GameServer server{server_link, world, config, &store};
    constexpr int count = 3;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (int i = 0; i < count; ++i) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + i), 1}));
        clients.push_back(std::make_unique<GameClient>(
            *links.back(), world, ClientConfig{.server = server_at, .name = std::format("Droid {}", i + 1)}));
    }
    double now = 0;
    std::vector<std::optional<Bot>> bots(count);
    double closest = 1e9;  // between any two, over the last 10 s
    const auto run = [&](double s, bool watch = false) {
        for (const double end = now + s; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (int i = 0; i < count; ++i) {
                if (bots[size_t(i)]) bots[size_t(i)]->update(*clients[size_t(i)], world, now);
            }
            for (auto& c : clients) c->update(now);
            for (int i = 0; watch && i < count; ++i) {
                for (int j = i + 1; j < count; ++j) {
                    const Vec3 a = clients[size_t(i)]->predicted().position, b = clients[size_t(j)]->predicted().position;
                    closest = std::min(closest, std::hypot(a.x - b.x, a.z - b.z));
                }
            }
        }
    };
    run(1.0);
    CityBattleSetup setup = small_setup();
    setup.area_radius = 150;
    setup.tickets = 50;
    setup.bleed = 0;
    setup.abandon_after = 1e9;
    setup.posts = {post_at(30, 0)};
    server.start_city_battle(setup);
    run(1.5);
    for (auto& c : clients) c->service(net::ServiceRequest::battle_side, "", 0, 0);
    run(0.5);
    for (auto& c : clients) c->request_spawn(0, int(setup.posts.size()));
    run(0.5);
    for (auto& c : clients) {
        MoveState s = *server.state_of(c->entity_id());
        s.position = {-10, 0, 0};
        s.velocity = {};
        server.set_state(c->entity_id(), s);
    }
    run(0.5);
    for (auto& c : clients) CHECK(c->player_status().pvp_side == 0);
    // One that fights on foot, all alike.
    uint64_t seed = 1;
    for (; seed < 200; ++seed) {
        bots[0].emplace(seed);
        bots[0]->update(*clients[0], world, now);
        if (!bots[0]->pilot()) break;
    }
    for (int i = 1; i < count; ++i) {
        bots[size_t(i)].emplace(seed);
        bots[size_t(i)]->update(*clients[size_t(i)], world, now);
    }
    for (auto& b : bots) CHECK(!b->pilot());
    run(30);
    run(10, true);
    std::printf("  bots keep apart: the closest two %.2f m apart over the last 10 s\n", closest);
    for (auto& c : clients) {
        const Vec3 at = c->predicted().position;
        std::printf("    %s at %.2f %.2f, %.1f m from the post\n", c->config().name.c_str(), at.x, at.z,
                    std::hypot(at.x - 30, at.z));
        CHECK(std::hypot(at.x - 30, at.z) < 8);
    }
    CHECK(closest > 0.8);
}

#ifndef SWBFO_CITY_BATTLE_PART
#define SWBFO_CITY_BATTLE_PART 1  // main()'s tests: 1 city_battle_test's, 2 and 3 the two slow ones
#endif

int main() {
    // In three exes, so a parallel run (tools/test/run_core_tests.sh) isn't
    // held up by this file: the hub's bots and the hub's city ships, its two
    // slowest tests (some 40 s each), are city_battle_bots_test.cpp's and
    // city_battle_ships_test.cpp's; everything else is city_battle_test's.
    const auto in_part = [](int part) { return SWBFO_CITY_BATTLE_PART == part; };
    if (in_part(1)) test_client_bot_city_routes();
    if (in_part(1)) test_bots_keep_apart();
    if (in_part(1)) test_flag_rules();
    if (in_part(1)) test_battle_rules();
    if (in_part(1)) test_post_needs_soldiers_on_foot();
    if (in_part(1)) test_player_city_rules();
    if (in_part(1)) test_spawn_spots();
    if (in_part(1)) test_post_placement();
    if (in_part(1)) test_town_staging_clear();
    if (in_part(1)) test_wire();
    if (in_part(1)) test_server();
    if (in_part(1)) test_loadout_switch_in_battle();
    if (in_part(1)) test_city_vehicles();
    if (in_part(1)) test_side_out();
    if (in_part(1)) test_placements();
    if (in_part(1)) test_spectators();
    if (in_part(1)) test_spectator_ghosts();
    if (in_part(1)) test_out_side_bots();
    if (in_part(1)) test_city_battle_kill_xp();
    if (in_part(1)) test_city_battle_vehicle_xp();
    if (in_part(1)) test_city_battle_starfighter_assist();
    if (in_part(1)) test_world_stock_ships();
    if (in_part(1)) test_city_ships();
    if (in_part(1)) test_city_ships_clear_towers();
    if (in_part(1)) test_town_city_ships();
    if (in_part(1)) test_city_ship_server();
    if (in_part(1)) test_enemy_hangar_summon();
    if (in_part(1)) test_city_hangar_loaners();
    if (in_part(1)) test_city_ship_lasers();
    if (in_part(1)) test_city_hangar_bots_take_off();
    if (in_part(1)) test_city_boarder_leaves_ship();
    if (in_part(1)) test_city_hangar_bots_unhang();
    if (in_part(1)) test_city_ship_droids();
    if (in_part(1)) test_city_ship_doors();
    if (in_part(1)) test_knocked_out_ship_goes();
    if (in_part(1)) test_city_fleet();
    if (in_part(1)) test_hub_schedule();
    if (in_part(1)) test_hub_next_battle();
    if (in_part(1)) test_hub_player_city();
    if (in_part(2)) test_hub_bots();
    if (in_part(2)) test_hub_battle_end_no_stall();
    if (in_part(3)) test_hub_city_ships();
    try {
        if (in_part(1)) test_hub_landing_pads();
    if (in_part(1)) test_hub_shuttleports();
    } catch (const std::exception& e) {
        std::printf("test_hub_landing_pads threw: %s\n", e.what());
        CHECK(false);
    }
    return swbfo::test::finish(SWBFO_CITY_BATTLE_PART == 2   ? "city_battle_bots_test"
                               : SWBFO_CITY_BATTLE_PART == 3 ? "city_battle_ships_test"
                                                             : "city_battle_test");
}
