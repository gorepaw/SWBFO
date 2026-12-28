// Planet control (docs/PLANET_CONTROL.md; bug report 127): a city
// battle's winner holds its planet, kept in the store across restarts; the
// holder's players (flagged for it, else Friendly or better with it and with
// no side above it) get the planet's buff, one modest stat, wherever they
// are; others get none, and a planet changing hands moves it, told to all.
// The buffs and the holders ride SpecialistSync, with what each effect does.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/planet_control.h"
#include "swbfo/core/pvp.h"
#include "swbfo/core/server.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto dir = std::filesystem::current_path();
    for (int i = 0; i < 6 && !std::filesystem::exists(dir / "game" / "hubs" / "galaxy.ini"); ++i) {
        dir = dir.parent_path();
    }
    return dir;
}

// One buff a planet of galaxy.ini's, none twice, each one stat and small.
void test_buff_table() {
    const GalaxyConfig galaxy = load_galaxy(repo_root() / "game" / "hubs" / "galaxy.ini");
    CHECK(planet_buffs().size() == galaxy.planets.size());
    for (const PlanetConfig& p : galaxy.planets) {
        const PlanetBuff* b = planet_buff(p.name);
        CHECK(b != nullptr);
        if (b == nullptr) continue;
        CHECK(!b->name.empty() && !b->detail.empty() && b->modifiers.size() == 1);
        for (const StatModifier& m : b->modifiers) {
            // (Corellia's ammo saving is an add of 0.10: -10% ammo use.)
            const double add_cap = m.stat == Stat::ammo_saving ? 0.10 : 0.05;
            CHECK(std::abs(m.add) <= add_cap + 1e-9 && std::abs(m.multiply - 1) <= 0.10 + 1e-9);
            CHECK(m.add != 0 || m.multiply != 1);
        }
        for (const PlanetBuff& other : planet_buffs()) {
            CHECK(&other == b || (other.name != b->name && !(other.modifiers == b->modifiers)));
        }
    }
    CHECK(planet_buff("yavin 4") == planet_buff("Yavin 4") && planet_buff("Kessel") == nullptr);
    CHECK(planet_effect_id("Yavin 4") == "planet:yavin 4" && is_planet_effect("planet:naboo") && !is_planet_effect("meal"));
}

void test_hold_text() {
    const PlanetHold h{"Naboo", 2, 1700000000};
    CHECK(decode_planet_hold("Naboo", encode_planet_hold(h)) == h);
    CHECK(encode_planet_hold({"Naboo", -1, 0}).empty());
    CHECK(decode_planet_hold("Naboo", "").side == -1 && decode_planet_hold("Naboo", "9 5").side == -1 &&
          decode_planet_hold("Naboo", "x").side == -1);
    CHECK(planet_control_key("Yavin 4") == "planet_control:yavin 4");
}

// Whose buffs: a flag's side first; else the side with the most reputation,
// at Friendly (3000) or better.
void test_buff_side() {
    CHECK(planet_buff_side(2, {{"empire", 30000}}) == 2);
    CHECK(planet_buff_side(-1, {}) == -1);
    CHECK(planet_buff_side(-1, {{"empire", 2999}}) == -1);
    CHECK(planet_buff_side(-1, {{"empire", 3000}}) == 1);
    CHECK(planet_buff_side(-1, {{"empire", 4000}, {"separatists", 9000}, {"rebellion", -5000}}) == 3);
    CHECK(planet_buff_side(-1, {{"town:theed", 40000}}) == -1);
}

void test_reputation_amounts() {
    // Bug report 225: 500, 300, 200, 100 by place, the Faction Points' own numbers; 100 with no winner.
    CHECK(city_reputation_reward(1) == 500 && city_reputation_reward(2) == 300 && city_reputation_reward(3) == 200 &&
          city_reputation_reward(4) == 100 && city_reputation_reward(0) == 100);
    for (int place = 0; place <= 4; ++place) CHECK(city_reputation_reward(place) == city_placement_reward(place));
}

// What an effect does, and every planet's holder, on the wire.
void test_wire() {
    net::SpecialistSync m;
    m.revision = 7;
    net::EffectStatus e;
    e.id = "hit:chilled";
    e.name = "Chilled";
    e.remaining = 1.5f;
    e.duration = 2;
    e.flags = effect_flag::debuff;
    e.modifiers = {{Stat::run_speed, 0, 0.75}, {Stat::effect_resistance, 0.25, 1}};
    e.damage_per_second = 12;
    e.damage_type = uint8_t(DamageType::laser);
    m.effects.push_back(e);
    m.planet_control.push_back({"Tatooine", 1, "Dune Racers", "+5% vehicle speed"});
    m.planet_control.push_back({"Naboo", -1, "Gungan Shield Lore", "+5% shield capacity"});
    const net::Message back = net::decode(net::encode(m));
    const auto* sync = std::get_if<net::SpecialistSync>(&back);
    CHECK(sync != nullptr && sync->revision == 7 && sync->effects == m.effects && sync->planet_control == m.planet_control);
}

