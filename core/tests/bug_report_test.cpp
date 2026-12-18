// The pause menu's Report Bug: the message on the wire, the reports a store
// keeps, and a server stamping and keeping them (or handing them to a hub),
// with a screenshot sent after one in parts (bug report 40). And Report
// Player: the same, with the reported player's last chat as evidence.
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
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
    // A player, not an admin (without an auth key every player is one).
    server.admit = [](const auto&, auto, auto) {
        return std::optional<GameServer::Admission>(GameServer::Admission{.credentials = {.account = 42}});
    };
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

// Bug report 78: an admin's account (its join token's or hub ticket's word,
// never the client's) may send them one after another; a player beside them
// still sends one a minute.
void test_admin_not_limited() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    MemoryCharacterStore store;
    ServerConfig config;
    config.planet = "Tatooine";
    GameServer server(server_link, world, config, &store);
    server.admit = [](const std::string& name, auto, auto) {
        GameServer::Admission admission;
        admission.credentials.account = name == "Lando" ? 2 : 42;
        admission.credentials.admin = name == "Lando";
        return std::optional<GameServer::Admission>(admission);
    };
    GameClient owner(a_link, world, ClientConfig{.server = {1, 1}, .name = "Lando"});
    GameClient player(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bossk"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            owner.update(now);
            player.update(now);
            server.update(now);
        }
    };
    run(1.0);
    CHECK(owner.status() == GameClient::Status::connected && player.status() == GameClient::Status::connected);
    CHECK(owner.player_status().admin && !player.player_status().admin);
    const auto from = [&](const std::string& who) {
        const auto all = store.list_bugs(100);
        return std::count_if(all.begin(), all.end(), [&](const BugReport& r) { return r.reporter == who; });
    };
    // The admin: three, seconds apart, all kept.
    for (const char* text : {"Labels overlap", "And another", "And a third"}) {
        CHECK(owner.send_bug_report(text, ""));
        run(2.0);
        CHECK(notice_of(owner) == "Bug report sent. Thank you!");
    }
    CHECK(from("Lando") == 3);
    // The player: the second within the minute refused, as ever.
    CHECK(player.send_bug_report("First", ""));
    run(2.0);
    CHECK(notice_of(player) == "Bug report sent. Thank you!");
    CHECK(player.send_bug_report("Second", ""));
    run(2.0);
    CHECK(notice_of(player).starts_with("Bug report: one a minute") && from("Bossk") == 1);
    run(60.0);
    CHECK(player.send_bug_report("A minute on", ""));
    run(1.0);
    CHECK(from("Bossk") == 2 && from("Lando") == 3);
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

