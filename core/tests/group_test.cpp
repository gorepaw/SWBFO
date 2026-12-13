// Players' groups (groups.h, server_groups.cpp): the roster's rules, the chat's
// group commands, the wire, and group loot through a server: corpses in turn,
// green-or-better gear rolled for (Need over Greed, all-pass back on the
// corpse, a roll left unanswered settling when its time runs out).

#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "swbfo/core/chat.h"
#include "swbfo/core/client.h"
#include "swbfo/core/groups.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/server.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

void test_roster() {
    GroupRoster r;
    for (const char* n : {"Ann", "Ben", "Cal", "Dee"}) r.present(n, "Tatooine");
    CHECK(r.invite("Ann", "Ann", 0) == GroupResult::self);
    CHECK(r.invite("Ann", "Ben", 0) == GroupResult::ok);
    CHECK(r.invite_for("Ben", 10) == "Ann");
    CHECK(r.invite_for("Ben", 61).empty());  // ran out
    CHECK(r.accept("Ben", 61) == GroupResult::no_invite);
    CHECK(r.invite("Ann", "Ben", 100) == GroupResult::ok);
    CHECK(r.accept("Ben", 101) == GroupResult::ok);
    auto g = r.group_of("Ben");
    CHECK(g && g->leader == "Ann" && g->members == std::vector<std::string>({"Ann", "Ben"}));
    // Only the leader invites; one in a group can't be invited to another.
    CHECK(r.invite("Ben", "Cal", 101) == GroupResult::not_leader);
    CHECK(r.invite("Cal", "Ben", 101) == GroupResult::in_group);
    CHECK(r.invite("Ann", "Cal", 101) == GroupResult::ok);
    CHECK(r.decline("Cal") == GroupResult::ok && r.accept("Cal", 102) == GroupResult::no_invite);
    CHECK(r.invite("Ann", "Cal", 102) == GroupResult::ok && r.accept("Cal", 102) == GroupResult::ok);
    CHECK(r.invite("Ann", "Dee", 102) == GroupResult::ok && r.accept("Dee", 102) == GroupResult::ok);
    // Corpses in turn, among those at the kill.
    const uint32_t id = r.group_of("Ann")->id;
    CHECK(r.next_looter(id, {"Ann", "Ben", "Cal", "Dee"}) == "Ann");
    CHECK(r.next_looter(id, {"Ann", "Ben", "Cal", "Dee"}) == "Ben");
    CHECK(r.next_looter(id, {"Ann", "Dee"}) == "Dee");  // (Cal wasn't there)
    CHECK(r.next_looter(id, {"Ann", "Ben", "Cal", "Dee"}) == "Ann");
    CHECK(r.next_looter(id, {"Zed"}).empty());
    // The lead: passed, and taken from a leader who's nowhere.
    CHECK(r.promote("Ben", "Cal") == GroupResult::not_leader);
    CHECK(r.promote("Ann", "Ben") == GroupResult::ok && r.group_of("Ann")->leader == "Ben");
    r.absent("Ben", "Naboo");  // (not where he is: no change)
    CHECK(r.where("Ben") == "Tatooine");
    r.absent("Ben", "Tatooine");
    CHECK(r.kick("Cal", "Dee") == GroupResult::ok);  // Ben's away: Cal leads now
    CHECK(r.group_of("Cal")->leader == "Cal" && !r.group_of("Dee"));
    // A leader's leaving passes the lead; a group of one is no more.
    CHECK(r.leave("Cal") == GroupResult::ok && r.group_of("Ann")->leader == "Ann");
    CHECK(r.leave("Ben") == GroupResult::ok && !r.group_of("Ann"));
    CHECK(r.leave("Ann") == GroupResult::not_grouped);
    // Full at group_max_members.
    r.present("L", "Tatooine");
    for (size_t i = 1; i < group_max_members; ++i) {
        const std::string n = std::format("M{}", i);
        CHECK(r.invite("L", n, 200) == GroupResult::ok && r.accept(n, 200) == GroupResult::ok);
    }
    CHECK(r.group_of("L")->members.size() == group_max_members);
    CHECK(r.invite("L", "Late", 200) == GroupResult::full);
}

