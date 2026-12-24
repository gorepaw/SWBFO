// A city battle's town closing for it (docs/CITY_BATTLES.md, The area): its
// people (the townspeople, quest givers, shopkeepers) leave the server and
// every client for the battle, its terminals are closed, and both come back
// as they were when it ends. Whoever stands at one of them as it's announced
// is told it's closed; a Sabacc match under way in the area is called off
// with the stakes handed back; the town's crafting stations and its bazaar
// terminal refuse work; a quest step that points at someone gone keeps its
// waypoint and is neither failed nor reset, and is done once they're back.
// A client joining mid-battle never gets them; one there at the end does.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "swbfo/core/city_battle.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

class TestNetwork : public HubNetwork {
public:
    explicit TestNetwork(net::LoopbackHub& hub) : hub_(hub) {}
    std::unique_ptr<net::Link> open_server(uint16_t& port) override {
        port = next_port_++;
        return std::make_unique<net::LoopbackLink>(hub_, net::Endpoint{1, port});
    }
    std::unique_ptr<net::Link> open_client() override {
        return std::make_unique<net::LoopbackLink>(hub_, net::Endpoint{next_client_++, 1});
    }
    net::Endpoint local(uint16_t port) const override { return {1, port}; }

private:
    net::LoopbackHub& hub_;
    uint16_t next_port_ = 100;
    uint32_t next_client_ = 1000;
};

bool sees(const GameClient& client, uint32_t entity) {
    const auto remotes = client.remotes();  // (a copy: one, not two, to walk)
    return std::any_of(remotes.begin(), remotes.end(), [&](const net::EntityState& r) { return r.id == entity; });
}

const net::QuestInfo* active_quest(const GameClient& client, const std::string& id) {
    for (const net::QuestInfo& q : client.quests().active) {
        if (q.id == id) return &q;
    }
    return nullptr;
}

