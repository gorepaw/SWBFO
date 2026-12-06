// Battlefront II's awards (docs/AWARDS.md): the medal table, a life's
// progress, career levels and the career's encoding; medals earned in a
// match; and a career saved, then sent to its player (CareerSync).
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <variant>
#include <vector>

#include "swbfo/core/awards.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

void test_medal_table() {
    // Battlefront II's career screen: its order and its thresholds; no Tinker.
    const auto defs = medal_defs();
    CHECK(defs.size() == medal_count);
    const std::vector<std::pair<std::string_view, int>> expected{
        {"gunslinger", 6}, {"demolition", 4}, {"regulator", 8}, {"guardian", 24}, {"frenzy", 12},
        {"technician", 1}, {"marksman", 6}, {"endurance", 12}, {"war_hero", 36}};
    for (size_t i = 0; i < defs.size() && i < expected.size(); ++i) {
        CHECK(defs[i].id == expected[i].first && defs[i].need == expected[i].second);
        CHECK(find_medal(defs[i].id) == &defs[i] && medal_def(defs[i].medal).id == defs[i].id);
    }
    CHECK(find_medal("tinker") == nullptr);
    // The weapon medals' awards are sold, not given; the rest are bonuses.
    int weapons = 0;
    for (const MedalDef& d : defs) weapons += d.weapon ? 1 : 0;
    CHECK(weapons == 5 && !find_medal("war_hero")->weapon && find_medal("frenzy")->weapon);
    CHECK(award_effect_id(Medal::war_hero) == "award:war_hero");
}

void test_life_progress() {
    AwardLife life;
    // Points: Endurance at 12, Guardian at 24, War Hero at 36, each once.
    CHECK(add_award_progress(life, AwardCount::points, 10).empty());
    auto earned = add_award_progress(life, AwardCount::points, 2);
    CHECK(earned.size() == 1 && earned[0] == Medal::endurance);
    CHECK(add_award_progress(life, AwardCount::points, 2).empty());
    earned = add_award_progress(life, AwardCount::points, 30);  // past both at once
    CHECK(earned.size() == 2 && earned[0] == Medal::guardian && earned[1] == Medal::war_hero);
    CHECK(add_award_progress(life, AwardCount::points, 50).empty() && life.points() == 94);
    // One enemy vehicle taken: Technician; again, nothing.
    earned = add_award_progress(life, AwardCount::enemy_vehicles_taken);
    CHECK(earned.size() == 1 && earned[0] == Medal::technician);
    CHECK(add_award_progress(life, AwardCount::enemy_vehicles_taken).empty());
    // Nothing for nothing.
    CHECK(add_award_progress(life, AwardCount::pistol_kills, 0).empty() && life.counts[0] == 0);
    // Six sniper headshots: Marksman.
    for (int i = 0; i < 5; ++i) CHECK(add_award_progress(life, AwardCount::sniper_headshots).empty());
    earned = add_award_progress(life, AwardCount::sniper_headshots);
    CHECK(earned.size() == 1 && earned[0] == Medal::marksman);

    // Which weapons count toward which medal.
    CHECK(kill_award_for("pistol") == AwardCount::pistol_kills && kill_award_for("scatter_pistol") == AwardCount::pistol_kills);
    CHECK(kill_award_for("rifle_auto") == AwardCount::rifle_kills && kill_award_for("carbine_burst") == AwardCount::rifle_kills);
    CHECK(kill_award_for("scatter") == AwardCount::shotgun_kills);
    CHECK(!kill_award_for("sniper") && !kill_award_for("heavy_launcher") && !kill_award_for(""));
    CHECK(is_sniper_archetype("sniper") && !is_sniper_archetype("rifle_auto"));
    CHECK(is_launcher_archetype("heavy_launcher") && !is_launcher_archetype("grenade"));
}

void test_levels() {
    CHECK(medal_level(0) == MedalLevel::green && medal_level(3) == MedalLevel::green);
    CHECK(medal_level(4) == MedalLevel::veteran && medal_level(15) == MedalLevel::veteran);
    CHECK(medal_level(16) == MedalLevel::elite && medal_level(64) == MedalLevel::legendary);
    CHECK(medal_level_name(MedalLevel::veteran) == "Veteran" && medal_level_name(MedalLevel::legendary) == "Legendary");
}