// F11: a screenshot for the website, an admin's (without an auth key every
// player is one). It goes up as a bug report's does and is kept in its own
// folder as `<taken>-<name>.webp`, byte for byte, with a `.txt` note of who
// and where; anything not a WebP, too big, too soon or not an admin's is
// refused and told.
void test_site_shot() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_site_shots_test";
    std::filesystem::remove_all(dir);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    MemoryCharacterStore store;
    ServerConfig config;
    config.planet = "Naboo";
    config.site_shot_dir = dir.string();
    GameServer server(server_link, world, config, &store);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Padme Amidala"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    run(1.0);
    net::Message wire = net::decode(net::encode(net::SiteShotSend{9, 1234567, "map Theed; 18:30"}));
    CHECK(std::get<net::SiteShotSend>(wire) == (net::SiteShotSend{9, 1234567, "map Theed; 18:30"}));
    std::vector<uint8_t> webp(300000);
    for (size_t i = 0; i < webp.size(); ++i) webp[i] = uint8_t(i * 13 + i / 241);
    std::memcpy(webp.data(), "RIFF", 4);
    std::memcpy(webp.data() + 8, "WEBP", 4);
    CHECK(a.send_site_shot(webp, "town Theed\ntime 18:30"));
    run(1.5);
    const auto up = a.bug_shot_upload();
    CHECK(up.done && !up.failed && up.acked == webp.size());
    CHECK(notice_of(a) == "Screenshot sent for the website");
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    CHECK(files.size() == 2);
    if (files.size() == 2) {
        CHECK(files[0].extension() == ".txt" && files[1].extension() == ".webp");
        CHECK(files[1].filename().string().ends_with("-Padme_Amidala.webp"));
        CHECK(files[0].stem() == files[1].stem());
        std::ifstream in(files[1], std::ios::binary);
        const std::vector<uint8_t> back{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        CHECK(back == webp);
        std::ifstream note_in(files[0]);
        const std::string note{std::istreambuf_iterator<char>(note_in), std::istreambuf_iterator<char>()};
        CHECK(note.find("by: Padme Amidala") != std::string::npos && note.find("where: Naboo at") != std::string::npos &&
              note.find("town Theed\ntime 18:30") != std::string::npos);
    }
    // Too soon after the last: refused and told; then not a WebP: refused.
    std::vector<uint8_t> png(5000, 0x89);
    CHECK(a.send_site_shot(png, ""));
    run(1.0);
    CHECK(a.bug_shot_upload().failed && notice_of(a).starts_with("Screenshot not sent: one every"));
    run(site_shot_gap);
    CHECK(a.send_site_shot(png, ""));
    run(1.0);
    CHECK(a.bug_shot_upload().failed && notice_of(a) == "Screenshot not sent: it wasn't a WebP");
    // Too big: not sent at all.
    CHECK(!a.send_site_shot(std::vector<uint8_t>(max_site_shot + 1, 0), ""));
    CHECK(std::distance(std::filesystem::directory_iterator(dir), std::filesystem::directory_iterator{}) == 2);
    std::filesystem::remove_all(dir);

    // Not an admin's (a battle's player whose hub says so): refused, told.
    LoopbackHub hub2;
    LoopbackLink server2_link(hub2, {1, 1});
    LoopbackLink b_link(hub2, {2, 1});
    GameServer server2(server2_link, world, config, &store);
    server2.admit = [](const auto&, auto, auto) {
        return std::optional<GameServer::Admission>(GameServer::Admission{});
    };
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Jar Jar"});
    const auto run2 = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            b.update(now);
            server2.update(now);
        }
    };
    run2(1.0);
    CHECK(b.status() == GameClient::Status::connected);
    CHECK(b.send_site_shot(webp, ""));
    run2(2.0);
    CHECK(b.bug_shot_upload().failed && notice_of(b).starts_with("Screenshot not sent: screenshots for the website"));
    CHECK(!std::filesystem::exists(dir));
}

// Report Player.
void test_player_report_wire_and_text() {
    const net::PlayerReportSend sent{"Bossk", uint8_t(net::ReportReason::scamming), "Took my 5000 credits\nand left"};
    CHECK(std::get<net::PlayerReportSend>(net::decode(net::encode(sent))) == sent);
    CHECK(std::string(net::report_reason_name(uint8_t(net::ReportReason::bots))) == "Bots or multiboxing");
    CHECK(std::string(net::report_reason_name(99)) == "Other");
    // Untrusted text: escape sequences, control characters and text-direction overrides out.
    CHECK(clean_report_text("a\x1b[2Jb\x07-c\td", 100, false) == "a [2Jb -c d");
    CHECK(clean_report_text("line one\r\n\n\nline two  ", 100, true) == "line one\nline two");
    CHECK(clean_report_text("x\xE2\x80\xAEyz\xC2\x9B!", 100, false) == "xyz!");  // U+202E, U+009B
    CHECK(clean_report_text("h\xC3\xA9llo", 3, false) == "h\xC3\xA9l");              // cut by characters
    CHECK(clean_report_text(std::string(5000, 'x'), 1000, false).size() == 1000);
}

