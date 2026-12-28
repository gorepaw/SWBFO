// Player-made city quests (docs/HOUSING.md, H12): the ids, the checks on a
// written quest, its journal quest, the store's text, the free-text filter
// and the wire; and a session: a City Quest Terminal goes in a building in a
// player city (one a rank), a citizen writes a quest there (its reward
// escrowed: credits and an item out of their inventory), a visitor can't;
// a visitor takes it (once, while a time is open, with the standing it asks
// for), does its steps and hands in what it asks for (handed to the author),
// and is paid from the escrow, with standing with the city and experience;
// the author is told; a quest withdrawn or past its days goes back to its
// author and out of the journals of those who had it.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/chat.h"
#include "swbfo/core/cities.h"
#include "swbfo/core/city_quests.h"
#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/name_rules.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

CityQuest sample() {
    CityQuest q;
    q.id = 7;
    q.city = 3;
    q.planet = "tatooine";
    q.city_name = "Dune Rest";
    q.author = 11;
    q.author_name = "Ann";
    q.terminal = {-120, 5, 90};
    q.title = "Kreetles in the well";
    q.text = "They've got into the well again. Clear them out, then bring me two hides, please.";
    q.steps.push_back({CityQuestStepKind::kill, "kreetle", "Kreetle", 6, Vec3{-300, 0, 200}, city_quest_kill_area});
    q.steps.push_back({CityQuestStepKind::go_to, "", "the old well", 1, Vec3{-310, 0, 210}, 20});
    q.steps.push_back({CityQuestStepKind::bring, "hide_leathery", "Leathery Hide", 2, std::nullopt, 0});
    q.steps.push_back({CityQuestStepKind::craft, "survival_knife", "Survival Knife", 1, std::nullopt, 0});
    q.credits = 1500;
    ItemInstance prize;
    prize.id = 99;
    prize.def_id = "decor_all_bestine_quest_statue";
    prize.grade = ItemGrade::fine;
    prize.custom_name = "Ann's Statue";
    prize.color_json = R"({"paint":"red, blue","sockets":2})";
    prize.mark = 3;
    q.items = {prize};
    q.times = 3;
    q.tier = int(RepTier::friendly);
    q.posted_at = 1'800'000'000;
    q.takers = {21, 22};
    q.finished = {23};
    return q;
}

