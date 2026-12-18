// Join tokens (docs/BACKEND.md): what the accounts API signs, the game server
// reads and judges, and a server with --auth only lets its holders in, each
// to their own account's characters.

#include <monocypher-ed25519.h>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "swbfo/core/auth.h"
#include "swbfo/core/client.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "test.h"

using namespace swbfo::core;
using namespace swbfo::core::net;

namespace {

// Made by web/api/src/crypto.js (signJoinToken) with a key made for this test:
// account 4242 "Kyle" (admin) and account 7 "Jan", both for "galaxy-1",
// expiring at 1800000000.
const char* vector_key = "618bebf2c0c5228bb0935329b71e6c75591e15a8c2e1c10cfd3c9604784966a2";
const char* vector_admin =
    "AZIQAAAAAAAAANJJawAAAAAbVWG5WCiF1DuapUyUik0IAQRLeWxlCGdhbGF4eS0xOqXWigT633E3NzvlVUun1pI5ozo1s48UVzoHcKAvPcVUMQVx12"
    "im2kZIYBD5Jj_9r7OY6uDbQiSIYKb4gXt-BQ";
const char* vector_player =
    "AQcAAAAAAAAAANJJawAAAAD8DPk7KBYjLgVn5-kkhmiBAANKYW4IZ2FsYXh5LTE9Fs6wIMj2DXb2wzO6AX7r7OFBawk8XMQUPYcV8R6BouMZZbyG"
    "QzlEVvmrrwJ2NtgjVWbEpNcgfjVY2LNsiPIP";

uint64_t unix_now() {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::string base64url(const std::vector<uint8_t>& bytes) {
    static const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    uint32_t bits = 0;
    int count = 0;
    for (const uint8_t b : bytes) {
        bits = (bits << 8) | b;
        count += 8;
        while (count >= 6) {
            count -= 6;
            out += digits[(bits >> count) & 63];
        }
    }
    if (count > 0) {
        out += digits[(bits << (6 - count)) & 63];
    }
    return out;
}

// The accounts API's signing, in C++, for tokens that expire relative to now.
struct Signer {
    uint8_t secret[64];
    PublicKey key{};
    uint64_t nonce = 1;
    Signer() {
        uint8_t seed[32];
        for (int i = 0; i < 32; ++i) seed[i] = uint8_t(i * 7 + 3);
        crypto_ed25519_key_pair(secret, key.data(), seed);
    }
    std::string sign(uint64_t account, const std::string& name, const std::string& server, uint64_t expires,
                     bool admin = false) {
        std::vector<uint8_t> body{1};
        for (int i = 0; i < 8; ++i) body.push_back(uint8_t(account >> (8 * i)));
        for (int i = 0; i < 8; ++i) body.push_back(uint8_t(expires >> (8 * i)));
        ++nonce;
        for (int i = 0; i < 16; ++i) body.push_back(uint8_t(i < 8 ? nonce >> (8 * i) : 0));
        body.push_back(admin ? 1 : 0);
        body.push_back(uint8_t(name.size()));
        body.insert(body.end(), name.begin(), name.end());
        body.push_back(uint8_t(server.size()));
        body.insert(body.end(), server.begin(), server.end());
        uint8_t signature[64];
        crypto_ed25519_sign(signature, secret, body.data(), body.size());
        body.insert(body.end(), signature, signature + 64);
        return base64url(body);
    }
};

void test_reading_tokens() {
    const auto key = parse_public_key(vector_key);
    CHECK(key.has_value());
    const auto admin = read_join_token(vector_admin, *key);
    CHECK(admin && admin->account == 4242 && admin->name == "Kyle" && admin->admin && admin->server == "galaxy-1" &&
          admin->expires == 1800000000);
    const auto player = read_join_token(vector_player, *key);
    CHECK(player && player->account == 7 && player->name == "Jan" && !player->admin);
    // Another key, or a changed byte, and it's nobody's.
    PublicKey other = *key;
    other[0] ^= 1;
    CHECK(!read_join_token(vector_admin, other));
    std::string tampered = vector_player;
    tampered[3] = tampered[3] == 'A' ? 'B' : 'A';
    CHECK(!read_join_token(tampered, *key));
    CHECK(!read_join_token("", *key));
    CHECK(!read_join_token("not base64 at all!", *key));
    CHECK(!parse_public_key("abc"));
}

void test_checking_tokens() {
    const auto key = *parse_public_key(vector_key);
    JoinTokenCheck check(key, "galaxy-1");
    const uint64_t before = 1700000000;
    CHECK(check.check(vector_player, before).token.has_value());
    CHECK(!check.check(vector_player, before).token.has_value());  // used once already
    CHECK(check.check(vector_player, before, true).token.has_value());  // an expected arrival
    CHECK(!check.check(vector_admin, 1800000001).token.has_value());  // expired
    CHECK(check.check(vector_admin, 1800000001, true).token.has_value());
    JoinTokenCheck elsewhere(key, "galaxy-2");
    const auto refused = elsewhere.check(vector_admin, before);
    CHECK(!refused.token && refused.refusal.find("another server") != std::string::npos);
}

void test_server_admits_token_holders() {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    Signer signer;
    MemoryCharacterStore store;
    LoopbackHub hub;
    const Endpoint server_at{1, 1};
    LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.auth_key = signer.key;
    config.server_id = "galaxy-1";
    GameServer server{server_link, world, config, &store};
    double now = 0;
    auto run = [&](std::vector<GameClient*> clients, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            server.update(now);
            for (GameClient* c : clients) c->update(now);
        }
    };

    // No token: refused, with a reason that says how to get one.
    LoopbackLink none_link{hub, {2, 1}};
    GameClient none{none_link, world, ClientConfig{.server = server_at, .name = "Kyle"}};
    run({&none}, 0.5);
    CHECK(none.status() == GameClient::Status::refused);
    CHECK(none.refusal().find("launcher") != std::string::npos);

    // A token for another server: refused.
    LoopbackLink wrong_link{hub, {3, 1}};
    ClientConfig wrong_config{.server = server_at, .name = "Kyle"};
    wrong_config.join_token = signer.sign(4242, "Kyle", "galaxy-2", unix_now() + 600);
    GameClient wrong{wrong_link, world, wrong_config};
    run({&wrong}, 0.5);
    CHECK(wrong.status() == GameClient::Status::refused);

    // A good one: in, and the new character is the account's.
    LoopbackLink kyle_link{hub, {4, 1}};
    ClientConfig kyle_config{.server = server_at, .name = "Kyle"};
    kyle_config.join_token = signer.sign(4242, "Kyle", "galaxy-1", unix_now() + 600);
    GameClient kyle{kyle_link, world, kyle_config};
    run({&kyle}, 0.5);
    CHECK(kyle.status() == GameClient::Status::connected);
    const auto saved = store.find_by_name("Kyle");
    CHECK(saved && store.get_extra(saved->id, "account") == "4242");

    // Another account can't take Kyle's character, even with a good token.
    kyle.disconnect();
    run({&kyle}, 0.5);
    LoopbackLink thief_link{hub, {5, 1}};
    ClientConfig thief_config{.server = server_at, .name = "Kyle"};
    thief_config.join_token = signer.sign(7, "Jan", "galaxy-1", unix_now() + 600);
    GameClient thief{thief_link, world, thief_config};
    run({&thief}, 0.5);
    CHECK(thief.status() == GameClient::Status::refused);
    CHECK(thief.refusal().find("another account") != std::string::npos);

    // The server's own machine needs no token (the deploy probe, its bots).
    LoopbackLink local_link{hub, {0x7F000001, 7}};
    GameClient local{local_link, world, ClientConfig{.server = server_at, .name = "deploy-probe"}};
    run({&local}, 0.5);
    CHECK(local.status() == GameClient::Status::connected);

    // Kyle comes back later (from a battle, say) with the same, now spent
    // token: let back in, being the account that joined as Kyle.
    LoopbackLink back_link{hub, {6, 1}};
    GameClient back{back_link, world, kyle_config};
    run({&back}, 0.5);
    CHECK(back.status() == GameClient::Status::connected);

    // A second character of the account while Kyle plays: refused (one
    // character at a time, no multiboxing).
    LoopbackLink twin_link{hub, {9, 1}};
    ClientConfig alt_config = kyle_config;
    alt_config.name = "Katarn";
    GameClient twin{twin_link, world, alt_config};
    run({&back, &twin}, 0.5);
    CHECK(twin.status() == GameClient::Status::refused);
    CHECK(twin.refusal().find("one character at a time") != std::string::npos);
    CHECK(!store.find_by_name("Katarn"));

    // Once Kyle has left, a new character made in the same game (its one
    // token spent): in, and the account's.
    back.disconnect();
    run({&back}, 0.5);
    LoopbackLink alt_link{hub, {8, 1}};
    GameClient alt{alt_link, world, alt_config};
    run({&alt}, 0.5);
    CHECK(alt.status() == GameClient::Status::connected);
    const auto alt_saved = store.find_by_name("Katarn");
    CHECK(alt_saved && store.get_extra(alt_saved->id, "account") == "4242");

    // Whose a character is, for a battle's bug report (they came by ticket):
    // playing, or not (the saved character's), and no one for strangers.
    CHECK(server.account_of("Kyle") == 4242 && server.account_of("Katarn") == 4242);
    CHECK(server.account_of("deploy-probe") == 0 && server.account_of("Nobody") == 0);
    alt.disconnect();
    run({&alt}, 0.5);
    CHECK(server.account_of("Kyle") == 4242);

    // New characters' names (swbfo.com/rules): nothing offensive, nothing
    // passing for staff; refused before any character is made.
    for (const char* name : {"Sh1t Head", "Server Admin"}) {
        LoopbackLink bad_link{hub, {10, 1}};
        ClientConfig bad_config{.server = server_at, .name = name};
        bad_config.join_token = signer.sign(31, name, "galaxy-1", unix_now() + 600);
        GameClient bad{bad_link, world, bad_config};
        run({&bad}, 0.5);
        CHECK(bad.status() == GameClient::Status::refused);
        CHECK(bad.refusal().find(std::string(name) == "Server Admin" ? "staff" : "offensive") != std::string::npos);
        CHECK(!store.find_by_name(name));
    }

    // An admin's account may play two at once (testing).
    LoopbackLink rahm_link{hub, {11, 1}};
    ClientConfig rahm_config{.server = server_at, .name = "Rahm"};
    rahm_config.join_token = signer.sign(55, "Rahm", "galaxy-1", unix_now() + 600, true);
    GameClient rahm{rahm_link, world, rahm_config};
    run({&rahm}, 0.5);
    LoopbackLink kota_link{hub, {12, 1}};
    ClientConfig kota_config = rahm_config;
    kota_config.name = "Kota";
    GameClient kota{kota_link, world, kota_config};
    run({&rahm, &kota}, 0.5);
    CHECK(rahm.status() == GameClient::Status::connected && kota.status() == GameClient::Status::connected);
}

// Game Masters (docs/GM.md): an admin account's character made as one is
// one; a player account's asking is made a normal character.
void test_game_masters_need_an_admin() {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    Signer signer;
    MemoryCharacterStore store;
    LoopbackHub hub;
    const Endpoint server_at{1, 1};
    LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.auth_key = signer.key;
    config.server_id = "galaxy-1";
    GameServer server{server_link, world, config, &store};
    double now = 0;
    auto run = [&](std::vector<GameClient*> clients, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            server.update(now);
            for (GameClient* c : clients) c->update(now);
        }
    };
    LoopbackLink admin_link{hub, {2, 1}};
    ClientConfig admin_config{.server = server_at, .name = "Overseer"};
    admin_config.join_token = signer.sign(4242, "Kyle", "galaxy-1", unix_now() + 600, true);
    admin_config.gm = true;
    GameClient admin{admin_link, world, admin_config};
    LoopbackLink player_link{hub, {3, 1}};
    ClientConfig player_config{.server = server_at, .name = "Pretender"};
    player_config.join_token = signer.sign(7, "Jan", "galaxy-1", unix_now() + 600);
    player_config.gm = true;
    GameClient player{player_link, world, player_config};
    run({&admin, &player}, 0.5);
    CHECK(admin.status() == GameClient::Status::connected && player.status() == GameClient::Status::connected);
    CHECK(admin.player_status().admin && admin.player_status().gm);
    CHECK(!player.player_status().admin && !player.player_status().gm);
    const auto overseer = store.find_by_name("Overseer");
    const auto pretender = store.find_by_name("Pretender");
    CHECK(overseer && store.get_extra(overseer->id, "gm") == "1");
    CHECK(pretender && store.get_extra(pretender->id, "gm").empty());
    // The same account's normal character (not asked for as a Game Master)
    // is an admin's, but no Game Master.
    LoopbackLink alt_link{hub, {4, 1}};
    ClientConfig alt_config{.server = server_at, .name = "Kyle"};
    alt_config.join_token = signer.sign(4242, "Kyle", "galaxy-1", unix_now() + 600, true);
    GameClient alt{alt_link, world, alt_config};
    run({&admin, &player, &alt}, 0.5);
    CHECK(alt.status() == GameClient::Status::connected && alt.player_status().admin && !alt.player_status().gm);
}