void test_player_report_store() {
    const auto path = std::filesystem::temp_directory_path() / "swbfo_player_report_test.sqlite";
    std::filesystem::remove(path);
    PlayerReport a;
    a.reporter = "Ahsoka";
    a.account = 42;
    a.target = "Bossk";
    a.target_account = 43;
    a.server = "tatooine-1";
    a.location = "Tatooine";
    a.reason = "Offensive name";
    a.text = "line one\nline two";
    a.evidence = "[chat] hello\n[say] there";
    {
        SqliteCharacterStore store(path.string());
        CHECK(store.record_player_report(a) == 1);
        PlayerReport b = a;
        b.reporter = "Han";
        b.account = 44;
        b.reported_at = 1700000000;
        CHECK(store.record_player_report(b) == 2);
        const auto all = store.list_player_reports(10);
        CHECK(all.size() == 2 && all[0].reporter == "Han" && all[1].reporter == "Ahsoka");  // newest first
        CHECK(all[0].reported_at == 1700000000 && all[1].reported_at > 1700000000);
        CHECK(all[1].account == 42 && all[1].target == "Bossk" && all[1].target_account == 43 &&
              all[1].server == "tatooine-1" && all[1].location == "Tatooine" && all[1].reason == "Offensive name" &&
              all[1].text == a.text && all[1].evidence == a.evidence);
        CHECK(store.list_player_reports(1).size() == 1);
        CHECK(store.count_player_reports_by(42, 0) == 1 && store.count_player_reports_by(44, 0) == 1);
        CHECK(store.count_player_reports_by(44, 1700000001) == 0 && store.count_player_reports_by(0, 0) == 0);
        CHECK(store.list_bugs(10).empty());  // (the bug reports' own table)
    }
    {
        SqliteCharacterStore store(path.string());  // kept, and cleared
        CHECK(store.list_player_reports(10).size() == 2);
        CHECK(store.clear_player_reports() == 2 && store.list_player_reports(10).empty());
    }
    std::filesystem::remove(path);
    MemoryCharacterStore memory;
    for (int64_t i = 0; i < max_player_reports; ++i) CHECK(memory.record_player_report(a) == i + 1);
    CHECK(memory.record_player_report(a) == 0);  // full: refused
    CHECK(memory.count_player_reports_by(42, 0) == max_player_reports);
    CHECK(memory.clear_player_reports() == max_player_reports && memory.record_player_report(a) != 0);
}