// A town's battle on a hub: Alpha, with a quest giver (Mendra), the person
// her errand sends you to (Dusk), a bank, a workbench, a mission terminal
// and a War Terminal inside its area, and a hermit out past it.
void test_town_closes_for_battle() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    GameServer server(hub_link, world, server_config, &store);
    HubConfig config;
    config.name = "Alpha";
    config.recruiters = {{"War Terminal", {0, 0, 20}, 4}};
    config.vendors = {{"Alpha Bank", "bank", {-20, 0, -20}, 4, ""}};
    config.mission_terminals = {{"Alpha Mission Terminal", {-40, 0, 30}, 3, "general"}};
    config.workbenches = {{"Alpha Workbench", {40, 0, -30}, 4, "general"}};
    HubTown alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.radius = 80;  // (its area: 200 m round its middle)
    config.towns = {alpha};
    config.looks = {"object/mobile/shared_dressed_commoner_tatooine_human_male_01.iff"};
    const Vec3 at_mendra{6, 0, 6}, at_dusk{30, 0, 10}, at_hermit{190, 0, 190};
    config.people = {HubPerson{.name = "Mendra", .look = 0, .position = at_mendra},
                     HubPerson{.name = "Dusk", .look = 0, .position = at_dusk},
                     HubPerson{.name = "Hermit", .look = 0, .position = at_hermit}};
    QuestDef errand;
    errand.id = "errand";
    errand.title = "An Errand";
    errand.giver = "Mendra";
    QuestStep to_dusk;
    to_dusk.kind = QuestStepKind::talk_to;
    to_dusk.npc = "Dusk";
    QuestStep back;
    back.kind = QuestStepKind::talk_to;
    back.npc = "Mendra";
    errand.steps = {to_dusk, back};
    config.quests.add(errand);
    Hub hub(server, 1, world, config, network);
    double now = 0;
    std::optional<GameClient> player, late;
    net::LoopbackLink player_link{links, {10, 1}};
    net::LoopbackLink late_link{links, {11, 1}};
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            if (player) player->update(now);
            if (late) late->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    const auto notice = [&] { return player->player_status().notice; };
    player.emplace(player_link, world, ClientConfig{.server = {1, 1}, .name = "Pat"});
    run(1.0);
    CHECK(player->status() == GameClient::Status::connected);
    // The town's people, by name.
    uint32_t mendra = 0, dusk = 0, hermit = 0;
    for (const uint32_t e : server.npcs()) {
        const auto info = server.npc_info(e);
        if (!info) continue;
        if (info->name == "Mendra") mendra = e;
        if (info->name == "Dusk") dusk = e;
        if (info->name == "Hermit") hermit = e;
    }
    CHECK(mendra != 0 && dusk != 0 && hermit != 0);
    const std::vector<uint32_t> people_before = server.npcs();
    // Mendra's errand, taken before the battle: its waypoint is Dusk.
    put(*player, at_mendra + Vec3{1, 0, 0});
    run(0.3);
    player->talk_to(mendra);
    run(0.3);
    player->accept_quest("errand");
    run(0.3);
    const auto errand_step = [&]() -> int {
        const net::QuestInfo* q = active_quest(*player, "errand");
        return q ? int(q->step) : -1;
    };
    const auto points_at_dusk = [&] {
        const net::QuestInfo* q = active_quest(*player, "errand");
        return q != nullptr && q->has_waypoint && std::hypot(q->waypoint.x - at_dusk.x, q->waypoint.z - at_dusk.z) < 1.5;
    };
    CHECK(errand_step() == 0 && points_at_dusk());
    // At the bank as the battle's announced (an admin's, set up on a thread
    // of its own: real time).
    put(*player, {-20, 0, -21});
    run(0.3);
    CHECK(sees(*player, mendra));
    CHECK(server.on_city_battle_request && server.on_city_battle_request("alp").starts_with("A battle for Alpha"));
    for (int i = 0; i < 600 && server.city_battle() == nullptr; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        run(0.1);
    }
    CHECK(server.city_battle() != nullptr);
    if (!server.city_battle()) return;
    // Told the bank's closed (the client closes its screen).
    CHECK(notice().find("The city is under attack: Alpha Bank is closed until the battle ends.") != std::string::npos);
    run(0.5);
    // Its people gone from the server (not simulated, not sent) and from the
    // client; the hermit out past the area stays. The battle's own things
    // stay: its posts, on the client too.
    CHECK(server.npc_info(mendra)->hidden && server.npc_info(dusk)->hidden && !server.npc_info(hermit)->hidden);
    CHECK(!sees(*player, mendra) && !sees(*player, dusk));
    CHECK(server.city_battle()->setup().posts.size() == 8);
    CHECK(player->city_battle() && player->city_battle()->posts.size() == 8);
    // Its terminals refuse: the bank.
    player->service(net::ServiceRequest::bank_deposit_credits, "", 5, 0);
    run(0.3);
    CHECK(notice() == "The town's services are closed during the battle.");
    // The errand's step points at Dusk still, but she's gone: talking to
    // her does nothing, and the errand is neither failed nor reset.
    put(*player, at_dusk + Vec3{1, 0, 0});
    run(0.3);
    player->talk_to(dusk);
    run(0.5);
    CHECK(errand_step() == 0 && points_at_dusk());
    CHECK(notice() == "The town's services are closed during the battle.");
    // One joining mid-battle, by Dusk: never sent her.
    late.emplace(late_link, world, ClientConfig{.server = {1, 1}, .name = "Lee"});
    run(1.0);
    CHECK(late->status() == GameClient::Status::connected);
    put(*late, at_dusk + Vec3{-1, 0, 0});
    run(0.5);
    CHECK(sees(*late, player->entity_id()) && !sees(*late, dusk) && !sees(*late, mendra));
    // Over: everyone back, the same people (the same ids), to the server
    // and to both clients; the errand goes on from where it was.
    server.end_city_battle();
    run(1.0);
    CHECK(server.city_battle() == nullptr && !server.war_zone({0, 0, 0}));
    CHECK(server.npcs() == people_before);
    CHECK(!server.npc_info(mendra)->hidden && !server.npc_info(dusk)->hidden && !server.npc_info(hermit)->hidden);
    CHECK(sees(*player, dusk) && sees(*late, dusk));
    player->talk_to(dusk);
    run(0.5);
    CHECK(errand_step() == 1);
    late->disconnect();
    player->disconnect();
    run(0.3);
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

CityBattleSetup town_setup(Vec3 center, double radius) {
    CityBattleSetup s;
    s.town_name = "Testville";
    s.center = center;
    s.area_radius = radius;
    CommandPost post;
    post.name = "cp";
    post.label = "Post";
    post.position = center + Vec3{30, 0, 0};
    post.radius = 8;
    s.posts = {post};
    for (size_t i = 0; i < s.staging.size(); ++i) s.staging[i] = center + Vec3{double(i) * 10.0, 0, 40};
    s.tickets = 50;
    s.warning = 600;  // (forming all through)
    return s;
}