// A character deleted on the player's machine and made again under the same
// name (Hello::fresh) starts anew instead of resuming the old one; another
// account's asking is still refused, and a plain rejoin resumes.
void test_fresh_character_replaces_old() {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    Signer signer;
    MemoryCharacterStore store;
    LoopbackHub hub;
    const Endpoint server_at{1, 1};
    LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.auth_key = signer.key;
    config.server_id = "galaxy-1";
    GameServer server{server_link, world, config, &store};
    double now = 0;
    auto run = [&](std::vector<GameClient*> clients, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            server.update(now);
            for (GameClient* c : clients) c->update(now);
        }
    };
    ClientConfig first_config{.server = server_at, .name = "Mara"};
    first_config.join_token = signer.sign(4242, "Kyle", "galaxy-1", unix_now() + 600);
    LoopbackLink first_link{hub, {2, 1}};
    GameClient first{first_link, world, first_config};
    run({&first}, 0.5);
    CHECK(first.status() == GameClient::Status::connected);
    first.disconnect();
    run({&first}, 0.5);
    const auto old_record = store.find_by_name("Mara");
    CHECK(old_record.has_value());
    if (!old_record) return;
    store.update_economy(old_record->id, 12345, 0, 999, 0);
    store.set_extra(old_record->id, "inspiration", "kept?");

    // Another account's fresh character by that name: refused, nothing lost.
    ClientConfig thief_config{.server = server_at, .name = "Mara"};
    thief_config.join_token = signer.sign(7, "Jan", "galaxy-1", unix_now() + 600);
    thief_config.fresh = true;
    LoopbackLink thief_link{hub, {3, 1}};
    GameClient thief{thief_link, world, thief_config};
    run({&thief}, 0.5);
    CHECK(thief.status() == GameClient::Status::refused);
    CHECK(store.find_by_name("Mara") && store.find_by_name("Mara")->id == old_record->id);

    // The account's own: a new record, none of the old one's credits or extras.
    ClientConfig fresh_config = first_config;
    fresh_config.fresh = true;
    LoopbackLink fresh_link{hub, {4, 1}};
    GameClient fresh{fresh_link, world, fresh_config};
    run({&fresh}, 0.5);
    CHECK(fresh.status() == GameClient::Status::connected);
    const auto new_record = store.find_by_name("Mara");
    CHECK(new_record && new_record->id != old_record->id && new_record->credits != 12345);
    CHECK(new_record && store.get_extra(new_record->id, "inspiration").empty());
    CHECK(new_record && store.get_extra(new_record->id, "account") == "4242");
    CHECK(!store.find(old_record->id));
    fresh.disconnect();
    run({&fresh}, 0.5);

    // Coming back normally (no flag) resumes the new one.
    LoopbackLink back_link{hub, {5, 1}};
    GameClient back{back_link, world, first_config};
    run({&back}, 0.5);
    CHECK(back.status() == GameClient::Status::connected);
    CHECK(new_record && store.find_by_name("Mara") && store.find_by_name("Mara")->id == new_record->id);
}