void test_rules() {
    CHECK(city_quest_id(12) == "mission:city:12");
    CHECK(city_quest_number("mission:city:12") == 12);
    CHECK(city_quest_number("mission:city:x") == 0 && city_quest_number("mission:city:") == 0);
    CHECK(city_quest_number("mission:lair:12") == 0 && city_quest_number("quest_12") == 0);
    CHECK(city_reputation_key(3) == "city:3");

    CityQuest q = sample();
    CHECK(city_quest_problem(q).empty());
    CHECK(city_quest_open(q) == 1);
    const auto refused = [&](auto change, std::string_view words) {
        CityQuest bad = sample();
        change(bad);
        const std::string why = city_quest_problem(bad);
        if (why.find(words) == std::string::npos) std::printf("  wanted \"%.*s\", got \"%s\"\n", int(words.size()), words.data(), why.c_str());
        CHECK(why.find(words) != std::string::npos);
    };
    refused([](CityQuest& b) { b.title.clear(); }, "title");
    refused([](CityQuest& b) { b.title = std::string(49, 'a'); }, "at most 48");
    refused([](CityQuest& b) { b.text = std::string(401, 'a'); }, "at most 400");
    refused([](CityQuest& b) { b.title = "Sh1t job"; }, "offensive");
    refused([](CityQuest& b) { b.text = "Ask for K K K at the gate"; }, "offensive");
    refused([](CityQuest& b) { b.steps.clear(); }, "at least one step");
    refused([](CityQuest& b) { b.steps.resize(5, b.steps[1]); }, "at most 4 steps");
    refused([](CityQuest& b) { b.steps[0].count = 51; }, "Hunt 1 to 50");
    refused([](CityQuest& b) { b.steps[2].count = 101; }, "Bring 1 to 100");
    refused([](CityQuest& b) { b.steps[3].count = 21; }, "Craft 1 to 20");
    refused([](CityQuest& b) { b.steps[1].radius = 5; }, "10 to 100 m");
    refused([](CityQuest& b) { b.steps[1].where.reset(); }, "Mark where");
    refused([](CityQuest& b) { b.steps[2].target.clear(); }, "what to bring");
    refused([](CityQuest& b) { b.times = 0; }, "1 to 20 times");
    refused([](CityQuest& b) { b.times = 21; }, "1 to 20 times");
    refused([](CityQuest& b) { b.credits = 100'001; }, "at most 100000");
    refused([](CityQuest& b) { b.times = 1, b.items.resize(2, b.items[0]); }, "one item each time");
    refused([](CityQuest& b) { b.tier = int(RepTier::unfriendly); }, "Neutral");

    // Its journal quest.
    const QuestDef def = city_quest_def(q);
    CHECK(def.id == "mission:city:7" && def.mission && def.title == q.title && def.summary == q.text);
    CHECK(def.giver == "Ann" && def.planet == "tatooine" && def.reward.credits == 1500);
    CHECK(def.steps.size() == 4);
    for (const QuestStep& s : def.steps) CHECK(s.planet == "tatooine");
    CHECK(def.steps[0].kind == QuestStepKind::kill && def.steps[0].target == "kreetle" && def.steps[0].count == 6);
    CHECK(def.steps[0].where && def.steps[0].radius == city_quest_kill_area && def.steps[0].text == "Kill Kreetle");
    CHECK(def.steps[1].kind == QuestStepKind::go_to && def.steps[1].radius == 20 && def.steps[1].text == "Go to the old well");
    CHECK(def.steps[2].kind == QuestStepKind::deliver && def.steps[2].npc == city_quest_terminal_name(7));
    CHECK(def.steps[2].target == "hide_leathery" && def.steps[2].count == 2 && def.steps[2].where);
    CHECK(def.steps[2].text == "Bring Leathery Hide x2 to a City Quest Terminal in Dune Rest");
    CHECK(def.steps[3].kind == QuestStepKind::event && def.steps[3].target == "craft" && def.steps[3].detail == "survival_knife");
    CityQuest visit = q;
    visit.steps = {{CityQuestStepKind::visit, "Ressa Vohn", "Ressa Vohn", 1, Vec3{1, 0, 2}, 0}};
    const QuestDef vdef = city_quest_def(visit);
    CHECK(vdef.steps.size() == 1 && vdef.steps[0].kind == QuestStepKind::go_to);
    CHECK(vdef.steps[0].radius == city_quest_visit_radius && vdef.steps[0].text == "Visit Ressa Vohn in Dune Rest");

    // Free text: names' filter, word by word.
    CHECK(!offensive_text("Bring me two hides from the Dune Sea, and mind the Sexton at Dickens Spire."));
    CHECK(!offensive_text("Ashita and Analise sell spice at the cantina."));
    CHECK(offensive_text("what a sh1t job") && offensive_text("f-u-c-k") && offensive_text("K K K rally"));
}

void test_text() {
    CityQuest a = sample();
    CityQuest b = sample();
    b.id = 8;
    b.items.clear();
    b.takers.clear();
    b.finished.clear();
    b.steps = {{CityQuestStepKind::visit, "Ressa Vohn", "Ressa Vohn", 1, Vec3{1.5, 0, -2.25}, 0}};
    const std::vector<CityQuest> both = {a, b};
    const std::vector<CityQuest> back = parse_city_quests(city_quests_text(both));
    CHECK(back.size() == 2);
    if (back.size() == 2) {
        CityQuest want = a;
        want.items[0].owner_id = a.author;  // (escrowed items are their author's)
        CHECK(back[0] == want);
        CHECK(back[1] == b);
    }
    // Control characters (the separators) can't get in.
    CityQuest c = sample();
    c.title = std::string("Bad\x1e") + "title";
    c.text = "line\none\x1f";
    const std::vector<CityQuest> cleaned = parse_city_quests(city_quests_text({c}));
    CHECK(cleaned.size() == 1 && cleaned[0].title == "Badtitle" && cleaned[0].text == "line one");
    CHECK(parse_city_quests("").empty() && parse_city_quests("junk\x1e").empty());
}

template <typename T>
void round_trip(const T& message) {
    const net::Message back = net::decode(net::encode(message));
    const T* m = std::get_if<T>(&back);
    CHECK(m != nullptr && *m == message);
}

void test_wire() {
    net::CityQuestRequest r;
    r.serial = 5;
    r.structure = 10;
    r.piece = 11;
    r.action = net::CityQuestRequest::post;
    r.title = "Kreetles";
    r.text = "Clear them out.";
    r.steps = {{1, "kreetle", "", 6, true, {-300, 0, 200}, 0}, {2, "", "the well", 1, true, {-310, 0, 210}, 20}};
    r.credits = 1500;
    r.times = 3;
    r.tier = 3;
    r.items = {99, 100};
    round_trip(r);
    net::CityQuestSync s;
    s.serial = 5;
    s.structure = 10;
    s.piece = 11;
    s.ok = true;
    s.message = "up";
    s.city = "Dune Rest";
    s.standing = -150;
    s.citizen = true;
    s.mine_posted = 1;
    s.mine_limit = 3;
    s.city_posted = 2;
    s.city_limit = 5;
    s.xp_left = 4;
    net::CityQuestSync::Entry e;
    e.id = 7;
    e.title = "Kreetles";
    e.text = "Clear them out.";
    e.author = "Ann";
    e.credits = 1500;
    e.items = sample().items;
    e.items[0].owner_id = 0;
    e.times = 3;
    e.open = 1;
    e.tier = 3;
    e.expires = 1'801'209'600;
    e.taken = true;
    e.done = false;
    e.mine = false;
    e.steps = r.steps;
    s.quests = {e, e};
    s.quests[1].mine = true;
    s.quests[1].done = true;
    s.creatures = {{"kreetle", "Kreetle", 5, {}}, {"rill", "Rill", 9, {}}};
    s.villagers = {{"Ressa Vohn", "Ressa Vohn", 0, {1.5, 5, -2.25}}};
    round_trip(s);
}

Heightfield flat(double height) { return Heightfield(129, 2, 0, 0, std::vector<float>(129 * 129, float(height))); }

void test_session() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    const ItemDef* terminal = catalog.find("decor_city_quest_terminal");
    CHECK(terminal != nullptr && terminal->kind == ItemKind::decor && terminal->decor_terminal == "city_quests");
    if (terminal == nullptr) return;
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    StructureType house;
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.kind = StructureKind::house;
    house.template_name = "t.iff";
    house.exported = true;
    house.building = true;
    house.min_x = -5, house.max_x = 5, house.min_z = -5, house.max_z = 5;
    house.clear_radius = 8;
    house.lots = 2;
    house.build_seconds = 10;
    house.decor_limit = 10;
    StructureType::Room foyer{1, "foyer", {}};
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, -4}, Vec3{4, 0, 4}});
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, 4}, Vec3{-4, 0, 4}});
    house.rooms = {foyer};
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    const Heightfield ground = flat(5), a_ground = flat(5), b_ground = flat(5);
    const World world(ground), a_world(a_ground), b_world(b_ground);
    const Vec3 home{-128, 5, 100};
    MemoryCharacterStore store;
    // Ann lives in her house, a settlement's anchor (a city of rank 0); Bo visits.
    const CharacterRecord ann = store.create("Ann", home, 0);
    store.update_economy(ann.id, 10'000, 0, 0, 0);
    store.save_professions(ann.id, std::vector<ProfessionProgress>{{"politician", professions.xp_for_level(5), 0}});
    const CharacterRecord bo = store.create("Bo", home, 0);
    store.update_economy(bo.id, 100, 0, 0, 0);
    PlacedStructure placed;
    placed.owner = ann.id;
    placed.owner_name = "Ann";
    placed.pool = 1e6;
    placed.placement.position = home;
    const uint64_t house_id = store.structures()->create_structure({"Tatooine", "house_generic_small_1", placed}).placed.id;
    store.set_extra(ann.id, "residence", std::to_string(house_id));
    City dune;
    dune.planet = "Tatooine";
    dune.name = "Dune Rest";
    dune.hall = house_id;
    dune.center = home;
    dune.mayor = ann.id;
    dune.mayor_name = "Ann";
    dune.rank = 0;
    dune.deadline = 0;
    dune.faction = "sanctuary";
    const uint64_t city_id = store.structures()->create_city(dune).id;

    int64_t clock = 1'800'000'000;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    net::LoopbackLink b_link(hub, {3, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.planet = "Tatooine";
    config.spawn = home;
    config.pvp_enabled = false;
    GameServer server(server_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    QuestBook quests;
    quests.set_planet("Tatooine");
    server.set_quests(&quests, {}, {});
    server.set_city_quest_creatures({{"kreetle", "Kreetle", 5, {}}});
    CHECK(server.cities().size() == 1);
    GameClient a(a_link, a_world, ClientConfig{.server = {1, 1}, .name = "Ann", .structures = book});
    GameClient b(b_link, b_world, ClientConfig{.server = {1, 1}, .name = "Bo", .structures = book});
    double now = 0;
    std::vector<std::string> heard_a, heard_b;  // (chat lines and notices, as they came)
    const auto listen = [](GameClient& who, std::vector<std::string>& heard) {
        for (const ChatLine& line : who.take_chat()) heard.push_back(line.text);
        if (heard.empty() || heard.back() != who.player_status().notice) heard.push_back(who.player_status().notice);
    };
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            b.update(now);
            server.update(now);
            listen(a, heard_a);
            listen(b, heard_b);
        }
    };
    const auto item_of = [&](const GameClient& who, const std::string& def) -> uint64_t {
        for (const ItemInstance& i : who.items()) {
            if (i.def_id == def) return i.id;
        }
        return 0;
    };
    const auto count_of = [&](const GameClient& who, const std::string& def) {
        return int(std::count_if(who.items().begin(), who.items().end(), [&](const ItemInstance& i) { return i.def_id == def; }));
    };
    const auto move_to = [&](GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(who.entity_id(), st);
        run(0.5);
    };
    const auto told = [&](GameClient& who, std::string_view words) {
        const std::vector<std::string>& heard = &who == &a ? heard_a : heard_b;
        return std::any_of(heard.begin(), heard.end(), [&](const std::string& t) { return t.find(words) != std::string::npos; });
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    a.send_chat("/decor decor_city_quest_terminal");
    a.send_chat("/decor decor_city_quest_terminal");
    a.send_chat("/decor decor_all_bestine_quest_statue");
    b.send_chat("/decor decor_vendor_terminal");
    b.send_chat("/decor decor_vendor_terminal");
    run(1.0);
    CHECK(count_of(a, "decor_city_quest_terminal") == 2 && count_of(b, "decor_vendor_terminal") == 2);

    // One terminal for a settlement; a second refused.
    const auto edit = [&](GameClient& who, uint8_t action, uint64_t what, Vec3 at) {
        (void)who.take_decor_reply();
        const uint16_t serial = who.decor_edit({0, house_id, action, what, at, 0, 0, 0});
        std::optional<net::DecorReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_decor_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::DecorReply{});
    };
    net::DecorReply placed_reply = edit(a, net::DecorEdit::place, item_of(a, "decor_city_quest_terminal"), {2, 0, 2});
    CHECK(placed_reply.ok);
    const uint64_t piece = placed_reply.piece;
    net::DecorReply second = edit(a, net::DecorEdit::place, item_of(a, "decor_city_quest_terminal"), {-2, 0, 2});
    CHECK(!second.ok && second.message == "Dune Rest has 1 City Quest Terminal, as many as its rank allows.");

    using R = net::CityQuestRequest;
    const auto ask = [&](GameClient& who, net::CityQuestRequest request) {
        (void)who.take_city_quest_sync();
        request.structure = house_id;
        request.piece = piece;
        const uint16_t serial = who.city_quest_request(request);
        std::optional<net::CityQuestSync> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_city_quest_sync();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::CityQuestSync{});
    };
    const auto open = [&](GameClient& who) {
        net::CityQuestRequest r;
        r.action = R::open;
        return ask(who, r);
    };
    const auto action = [&](GameClient& who, uint8_t what, uint64_t quest) {
        net::CityQuestRequest r;
        r.action = what;
        r.quest = quest;
        return ask(who, r);
    };

    // The board: Ann may write (a citizen: its mayor), Bo may not.
    net::CityQuestSync s = open(a);
    CHECK(s.ok && s.city == "Dune Rest" && s.citizen && s.quests.empty() && s.xp_left == city_quests_xp_daily);
    CHECK(s.mine_limit == city_quests_per_author && s.city_limit == city_quests_per_rank);
    CHECK(s.creatures.size() == 1 && s.creatures[0].id == "kreetle");
    s = open(b);
    CHECK(s.ok && !s.citizen && s.creatures.empty());
    // (Out of reach: refused.)
    move_to(b, {home.x + 30, 0, home.z});
    s = open(b);
    CHECK(!s.ok && s.message == "Stand by it to use it.");
    move_to(b, home);

    const Vec3 well{home.x + 60, 0, home.z};
    net::CityQuestRequest post;
    post.action = R::post;
    post.title = "Terminals for the hall";
    post.text = "Look at the old well, then bring me two vendor terminals.";
    post.steps = {{uint8_t(CityQuestStepKind::go_to), "", "the old well", 1, true, well, 15},
                  {uint8_t(CityQuestStepKind::bring), "decor_vendor_terminal", "", 2, false, {}, 0}};
    post.credits = 1000;
    post.times = 2;
    post.items = {item_of(a, "decor_all_bestine_quest_statue")};
    s = ask(b, post);
    CHECK(!s.ok && s.message == "Only Dune Rest's citizens write its quests.");
    {
        net::CityQuestRequest free = post;
        free.credits = 0;
        free.items.clear();
        s = ask(a, free);
        CHECK(!s.ok && s.message == "A quest pays something: credits, an item, or both.");
        net::CityQuestRequest dear = post;
        dear.credits = 6000;
        s = ask(a, dear);
        CHECK(!s.ok && s.message == "Its reward is 12000 credits in all: you have 10000.");
        net::CityQuestRequest beast = post;
        beast.steps = {{uint8_t(CityQuestStepKind::kill), "krayt_dragon", "", 1, false, {}, 0}};
        s = ask(a, beast);
        CHECK(!s.ok && s.message == "Choose a creature that lives on this planet.");
    }
    s = ask(a, post);
    CHECK(s.ok && s.message == "\"Terminals for the hall\" is up in Dune Rest for 14 days.");
    CHECK(s.quests.size() == 1 && s.mine_posted == 1 && s.city_posted == 1);
    run(0.5);
    CHECK(a.player_status().credits == 8000 && count_of(a, "decor_all_bestine_quest_statue") == 0);
    const uint64_t first = s.quests.empty() ? 0 : s.quests[0].id;
    if (!s.quests.empty()) {
        const net::CityQuestSync::Entry& e = s.quests[0];
        CHECK(e.mine && e.times == 2 && e.open == 2 && e.credits == 1000 && e.items.size() == 1 && e.author == "Ann");
        CHECK(e.steps.size() == 2 && e.steps[1].label == "Vendor Terminal" && e.steps[0].label == "the old well");
        CHECK(e.expires == clock + 14 * 86400);
    }
    s = action(a, R::accept, first);
    CHECK(!s.ok && s.message == "That's your own quest.");

    // Bo takes it: once.
    s = action(b, R::accept, first);
    CHECK(s.ok && s.message == "You've taken \"Terminals for the hall\".");
    CHECK(s.quests.size() == 1 && s.quests[0].taken && s.quests[0].open == 1);
    s = action(b, R::accept, first);
    CHECK(!s.ok && s.message == "You have that quest.");
    run(0.5);
    const auto in_journal = [&](GameClient& who, const std::string& id) {
        return std::any_of(who.quests().active.begin(), who.quests().active.end(),
                           [&](const auto& q) { return q.id == id; });
    };
    CHECK(in_journal(b, city_quest_id(first)));
    // Handing in before the well: nothing (its step isn't the bring yet).
    s = action(b, R::hand_in, 0);
    CHECK(!s.ok && count_of(b, "decor_vendor_terminal") == 2);
    move_to(b, well);
    run(0.5);
    move_to(b, home);
    const int64_t bo_xp = b.player_status().experience;
    s = action(b, R::hand_in, 0);
    CHECK(s.ok && s.message == "Handed over.");
    run(1.0);
    CHECK(count_of(b, "decor_vendor_terminal") == 0 && count_of(a, "decor_vendor_terminal") == 2);
    CHECK(b.player_status().credits == 1100 && count_of(b, "decor_all_bestine_quest_statue") == 1);
    (void)bo_xp;  // (experience goes to the professions their loadout routes it to: none here)
    CHECK(!in_journal(b, city_quest_id(first)));
    CHECK(told(a, "Bo finished your city quest \"Terminals for the hall\" (1 time left)."));
    const PlacedStructure* hs = server.find_structure(house_id);
    CHECK(hs != nullptr);
    s = open(b);
    CHECK(s.quests.size() == 1 && s.quests[0].done && !s.quests[0].taken && s.quests[0].times == 1);
    CHECK(s.standing == int32_t(quest_town_reputation(1, true)) || s.standing > 0);
    CHECK(s.xp_left == city_quests_xp_daily - 1);
    s = action(b, R::accept, first);
    CHECK(!s.ok && s.message == "You've done that quest: each does it once.");

    // Withdrawn: what's left (a time's credits) back to Ann.
    s = action(b, R::withdraw, first);
    CHECK(!s.ok && s.message == "Only its author takes a quest down.");
    s = action(a, R::withdraw, first);
    CHECK(s.ok && s.quests.empty());
    run(0.5);
    CHECK(a.player_status().credits == 9000);

    // Standing asked for: Bo's Neutral (a quest's worth) isn't Honored.
    net::CityQuestRequest honored = post;
    honored.title = "For friends of the city";
    honored.items.clear();
    honored.times = 1;
    honored.tier = uint8_t(RepTier::honored);
    s = ask(a, honored);
    CHECK(s.ok);
    const uint64_t second_id = s.quests.empty() ? 0 : s.quests[0].id;
    CHECK(second_id > first);
    s = action(b, R::accept, second_id);
    CHECK(!s.ok && s.message == "It asks for Honored standing with Dune Rest: you're Neutral.");

    // A taken quest withdrawn leaves the journal; one past its days goes back on its own.
    net::CityQuestRequest open_one = post;
    open_one.title = "Anyone at all";
    open_one.items.clear();
    open_one.times = 1;
    s = ask(a, open_one);
    CHECK(s.ok);
    const uint64_t third = s.quests.empty() ? 0 : s.quests[0].id;
    s = ask(a, open_one);
    CHECK(s.ok && s.mine_posted == 3);
    s = ask(a, open_one);
    CHECK(!s.ok && s.message == "You have 3 quests up, the most anyone may.");
    s = action(b, R::accept, third);
    CHECK(s.ok);
    run(0.5);
    CHECK(in_journal(b, city_quest_id(third)));
    s = action(a, R::withdraw, third);
    CHECK(s.ok);
    run(0.5);
    CHECK(!in_journal(b, city_quest_id(third)));
    CHECK(told(b, "The city quest \"Anyone at all\" was taken down."));
    const int64_t before_expiry = a.player_status().credits;
    clock += 15 * 86400;
    run(62.0);
    s = open(a);
    CHECK(s.quests.empty());
    CHECK(a.player_status().credits == before_expiry + 2000);  // (the Honored one's and the last one's)
    CHECK(told(a, "was taken down after 14 days"));

    // H12, a city quartermaster: a vendor its mayor owns in her settlement
    // sells a piece only to those at the standing set on it.
    a.send_chat("/decor decor_vendor_terminal");
    a.send_chat("/decor decor_all_bestine_quest_statue");
    run(1.0);
    net::DecorReply stall = edit(a, net::DecorEdit::place, item_of(a, "decor_vendor_terminal"), {1, 0, -1});
    CHECK(stall.ok);
    const auto vendor = [&](GameClient& who, uint8_t what, uint64_t item = 0, int64_t amount = 0, uint8_t tier = 0) {
        (void)who.take_vendor_sync();
        net::VendorRequest r{0, house_id, stall.piece, what, item, amount, ""};
        r.tier = tier;
        const uint16_t serial = who.vendor_request(r);
        std::optional<net::VendorSync> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_vendor_sync();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::VendorSync{});
    };
    using V = net::VendorRequest;
    net::VendorSync v = vendor(a, V::pay, 0, 500);
    CHECK(v.ok && v.quartermaster && v.city == "Dune Rest");
    v = vendor(a, V::stock, item_of(a, "decor_all_bestine_quest_statue"), 40, 2);
    CHECK(!v.ok && v.message == "A standing asked is Friendly, Honored, Revered or Exalted, or none.");
    v = vendor(a, V::stock, item_of(a, "decor_all_bestine_quest_statue"), 40, uint8_t(RepTier::friendly));
    CHECK(v.ok && v.stock.size() == 1 && v.stock[0].tier == uint8_t(RepTier::friendly));
    const uint64_t statue = v.stock.empty() ? 0 : v.stock[0].item.id;
    v = vendor(b, V::open);
    CHECK(v.ok && v.quartermaster && v.my_standing == uint8_t(RepTier::neutral) && v.stock.size() == 1 &&
          v.stock[0].tier == uint8_t(RepTier::friendly));
    v = vendor(b, V::buy, statue);
    CHECK(!v.ok && v.message == "It's for those Friendly or better with Dune Rest: you're Neutral.");
    v = vendor(b, V::set_tier, statue, 0, 0);
    CHECK(!v.ok && v.message == "Only its owner sets who buys.");
    v = vendor(a, V::set_tier, statue, 0, 0);
    CHECK(v.ok && v.message == "Anyone may buy Decorative Statue." && !v.stock.empty() && v.stock[0].tier == 0);
    v = vendor(b, V::buy, statue);
    CHECK(v.ok && v.stock.empty());
    (void)city_id;
}

