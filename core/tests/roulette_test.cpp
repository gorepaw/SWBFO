// The Jubilee Wheel (roulette.h): its bets' odds, and spins on the server.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/roulette.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

const std::vector<std::string> outside{"blue", "orange", "odd", "even", "low", "high",
                                       "d1", "d2", "d3", "c1", "c2", "c3"};

void test_wheel() {
    // Every number once round the wheel, the colours alternating after the zero.
    std::set<int> seen(roulette_wheel.begin(), roulette_wheel.end());
    CHECK(seen.size() == size_t(roulette_pockets) && *seen.begin() == 0 && *seen.rbegin() == 36);
    for (size_t i = 1; i < roulette_wheel.size(); ++i) {
        CHECK(roulette_blue(roulette_wheel[i]) == (i % 2 == 1));
    }
    int blue = 0;
    for (int n = 1; n <= 36; ++n) blue += roulette_blue(n);
    CHECK(blue == 18 && !roulette_blue(0));
}

void test_spots() {
    for (int n = 0; n <= 36; ++n) CHECK(is_roulette_spot("n" + std::to_string(n)));
    for (const std::string& s : outside) CHECK(is_roulette_spot(s));
    for (const char* bad : {"", "n", "n37", "n-1", "n07", "n1x", "red", "d0", "d4", "c", "x1"}) {
        CHECK(!is_roulette_spot(bad));
    }
    CHECK(is_roulette_stake(10) && is_roulette_stake(100) && !is_roulette_stake(25) && !is_roulette_stake(0));
}

void test_pays() {
    CHECK(roulette_return("n17", 17, 10) == 380);  // 37 to 1
    CHECK(roulette_return("n17", 18, 10) == 0);
    CHECK(roulette_return("n0", 0, 10) == 380);    // the zero, backed: a number like any
    CHECK(roulette_return("blue", 32, 10) == 20);
    CHECK(roulette_return("orange", 32, 10) == 0);
    CHECK(roulette_return("odd", 7, 20) == 40 && roulette_return("even", 7, 20) == 0);
    CHECK(roulette_return("low", 18, 10) == 20 && roulette_return("high", 18, 10) == 0);
    CHECK(roulette_return("d2", 13, 10) == 30 && roulette_return("d2", 25, 10) == 0);
    CHECK(roulette_return("c1", 34, 10) == 30 && roulette_return("c3", 36, 10) == 30 && roulette_return("c2", 36, 10) == 0);
    for (const std::string& s : outside) CHECK(roulette_return(s, 0, 50) == 55);  // the Jubilee
    CHECK(roulette_return("n5", 37, 10) == 0 && roulette_return("bogus", 5, 10) == 0);
}

// A bet's average return and its spread per stake.
std::pair<double, double> odds_of(const std::string& spot) {
    double mean = 0, square = 0;
    for (int p = 0; p < roulette_pockets; ++p) {
        const double back = double(roulette_return(spot, p, 10)) / 10.0;
        mean += back / roulette_pockets;
        square += back * back / roulette_pockets;
    }
    return {mean, std::sqrt(square - mean * mean)};
}

void test_odds() {
    // Every stake comes back a little ahead on average, for every bet.
    for (const int64_t stake : roulette_stakes) {
        CHECK(swbfo::test::near(roulette_return_to_player("n9", stake), 38.0 / 37.0, 1e-12));
        for (const std::string& s : outside) {
            CHECK(swbfo::test::near(roulette_return_to_player(s, stake), 37.1 / 37.0, 1e-12));
        }
    }
    // ...but never so far that 1,000 spins make it a sure thing: the edge
    // stays inside a seventh of the luck's spread (ahead 52-56% of the time).
    for (const std::string& s : std::vector<std::string>{"n9", "blue", "d1", "c3", "low"}) {
        const auto [mean, spread] = odds_of(s);
        const double edge_in_spreads = (mean - 1.0) * 1000.0 / (spread * std::sqrt(1000.0));
        CHECK(edge_in_spreads > 0.0 && edge_in_spreads < 0.15);
    }
}

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

