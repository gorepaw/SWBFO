// The pause menu's Report Bug: the message on the wire, the reports a store
// keeps, and a server stamping and keeping them (or handing them to a hub).
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::core::net::LoopbackHub;
using swbfo::core::net::LoopbackLink;

namespace {

void test_wire() {
    const net::BugReportSend sent{"Fell through the cantina floor\nnear the bar", "build dev; map Mos Eisley"};
    const net::Message back = net::decode(net::encode(sent));
    const auto* got = std::get_if<net::BugReportSend>(&back);
    CHECK(got != nullptr && got->text == sent.text && got->context == sent.context);
    // Too long: cut to 2048 bytes on the wire, still decodable.
    const net::Message cut = net::decode(net::encode(net::BugReportSend{std::string(5000, 'x'), ""}));
    CHECK(std::get<net::BugReportSend>(cut).text.size() == 2048);
}

void test_sqlite_store() {
    const auto path = std::filesystem::temp_directory_path() / "swbfo_bug_report_test.sqlite";
    std::filesystem::remove(path);
    {
        SqliteCharacterStore store(path.string());
        BugReport a;
        a.reporter = "Ahsoka";
        a.account = 42;
        a.server = "tatooine-1";
        a.location = "Tatooine";
        a.position = {1.5, 2, -3};
        a.text = "A";
        a.context = "build dev";
        CHECK(store.record_bug(a) == 1);
        BugReport b = a;
        b.reporter = "Bossk";
        b.reported_at = 1700000000;
        b.text = "B";
        CHECK(store.record_bug(b) == 2);
        const auto all = store.list_bugs(10);
        CHECK(all.size() == 2 && all[0].text == "B" && all[1].text == "A");  // newest first
        CHECK(all[0].reported_at == 1700000000 && all[1].reported_at > 1700000000);
        CHECK(all[1].reporter == "Ahsoka" && all[1].account == 42 && all[1].server == "tatooine-1" &&
              all[1].location == "Tatooine" && all[1].position.x == 1.5 && all[1].position.z == -3 &&
              all[1].context == "build dev");
        CHECK(store.list_bugs(1).size() == 1);
    }
    {
        SqliteCharacterStore store(path.string());  // kept, and cleared
        CHECK(store.list_bugs(10).size() == 2);
        CHECK(store.clear_bugs() == 2 && store.list_bugs(10).empty());
    }
    std::filesystem::remove(path);
}

void test_memory_store_cap() {
    MemoryCharacterStore store;
    BugReport r;
    r.text = "x";
    for (int64_t i = 0; i < max_bug_reports; ++i) CHECK(store.record_bug(r) == i + 1);
    CHECK(store.record_bug(r) == 0);  // full: refused
    CHECK(store.clear_bugs() == max_bug_reports && store.record_bug(r) != 0);
}

std::string notice_of(const GameClient& client) { return client.player_status().notice; }

void test_through_a_server() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    MemoryCharacterStore store;
    ServerConfig config;
    config.planet = "Tatooine";
    GameServer server(server_link, world, config, &store);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    CHECK(a.send_bug_report("Stuck in a wall", "build dev"));
    run(0.5);
    auto kept = store.list_bugs(10);
    CHECK(kept.size() == 1);
    if (!kept.empty()) {
        CHECK(kept[0].reporter == "Ahsoka" && kept[0].text == "Stuck in a wall" && kept[0].context == "build dev" &&
              kept[0].server == "local" && kept[0].location == "Tatooine" && kept[0].reported_at > 0);
    }
    CHECK(notice_of(a) == "Bug report sent. Thank you!");
    // Another within the minute: refused, told so; nothing kept.
    CHECK(a.send_bug_report("Again", ""));
    run(0.5);
    CHECK(store.list_bugs(10).size() == 1 && notice_of(a).starts_with("Bug report: one a minute"));
    // Blank: ignored.
    run(61.0);
    CHECK(a.send_bug_report(" \n ", ""));
    run(0.5);
    CHECK(store.list_bugs(10).size() == 1);
    // A hub's battle: handed to the hook, not the store; the hook refusing is told.
    std::vector<BugReport> handed;
    int64_t answer = 7;
    server.on_bug_report = [&](const BugReport& report) {
        handed.push_back(report);
        return answer;
    };
    CHECK(a.send_bug_report("In a battle", ""));
    run(0.5);
    CHECK(handed.size() == 1 && handed[0].text == "In a battle" && store.list_bugs(10).size() == 1);
    CHECK(notice_of(a) == "Bug report sent. Thank you!");
    answer = 0;
    run(61.0);
    CHECK(a.send_bug_report("Full", ""));
    run(0.5);
    CHECK(handed.size() == 2 && notice_of(a).starts_with("Bug report couldn't be saved"));
    // Not connected: nothing sent.
    a.disconnect();
    run(0.5);
    CHECK(!a.send_bug_report("Gone", ""));
}

} // namespace

int main() {
    test_wire();
    test_sqlite_store();
    test_memory_store_cap();
    test_through_a_server();
    return swbfo::test::finish("bug_report_test");
}