void test_commands_and_wire() {
    using K = ChatCommand::Kind;
    CHECK(parse_chat_command("/invite Bossk").kind == K::invite && parse_chat_command("/inv Bossk").name == "Bossk");
    CHECK(parse_chat_command("/join").kind == K::join && parse_chat_command("/decline").kind == K::decline);
    CHECK(parse_chat_command("/leave").kind == K::leave && parse_chat_command("/kick Cad").name == "Cad");
    CHECK(parse_chat_command("/leader Cad").kind == K::leader);
    const ChatCommand g = parse_chat_command("/g pull the next one");
    CHECK(g.kind == K::group && g.text == "pull the next one");

    net::GroupSync sync;
    sync.revision = 7;
    sync.leader = "Ahsoka";
    sync.members = {{"Ahsoka", "Tatooine", 4}, {"Bossk", "", 0}};
    sync.invite_from = "Cad";
    sync.rolls = {{3, {0, "wp_rifle_e11", ItemGrade::fine, 2}, 41.5f, net::GroupRequest::greed, "Womp Rat"}};
    sync.trip_from = "Ahsoka";  // a trip offer (docs/DUNGEONS.md, E1)
    sync.trip = "Corellian Corvette";
    CHECK(std::get<net::GroupSync>(net::decode(net::encode(sync))) == sync);
    const net::GroupRequest req{net::GroupRequest::roll, 3, net::GroupRequest::need};
    CHECK(std::get<net::GroupRequest>(net::decode(net::encode(req))) == req);
    const net::GroupRequest trip{net::GroupRequest::trip_decline};
    CHECK(std::get<net::GroupRequest>(net::decode(net::encode(trip))) == trip);
    CHECK(std::get<net::GroupAck>(net::decode(net::encode(net::GroupAck{9}))).revision == 9);
}

struct Table {
    ItemCatalog catalog;
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::LoopbackLink srv_link{links, {1, 1}};
    net::LoopbackLink a_link{links, {2, 1}};
    net::LoopbackLink b_link{links, {3, 1}};
    net::LoopbackLink c_link{links, {4, 1}};
    std::unique_ptr<GameServer> server;
    std::unique_ptr<GameClient> a, b, c;
    std::vector<ChatLine> seen_a, seen_b, seen_c;
    double now = 0;

    Table() {
        catalog.load(repo_root() / "game" / "items" / "swg_catalog.ini");
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        server = std::make_unique<GameServer>(srv_link, world, config);
        a = std::make_unique<GameClient>(a_link, world, ClientConfig{.server = {1, 1}, .name = "Ahsoka"});
        b = std::make_unique<GameClient>(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bossk"});
        c = std::make_unique<GameClient>(c_link, world, ClientConfig{.server = {1, 1}, .name = "Cad"});
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server->update(now);
            a->update(now);
            b->update(now);
            c->update(now);
            for (ChatLine& l : a->take_chat()) seen_a.push_back(std::move(l));
            for (ChatLine& l : b->take_chat()) seen_b.push_back(std::move(l));
            for (ChatLine& l : c->take_chat()) seen_c.push_back(std::move(l));
        }
    }
    void place(const GameClient& who, double x) {
        MoveState state = *server->state_of(who.entity_id());
        state.position = {x, 0, 0};
        state.velocity = {};
        server->set_state(who.entity_id(), state);
    }
    static bool said(const std::vector<ChatLine>& seen, const std::string& start) {
        return std::any_of(seen.begin(), seen.end(), [&](const ChatLine& l) { return l.text.starts_with(start); });
    }
    static size_t held(const GameClient& who, const std::string& def) {
        return size_t(std::count_if(who.items().begin(), who.items().end(),
                                    [&](const ItemInstance& i) { return i.def_id == def; }));
    }
};