void test_player_report_through_a_server() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    MemoryCharacterStore store;
    const auto greedo = store.create_character({0, "Greedo", {0, 0, 0}, 0, "rodian", "male"});
    store.set_extra(greedo.id, "account", "77");
    int64_t wall = 1'800'000'000;
    ServerConfig config;
    config.planet = "Tatooine";
    config.wall_clock = [&] { return wall; };
    GameServer server(server_link, world, config, &store);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bossk"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            b.update(now);
            server.update(now);
        }
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    const auto report = [&](const std::string& target, int reason, const std::string& text) {
        CHECK(a.send_player_report(target, reason, text));
        run(0.5);
        return notice_of(a);
    };
    // What Bossk said is the evidence: 25 lines, 20 kept; a line of Ahsoka's isn't theirs.
    for (int i = 1; i <= 25; ++i) {
        b.send_chat(std::format("insult {}", i));
        run(1.6);
    }
    a.send_chat("stop it");
    run(1.6);
    b.send_chat("/w Ahsoka you'll see");
    run(1.6);
    b.send_chat("/me laughs");
    run(1.6);

    // Not themselves (any case), not a stranger, not nothing: told so, and the minute isn't spent.
    CHECK(report("ahsoka", 0, "me") == "Report not sent: you can't report yourself.");
    CHECK(report("Nobody At All", 0, "x").starts_with("Report not sent: there's no player named Nobody At All"));
    CHECK(report("   ", 0, "x") == "Report not sent: say which player.");
    CHECK(store.list_player_reports(10).empty());

    // A real one (their name's case as it is; the escape sequence cleaned out).
    CHECK(report("bOSSK", int(net::ReportReason::harassment), "Keeps\x1b[31m insulting me") ==
          "Report sent. Thank you.");
    auto kept = store.list_player_reports(10);
    CHECK(kept.size() == 1);
    if (!kept.empty()) {
        const PlayerReport& r = kept[0];
        CHECK(r.reporter == "Ahsoka" && r.target == "Bossk" && r.reason == "Harassment or hate speech" &&
              r.text == "Keeps [31m insulting me" && r.server == "local" && r.location == "Tatooine" &&
              r.reported_at == wall && r.account == 0 && r.target_account == 0);
        // The last 20 lines of theirs: insults 7 to 25, the whisper and the emote; nothing of Ahsoka's.
        std::vector<std::string> lines;
        for (size_t at = 0; at < r.evidence.size();) {
            const size_t end = r.evidence.find('\n', at);
            lines.push_back(r.evidence.substr(at, end == std::string::npos ? end : end - at));
            at = end == std::string::npos ? r.evidence.size() : end + 1;
        }
        CHECK(lines.size() == 20);
        if (lines.size() == 20) {
            CHECK(lines[0] == "[chat] insult 8" && lines[17] == "[chat] insult 25");
            CHECK(lines[18] == "[whisper] you'll see" && lines[19].starts_with("[emote] ") &&
                  lines[19].find("laughs") != std::string::npos);
        }
        CHECK(r.evidence.find("stop it") == std::string::npos);
    }
    // Another within the minute: refused, nothing more kept; a minute on, taken.
    CHECK(report("Bossk", 1, "again") == "Report not sent: one a minute, please; wait a moment and send it again.");
    CHECK(store.list_player_reports(10).size() == 1);
    wall += 61;
    run(61.0);
    // Offline but saved: a known character; their account is stamped.
    CHECK(report("Greedo", int(net::ReportReason::offensive_name), "") == "Report sent. Thank you.");
    kept = store.list_player_reports(10);
    CHECK(kept.size() == 2 && kept[0].target == "Greedo" && kept[0].target_account == 77 &&
          kept[0].reason == "Offensive name" && kept[0].text.empty() && kept[0].evidence.empty());
    // A hub's battle: handed to the hook; the hook refusing is told.
    std::vector<PlayerReport> handed;
    int64_t answer = 7;
    server.on_player_report = [&](const PlayerReport& r) {
        handed.push_back(r);
        return answer;
    };
    wall += 61;
    run(61.0);
    CHECK(report("Bossk", int(net::ReportReason::cheating), "Flying") == "Report sent. Thank you.");
    CHECK(handed.size() == 1 && handed[0].reason == "Cheating or exploits" && store.list_player_reports(10).size() == 2);
    answer = 0;
    wall += 61;
    run(61.0);
    CHECK(report("Bossk", int(net::ReportReason::bots), "Bot") == "Report not sent: it couldn't be saved; please try later.");
    server.on_player_report = nullptr;
    // A player's day: 20 in all (the four above counted), then none till the day is out.
    int accepted = 4;
    std::string last;
    for (int i = 0; i < 30; ++i) {
        wall += 61;
        run(61.0);
        last = report("Bossk", 0, "again");
        if (last != "Report sent. Thank you.") break;
        ++accepted;
    }
    CHECK(accepted == 20 && last == "Report not sent: 20 reports a day is the most; try again tomorrow.");
    wall += 86400;
    run(61.0);
    CHECK(report("Bossk", 0, "a new day") == "Report sent. Thank you.");
}

} // namespace

int main() {
    test_wire();
    test_sqlite_store();
    test_memory_store_cap();
    test_through_a_server();
    test_admin_not_limited();
    test_screenshot();
    test_site_shot();
    test_player_report_wire_and_text();
    test_player_report_store();
    test_player_report_through_a_server();
    return swbfo::test::finish("bug_report_test");
}