void test_career() {
    Career career;
    CareerMatch won;
    won.outcome = CareerMatch::victory;
    won.kills = 7;
    won.deaths = 2;
    won.captures = 1;
    won.headshots = 3;
    won.vehicles = 1;
    won.points = 18;
    won.best_points = 12;
    won.best_streak = 5;
    won.medals = {{"endurance", uint16_t(1)}, {"gunslinger", uint16_t(2)}, {"tinker", uint16_t(1)}};  // (no such medal: left out)
    won.weapon_kills = {{"wp_pistol_dl44", uint16_t(6)}, {"vehicle:imp_hover_speederbike", uint16_t(1)}};
    add_to_career(career, won);
    CareerMatch left;
    left.outcome = CareerMatch::left;
    left.kills = 1;
    left.best_points = 2;
    left.best_streak = 9;
    left.medals = {{"endurance", uint16_t(1)}};
    add_to_career(career, left);
    CHECK(career["matches"] == 2 && career["wins"] == 1 && career["left"] == 1 && !career.contains("losses"));
    CHECK(career["kills"] == 8 && career["deaths"] == 2 && career["headshots"] == 3 && career["vehicles"] == 1);
    CHECK(career["best_points"] == 12 && career["best_streak"] == 9 && career["points"] == 18);
    CHECK(career["medals"] == 4 && career["medal.endurance"] == 2 && career["medal.gunslinger"] == 2);
    CHECK(!career.contains("medal.tinker") && career["weapon.wp_pistol_dl44"] == 6);
    CHECK(!career.contains("weapon.vehicle:imp_hover_speederbike"));
    // Kept as text, and read back the same; junk is skipped.
    const std::string text = encode_career(career);
    CHECK(decode_career(text) == career);
    const Career junk = decode_career("kills=3,=4,nonsense,deaths=x,wins=2,,best_streak=-1");
    CHECK(junk.size() == 3 && junk.at("kills") == 3 && junk.at("wins") == 2 && junk.at("best_streak") == -1);
    CHECK(decode_career("").empty() && encode_career({}).empty());
}

void test_wire() {
    net::CareerSync sent;
    sent.revision = 3;
    sent.career = {{"kills", 120}, {"medal.war_hero", 2}, {"weapon.wp_bf2_imp_award_rifle", 40}};
    const net::Message back = net::decode(net::encode(sent));
    const auto* got = std::get_if<net::CareerSync>(&back);
    CHECK(got != nullptr && *got == sent);
    const net::Message ack = net::decode(net::encode(net::CareerAck{3}));
    CHECK(std::holds_alternative<net::CareerAck>(ack) && std::get<net::CareerAck>(ack).revision == 3);
}

// A match server on flat ground: the Empire's soldier carries a pistol.
struct Field {
    double now = 0;
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    std::unique_ptr<GameServer> server;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;

    explicit Field(const Battlefield& battlefield) {
        ServerConfig config;
        config.battlefield = battlefield;
        config.respawn_delay = 1;
        server = std::make_unique<GameServer>(server_link, world, config);
    }
    GameClient& join(const std::string& name) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(10 + links.size()), 1}));
        ClientConfig config{.server = {1, 1}, .name = name};
        config.battlefield = server->match()->battlefield();
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, config));
        return *clients.back();
    }
    template <typename Steer>
    void run(double seconds, Steer steer, double step = 1.0 / 60) {
        for (const double end = now + seconds; now < end; now += step) {
            steer();
            server->update(now);
            for (auto& client : clients) client->update(now);
        }
    }
    void run(double seconds) {
        run(seconds, [] {});
    }
};

