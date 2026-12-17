// The pause menu's Report Bug: the message on the wire, the reports a store
// keeps, and a server stamping and keeping them (or handing them to a hub),
// with a screenshot sent after one in parts (bug report 40).
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/bytes.h"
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
    // With a screenshot to follow: its token and size; its parts and their
    // acknowledgements.
    const net::Message with = net::decode(net::encode(net::BugReportSend{"Zoomed in", "", 77, 130000}));
    CHECK(std::get<net::BugReportSend>(with).shot_token == 77 && std::get<net::BugReportSend>(with).shot_size == 130000);
    net::BugShotPart part{77, 49152, std::vector<uint8_t>(net::max_blob, 0xAB)};
    CHECK(std::get<net::BugShotPart>(net::decode(net::encode(part))) == part);
    const net::BugShotAck ack{77, 98304, false, true};
    CHECK(std::get<net::BugShotAck>(net::decode(net::encode(ack))) == ack);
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

// Bug report 40: a report with a screenshot. It goes up in parts, each once
// the last is acknowledged, and is kept beside the store as
// `<reported_at>-<reporter>.jpg`, byte for byte; what isn't a JPEG is
// refused, and so is any with nowhere to keep it.
void test_screenshot() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_bug_shots_test";
    std::filesystem::remove_all(dir);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    MemoryCharacterStore store;
    ServerConfig config;
    config.planet = "Tatooine";
    config.bug_shot_dir = dir.string();
    GameServer server(server_link, world, config, &store);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Han Solo"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    run(1.0);
    std::vector<uint8_t> jpeg(130000);
    for (size_t i = 0; i < jpeg.size(); ++i) jpeg[i] = uint8_t(i * 7 + i / 251);
    jpeg[0] = 0xFF;
    jpeg[1] = 0xD8;
    jpeg[2] = 0xFF;
    CHECK(a.send_bug_report("Camera zoomed in", "build dev", jpeg));
    run(2.0);
    const auto up = a.bug_shot_upload();
    CHECK(up.done && !up.failed && up.acked == jpeg.size() && up.size == jpeg.size());
    const auto kept = store.list_bugs(10);
    CHECK(kept.size() == 1);
    const auto file = dir / std::format("{}-Han_Solo.jpg", kept.empty() ? 0 : kept[0].reported_at);
    {
        std::ifstream in(file, std::ios::binary);
        const std::vector<uint8_t> back{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        CHECK(back == jpeg);
    }
    // Not a JPEG: refused, nothing kept.
    run(61.0);
    std::vector<uint8_t> png(5000, 0x89);
    CHECK(a.send_bug_report("Another", "", png));
    run(2.0);
    CHECK(a.bug_shot_upload().failed && !a.bug_shot_upload().done);
    CHECK(std::distance(std::filesystem::directory_iterator(dir), std::filesystem::directory_iterator{}) == 1);
    // Too big to send: the report goes without it.
    run(61.0);
    CHECK(a.send_bug_report("Huge", "", std::vector<uint8_t>(max_bug_shot + 1, 0xFF)));
    run(1.0);
    CHECK(a.bug_shot_upload().token == 0 && store.list_bugs(10).size() == 3);
    std::filesystem::remove_all(dir);

    // A server with nowhere to keep them: refused; the report kept still.
    LoopbackHub hub2;
    LoopbackLink server2_link(hub2, {1, 1});
    LoopbackLink b_link(hub2, {2, 1});
    MemoryCharacterStore store2;
    ServerConfig plain;
    GameServer server2(server2_link, world, plain, &store2);
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Leia"});
    for (const double end = now + 1.0; now < end; now += 1.0 / 30.0) {
        b.update(now);
        server2.update(now);
    }
    CHECK(b.send_bug_report("No room", "", jpeg));
    for (const double end = now + 2.0; now < end; now += 1.0 / 30.0) {
        b.update(now);
        server2.update(now);
    }
    CHECK(b.bug_shot_upload().failed && store2.list_bugs(10).size() == 1);
}

} // namespace

int main() {
    test_wire();
    test_sqlite_store();
    test_memory_store_cap();
    test_through_a_server();
    test_screenshot();
    return swbfo::test::finish("bug_report_test");
}
