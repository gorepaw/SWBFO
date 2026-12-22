// Friends and ignores (docs/SOCIAL.md; groups.h, server_social.cpp): the
// chat's commands and their answers, the lists saved and read back after a
// restart, an ignored player's chat, whispers, emotes and invites kept from
// whoever ignores them, and friends' places sent only to a friend who has
// them back, on the same server.

#include <algorithm>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "swbfo/core/chat.h"
#include "swbfo/core/client.h"
#include "swbfo/core/groups.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

// A database file in the temp folder, deleted before and after.
struct TempDatabase {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "swbfo_social_test.sqlite";
    TempDatabase() { remove(); }
    ~TempDatabase() { remove(); }
    void remove() const {
        for (const char* suffix : {"", "-wal", "-shm"}) std::filesystem::remove(path.string() + suffix);
    }
};

void test_commands_and_wire() {
    using K = ChatCommand::Kind;
    CHECK(parse_chat_command("/friend Bossk").kind == K::friend_add && parse_chat_command("/friend Bossk").name == "Bossk");
    CHECK(parse_chat_command("/addfriend Cad").kind == K::friend_add);
    CHECK(parse_chat_command("/FRIEND").kind == K::friend_add && parse_chat_command("/friend").name.empty());
    CHECK(parse_chat_command("/unfriend Cad").kind == K::friend_remove && parse_chat_command("/removefriend Cad").name == "Cad");
    CHECK(parse_chat_command("/friends").kind == K::friends && parse_chat_command("/friendlist").kind == K::friends);
    CHECK(parse_chat_command("/ignore Cad extra").kind == K::ignore_add && parse_chat_command("/ignore Cad extra").name == "Cad");
    CHECK(parse_chat_command("/unignore Cad").kind == K::ignore_remove);
    CHECK(parse_chat_command("/ignores").kind == K::ignores && parse_chat_command("/ignorelist").kind == K::ignores);

    net::SocialSync sync;
    sync.revision = 5;
    sync.friends = {{"Bossk", "Tatooine", true, true, -120.0f, 44.0f}, {"Cad", "", false, false, 0, 0},
                    {"Dengar", "Naboo", true, false, 0, 0}};
    sync.ignores = {"Greedo"};
    CHECK(std::get<net::SocialSync>(net::decode(net::encode(sync))) == sync);
    CHECK(std::get<net::SocialAck>(net::decode(net::encode(net::SocialAck{11}))).revision == 11);
    // Not shown: no place on the wire (none comes back).
    net::SocialSync hidden;
    hidden.friends = {{"Cad", "Naboo", true, false, 3.0f, 4.0f}};
    const auto back = std::get<net::SocialSync>(net::decode(net::encode(hidden)));
    CHECK(back.friends.size() == 1 && back.friends[0].x == 0 && back.friends[0].z == 0);
}

void test_roster_and_channel() {
    GroupRoster r;
    CHECK(!r.has_social("Ann") && r.social("Ann").friends.empty());
    const uint64_t before = r.social_revision();
    r.set_social("Ann", {{"Ben"}, {"Cal"}});
    CHECK(r.has_social("Ann") && r.social_revision() > before);
    CHECK(r.befriends("Ann", "ben") && !r.befriends("Ben", "Ann"));
    CHECK(r.ignores("Ann", "CAL") && !r.ignores("Ann", "Ben") && !r.ignores("Zed", "Ann"));

    // An ignored player's lines aren't sent to whoever ignores them: theirs
    // to everyone, said aloud, emoted, to the group, whispered; the system's
    // and your own whispers to them still are.
    ChatChannel chat;
    chat.arrive("Ann");
    chat.arrive("Cal");
    const uint32_t start = chat.latest();
    chat.say("Cal", "hello all");
    chat.local(ChatKind::say, "Cal", 4, "psst", {"Ann", "Cal"});
    chat.local(ChatKind::emote, "Cal", 4, "Cal waves.", {"Ann", "Cal"});
    chat.group("Cal", "pull", {"Ann", "Cal"});
    chat.whisper("Cal", "Ann", "hi Ann");
    chat.whisper("Ann", "Cal", "go away");
    chat.notice("Ann", "Cal is ignoring you.");
    chat.say("Ben", "hi");
    const std::vector<ChatLine> seen = chat.since_for("Ann", start, chat_kept, {"cal"});
    CHECK(seen.size() == 3);
    CHECK(std::none_of(seen.begin(), seen.end(), [](const ChatLine& l) {
        return l.from == "Cal" && l.kind != ChatKind::whisper_out;
    }));
    CHECK(std::any_of(seen.begin(), seen.end(), [](const ChatLine& l) { return l.kind == ChatKind::whisper_out; }));
    CHECK(std::any_of(seen.begin(), seen.end(), [](const ChatLine& l) { return l.kind == ChatKind::notice; }));
    CHECK(chat.since_for("Ann", start).size() == 8);  // (ignoring no one)
}