void test_medals_in_a_match() {
    Battlefield battlefield;
    Loadout pistol;
    pistol.weapons[0]->archetype = "pistol";
    battlefield.teams[0] = {"Empire", {pistol}};
    battlefield.teams[1] = {"Rebellion", {Loadout{}}};
    battlefield.min_x = -100;
    battlefield.max_x = 100;
    battlefield.min_z = -50;
    battlefield.max_z = 50;
    battlefield.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                         {.name = "Middle", .position = {0, 0, 0}},
                         {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    battlefield.warmup = 1;
    battlefield.results = 2;
    battlefield.tickets = 50;
    Field field(battlefield);
    GameClient& a = field.join("a");
    GameClient& b = field.join("b");
    field.run(1.6);
    CHECK(a.match() && a.match()->phase == Phase::live);
    a.request_spawn(0, 0);
    field.run(0.3);
    CHECK(a.alive() && a.self().team == 0 && b.self().team == 1);
    const auto aim = [&](GameClient& from, uint32_t at) {
        GameClient::Controls controls;
        for (const auto& r : from.remotes()) {
            if (r.id == at) {
                const Vec3 d = r.state.position + Vec3{0, 1.0, 0} - (from.predicted().position + Vec3{0, eye_height, 0});
                controls.yaw = std::atan2(-d.x, -d.z);
                controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
                controls.fire = true;
            }
        }
        return controls;
    };
    // B keeps coming at A, who shoots it down six times without dying:
    // six pistol kills (Gunslinger) and twelve points (Endurance).
    for (int i = 0; i < 120 * 60 && a.self().kills < 6; ++i) {
        field.run(1.0 / 60, [&] {
            if (b.self().life == Life::waiting) b.request_spawn(0, 2);
            a.set_input(aim(a, b.entity_id()));
            b.set_input({.forward = b.alive() ? 1.0 : 0.0, .yaw = float(std::numbers::pi / 2)});
        });
    }
    CHECK(a.self().kills == 6 && a.self().deaths == 0);
    field.run(0.2, [&] { a.set_input({}); });
    // Both told at once (one notice): the bonus medal says what it gives.
    CHECK(a.player_status().notice == "Medal: Endurance (Energy Regen until you fall)  |  Medal: Gunslinger");
    // A leaves: its figures go to the hub as it goes.
    std::vector<PlayerResult> left;
    field.server->on_left_match = [&](const PlayerResult& p) { left.push_back(p); };
    a.disconnect();
    field.run(0.5);
    CHECK(left.size() == 1);
    if (!left.empty()) {
        const PlayerResult& p = left[0];
        CHECK(p.kills == 6 && p.points == 12 && p.best_life_points == 12 && p.best_streak == 6);
        CHECK(p.medals.size() == 2 && p.medals.at("gunslinger") == 1 && p.medals.at("endurance") == 1);
        const CareerMatch m = career_match(p, CareerMatch::left);
        CHECK(m.kills == 6 && m.points == 12 && m.best_streak == 6 && m.medals == p.medals);
    }
}

void test_career_saved_and_sent() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    MemoryCharacterStore store;
    GameServer server(server_link, world, ServerConfig{}, &store);
    double now = 0;
    // Away (in a battle, say): saved for when they're back.
    const CharacterRecord rex = store.create("Rex", {0, 0, 0}, 0);
    CareerMatch m;
    m.outcome = CareerMatch::victory;
    m.kills = 4;
    m.medals = {{"marksman", uint16_t(1)}};
    server.record_career("Rex", m);
    server.record_career("Nobody", m);  // (no such character: nothing)
    CHECK(decode_career(store.get_extra(rex.id, "career"))["kills"] == 4);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Rex"});
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    CHECK(a.career().career.contains("kills") && a.career().career.at("kills") == 4);
    CHECK(a.career().career.at("medal.marksman") == 1 && a.career().career.at("wins") == 1);
    // Here: saved, and sent again.
    m.outcome = CareerMatch::defeat;
    server.record_career("Rex", m);
    run(0.5);
    CHECK(a.career().career.at("kills") == 8 && a.career().career.at("losses") == 1 &&
          a.career().career.at("medals") == 2 && a.career().career.at("matches") == 2);
}

}  // namespace

int main() {
    test_medal_table();
    test_life_progress();
    test_levels();
    test_career();
    test_wire();
    test_medals_in_a_match();
    test_career_saved_and_sent();
    return swbfo::test::finish("awards_test");
}
