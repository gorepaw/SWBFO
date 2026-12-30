// The Lugjack (slots.h): its pay table's odds, and spins on the server,
// with the character's lifetime record kept across visits (bug report 196),
// its running net's peak and trough with it (bug report 236).

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/gamble_record.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/slots.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using S = SlotSymbol;

namespace {

void test_reels() {
    // The weights fill the reel, and each stop shows its symbol.
    int total = 0;
    for (const int w : slot_reel_weights) total += w;
    CHECK(total == slot_reel_stops);
    std::vector<int> seen(slot_symbol_count, 0);
    for (int stop = 0; stop < slot_reel_stops; ++stop) ++seen[size_t(slot_symbol_at(stop))];
    for (int i = 0; i < slot_symbol_count; ++i) CHECK(seen[size_t(i)] == slot_reel_weights[size_t(i)]);
    CHECK(slot_symbol_at(slot_reel_stops) == slot_symbol_at(0));  // (wraps)
    CHECK(slot_symbol_at(-1) == slot_symbol_at(slot_reel_stops - 1));
}

void test_pay_table() {
    CHECK(slot_payout({S::holocron, S::holocron, S::holocron}) == 500);
    CHECK(slot_payout({S::saber, S::saber, S::saber}) == 100);
    CHECK(slot_payout({S::rebel, S::rebel, S::rebel}) == 15);
    CHECK(slot_payout({S::separatist, S::separatist, S::separatist}) == 15);
    CHECK(slot_payout({S::holocron, S::detonator, S::holocron}) == 10);
    CHECK(slot_payout({S::detonator, S::detonator, S::detonator}) == 7);
    CHECK(slot_payout({S::saber, S::rebel, S::saber}) == 5);
    CHECK(slot_payout({S::rebel, S::imperial, S::imperial}) == 4);     // the Galactic Civil War's
    CHECK(slot_payout({S::republic, S::separatist, S::republic}) == 4);  // the Clone Wars'
    CHECK(slot_payout({S::rebel, S::republic, S::imperial}) == 0);     // emblems of both wars
    CHECK(slot_payout({S::detonator, S::saber, S::rebel}) == 1);       // the bet back
    CHECK(slot_payout({S::holocron, S::holocron, S::saber}) == 10);    // the best line, not both
    CHECK(slot_payout({S::detonator, S::detonator, S::holocron}) == 0);
    // The table the machine shows pays what it says.
    for (const SlotPayRow& row : slot_pay_table()) {
        if (row.shows[0] >= 0 && row.shows[1] >= 0 && row.shows[2] >= 0) {
            CHECK(slot_payout({S(row.shows[0]), S(row.shows[1]), S(row.shows[2])}) == row.multiplier);
        }
    }
}

void test_odds() {
    // A little in the player's favour on average (docs: 268739 / 262144)...
    const double rtp = slot_return_to_player();
    CHECK(swbfo::test::near(rtp, 268739.0 / 262144.0, 1e-9));
    CHECK(rtp > 1.0 && rtp < 1.04);
    CHECK(slot_hit_rate() > 0.25 && slot_hit_rate() < 0.4);
    // ...but not reliably: over 1,000 spins the edge is well inside a
    // standard deviation of luck (ahead about 55% of the time).
    double mean = 0, square = 0;
    const double all = double(slot_reel_stops) * slot_reel_stops * slot_reel_stops;
    for (int i = 0; i < slot_symbol_count; ++i) {
        for (int j = 0; j < slot_symbol_count; ++j) {
            for (int k = 0; k < slot_symbol_count; ++k) {
                const double odds = double(slot_reel_weights[size_t(i)]) * slot_reel_weights[size_t(j)] *
                                    slot_reel_weights[size_t(k)] / all;
                const double pays = slot_payout({S(i), S(j), S(k)});
                mean += odds * pays;
                square += odds * pays * pays;
            }
        }
    }
    CHECK(swbfo::test::near(mean, rtp, 1e-12));
    const double spread = std::sqrt(square - mean * mean);
    const double edge_in_spreads = (mean - 1.0) * 1000.0 / (spread * std::sqrt(1000.0));
    CHECK(edge_in_spreads > 0.0 && edge_in_spreads < 0.25);
    CHECK(is_slot_bet(10) && is_slot_bet(100) && !is_slot_bet(0) && !is_slot_bet(-10) && !is_slot_bet(1000));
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
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_slots_test.sqlite";
    std::filesystem::remove(db_path);
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    int64_t paid = 0;  // what the machine paid over the first visit's pulls
    int64_t high = 0, low = 0;  // the running net's peak and trough over them (bug report 236)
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
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Gambler"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        // The machine's town: each pull earns a point of standing with it.
        server.set_towns({{"testtown", "Testtown", {0, 0, 0}, 100}});
        // A roulette wheel at hand isn't a slot machine.
        server.set_vendors({{"Roulette Wheel", "gambling", {0, 0, 0}, 4, "Test Gaming"}});
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const int64_t start = client.player_status().credits;
        CHECK(start >= 100);
        client.service(net::ServiceRequest::slot_spin, "", 10, 0);
        run(0.3);
        CHECK(client.slot_spin().serial == 0 && client.player_status().credits == start);

        server.set_vendors({{"Slot Machine", "gambling", {0, 0, 0}, 4, "Test Gaming"}});
        run(0.1);
        // Not a bet the machine takes.
        client.service(net::ServiceRequest::slot_spin, "", 7, 0);
        run(0.3);
        CHECK(client.slot_spin().serial == 0);

        // A new character's lifetime record: nothing yet (bug report 196).
        CHECK(client.slot_spin().lifetime_pulls == 0 && client.slot_spin().lifetime_staked == 0 &&
              client.slot_spin().lifetime_paid == 0);

        // Spins: each takes the bet and pays what its line pays.
        int64_t credits = start;
        for (uint32_t n = 1; n <= 5; ++n) {
            client.service(net::ServiceRequest::slot_spin, "", 10, 0);
            run(0.3);
            const net::SlotSpin& spin = client.slot_spin();
            CHECK(spin.serial == n && spin.bet == 10);
            const SlotReels reels{S(spin.reels[0]), S(spin.reels[1]), S(spin.reels[2])};
            CHECK(std::all_of(spin.reels.begin(), spin.reels.end(), [](uint8_t s) { return s < slot_symbol_count; }));
            CHECK(spin.payout == 10 * slot_payout(reels));
            credits += spin.payout - 10;
            paid += spin.payout;
            high = std::max(high, paid - 10 * int64_t(n));
            low = std::min(low, paid - 10 * int64_t(n));
            CHECK(client.player_status().credits == credits);
            // The lifetime record counts each pull, its bet and what it paid.
            CHECK(spin.lifetime_pulls == int64_t(n) && spin.lifetime_staked == 10 * int64_t(n) &&
                  spin.lifetime_paid == paid);
            // And a point of the town's standing.
            const auto rep = client.reputation().find("town:testtown");
            CHECK(rep != client.reputation().end() && rep->second == int64_t(n) * slot_pull_reputation);
            // Again before the reels stop: nothing.
            client.service(net::ServiceRequest::slot_spin, "", 10, 0);
            run(0.3);
            CHECK(client.slot_spin().serial == n && client.slot_spin().lifetime_pulls == int64_t(n));
            run(slot_spin_interval);
        }
        CHECK(store.find_by_name("Gambler").value_or(CharacterRecord{}).credits == credits);  // saved as it goes
        const PersistentId gambler = store.find_by_name("Gambler").value_or(CharacterRecord{}).id;
        CHECK(gambler != 0 && store.get_extra(gambler, "slots_lifetime") == std::format("5 50 {} {} {}", paid, high, low));
        CHECK(store.list_reputation(gambler)["town:testtown"] == 5);  // (saved as it goes)

        // Away from the machine: no play, and nothing on the record.
        server.set_vendors({{"Slot Machine", "gambling", {50, 0, 50}, 4, "Test Gaming"}});
        run(0.1);
        client.service(net::ServiceRequest::slot_spin, "", 10, 0);
        run(0.3);
        CHECK(client.slot_spin().serial == 5 && client.player_status().credits == credits);
        CHECK(client.slot_spin().lifetime_pulls == 5 && client.reputation().at("town:testtown") == 5);
        client.disconnect();
        run(0.2);
    }
    {
        // Back another day (a new server on the same store): the record is
        // shown from joining, before any pull, and the next pull adds to it.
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
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Gambler"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        server.set_vendors({{"Slot Machine", "gambling", {0, 0, 0}, 4, "Test Gaming"}});
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(client.slot_spin().serial == 0);  // (none this visit)
        CHECK(client.slot_spin().lifetime_pulls == 5 && client.slot_spin().lifetime_staked == 50 &&
              client.slot_spin().lifetime_paid == paid);
        client.service(net::ServiceRequest::slot_spin, "", 25, 0);
        run(0.3);
        const net::SlotSpin& spin = client.slot_spin();
        CHECK(spin.serial == 1 && spin.bet == 25);
        CHECK(spin.lifetime_pulls == 6 && spin.lifetime_staked == 75 && spin.lifetime_paid == paid + spin.payout);
        const PersistentId gambler = store.find_by_name("Gambler").value_or(CharacterRecord{}).id;
        const int64_t net = paid + spin.payout - 75;
        CHECK(store.get_extra(gambler, "slots_lifetime") ==
              std::format("6 75 {} {} {}", paid + spin.payout, std::max(high, net), std::min(low, net)));

        // A pull adds to the record as the store holds it, never to the copy
        // this server read at joining, which can be behind it: a join whose
        // inventory load failed part way went on without reading it, and an
        // admin's character can be in on a second server (admin report 384).
        // Here the stored record moves on without this server; the next pull
        // is its 101st, on the screen and in the store, not a 7th written
        // over it.
        store.set_extra(gambler, "slots_lifetime", "100 1000 900 0 -250");
        run(slot_spin_interval);
        client.service(net::ServiceRequest::slot_spin, "", 10, 0);
        run(0.3);
        const net::SlotSpin& next = client.slot_spin();
        CHECK(next.serial == 2 && next.bet == 10);
        CHECK(next.lifetime_pulls == 101 && next.lifetime_staked == 1010 && next.lifetime_paid == 900 + next.payout);
        const int64_t next_net = 900 + next.payout - 1010;
        CHECK(store.get_extra(gambler, "slots_lifetime") ==
              std::format("101 1010 {} {} {}", 900 + next.payout, std::max<int64_t>(0, next_net),
                          std::min<int64_t>(-250, next_net)));
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// The lifetime record's text (gamble_record.h, bug report 236): plays, staked,
// paid, and the running net's peak and trough, which the website ranks.
void test_record() {
    CHECK(parse_gamble_record("") == GambleRecord{});
    CHECK(parse_gamble_record("junk") == GambleRecord{});
    CHECK(parse_gamble_record("-1 0 0") == GambleRecord{});
    GambleRecord r;
    r.add(100, 0);    // net -100
    r.add(100, 500);  // +300
    r.add(50, 0);     // +250
    CHECK(r.plays == 3 && r.staked == 250 && r.paid == 500 && r.net() == 250);
    CHECK(r.net_high == 300 && r.net_low == -100);
    CHECK(gamble_record_text(r) == "3 250 500 300 -100");
    CHECK(parse_gamble_record(gamble_record_text(r)) == r);
    // A record from before the peak and trough were kept starts them from its net (and 0).
    const GambleRecord old_loss = parse_gamble_record("382 25780 24970");
    CHECK(old_loss.plays == 382 && old_loss.net() == -810 && old_loss.net_high == 0 && old_loss.net_low == -810);
    const GambleRecord old_win = parse_gamble_record("10 100 160");
    CHECK(old_win.net() == 60 && old_win.net_high == 60 && old_win.net_low == 0);
    // And they move on from there.
    GambleRecord next = old_loss;
    next.add(100, 0);
    CHECK(next.net() == -910 && next.net_low == -910 && next.net_high == 0);
    next.add(10, 1000);
    CHECK(next.net() == 80 && next.net_high == 80 && next.net_low == -910);
}

} // namespace

int main() {
    test_reels();
    test_pay_table();
    test_odds();
    test_record();
    test_server_spins();
    return swbfo::test::finish("slots_test");
}