// One or two planets' servers in a process (sharing the chat and the
// roster, as a galaxy's do), with players on them.
struct Process {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    std::shared_ptr<ChatChannel> chat = std::make_shared<ChatChannel>();
    std::shared_ptr<GroupRoster> groups = std::make_shared<GroupRoster>();
    std::vector<std::unique_ptr<net::LoopbackLink>> server_links;
    std::vector<std::unique_ptr<GameServer>> servers;
    struct Player {
        std::unique_ptr<net::LoopbackLink> link;
        std::unique_ptr<GameClient> client;
        std::vector<ChatLine> seen;
    };
    std::vector<std::unique_ptr<Player>> players;
    double now = 0;

    explicit Process(CharacterStore* store, std::vector<std::string> planets = {"Tatooine"}) {
        for (size_t i = 0; i < planets.size(); ++i) {
            ServerConfig config;
            config.pvp_enabled = false;
            config.spawn = {0, 0, 0};
            config.planet = planets[i];
            config.chat = chat;
            config.groups = groups;
            server_links.push_back(std::make_unique<net::LoopbackLink>(links, net::Endpoint{1, uint16_t(1 + i)}));
            servers.push_back(std::make_unique<GameServer>(*server_links.back(), world, config, store));
        }
    }
    Player& join(const std::string& name, size_t server = 0) {
        static uint16_t port = 100;
        auto p = std::make_unique<Player>();
        p->link = std::make_unique<net::LoopbackLink>(links, net::Endpoint{2, port++});
        p->client = std::make_unique<GameClient>(
            *p->link, world, ClientConfig{.server = {1, uint16_t(1 + server)}, .name = name});
        players.push_back(std::move(p));
        return *players.back();
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            for (auto& s : servers) s->update(now);
            for (auto& p : players) {
                if (!p->client) continue;
                p->client->update(now);
                for (ChatLine& l : p->client->take_chat()) p->seen.push_back(std::move(l));
            }
        }
    }
    void leave(Player& p) {
        p.client->disconnect();
        run(0.3);
        p.client.reset();
    }
    void place(GameServer& server, const GameClient& who, double x, double z) {
        MoveState state = *server.state_of(who.entity_id());
        state.position = {x, 0, z};
        state.velocity = {};
        server.set_state(who.entity_id(), state);
    }
    static bool told(const Player& p, const std::string& part) {
        return std::any_of(p.seen.begin(), p.seen.end(),
                           [&](const ChatLine& l) { return l.text.find(part) != std::string::npos; });
    }
    static const net::FriendState* friend_of(const GameClient& who, const std::string& name) {
        for (const net::FriendState& f : who.social().friends) {
            if (f.name == name) return &f;
        }
        return nullptr;
    }
};