// A Sabacc match under way at a table in the area as the battle's announced:
// called off, the stake back, the players up from the table; one waiting
// there stops waiting. A table out of the area plays on.
void test_sabacc_called_off() {
    using R = net::ServiceRequest;
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    if (catalog.find("sabacc_plus_1") == nullptr) {
        std::printf("no catalog at %s: skipped\n", root.string().c_str());
        CHECK(false);
        return;
    }
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const char* starter[] = {"sabacc_plus_1", "sabacc_plus_2", "sabacc_plus_3", "sabacc_plus_4", "sabacc_plus_5",
                             "sabacc_minus_1", "sabacc_minus_2", "sabacc_minus_3", "sabacc_minus_4", "sabacc_minus_5"};
    std::string deck;
    for (const char* id : starter) deck += std::string(deck.empty() ? "" : ",") + id;
    MemoryCharacterStore store;
    net::LoopbackHub links;
    const net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink a_link{links, {2, 1}}, b_link{links, {3, 1}}, c_link{links, {4, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    // The cantina's table in the town; another a long way out.
    server.set_vendors({{"Sabacc Table", "gambling", {0, 0, 0}, 6, "Test Gaming"},
                        {"Far Sabacc Table", "gambling", {150, 0, 150}, 6, "Far Gaming"}});
    std::vector<GameClient*> playing;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (GameClient* c : playing) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    uint64_t chars[3] = {};
    {
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Sharper"});
        GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Mark"});
        GameClient c(c_link, world, ClientConfig{.server = server_ep, .name = "Far"});
        playing = {&a, &b, &c};
        run(0.5);
        chars[0] = a.character_id();
        chars[1] = b.character_id();
        chars[2] = c.character_id();
        for (GameClient* p : playing) p->disconnect();
        run(0.3);
        playing.clear();
    }
    for (const uint64_t ch : chars) {
        CHECK(ch != 0);
        for (const char* id : starter) store.grant_item({0, ch, id, ItemGrade::standard, "", "{}", 1});
        store.update_economy(ch, 1000, 0, 0, 0);
    }
    GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Sharper"});
    GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Mark"});
    GameClient c(c_link, world, ClientConfig{.server = server_ep, .name = "Far"});
    playing = {&a, &b, &c};
    run(0.5);
    put(c, {150, 0, 151});
    run(0.3);
    for (GameClient* p : playing) {
        p->service(R::sabacc_open, "", 0, 0);
        p->service(R::sabacc_deck, deck, 0, 0);
    }
    run(0.3);
    // Sharper plays the house for 40; Mark waits for a player at 20; Far
    // plays the house at the far table for 100.
    a.service(R::sabacc_house, "", 40, 0);
    b.service(R::sabacc_seek, "", 20, 0);
    c.service(R::sabacc_house, "", 100, 0);
    run(0.3);
    CHECK(a.sabacc().game != 0 && a.player_status().credits == 960);
    CHECK(b.sabacc().seeking == 20);
    CHECK(c.sabacc().game != 0 && c.player_status().credits == 900);
    // The battle round the cantina (not the far table).
    server.start_city_battle(town_setup({0, 0, 0}, 100));
    run(0.5);
    CHECK(a.sabacc().game == 0 && a.sabacc().table.empty() && a.player_status().credits == 1000);
    CHECK(a.sabacc().note.find("called off") != std::string::npos);
    CHECK(a.player_status().notice.find("The city is under attack: Sabacc Table is closed until the battle ends.") !=
          std::string::npos);
    CHECK(store.find_by_name("Sharper").value_or(CharacterRecord{}).credits == 1000);
    CHECK(b.sabacc().seeking == 0 && b.sabacc().table.empty() && b.player_status().credits == 1000);
    CHECK(c.sabacc().game != 0 && c.player_status().credits == 900);
    CHECK(c.player_status().notice.find("under attack") == std::string::npos);
    // Sitting down again is refused while it's on; getting up never is.
    a.service(R::sabacc_open, "", 0, 0);
    run(0.3);
    CHECK(a.sabacc().table.empty() && a.player_status().notice == "The town's services are closed during the battle.");
    server.end_city_battle();
    run(0.3);
    a.service(R::sabacc_open, "", 0, 0);
    run(0.3);
    CHECK(a.sabacc().table == "Sabacc Table");
    for (GameClient* p : playing) p->disconnect();
    run(0.3);
}

}  // namespace

int main() {
    test_sabacc_called_off();
    test_town_closes_for_battle();
    return swbfo::test::finish("city_battle_town_test");
}