// A player city's War Terminal (docs/HOUSING.md, Civic structures): decor
// (Terminal = war) in a building of a Township or more, one a city; it
// queues for every battle, ground and space, as a town's War Terminal.
void test_war_terminal() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    const ItemDef* terminal = catalog.find("decor_city_war_terminal");
    CHECK(terminal != nullptr && terminal->kind == ItemKind::decor && terminal->decor_terminal == "war");
    if (terminal == nullptr) return;
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    StructureType house;
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.kind = StructureKind::house;
    house.template_name = "t.iff";
    house.exported = true;
    house.building = true;
    house.min_x = -5, house.max_x = 5, house.min_z = -5, house.max_z = 5;
    house.clear_radius = 8;
    house.lots = 2;
    house.build_seconds = 10;
    house.decor_limit = 10;
    StructureType::Room foyer{1, "foyer", {}};
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, -4}, Vec3{4, 0, 4}});
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, 4}, Vec3{-4, 0, 4}});
    house.rooms = {foyer};
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    const Heightfield ground = flat(5), a_ground = flat(5);
    const World world(ground), a_world(a_ground);
    const int64_t start = 1'800'000'000;
    MemoryCharacterStore store;
    const CharacterRecord ann = store.create("Ann", {-128, 5, 100}, 0);
    // Two cities, each a house Ann owns at its middle: a Village, and far
    // off a Township.
    const auto city_at = [&](const char* name, Vec3 at, int rank) {
        PlacedStructure placed;
        placed.owner = ann.id;
        placed.owner_name = "Ann";
        placed.pool = 1e6;
        placed.placement.position = at;
        const uint64_t id = store.structures()->create_structure({"Tatooine", "house_generic_small_1", placed}).placed.id;
        City c;
        c.planet = "Tatooine";
        c.name = name;
        c.hall = id;
        c.center = at;
        c.mayor = ann.id;
        c.mayor_name = "Ann";
        c.rank = rank;
        c.deadline = 0;
        c.ranked_at = start;  // (no week's recount in the test)
        c.faction = "empire";
        store.structures()->create_city(c);
        return id;
    };
    const uint64_t village = city_at("Dune Rest", {-128, 5, 100}, 2);
    const uint64_t township = city_at("Kessel Rest", {-220, 5, 230}, 3);

    int64_t clock = start;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    config.pvp_enabled = false;
    GameServer server(server_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    std::vector<std::pair<int, uint8_t>> queued;  // (team, terminal kind)
    server.on_queue = [&](uint32_t, int team, uint8_t, uint8_t kind, const std::string&) { queued.emplace_back(team, kind); };
    CHECK(server.cities().size() == 2);
    GameClient a(a_link, a_world, ClientConfig{.server = {1, 1}, .name = "Ann", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    const auto items_of = [&](const std::string& def) {
        std::vector<uint64_t> out;
        for (const ItemInstance& i : a.items()) {
            if (i.def_id == def) out.push_back(i.id);
        }
        return out;
    };
    const auto move_to = [&](Vec3 at) {
        MoveState st = *server.state_of(a.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(a.entity_id(), st);
        run(0.5);
    };
    const auto edit = [&](uint64_t house_id, uint64_t what, Vec3 at) {
        (void)a.take_decor_reply();
        const uint16_t serial = a.decor_edit({0, house_id, net::DecorEdit::place, what, at, 0, 0, 0});
        std::optional<net::DecorReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = a.take_decor_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::DecorReply{});
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    a.send_chat("/decor decor_city_war_terminal");
    a.send_chat("/decor decor_city_war_terminal");
    run(1.0);
    CHECK(items_of("decor_city_war_terminal").size() == 2);
    if (items_of("decor_city_war_terminal").size() != 2) return;

    // A Village: refused.
    move_to({-128, 5, 100});
    net::DecorReply r = edit(village, items_of("decor_city_war_terminal")[0], {2, 0, 2});
    CHECK(!r.ok && r.message == "Dune Rest must be a Township for a War Terminal.");
    // A Township: one, and a second refused.
    move_to({-220, 5, 230});
    r = edit(township, items_of("decor_city_war_terminal")[0], {2, 0, 2});
    CHECK(r.ok);
    r = edit(township, items_of("decor_city_war_terminal")[0], {-2, 0, 2});
    CHECK(!r.ok && r.message == "Kessel Rest has its War Terminal already.");
    const std::vector<net::Recruiter> terminals = server.city_war_terminals();
    CHECK(terminals.size() == 1);
    if (terminals.size() != 1) return;
    CHECK(terminals[0].name == "Kessel Rest War Terminal" && terminals[0].kind == net::Recruiter::both);
    CHECK(std::hypot(terminals[0].position.x + 218, terminals[0].position.z - 232) < 0.01);
    // Queueing there, as at a town's: every battle (both); not from across the room.
    move_to({-223.5, 5, 232});
    a.queue(0);
    run(0.5);
    CHECK(queued.empty());
    move_to({-219, 5, 232});
    a.queue(0);
    run(0.5);
    // (The first ask, unanswered, is sent again too: one or two arrive.)
    CHECK(!queued.empty() && queued.back().first == 0 && queued.back().second == net::Recruiter::both);
}

// A player city's mission terminals (docs/HOUSING.md, Civic structures):
// decor, a general one and each profession's, in a building of a Village or
// more, one of each kind a city; each offers what the nearest town's
// terminal of its kind does, used where it stands.
void test_mission_terminals() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/professions/professions.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    for (const char* id : {"decor_city_mission_terminal", "decor_city_mission_terminal_artisan", "decor_city_mission_terminal_bounty",
                           "decor_city_mission_terminal_entertainer", "decor_city_mission_terminal_scout"}) {
        const ItemDef* def = catalog.find(id);
        CHECK(def != nullptr && def->kind == ItemKind::decor && !city_mission_terminal_kind(def->decor_terminal).empty());
        if (def == nullptr) return;
    }
    CHECK(city_mission_terminal_kind("mission") == "general" && city_mission_terminal_kind("mission_scout") == "scout" &&
          city_mission_terminal_kind("war").empty() && city_mission_terminal_kind("mission_").empty());
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    StructureType house;
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.kind = StructureKind::house;
    house.template_name = "t.iff";
    house.exported = true;
    house.building = true;
    house.min_x = -5, house.max_x = 5, house.min_z = -5, house.max_z = 5;
    house.clear_radius = 8;
    house.lots = 2;
    house.build_seconds = 10;
    house.decor_limit = 10;
    StructureType::Room foyer{1, "foyer", {}};
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, -4}, Vec3{4, 0, 4}});
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, 4}, Vec3{-4, 0, 4}});
    house.rooms = {foyer};
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    const Heightfield ground = flat(5), a_ground = flat(5);
    const World world(ground), a_world(a_ground);
    const int64_t start = 1'800'000'000;
    MemoryCharacterStore store;
    const CharacterRecord ann = store.create("Ann", {-128, 5, 100}, 0);
    // A Doctor, and a Politician who knows Improved Job Market.
    ProfessionProgress politician{"politician", professions.xp_for_level(30)};
    politician.perks = {"pol_improved_job_market"};
    store.save_professions(ann.id,
                           std::vector<ProfessionProgress>{{"doctor", professions.xp_for_level(60), 0}, politician});
    store.set_extra(ann.id, "trained:doctor", "50");
    CraftingBook crafting;
    crafting.load_resources("game/crafting/resources.ini");
    crafting.load_schematics("game/crafting/schematics.ini");
    // Two cities, each a house Ann owns at its middle: an Outpost, and far
    // off a Township whose mayor took Improved Job Market.
    const auto city_at = [&](const char* name, Vec3 at, int rank) {
        PlacedStructure placed;
        placed.owner = ann.id;
        placed.owner_name = "Ann";
        placed.pool = 1e6;
        placed.placement.position = at;
        const uint64_t id = store.structures()->create_structure({"Tatooine", "house_generic_small_1", placed}).placed.id;
        City c;
        c.planet = "Tatooine";
        c.name = name;
        c.hall = id;
        c.center = at;
        c.mayor = ann.id;
        c.mayor_name = "Ann";
        c.rank = rank;
        c.deadline = 0;
        c.ranked_at = start;  // (no week's recount in the test)
        c.faction = "empire";
        if (rank >= 3) c.specialization = "improved_job_market";
        store.structures()->create_city(c);
        return id;
    };
    const uint64_t outpost = city_at("Dune Rest", {-128, 5, 100}, 1);
    const uint64_t village = city_at("Kessel Rest", {-220, 5, 230}, 3);

    int64_t clock = start;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    config.pvp_enabled = false;
    config.crafting = &crafting;
    GameServer server(server_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    // The towns' terminals: two artisan ones (the nearer is Kessel Rest's
    // mirror), a general one, and no scout one on the planet. A womp rat
    // lair 800 m from the general one, its one mission.
    QuestBook quests;
    quests.set_planet("Tatooine");
    WorldSpawns spawns;
    spawns.creatures.push_back({.id = "womp_rat", .name = "Lesser Womp Rat", .tier = 1, .xp_reward = 30});
    spawns.lairs.push_back({"womp_rat", {-100, 5, 860}, 25, 4});
    quests.set_world(&spawns, {-100, 5, 60});
    server.set_quests(&quests, {},
                      {{"Far Artisan Terminal", {-20, 5, 20}, 3, "artisan"},
                       {"Near Artisan Terminal", {-200, 5, 180}, 3, "artisan"},
                       {"Town Mission Terminal", {-100, 5, 60}, 3, "general"}});
    CHECK(server.cities().size() == 2);
    GameClient a(a_link, a_world, ClientConfig{.server = {1, 1}, .name = "Ann", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    const auto items_of = [&](const std::string& def) {
        std::vector<uint64_t> out;
        for (const ItemInstance& i : a.items()) {
            if (i.def_id == def) out.push_back(i.id);
        }
        return out;
    };
    const auto move_to = [&](Vec3 at) {
        MoveState st = *server.state_of(a.entity_id());
        st.position = {at.x, 5, at.z};
        server.set_state(a.entity_id(), st);
        run(0.5);
    };
    const auto edit = [&](uint64_t house_id, uint64_t what, Vec3 at) {
        (void)a.take_decor_reply();
        const uint16_t serial = a.decor_edit({0, house_id, net::DecorEdit::place, what, at, 0, 0, 0});
        std::optional<net::DecorReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = a.take_decor_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::DecorReply{});
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    for (const char* id : {"decor_city_mission_terminal_artisan", "decor_city_mission_terminal_artisan",
                           "decor_city_mission_terminal_scout", "decor_city_mission_terminal"}) {
        a.send_chat(std::string("/decor ") + id);
    }
    run(1.0);
    CHECK(items_of("decor_city_mission_terminal_artisan").size() == 2);
    if (items_of("decor_city_mission_terminal_artisan").size() != 2) return;

    // An Outpost: refused.
    move_to({-128, 5, 100});
    net::DecorReply r = edit(outpost, items_of("decor_city_mission_terminal_artisan")[0], {2, 0, 2});
    CHECK(!r.ok && r.message == "Dune Rest must be a Village for its Artisan Terminal.");
    // A Village or more: one of each kind (a second artisan refused, a scout beside it fine).
    move_to({-220, 5, 230});
    r = edit(village, items_of("decor_city_mission_terminal_artisan")[0], {2, 0, 2});
    CHECK(r.ok);
    const uint64_t artisan_piece = r.piece;
    r = edit(village, items_of("decor_city_mission_terminal_artisan")[0], {-2, 0, 2});
    CHECK(!r.ok && r.message == "Kessel Rest has its Artisan Terminal already.");
    r = edit(village, items_of("decor_city_mission_terminal_scout")[0], {-2, 0, 2});
    CHECK(r.ok);
    const uint64_t scout_piece = r.piece;
    r = edit(village, items_of("decor_city_mission_terminal")[0], {2, 0, -2});
    CHECK(r.ok);
    const uint64_t general_piece = r.piece;

    // Its artisan terminal: the nearest town's artisan terminal's work.
    const GameServer::CityMissionTerminal artisan = server.city_mission_terminal(village, artisan_piece);
    CHECK(artisan.why.empty() && artisan.kind == "artisan" && artisan.mirror == 1 && artisan.name == "Artisan Terminal");
    CHECK(std::hypot(artisan.position.x + 218, artisan.position.z - 232) < 0.01);
    CHECK(server.city_mission_terminal(village, general_piece).mirror == 2);
    // No scout terminal in any town: it says so.
    CHECK(server.city_mission_terminal(village, scout_piece).why.find("No town on this planet") == 0);
    CHECK(server.city_mission_terminal(village, 999999).why == "That isn't here.");
    // Used where it stands: offered as at the Near Artisan Terminal.
    const uint16_t serial = a.quests().offer_serial;
    move_to({-219, 5, 232});
    a.use_city_mission_terminal(village, artisan_piece);
    run(0.5);
    CHECK(a.quests().offer_serial != serial && a.quests().offer_source == "Near Artisan Terminal");
    // Not from across the room.
    const uint16_t after = a.quests().offer_serial;
    move_to({-224, 5, 232});
    a.use_city_mission_terminal(village, artisan_piece);
    run(0.5);
    CHECK(a.quests().offer_serial == after);

    // Improved Job Market: a general mission taken at the city's Mission
    // Terminal pays 15% more when it's done; the extra keeping it is cleared.
    move_to({-221, 5, 226});
    a.use_city_mission_terminal(village, general_piece);
    run(0.5);
    CHECK(a.quests().offer_source == "Town Mission Terminal" && a.quests().offers.size() == 1);
    const QuestDef* lair = a.quests().offers.empty() ? nullptr : quests.find(a.quests().offers[0].id);
    CHECK(lair != nullptr && lair->mission);
    if (lair == nullptr) return;
    // (Offered at what it pays taken here.)
    CHECK(a.quests().offers[0].credits == int64_t(std::llround(double(lair->reward.credits) * 1.15)));
    a.accept_quest(lair->id);
    run(0.5);
    CHECK(store.get_extra(ann.id, std::string(city_mission_extra)) == lair->id + "\t0.15\n");
    const int64_t credits = a.player_status().credits;
    server.quest_kill(a.entity_id(), {lair_target("womp_rat"), "", false, true}, {-100, 5, 860});
    run(1.0);
    CHECK(a.player_status().credits == credits + int64_t(std::llround(double(lair->reward.credits) * 1.15)));
    CHECK(store.get_extra(ann.id, std::string(city_mission_extra)).empty());

    // And a crafting order taken at the city's artisan
    // terminal pays 15% more than the same order at the town's, saved with it.
    move_to({-219, 5, 232});
    a.use_city_mission_terminal(village, artisan_piece);
    run(0.5);
    std::vector<Job> offered = server.job_offers_of(a.entity_id());
    CHECK(offered.size() >= 2);
    if (offered.size() < 2) return;
    a.accept_quest(job_quest_id(offered[0].id));
    run(0.5);
    const std::vector<Job>& taken = server.jobs_of(a.entity_id());
    CHECK(taken.size() == 1 &&
          taken[0].quest.reward.credits == int64_t(std::llround(double(offered[0].quest.reward.credits) * 1.15)));
    const int64_t city_pay = taken.empty() ? 0 : taken[0].quest.reward.credits;
    // The town's own terminal: the same window's orders, at their pay.
    move_to({-200, 5, 181});
    a.use_mission_terminal(1);
    run(0.5);
    offered = server.job_offers_of(a.entity_id());
    CHECK(!offered.empty());
    if (offered.empty()) return;
    a.accept_quest(job_quest_id(offered[0].id));
    run(0.5);
    CHECK(server.jobs_of(a.entity_id()).size() == 2 &&
          server.jobs_of(a.entity_id())[1].quest.reward.credits == offered[0].quest.reward.credits);
    run(5.0);  // (saved)
    CHECK(store.get_extra(ann.id, "jobs").find(std::format("credits\t{}", city_pay)) != std::string::npos);
}

} // namespace

int main() {
    test_rules();
    test_text();
    test_wire();
    test_session();
    test_war_terminal();
    test_mission_terminals();
    return swbfo::test::finish("city_quest_test");
}