// The commands' answers, the caps, and the lists saved and read back after a restart.
void test_commands_saved() {
    TempDatabase database;
    {
        SqliteCharacterStore store(database.path);
        for (int i = 0; i < int(friends_max) + 1; ++i) store.create(std::format("Fan{}", i), {0, 0, 0}, 0);
        Process p(&store);
        auto& ahsoka = p.join("Ahsoka");
        auto& bossk = p.join("Bossk");
        auto& cad = p.join("Cad");
        p.run(0.6);
        CHECK(ahsoka.client->spawned() && bossk.client->spawned() && cad.client->spawned());
        p.leave(bossk);  // (offline now: a saved character still found by name)

        ahsoka.client->send_chat("/friend Nobody");
        ahsoka.client->send_chat("/friend ahsoka");
        ahsoka.client->send_chat("/friend BOSSK");
        p.run(0.5);
        CHECK(Process::told(ahsoka, "No one is called \"Nobody\""));
        CHECK(Process::told(ahsoka, "You can't add yourself"));
        CHECK(Process::told(ahsoka, "Bossk is now on your friends list"));
        ahsoka.client->send_chat("/friend bossk");
        ahsoka.client->send_chat("/ignore cad");
        ahsoka.client->send_chat("/ignore Cad");
        ahsoka.client->send_chat("/ignore Ahsoka");
        p.run(0.5);
        CHECK(Process::told(ahsoka, "Bossk is already on your friends list"));
        CHECK(Process::told(ahsoka, "You're ignoring Cad now"));
        CHECK(Process::told(ahsoka, "You're already ignoring Cad"));
        CHECK(Process::told(ahsoka, "You can't ignore yourself"));
        ahsoka.client->send_chat("/friends");
        ahsoka.client->send_chat("/ignores");
        p.run(0.5);
        CHECK(Process::told(ahsoka, "Friends (1 of 100): Bossk (offline)."));
        CHECK(Process::told(ahsoka, "Ignoring (1 of 100): Cad."));
        CHECK(ahsoka.client->social().friends.size() == 1 && ahsoka.client->social().friends[0].name == "Bossk");
        CHECK(ahsoka.client->social().friends[0].where.empty());  // offline
        CHECK(ahsoka.client->social().ignores == std::vector<std::string>{"Cad"});

        // Friending one ignored stops ignoring them, and the other way round.
        cad.client->send_chat("/friend Ahsoka");
        cad.client->send_chat("/ignore Ahsoka");
        p.run(0.5);
        CHECK(Process::told(cad, "Ahsoka is now on your friends list"));
        CHECK(!Process::told(ahsoka, "Cad added you as a friend"));  // (she ignores him: not told)
        CHECK(Process::told(cad, "and they're off your friends list"));
        CHECK(cad.client->social().friends.empty() && cad.client->social().ignores == std::vector<std::string>{"Ahsoka"});
        cad.client->send_chat("/unignore ahsoka");
        cad.client->send_chat("/unignore ahsoka");
        cad.client->send_chat("/unfriend Bossk");
        p.run(0.5);
        CHECK(Process::told(cad, "You're no longer ignoring Ahsoka"));
        CHECK(Process::told(cad, "You're not ignoring ahsoka"));
        CHECK(Process::told(cad, "Bossk isn't on your friends list"));

        // Full at friends_max.
        for (int i = 0; i < int(friends_max); ++i) {
            cad.client->send_chat(std::format("/friend fan{}", i));
            if (i % 20 == 19) p.run(0.4);
        }
        p.run(0.5);
        CHECK(cad.client->social().friends.size() == friends_max);
        cad.client->send_chat(std::format("/friend Fan{}", friends_max));
        p.run(0.5);
        CHECK(Process::told(cad, "Your friends list is full (100)"));
        CHECK(cad.client->social().friends.size() == friends_max);
        CHECK(cad.client->social().friends[0].name == "Fan0");  // (as the character's name is written)
    }
    // A restart: the lists are as they were.
    {
        SqliteCharacterStore store(database.path);
        Process p(&store);
        auto& ahsoka = p.join("Ahsoka");
        auto& cad = p.join("Cad");
        p.run(1.5);
        CHECK(ahsoka.client->social().friends.size() == 1 && ahsoka.client->social().friends[0].name == "Bossk");
        CHECK(ahsoka.client->social().ignores == std::vector<std::string>{"Cad"});
        CHECK(cad.client->social().friends.size() == friends_max && cad.client->social().ignores.empty());
        ahsoka.client->send_chat("/unfriend Bossk");
        p.run(0.5);
        CHECK(Process::told(ahsoka, "Bossk is off your friends list"));
        CHECK(ahsoka.client->social().friends.empty());
        CHECK(store.load_social(ahsoka.client->character_id()).friends.empty());
        CHECK(store.load_social(ahsoka.client->character_id()).ignores == std::vector<std::string>{"Cad"});
    }
}

// Ignored: what they say, emote and whisper, and their invites, kept from whoever ignores them.
void test_ignore() {
    MemoryCharacterStore store;
    Process p(&store);
    auto& ahsoka = p.join("Ahsoka");
    auto& bossk = p.join("Bossk");
    auto& cad = p.join("Cad");
    p.run(0.6);
    bossk.client->send_chat("/ignore Ahsoka");
    p.run(0.5);
    for (auto* who : {&ahsoka, &bossk, &cad}) who->seen.clear();

    ahsoka.client->send_chat("hello everyone");
    p.run(0.3);
    ahsoka.client->send_chat("/say over here");
    p.run(0.3);
    ahsoka.client->send_chat("/me waves");
    p.run(0.3);
    ahsoka.client->send_chat("/tell bossk you there?");
    p.run(0.3);
    ahsoka.client->send_chat("/invite Bossk");
    p.run(0.5);
    CHECK(!Process::told(bossk, "hello everyone") && Process::told(cad, "hello everyone"));
    CHECK(!Process::told(bossk, "over here") && Process::told(cad, "over here"));
    CHECK(!Process::told(bossk, "Ahsoka waves") && Process::told(cad, "Ahsoka waves"));
    CHECK(!Process::told(bossk, "you there?") && Process::told(ahsoka, "Bossk is ignoring you."));
    CHECK(!Process::told(bossk, "invites you") && bossk.client->group().invite_from.empty());
    CHECK(std::count_if(ahsoka.seen.begin(), ahsoka.seen.end(),
                        [](const ChatLine& l) { return l.text == "Bossk is ignoring you."; }) == 2);
    // Nor can one ignoring whisper or invite whom they ignore.
    bossk.client->send_chat("/w Ahsoka leave me be");
    bossk.client->send_chat("/invite ahsoka");
    p.run(0.5);
    CHECK(!Process::told(ahsoka, "leave me be") && ahsoka.client->group().invite_from.empty());
    CHECK(Process::told(bossk, "You're ignoring Ahsoka: /unignore Ahsoka first."));
    // An invite waiting when you ignore its sender goes.
    cad.client->send_chat("/invite Bossk");
    p.run(0.5);
    CHECK(bossk.client->group().invite_from == "Cad");
    bossk.client->send_chat("/ignore Cad");
    p.run(1.5);
    CHECK(bossk.client->group().invite_from.empty());
    // Unignored: heard again.
    bossk.client->send_chat("/unignore Ahsoka");
    p.run(0.3);
    ahsoka.client->send_chat("back again");
    p.run(0.5);
    CHECK(Process::told(bossk, "back again"));
}