void test_server_spins() {
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_roulette_test.sqlite";
    std::filesystem::remove(db_path);
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Croupier"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        // The wheel's town: each spin earns a point of standing with it.
        server.set_towns({{"testtown", "Testtown", {0, 0, 0}, 100}});
        // A slot machine at hand isn't a wheel.
        server.set_vendors({{"Slot Machine", "gambling", {0, 0, 0}, 4, "Test Gaming"}});
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const int64_t start = client.player_status().credits;
        CHECK(start >= 100);
        client.service(net::ServiceRequest::roulette_spin, "blue", 10, 0);
        run(0.3);
        CHECK(client.roulette_spin().serial == 0 && client.player_status().credits == start);

        server.set_vendors({{"Roulette Wheel", "gambling", {0, 0, 0}, 4, "Test Gaming"}});
        run(0.1);
        // Not bets the wheel takes.
        client.service(net::ServiceRequest::roulette_spin, "red", 10, 0);
        client.service(net::ServiceRequest::roulette_spin, "blue", 25, 0);
        run(0.3);
        CHECK(client.roulette_spin().serial == 0 && client.player_status().credits == start);

        // Spins: each takes the stake and pays what the pocket pays it.
        int64_t credits = start;
        int64_t paid = 0;
        int64_t high = 0, low = 0;  // the running net's peak and trough (bug report 236)
        const char* spots[] = {"blue", "n17", "d3", "odd"};
        for (uint32_t n = 1; n <= 4; ++n) {
            client.service(net::ServiceRequest::roulette_spin, spots[n - 1], 10, 0);
            run(0.3);
            const net::RouletteSpin& spin = client.roulette_spin();
            CHECK(spin.serial == n && spin.stake == 10 && spin.spot == spots[n - 1] && spin.pocket < roulette_pockets);
            CHECK(spin.payout == roulette_return(spots[n - 1], spin.pocket, 10));
            credits += spin.payout - 10;
            paid += spin.payout;
            high = std::max(high, paid - 10 * int64_t(n));
            low = std::min(low, paid - 10 * int64_t(n));
            CHECK(client.player_status().credits == credits);
            // The lifetime record (bug report 196) counts each spin, its stake and what it paid.
            CHECK(spin.lifetime_spins == int64_t(n) && spin.lifetime_staked == 10 * int64_t(n) &&
                  spin.lifetime_paid == paid);
            // And a point of the town's standing.
            const auto rep = client.reputation().find("town:testtown");
            CHECK(rep != client.reputation().end() && rep->second == int64_t(n) * roulette_spin_reputation);
            // Another bet while the ball rolls: nothing.
            client.service(net::ServiceRequest::roulette_spin, "orange", 10, 0);
            run(0.3);
            CHECK(client.roulette_spin().serial == n);
            run(roulette_spin_interval);
        }
        CHECK(store.find_by_name("Croupier").value_or(CharacterRecord{}).credits == credits);
        CHECK(store.get_extra(store.find_by_name("Croupier").value_or(CharacterRecord{}).id, "roulette_lifetime") ==
              "4 40 " + std::to_string(paid) + " " + std::to_string(high) + " " + std::to_string(low));
        CHECK(store.list_reputation(store.find_by_name("Croupier").value_or(CharacterRecord{}).id)["town:testtown"] == 4);

        // A spin adds to the record as the store holds it, not to the copy
        // read at joining, which can be behind it (admin report 384, as at
        // the Lugjack): the stored record moved on, the next spin is its 101st.
        const PersistentId croupier = store.find_by_name("Croupier").value_or(CharacterRecord{}).id;
        store.set_extra(croupier, "roulette_lifetime", "100 1000 900 0 -250");
        client.service(net::ServiceRequest::roulette_spin, "blue", 10, 0);
        run(0.3);
        const net::RouletteSpin& next = client.roulette_spin();
        CHECK(next.serial == 5 && next.lifetime_spins == 101 && next.lifetime_staked == 1010 &&
              next.lifetime_paid == 900 + next.payout);
        const int64_t next_net = 900 + next.payout - 1010;
        CHECK(store.get_extra(croupier, "roulette_lifetime") ==
              "101 1010 " + std::to_string(900 + next.payout) + " " + std::to_string(std::max<int64_t>(0, next_net)) +
                  " " + std::to_string(std::min<int64_t>(-250, next_net)));
        credits += next.payout - 10;
        run(roulette_spin_interval);

        // Away from the wheel: no bet.
        server.set_vendors({{"Roulette Wheel", "gambling", {50, 0, 50}, 4, "Test Gaming"}});
        run(0.1);
        client.service(net::ServiceRequest::roulette_spin, "blue", 10, 0);
        run(0.3);
        CHECK(client.roulette_spin().serial == 5 && client.player_status().credits == credits);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

} // namespace

int main() {
    test_wheel();
    test_spots();
    test_pays();
    test_odds();
    test_server_spins();
    return swbfo::test::finish("roulette_test");
}