// A queued battle's players are who the hub checked them in as (its ticket
// carries their account and an admin's rights; the battle takes no join
// token): their bug and player reports carry their accounts, a player isn't
// an admin there, and a character off in a battle counts against the
// account's one character at a time.
void test_battles_keep_the_hubs_accounts() {
    const Heightfield ground(2, 200.0, -100, -100, std::vector<float>(4, 0.0f));
    const World world(ground);
    Signer signer;
    MemoryCharacterStore store;

    Battlefield field;
    field.name = "Dunes";
    field.min_x = field.min_z = -90;
    field.max_x = field.max_z = 90;
    Loadout trooper;
    trooper.name = "Trooper";
    field.teams = {Team{"Rebellion", {trooper}}, Team{"Empire", {trooper}}};
    field.posts = {{"North", {0, 0, -20}, 5, 0, true}, {"South", {0, 0, 20}, 5, 1, true}};
    HubConfig hub_cfg;
    hub_cfg.name = "Mos Eisley";
    hub_cfg.sides = {"Rebellion", "Empire"};
    hub_cfg.battlefields = {{"dunes", field, {0, 1}}};
    hub_cfg.recruiters = {{"Terminal", {0, 0, 0}, 10}};
    hub_cfg.team_size = 1;
    hub_cfg.queue_time = 0.05;
    hub_cfg.return_delay = 0.1;

    // Players from another machine (not 127.0.0.1): the hub wants their tokens.
    struct LoopNet : HubNetwork {
        LoopbackHub hub;
        uint16_t next_port = 100;
        std::unique_ptr<Link> open_server(uint16_t& port) override {
            port = next_port++;
            return std::make_unique<LoopbackLink>(hub, Endpoint{1, port});
        }
        std::unique_ptr<Link> open_client() override {
            return std::make_unique<LoopbackLink>(hub, Endpoint{2, next_port++});
        }
        Endpoint local(uint16_t port) const override { return {1, port}; }
    } network;
    uint16_t hub_port = 0;
    auto hub_link = network.open_server(hub_port);
    ServerConfig config;
    config.auth_key = signer.key;
    config.server_id = "galaxy-1";
    GameServer hub_server(*hub_link, world, config, &store);
    Hub hub(hub_server, hub_port, world, hub_cfg, network);
    hub.load_battle_world = [](const Battlefield&) { return std::shared_ptr<const World>{}; };

    // Jan (a player's account) for the Rebellion, Landon (an admin's) for the Empire.
    const auto session_config = [&](const std::string& name, uint64_t account, bool admin) {
        ClientConfig c{.server = {1, hub_port}, .name = name};
        c.join_token = signer.sign(account, name, "galaxy-1", unix_now() + 600, admin);
        return c;
    };
    const auto finder = [&](const std::string&) -> std::optional<Battlefield> { return field; };
    auto jan_link = network.open_client();
    auto landon_link = network.open_client();
    ClientSession jan(*jan_link, world, session_config("Jan", 7, false), finder);
    ClientSession landon(*landon_link, world, session_config("Landon", 2, true), finder);
    std::vector<GameClient*> others;
    double now = 0;
    const auto run = [&](double seconds, const std::function<bool()>& done = {}) {
        // (A millisecond of real time a tick: the hub loads the battle's world on another thread.)
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            jan.update(now);
            landon.update(now);
            for (GameClient* c : others) c->update(now);
            hub_server.update(now);
            hub.update(now);
            if (done && done()) return;
        }
    };
    bool jan_queued = false, landon_queued = false;
    const auto in_battle = [](ClientSession& s) {
        return s.generation() == 1 && s.client().match() && s.client().status() == GameClient::Status::connected;
    };
    run(10.0, [&] {
        if (jan.generation() == 0 && jan.client().spawned() && !jan_queued) {
            jan.client().queue(0);
            jan_queued = true;
        }
        if (landon.generation() == 0 && landon.client().spawned() && !landon_queued) {
            landon.client().queue(1);
            landon_queued = true;
        }
        return in_battle(jan) && in_battle(landon);
    });
    CHECK(in_battle(jan) && in_battle(landon) && hub.battle_servers().size() == 1);
    if (!in_battle(jan) || !in_battle(landon) || hub.battle_servers().size() != 1) return;
    run(0.5);
    const GameServer& battle = *hub.battle_servers()[0];
    CHECK(battle.account_of("Jan") == 7 && battle.account_of("Landon") == 2);
    // An admin there only if the hub knew them as one (a battle has no --auth of its own).
    CHECK(!jan.client().player_status().admin && landon.client().player_status().admin);

    // Their reports from the battle: in the hub's store, with their accounts.
    CHECK(landon.client().send_bug_report("In a battle", ""));
    run(0.5);
    const std::vector<BugReport> bugs = store.list_bugs(10);
    CHECK(bugs.size() == 1 && bugs[0].reporter == "Landon" && bugs[0].account == 2 &&
          bugs[0].location == "battle Dunes");
    CHECK(jan.client().send_player_report("Landon", int(ReportReason::cheating), "Flying"));
    run(0.5);
    const std::vector<PlayerReport> reports = store.list_player_reports(10);
    CHECK(reports.size() == 1 && reports[0].reporter == "Jan" && reports[0].account == 7 &&
          reports[0].target == "Landon" && reports[0].target_account == 2);

    // Another of Jan's characters while Jan fights (gone from the hub's
    // server): refused at the hub (one character at a time). An admin's
    // account may play two.
    run(3.5);
    CHECK(!hub_server.entity_named("Jan") && !hub_server.entity_named("Landon"));
    auto kota_link = network.open_client();
    GameClient kota(*kota_link, world, session_config("Kota", 7, false));
    auto rahm_link = network.open_client();
    GameClient rahm(*rahm_link, world, session_config("Rahm", 2, true));
    others = {&kota, &rahm};
    run(0.5);
    CHECK(kota.status() == GameClient::Status::refused);
    CHECK(kota.refusal().find("Jan on your account is still in the game") != std::string::npos);
    CHECK(!store.find_by_name("Kota"));
    CHECK(rahm.status() == GameClient::Status::connected);

    // Jan leaves the battle for the hub: the ticket he came with lets nobody
    // back in (a client keeping it can't fight there as Jan while the
    // account plays another character in the world).
    others.clear();
    const ClientConfig in_battle_as = jan.client().config();
    CHECK(in_battle_as.ticket != 0);
    jan.client().service(ServiceRequest::leave_match, "", 0, 0);
    run(10.0, [&] {
        return jan.generation() == 2 && jan.client().status() == GameClient::Status::connected &&
               !jan.client().match();
    });
    CHECK(jan.generation() == 2 && jan.client().status() == GameClient::Status::connected);
    run(3.5);
    CHECK(battle.account_of("Jan") == 0 && battle.account_of("Landon") == 2);  // gone; the battle goes on
    auto again_link = network.open_client();
    GameClient again(*again_link, world, in_battle_as);
    others = {&again};
    run(0.5);
    CHECK(again.status() == GameClient::Status::refused);
    CHECK(again.refusal().find("only admits players sent by its hub") != std::string::npos);
    CHECK(battle.account_of("Jan") == 0);
}

} // namespace

int main() {
    test_reading_tokens();
    test_checking_tokens();
    test_server_admits_token_holders();
    test_game_masters_need_an_admin();
    test_fresh_character_replaces_old();
    test_battles_keep_the_hubs_accounts();
    return swbfo::test::finish("auth_test");
}