// Friends on the map: only those who have you back, only on your server,
// and only to whoever friended them.
void test_friends_on_map() {
    MemoryCharacterStore store;
    Process p(&store, {"Tatooine", "Naboo"});
    auto& ahsoka = p.join("Ahsoka", 0);
    auto& bossk = p.join("Bossk", 0);
    auto& cad = p.join("Cad", 0);
    auto& dengar = p.join("Dengar", 1);
    p.run(0.6);
    GameServer& tatooine = *p.servers[0];
    p.place(tatooine, *bossk.client, -120, 44);
    p.place(tatooine, *ahsoka.client, 10, 10);
    p.place(tatooine, *cad.client, 30, -30);
    ahsoka.client->send_chat("/friend Bossk");
    ahsoka.client->send_chat("/friend Dengar");
    p.run(1.5);
    // One-way: listed, online and where, but not on the map.
    const net::FriendState* b = Process::friend_of(*ahsoka.client, "Bossk");
    CHECK(b != nullptr && b->where == "Tatooine" && !b->mutual && !b->shown);
    CHECK(Process::told(bossk, "Ahsoka added you as a friend. /friend Ahsoka"));
    bossk.client->send_chat("/friend ahsoka");
    dengar.client->send_chat("/friend Ahsoka");
    p.run(1.5);
    b = Process::friend_of(*ahsoka.client, "Bossk");
    CHECK(b != nullptr && b->mutual && b->shown && b->x == -120.0f && b->z == 44.0f);
    const net::FriendState* a = Process::friend_of(*bossk.client, "Ahsoka");
    CHECK(a != nullptr && a->shown && a->x == 10.0f && a->z == 10.0f);
    // On another planet's server: online and where, never where on it.
    const net::FriendState* d = Process::friend_of(*ahsoka.client, "Dengar");
    CHECK(d != nullptr && d->mutual && d->where == "Naboo" && !d->shown);
    CHECK(Process::friend_of(*dengar.client, "Ahsoka") != nullptr && !Process::friend_of(*dengar.client, "Ahsoka")->shown);
    // Cad has no friends: nobody's place is sent to him.
    CHECK(cad.client->social().friends.empty());
    // Moving: sent again (within a second or so).
    p.place(tatooine, *bossk.client, -100, 60);
    p.run(1.5);
    b = Process::friend_of(*ahsoka.client, "Bossk");
    CHECK(b != nullptr && b->shown && b->x == -100.0f && b->z == 60.0f);
    // Taken off either list: off the map.
    bossk.client->send_chat("/unfriend Ahsoka");
    p.run(1.5);
    b = Process::friend_of(*ahsoka.client, "Bossk");
    CHECK(b != nullptr && !b->mutual && !b->shown);
    ahsoka.client->send_chat("/friends");
    p.run(0.5);
    CHECK(Process::told(ahsoka, "Bossk (Tatooine, hasn't added you)"));
    CHECK(Process::told(ahsoka, "Dengar (Naboo)"));
    // Offline: listed so, nowhere.
    p.leave(dengar);
    p.run(chat_offline_grace + 2);
    d = Process::friend_of(*ahsoka.client, "Dengar");
    CHECK(d != nullptr && d->where.empty() && !d->mutual && !d->shown);
}

} // namespace

int main() {
    test_commands_and_wire();
    test_roster_and_channel();
    test_commands_saved();
    test_ignore();
    test_friends_on_map();
    return swbfo::test::finish("social_test");
}
