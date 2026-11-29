#include <algorithm>
#include <string>
#include <vector>

#include "swbfo/core/chat.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/server.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::core::net::LoopbackHub;
using swbfo::core::net::LoopbackLink;

namespace {

std::vector<std::string> texts(const std::vector<ChatLine>& lines) {
    std::vector<std::string> out;
    for (const ChatLine& line : lines) out.push_back(line.from.empty() ? "* " + line.text : line.from + ": " + line.text);
    return out;
}

// The channel alone: lines cleaned and numbered; online once (on two
// servers at once, or back within the grace), offline after it.
void test_channel() {
    ChatChannel chat;
    chat.arrive("Lando");
    CHECK(texts(chat.since(0)) == std::vector<std::string>{"* Lando has come online."});
    CHECK(chat.say("Lando", "  hello\n  there   ") == 2);
    CHECK(chat.since(1).size() == 1 && chat.since(1)[0].text == "hello there");
    CHECK(chat.say("Lando", " \t ") == 0 && chat.say("", "hi") == 0);  // nothing to say, or no one saying it
    CHECK(chat.say("Lando", std::string(500, 'a')) != 0 && chat.since(2)[0].text.size() == chat_max_length);
    const uint32_t before = chat.latest();
    chat.arrive("Lando");  // a second server (a planet, a battle)
    chat.depart("Lando", 0);
    chat.update(100);
    CHECK(chat.latest() == before && chat.online("Lando"));  // still on the other
    chat.depart("Lando", 100);  // off both: leaving...
    chat.update(105);
    chat.arrive("Lando");  // ...and back within the grace (a starship's hop)
    chat.update(200);
    CHECK(chat.latest() == before);
    chat.depart("Lando", 200);
    chat.update(200 + chat_offline_grace - 1);
    CHECK(chat.latest() == before && chat.online("Lando"));
    chat.update(200 + chat_offline_grace);
    CHECK(chat.since(before).size() == 1 && chat.since(before)[0].text == "Lando has gone offline." &&
          !chat.online("Lando"));
    for (int i = 0; i < 100; ++i) chat.say("Kyle", "spam");
    CHECK(chat.since(0).size() == chat_kept && chat.since(0, 5).size() == 5 &&
          chat.since(0, 5).back().id == chat.latest());
}

// Through a server: two players see each other come online and what each
// says; one saying too much at once is slowed; leaving, offline.
void test_through_a_server() {
    const Heightfield ground(33, 4.0, -64.0, -64.0, std::vector<float>(33 * 33, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    ServerConfig config;
    GameServer server(server_link, world, config);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bossk"});
    std::vector<std::string> seen_a, seen_b;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            b.update(now);
            server.update(now);
            for (const std::string& t : texts(a.take_chat())) seen_a.push_back(t);
            for (const std::string& t : texts(b.take_chat())) seen_b.push_back(t);
        }
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    CHECK(std::count(seen_b.begin(), seen_b.end(), "* Ahsoka has come online.") == 1);
    CHECK(std::count(seen_b.begin(), seen_b.end(), "* Bossk has come online.") == 1);
    a.send_chat("Hello there");
    run(0.5);
    CHECK(std::count(seen_b.begin(), seen_b.end(), "Ahsoka: Hello there") == 1);
    CHECK(std::count(seen_a.begin(), seen_a.end(), "Ahsoka: Hello there") == 1);  // their own too
    // Ten at once: the first chat_burst, then slowed.
    for (int i = 0; i < 10; ++i) b.send_chat("line " + std::to_string(i));
    run(0.5);
    const auto said = std::count_if(seen_a.begin(), seen_a.end(), [](const std::string& t) {
        return t.starts_with("Bossk: line");
    });
    CHECK(said == long(chat_burst));
    run(chat_refill * 2);
    b.send_chat("later");
    run(0.5);
    CHECK(std::count(seen_a.begin(), seen_a.end(), "Bossk: later") == 1);
    // Bossk leaves: offline once the grace is up.
    b.disconnect();
    run(chat_offline_grace + 1.0);
    CHECK(std::count(seen_a.begin(), seen_a.end(), "* Bossk has gone offline.") == 1);
}

} // namespace

int main() {
    test_channel();
    test_through_a_server();
    return swbfo::test::finish("chat_test");
}