class Session {
public:
    Session(const char* planet, CharacterStore& store) : world{ground} {
        config.spawn = {0, 0, 0};
        config.pvp_enabled = false;  // the open world
        config.planet = planet;
        config.specialists = &book;  // (effects reach the client with SpecialistSync)
        server = std::make_unique<GameServer>(server_link, world, config, &store);
    }
    GameClient& join(const char* name) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, ClientConfig{.server = server_at, .name = name}));
        return *clients.back();
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server->update(now);
            for (auto& c : clients) c->update(now);
        }
    }

    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world;
    net::LoopbackHub hub;
    net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    SpecialistBook book;
    ServerConfig config;
    std::unique_ptr<GameServer> server;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    double now = 0;
};

const net::EffectStatus* planet_effect(const GameClient& c, std::string_view id) {
    for (const net::EffectStatus& e : c.specialist().effects) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

size_t planet_effects(const GameClient& c) {
    return size_t(std::count_if(c.specialist().effects.begin(), c.specialist().effects.end(),
                                [](const net::EffectStatus& e) { return is_planet_effect(e.id); }));
}

// On a server: the planet held, its buff on the holder's players and no one
// else's, kept across a restart, moved as the planet changes hands; the
// galaxy's holders, every planet's buff.
void test_server() {
    MemoryCharacterStore store;
    {
        Session s("Tatooine", store);
        GameClient& ann = s.join("Ann");  // Friendly with the Empire
        GameClient& bob = s.join("Bob");  // Neutral with everyone
        s.run(1.0);
        CHECK(ann.status() == GameClient::Status::connected && bob.status() == GameClient::Status::connected);
        s.server->award_battle_rewards("Ann", "empire", BattleReward{.faction_points = 3500});
        s.run(1.5);
        CHECK(s.server->planet_hold().side == -1 && planet_effects(ann) == 0);
        CHECK(ann.specialist().planet_control.size() == 1 && ann.specialist().planet_control[0].side == -1);

        // The Empire wins a battle here.
        s.server->hold_planet(1);
        s.run(1.5);
        const net::EffectStatus* e = planet_effect(ann, "planet:tatooine");
        CHECK(e != nullptr && planet_effects(bob) == 0);
        if (e != nullptr) {
            CHECK(e->name == "Dune Racers (Tatooine)" && e->remaining > 86400 && (e->flags & effect_flag::debuff) == 0);
            CHECK(e->modifiers.size() == 1 && e->modifiers[0].stat == Stat::vehicle_speed);
        }
        CHECK(ann.specialist().planet_control.size() == 1 && ann.specialist().planet_control[0].side == 1 &&
              ann.specialist().planet_control[0].buff == "Dune Racers");
        CHECK(ann.player_status().notice.find("The Empire now holds Tatooine") != std::string::npos);
        CHECK(s.server->planet_hold().since > 0);

        // Won again: kept, since it was first taken.
        const int64_t since = s.server->planet_hold().since;
        CHECK(s.server->hold_planet_command("imperial") == "The Empire now holds Tatooine.");
        CHECK(s.server->planet_hold().side == 1 && s.server->planet_hold().since == since);
    }
    {
        // A restart: still the Empire's, from the store.
        Session s("Tatooine", store);
        CHECK(s.server->planet_hold().side == 1);
        GameClient& ann = s.join("Ann");
        s.run(1.0);
        // (No catalog here, so a join doesn't load the saved standing: earned again.)
        s.server->award_battle_rewards("Ann", "empire", BattleReward{.faction_points = 3500});
        s.run(1.5);
        CHECK(planet_effect(ann, "planet:tatooine") != nullptr);

        // The Rebellion takes it: Ann's buff goes.
        CHECK(s.server->hold_planet_command("rebel") == "The Rebellion now holds Tatooine.");
        s.run(1.5);
        CHECK(planet_effects(ann) == 0 && s.server->planet_hold().side == 0);
        CHECK(ann.player_status().notice.find("The Rebellion now holds Tatooine") != std::string::npos);
        CHECK(s.server->hold_planet_command("nobody").starts_with("No such side"));

        // The galaxy's holders (the Galaxy's galaxy_control): every planet
        // the Empire holds, its buff.
        s.server->galaxy_control = [] {
            return std::vector<PlanetHold>{{"Tatooine", 1, 1}, {"Naboo", 1, 1}, {"Lok", 0, 1}, {"Endor", -1, 0}};
        };
        s.run(1.5);
        CHECK(planet_effects(ann) == 2 && planet_effect(ann, "planet:naboo") != nullptr &&
              planet_effect(ann, "planet:lok") == nullptr);
        CHECK(ann.specialist().planet_control.size() == 4);
        // Dead, none; back, all again.
        s.server->npc_melee(0, ann.entity_id(), 1e6, DamageType::ballistic);
        s.run(0.5);
        CHECK(planet_effects(ann) == 0);
        s.run(ServerConfig{}.respawn_delay + 2.0);
        CHECK(s.server->alive(ann.entity_id()) && planet_effects(ann) == 2);
    }
    {
        Session s("Tatooine", store);
        CHECK(s.server->planet_hold().side == 0);
    }
}

} // namespace

int main() {
    test_buff_table();
    test_hold_text();
    test_buff_side();
    test_reputation_amounts();
    test_wire();
    test_server();
    return swbfo::test::finish("planet_control_test");
}