void test_group_loot() {
    Table t;
    t.run(0.5);
    CHECK(t.a->spawned() && t.b->spawned() && t.c->spawned());
    // Ahsoka asks Bossk (by name) and Cad (aimed at); Bossk joins with the
    // invite's key, Cad by the chat.
    t.a->send_chat("/invite bossk");
    t.run(0.5);
    CHECK(t.b->group().invite_from == "Ahsoka");
    CHECK(Table::said(t.seen_b, "Ahsoka invites you to a group"));
    t.b->group_request(net::GroupRequest::accept);
    t.run(0.5);
    t.a->send_chat("/invite", t.c->entity_id());
    t.run(0.5);
    t.c->send_chat("/join");
    t.run(1.5);
    for (const GameClient* who : {t.a.get(), t.b.get(), t.c.get()}) {
        CHECK(who->group().leader == "Ahsoka" && who->group().members.size() == 3);
    }
    CHECK(t.a->group().members[1].name == "Bossk" && t.a->group().members[1].entity == t.b->entity_id());
    CHECK(t.a->group().members[1].where == "here");
    // Group chat: theirs alone.
    t.b->send_chat("/g on my mark");
    t.run(0.5);
    CHECK(std::any_of(t.seen_c.begin(), t.seen_c.end(),
                      [](const ChatLine& l) { return l.kind == ChatKind::group && l.text == "on my mark"; }));

    // Who shares a kill: those within group_share_range of it.
    t.place(*t.a, 0);
    t.place(*t.b, 3);
    t.place(*t.c, 150);
    t.run(0.2);
    std::vector<uint32_t> party = t.server->kill_party(t.a->entity_id(), {2, 0, 0});
    CHECK(party.size() == 2 && party[0] == t.a->entity_id() && party[1] == t.b->entity_id());
    t.place(*t.c, 5);
    t.run(0.2);
    party = t.server->kill_party(t.a->entity_id(), {2, 0, 0});
    CHECK(party.size() == 3);

    // A drop: the junk and a Flawed (white) rifle stay on the corpse, for
    // whose turn it is (Ahsoka's, first); the Fine one's rolled for.
    t.server->drop_loot(0xE0000001u, party, "Womp Rat", {2, 0, 0},
                        {{0, "junk_womp_rat_hide"}, {1, "wp_rifle_e11", ItemGrade::flawed, 1},
                         {2, "wp_rifle_e11", ItemGrade::fine, 1}});
    t.run(0.5);
    CHECK(t.server->loot_roll_count() == 1);
    CHECK(t.a->corpses().size() == 1 && t.a->corpses()[0].items.size() == 2);
    CHECK(t.b->corpses().empty() && t.c->corpses().empty());
    for (const GameClient* who : {t.a.get(), t.b.get(), t.c.get()}) {
        CHECK(who->group().rolls.size() == 1 && who->group().rolls[0].item.grade == ItemGrade::fine);
    }
    // The next corpses: Bossk's, then Cad's.
    t.server->drop_loot(0xE0000002u, party, "Womp Rat", {2, 0, 0}, {{0, "junk_womp_rat_hide"}});
    t.server->drop_loot(0xE0000003u, party, "Womp Rat", {2, 0, 0}, {{0, "junk_womp_rat_hide"}});
    t.run(0.5);
    CHECK(t.b->corpses().size() == 1 && t.b->corpses()[0].entity_id == 0xE0000002u);
    CHECK(t.c->corpses().size() == 1 && t.c->corpses()[0].entity_id == 0xE0000003u);

    // Need beats Greed: Cad needs, Ahsoka greeds, Bossk passes.
    const uint32_t roll = t.a->group().rolls[0].id;
    const size_t cad_before = Table::held(*t.c, "wp_rifle_e11");
    t.c->group_request(net::GroupRequest::roll, roll, net::GroupRequest::need);
    t.a->group_request(net::GroupRequest::roll, roll, net::GroupRequest::greed);
    t.run(0.3);
    CHECK(t.server->loot_roll_count() == 1);  // (Bossk yet to choose)
    CHECK(t.c->group().rolls.size() == 1 && t.c->group().rolls[0].choice == net::GroupRequest::need);
    t.b->group_request(net::GroupRequest::roll, roll, net::GroupRequest::pass);
    t.run(0.5);
    CHECK(t.server->loot_roll_count() == 0);
    CHECK(Table::held(*t.c, "wp_rifle_e11") == cad_before + 1);
    CHECK(t.a->group().rolls.empty());
    CHECK(std::any_of(t.seen_b.begin(), t.seen_b.end(), [](const ChatLine& l) {
        return l.text.find("Cad wins (Need") != std::string::npos && l.text.find("Bossk passed") != std::string::npos;
    }));

    // All pass: back on the corpse, for whose turn it was (Ahsoka's, the next).
    t.server->drop_loot(0xE0000004u, party, "Womp Rat", {2, 0, 0}, {{0, "wp_rifle_e11", ItemGrade::standard, 1}});
    t.run(0.5);
    CHECK(t.server->loot_roll_count() == 1);
    const uint32_t pass_roll = t.a->group().rolls[0].id;
    for (GameClient* who : {t.a.get(), t.b.get(), t.c.get()}) {
        who->group_request(net::GroupRequest::roll, pass_roll, net::GroupRequest::pass);
    }
    t.run(0.5);
    CHECK(t.server->loot_roll_count() == 0);
    const auto on_corpse = [&](const GameClient& who, uint32_t id) {
        for (const auto& c : who.corpses()) {
            if (c.entity_id == id) return c.items.size();
        }
        return size_t(0);
    };
    // (Everything on it was rolled for: it's put down anew, its own id.)
    CHECK(std::any_of(t.a->corpses().begin(), t.a->corpses().end(), [](const net::CorpseLootState& c) {
        return c.entity_id >= 0xF0000000u && c.items.size() == 1 && c.items[0].def_id == "wp_rifle_e11" &&
               c.items[0].grade == ItemGrade::standard;
    }));
    CHECK(t.b->corpses().size() == 1);  // (still just its own)
    CHECK(Table::said(t.seen_c, "Everyone passed on"));

    // Unanswered: settled when its time runs out (Bossk's Greed wins it).
    t.server->drop_loot(0xE0000005u, party, "Womp Rat", {2, 0, 0}, {{0, "wp_rifle_e11", ItemGrade::exceptional, 1}});
    t.run(0.5);
    const uint32_t late_roll = t.b->group().rolls[0].id;
    CHECK(t.b->group().rolls[0].seconds_left > 50);
    const size_t bossk_before = Table::held(*t.b, "wp_rifle_e11");
    t.b->group_request(net::GroupRequest::roll, late_roll, net::GroupRequest::greed);
    t.run(30);
    CHECK(t.server->loot_roll_count() == 1);
    t.run(31);
    CHECK(t.server->loot_roll_count() == 0);
    CHECK(Table::held(*t.b, "wp_rifle_e11") == bossk_before + 1);

    // Ungrouped, it's all the killer's corpse, nothing rolled.
    t.b->send_chat("/leave");
    t.run(0.5);
    CHECK(Table::said(t.seen_a, "Bossk leaves the group"));
    t.a->send_chat("/kick cad");
    t.run(1.5);
    CHECK(t.a->group().leader.empty() && t.c->group().members.empty());
    CHECK(Table::said(t.seen_c, "Ahsoka removes you from the group"));
    party = t.server->kill_party(t.a->entity_id(), {2, 0, 0});
    CHECK(party.size() == 1);
    t.server->drop_loot(0xE0000006u, party, "Womp Rat", {2, 0, 0}, {{0, "wp_rifle_e11", ItemGrade::fine, 1}});
    t.run(0.5);
    CHECK(t.server->loot_roll_count() == 0 && on_corpse(*t.a, 0xE0000006u) == 1);
}

} // namespace

int main() {
    test_roster();
    test_commands_and_wire();
    test_group_loot();
    return swbfo::test::finish("group_test");
}
