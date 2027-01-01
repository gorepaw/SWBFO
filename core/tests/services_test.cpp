// A hub's service points: the bank (credits and items, kept across visits), a
// clinic's patch-up, a cloning terminal (where the clone is kept), and the
// quest steps that ask for something done at them.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <tuple>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/fall_damage.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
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

void test_services() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_services_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};

    uint64_t character = 0;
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
        server.set_vendors({{"Bank", "bank", {0, 0, 0}, 4, ""},
                            {"Clinic", "clinic", {0, 0, 0}, 4, ""},
                            {"Clone Vat", "cloning", {0, 0, 0}, 4, ""}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Banker"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        character = client.character_id();
        const int64_t start = client.player_status().credits;
        CHECK(start > 0);

        // Credits go in and come out.
        client.service(net::ServiceRequest::bank_deposit_credits, "", 200, 0);
        run(0.3);
        CHECK(client.bank_credits() == 200 && client.player_status().credits == start - 200);
        client.service(net::ServiceRequest::bank_deposit_credits, "", 1'000'000'000, 0);  // all there is
        run(0.3);
        CHECK(client.bank_credits() == start && client.player_status().credits == 0);
        client.service(net::ServiceRequest::bank_withdraw_credits, "", 50, 0);
        run(0.3);
        CHECK(client.bank_credits() == start - 50 && client.player_status().credits == 50);

        // An item goes in, and the same one comes out. (Not an equipped one.)
        uint64_t spare = 0;
        const auto& loadout = client.char_loadouts().at(0);
        for (const ItemInstance& item : client.items()) {
            const ItemDef* def = catalog.find(item.def_id);
            const bool worn = item.id == loadout.primary_id || item.id == loadout.sidearm_id || item.id == loadout.secondary_id;
            const auto in = [&](const std::map<std::string, uint64_t>& ids) {
                return std::any_of(ids.begin(), ids.end(), [&](const auto& slot) { return slot.second == item.id; });
            };
            if (def != nullptr && !worn && def->kind == ItemKind::clothing && !in(loadout.gear_ids) &&
                !in(loadout.appearance_ids)) {
                spare = item.id;
            }
        }
        CHECK(spare != 0);
        const size_t before = client.items().size();
        client.service(net::ServiceRequest::bank_deposit_item, "", 0, spare);
        run(0.3);
        CHECK(client.items().size() == before - 1 && client.bank_items().size() == 1);
        client.service(net::ServiceRequest::bank_deposit_item, "", 0, spare);  // gone: nothing happens
        run(0.2);
        CHECK(client.bank_items().size() == 1);

        // A clinic patches you up for a fee (nothing to patch: no charge).
        client.service(net::ServiceRequest::heal, "", 0, 0);
        run(0.2);
        CHECK(client.player_status().credits == 50);

        // A cloning terminal keeps your clone.
        client.service(net::ServiceRequest::bind, "", 0, 0);
        run(0.2);
        client.disconnect();
        run(0.2);
    }
    {
        // Kept across visits.
        SqliteCharacterStore store(db_path);
        CHECK(!store.get_extra(character, "bank_items").empty());
        CHECK(std::atoll(store.get_extra(character, "bank_credits").c_str()) > 0);
        CHECK(!store.get_extra(character, "bound").empty());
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
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Banker"});
        double now = 0;
        for (const double end = 0.5; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
        CHECK(client.bank_items().size() == 1 && client.bank_credits() > 0);
    }
    std::filesystem::remove(db_path);
}

void test_event_steps() {
    QuestBook book;
    QuestDef def;
    def.id = "doing";
    def.title = "Doing";
    def.giver = "Someone";
    QuestStep twice;
    twice.kind = QuestStepKind::event;
    twice.target = "extract";
    twice.count = 2;
    twice.text = "Extract twice";
    QuestStep once;
    once.kind = QuestStepKind::event;
    once.target = "craft";
    once.text = "Craft";
    def.steps = {twice, once};
    book.add(def);
    std::vector<QuestProgress> journal;
    book.accept(journal, *book.find("doing"));
    CHECK(!book.on_event(journal, "craft").changed);        // not yet what it waits on
    CHECK(book.on_event(journal, "extract").changed && journal[0].step == 0 && journal[0].count == 1);
    const QuestEffects second = book.on_event(journal, "Extract");  // (any case)
    CHECK(second.changed && journal[0].step == 1);
    const QuestEffects done = book.on_event(journal, "craft");
    CHECK(done.completed.size() == 1 && journal[0].done);
}

// A giver whose every offer is ten levels below yours is grey, not lit.
void test_trivial_quests_grey() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    QuestBook quests;
    for (const auto& [id, giver, level] : {std::tuple{"easy", "Easy Ana", 1}, std::tuple{"hard", "Hard Hal", 20}}) {
        QuestDef def;
        def.id = id;
        def.title = id;
        def.giver = giver;
        def.level = level;
        QuestStep go;
        go.kind = QuestStepKind::go_to;
        go.where = Vec3{50, 0, 0};
        go.radius = 5;
        def.steps = {go};
        quests.add(def);
    }
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_trivial_test.sqlite";
    std::filesystem::remove(db_path);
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
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        const uint32_t ana = server.add_npc("Easy Ana", {3, 0, 0}, 0, 1);
        const uint32_t hal = server.add_npc("Hard Hal", {-3, 0, 0}, 0, 1);
        server.set_quests(&quests, {{ana, "Easy Ana", {3, 0, 0}, true}, {hal, "Hard Hal", {-3, 0, 0}, true}}, {});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Veteran"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto has = [](const std::vector<std::string>& list, const std::string& name) {
            return std::find(list.begin(), list.end(), name) != list.end();
        };
        run(0.6);
        CHECK(client.player_status().combat_level == 1);
        // Hal's level-20 work is more than 10 above combat level 1: not open
        // yet, as if a prerequisite were missing (bug report 44).
        CHECK(has(client.quests().ready_givers, "Easy Ana") && !has(client.quests().ready_givers, "Hard Hal"));
        CHECK(has(client.quests().waiting_givers, "Hard Hal") && !has(client.quests().easy_givers, "Hard Hal"));
        // Enough weapon experience for level 23, with the armor's 1: combat
        // level 12. Ana's level-1 work is 11 below, trivial; Hal's isn't.
        server.award_xp(client.entity_id(), book.xp_for_level(23));
        run(0.8);
        CHECK(client.player_status().combat_level >= 12);
        CHECK(!has(client.quests().ready_givers, "Easy Ana") && has(client.quests().waiting_givers, "Easy Ana"));
        CHECK(has(client.quests().ready_givers, "Hard Hal"));  // (open from combat level 10)
        // Ana's work is open but too easy (an outlined marker), not locked away.
        CHECK(has(client.quests().easy_givers, "Easy Ana") && !has(client.quests().easy_givers, "Hard Hal"));
        client.disconnect();
        run(0.1);
    }
    std::filesystem::remove(db_path);
}

} // namespace

// Stage 13: a shuttle from one travel point to another, for a fare.
void test_travel() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_travel_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        const Vec3 there{-120, 0, 80};
        // T9: a zone's camp flights, among themselves only, each its own fare; a
        // camp with a quest after the bar is flown to once that quest is done.
        const Vec3 camp_a{50, 0, 0}, camp_b{-60, 0, -60}, camp_c{80, 0, -40};
        server.set_vendors({{"Home Shuttleport", "travel", {0, 0, 0}, 6, "Home"},
                            {"Far Shuttleport", "travel", there, 6, "Far"},
                            {"Camp A", "camp_travel", camp_a, 6, "0"},
                            {"Camp B", "camp_travel", camp_b, 6, "250"},
                            {"Camp C", "camp_travel", camp_c, 6, "300|qz_camps/3"}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Traveller"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const int64_t start = client.player_status().credits;
        CHECK(start >= 200);
        const auto distance_to = [&](Vec3 p) {
            const Vec3 at = server.state_of(client.entity_id())->position;
            return std::hypot(at.x - p.x, at.z - p.z);
        };

        // Nowhere to go: nothing happens.
        client.service(net::ServiceRequest::travel, "Nowhere", 0, 0);
        run(0.3);
        CHECK(distance_to({0, 0, 0}) < 8 && client.player_status().credits == start);

        // Off at the far end, the fare paid; the client jumps there too.
        client.service(net::ServiceRequest::travel, "Far Shuttleport", 0, 0);
        run(0.5);
        CHECK(distance_to(there) < 6);
        CHECK(client.player_status().credits == start - 100);
        CHECK(std::hypot(client.predicted().position.x - there.x, client.predicted().position.z - there.z) < 6);

        // And back, from there.
        client.service(net::ServiceRequest::travel, "Home Shuttleport", 0, 0);
        run(0.5);
        CHECK(distance_to({0, 0, 0}) < 6 && client.player_status().credits == start - 200);

        // A shuttleport doesn't fly to a camp; a camp flies only to camps.
        client.service(net::ServiceRequest::travel, "Camp B", 0, 0);
        run(0.3);
        CHECK(distance_to({0, 0, 0}) < 6 && client.player_status().credits == start - 200);
        MoveState at = *server.state_of(client.entity_id());
        at.position = camp_a;
        server.set_state(client.entity_id(), at);
        run(0.3);
        client.service(net::ServiceRequest::travel, "Far Shuttleport", 0, 0);
        run(0.3);
        CHECK(distance_to(camp_a) < 6);
        client.service(net::ServiceRequest::travel, "Camp B", 0, 0);
        run(0.5);
        CHECK(distance_to(camp_b) < 6 && client.player_status().credits == start - 450);
        // Camp C isn't found yet (its collection slot isn't done).
        client.service(net::ServiceRequest::travel, "Camp C", 0, 0);
        run(0.5);
        CHECK(distance_to(camp_b) < 6 && client.player_status().credits == start - 450);

        // T9: a zone's hazard, kept on whoever is in it (and not on whoever isn't).
        MapZone zone;
        zone.name = "The Zone";
        zone.min_x = -80;
        zone.max_x = -40;
        zone.min_z = -80;
        zone.max_z = -40;
        zone.no_vehicles = true;
        zone.hazard.push_back(parse_stat_modifier("max_energy * 0.9", "test"));
        zone.hazard_name = "Rot";
        zone.immune = "Shot";
        server.set_zones({zone});
        CHECK(server.zone_at(camp_b) != nullptr && server.zone_at({0, 0, 0}) == nullptr);
        const auto rotting = [&] {
            const SpecialistState* spec = server.specialist_state(client.entity_id());
            return spec != nullptr && std::any_of(spec->effects.begin(), spec->effects.end(),
                                                  [](const TimedEffect& e) { return e.name == "Rot"; });
        };
        run(1.5);
        CHECK(rotting());

        // docs/DUNGEONS.md, D1: a zone's Damage hurts only in its height band
        // (the Death Watch mine's gas, not the rooms over it).
        MapZone gas;
        gas.name = "Gas";
        gas.min_x = -1000;
        gas.max_x = -900;  // not here...
        gas.more.push_back({-80, -80, -40, -40});  // ...but here
        gas.min_y = 5;  // above the feet: not in it
        gas.damage = 0.2;
        gas.damage_every = 1;
        server.set_zones({gas});
        CHECK(server.zone_at(camp_b) == nullptr && server.zone_at({-60, 6, -60}) != nullptr);
        const double full = client.health();
        run(2.5);
        CHECK(client.health() == full);
        gas.min_y = -5;
        gas.max_y = 5;
        server.set_zones({gas});
        CHECK(server.zone_at(camp_b) != nullptr);
        run(2.5);
        CHECK(client.health() < full);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// The rescue beacon: every character has one (an old one is given one on
// joining); used, it takes them to Mos Eisley's starport (admin report 275:
// not the nearest cloning facility any more) and stays in the pack, and
// again only after 10 minutes; it isn't sold.
void test_rescue_beacon() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_beacon_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const ItemDef* def = catalog.find(rescue_beacon_item);
    CHECK(def != nullptr && def->sell_value == 0 && def->kind == ItemKind::supply);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        const Vec3 near_bay{-20, 0, 10}, far_bay{150, 0, -150}, starport{-120, 0, 80};
        server.set_cloning_facilities({{"Near Cloning Facility", near_bay}, {"Far Cloning Facility", far_bay}});
        server.set_vendors({{"Junk Dealer", "junk_dealer", {0, 0, 0}, 6, ""},
                            {"Mos Eisley Starport", "starport", starport, 2, ""},
                            {"Bestine Starport", "starport", {100, 0, 100}, 2, ""}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Stranded"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        uint64_t beacon = 0;
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == rescue_beacon_item) beacon = i.id;
        }
        CHECK(beacon != 0);
        const auto distance_to = [&](Vec3 p) {
            const Vec3 at = server.state_of(client.entity_id())->position;
            return std::hypot(at.x - p.x, at.z - p.z);
        };

        // Not sold, even to a junk dealer.
        const int64_t credits = client.player_status().credits;
        client.sell_item(beacon);
        run(0.3);
        CHECK(client.player_status().credits == credits);

        // To Mos Eisley's starport (not the clone bay by them), kept.
        client.use_item(beacon);
        run(0.5);
        CHECK(distance_to(starport) < 8);
        CHECK(client.player_status().notice.find("Mos Eisley Starport") != std::string::npos);
        CHECK(std::any_of(client.items().begin(), client.items().end(),
                          [&](const ItemInstance& i) { return i.id == beacon; }));

        // Again at once: still recharging, nowhere.
        MoveState moved = *server.state_of(client.entity_id());
        moved.position = {0, 0, 0};
        server.set_state(client.entity_id(), moved);
        run(0.3);
        client.use_item(beacon);
        run(0.5);
        CHECK(distance_to({0, 0, 0}) < 4);
        CHECK(client.player_status().notice.find("recharging") != std::string::npos);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// Bind Here (admin report 275): only in a starport's ground (StarportArea),
// the server's word; kept with the character (Mos Eisley's until then); the
// beacon then goes to the bound starport on this planet, and to another
// planet's through the galaxy (on_beacon_travel), recharging only once it goes.
void test_beacon_bind() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_beacon_bind_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    // Theed's, 30 m by 20 m round (60, 60), turned so its own x runs along game z.
    StarportArea theed;
    theed.name = "Theed Spaceport";
    theed.center = {60, 0, 60};
    theed.axis_x = {0, 0, 1};
    theed.axis_z = {-1, 0, 0};
    theed.min_x = -15, theed.max_x = 15, theed.min_z = -10, theed.max_z = 10;
    theed.min_y = -6, theed.max_y = 20;
    CHECK(theed.contains({60, 0, 74}) && theed.contains({50, 0, 60}) && !theed.contains({60, 0, 78}) &&
          !theed.contains({46, 0, 60}) && !theed.contains({60, 30, 60}));
    CHECK(starport_template("object/building/tatooine/shared_starport_tatooine.iff") &&
          starport_template("object/building/military/shared_outpost_starport.iff") &&
          starport_template("object/building/naboo/shared_hangar_naboo_theed.iff") &&
          !starport_template("object/building/naboo/shared_cantina_naboo.iff"));
    CHECK(decode_beacon_bind("").starport == "Mos Eisley Starport" && decode_beacon_bind("").planet == "Tatooine");
    CHECK(decode_beacon_bind("Naboo\tTheed Spaceport").planet == "Naboo" &&
          decode_beacon_bind(encode_beacon_bind({"Yavin 4", "Labor Outpost Starport"})).starport == "Labor Outpost Starport");
    uint64_t character = 0;
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.planet = "Naboo";
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_vendors({{"Theed Spaceport", "starport", {60, 0, 60}, 2, ""}});
        server.set_starports({theed});
        std::vector<std::pair<std::string, std::string>> flown;  // (planet, starport) the galaxy was asked for
        server.on_beacon_travel = [&](uint32_t, const std::string& planet, const std::string& port) {
            flown.emplace_back(planet, port);
            return true;
        };
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Binder"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto move_to = [&](Vec3 p) {
            MoveState moved = *server.state_of(client.entity_id());
            moved.position = p;
            server.set_state(client.entity_id(), moved);
            run(1.2);  // (where they stand is looked at each second)
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        character = client.character_id();
        uint64_t beacon = 0;
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == rescue_beacon_item) beacon = i.id;
        }
        CHECK(beacon != 0);
        // Mos Eisley's by default, a new character's and an old one's alike (no extra kept).
        CHECK(client.beacon_planet() == "Tatooine" && client.beacon_starport() == "Mos Eisley Starport");
        CHECK(client.beacon_here().empty() && store.get_extra(character, beacon_bind_extra).empty());

        // From Naboo, Mos Eisley's starport is the galaxy's to fly them to; the beacon recharges.
        client.use_item(beacon);
        run(0.4);
        CHECK(flown.size() == 1 && flown[0] == std::make_pair(std::string("Tatooine"), std::string("Mos Eisley Starport")));
        CHECK(std::atoll(store.get_extra(character, "rescue_beacon_ready").c_str()) > 0);
        // With no galaxy to fly them, nowhere, and no recharge spent.
        store.set_extra(character, "rescue_beacon_ready", "0");
        server.on_beacon_travel = nullptr;
        client.use_item(beacon);
        run(0.4);
        CHECK(client.player_status().notice.find("No ship answers your beacon") != std::string::npos);
        CHECK(store.get_extra(character, "rescue_beacon_ready") == "0");

        // Outside the starport (by its doors, 4 m past its end): refused, nothing kept.
        move_to({60, 0, 79});
        CHECK(client.beacon_here().empty());
        client.bind_beacon();
        run(0.3);
        CHECK(client.player_status().notice.find("Stand in a starport") != std::string::npos);
        CHECK(store.get_extra(character, beacon_bind_extra).empty() && client.beacon_starport() == "Mos Eisley Starport");

        // In it: told it's here, then bound, kept and said.
        move_to({60, 0, 72});
        CHECK(client.beacon_here() == "Theed Spaceport");
        client.bind_beacon();
        run(0.3);
        CHECK(client.beacon_planet() == "Naboo" && client.beacon_starport() == "Theed Spaceport");
        CHECK(store.get_extra(character, beacon_bind_extra) == "Naboo\tTheed Spaceport");
        CHECK(client.player_status().notice.find("Bound to Theed Spaceport") != std::string::npos);

        // Far off on the same planet, the beacon brings them to its terminal (no galaxy needed).
        move_to({-150, 0, -150});
        CHECK(client.beacon_here().empty());
        client.use_item(beacon);
        run(0.5);
        const Vec3 at = server.state_of(client.entity_id())->position;
        CHECK(std::hypot(at.x - 60, at.z - 60) < 6);
        CHECK(client.player_status().notice.find("brought you to Theed Spaceport") != std::string::npos);
        client.disconnect();
        run(0.2);
    }
    {
        // Kept across sessions.
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.planet = "Naboo";
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Binder"});
        for (double now = 0; now < 0.6; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
        CHECK(client.character_id() == character);
        CHECK(client.beacon_planet() == "Naboo" && client.beacon_starport() == "Theed Spaceport");
    }
    std::filesystem::remove(db_path);
}

// Fallen out of the world (deep under the ground with nothing below, as
// through a seam or out of a cellar under the terrain): brought to the
// nearest clone bay, with nothing a death costs (no credits lost, no death,
// no health), and told so. A long fall onto the ground is a fall
// (fall_damage.h: at most fall_most_damage of its health, never a death
// from full).
void test_fall_rescue() {
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_fall_rescue_test.sqlite";
    std::filesystem::remove(db_path);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        std::vector<std::string> said;
        server.log = [&](const std::string& line) { said.push_back(line); };
        const Vec3 near_bay{-120, 0, 80}, far_bay{150, 0, -150};
        server.set_cloning_facilities({{"Near Cloning Facility", near_bay}, {"Far Cloning Facility", far_bay}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Faller"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const int64_t credits = client.player_status().credits;
        const auto distance_to = [&](Vec3 p) {
            const Vec3 at = server.state_of(client.entity_id())->position;
            return std::hypot(at.x - p.x, at.z - p.z);
        };
        // From 300 m up: a long fall, onto the ground: the most a fall takes.
        const double full = server.health_of(client.entity_id());
        MoveState state = *server.state_of(client.entity_id());
        state.position = {-20, 300, 20};
        state.grounded = false;
        server.set_state(client.entity_id(), state);
        run(9);
        CHECK(server.state_of(client.entity_id())->grounded && distance_to({-20, 0, 20}) < 1);
        const double landed = server.health_of(client.entity_id());
        CHECK(std::abs(landed - full * (1 - fall_most_damage)) < 1e-6);
        // Through the ground, 20 m under it: brought to the clone bay.
        state = *server.state_of(client.entity_id());
        state.position = {-20, -20, 20};
        state.grounded = false;
        server.set_state(client.entity_id(), state);
        run(1);
        CHECK(distance_to(near_bay) < 8 && server.state_of(client.entity_id())->position.y > -0.01);
        CHECK(server.alive(client.entity_id()) && client.self().deaths == 0);
        CHECK(server.health_of(client.entity_id()) == landed);
        CHECK(client.player_status().credits == credits);
        CHECK(client.player_status().notice.find("fell out of the world") != std::string::npos);
        CHECK(std::any_of(said.begin(), said.end(), [](const std::string& l) { return l.find("fell out of the world") != std::string::npos; }));
        CHECK(std::none_of(said.begin(), said.end(), [](const std::string& l) { return l.find(" died") != std::string::npos; }));
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// The server's people and creatures fallen out of the world: put back
// where they were put (Npc::home), unhurt, and nothing else: no kill (so
// no loot, nothing their spawner hears of). Not deep enough to be sure,
// they're left be.
void test_npc_fall_rescue() {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::LoopbackLink srv_link{links, {1, 1}};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config);
    std::vector<std::string> said;
    server.log = [&](const std::string& line) { said.push_back(line); };
    int kills = 0;
    server.on_npc_killed = [&](uint32_t, uint32_t) { ++kills; };
    GameServer::NpcCombatSpec beast;
    beast.actor_kind = 2;
    beast.max_health = 300;
    const Vec3 lair{-30, 0, 40}, stall{25, 0, -10};
    const uint32_t creature = server.add_combat_npc("Womp Rat", lair, 0, 1, beast);
    const uint32_t citizen = server.add_npc("Vendor", stall, 0, 1);
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) server.update(now);
    };
    run(0.2);
    for (const uint32_t npc : {creature, citizen}) {
        MoveState under = *server.state_of(npc);
        under.position = under.position + Vec3{8, -25, -6};
        under.grounded = false;
        server.set_state(npc, under);
    }
    run(1);
    const Vec3 c = server.state_of(creature)->position, v = server.state_of(citizen)->position;
    CHECK((c - lair).length() < 0.01 && (v - stall).length() < 0.01);
    CHECK(server.state_of(creature)->grounded && server.npc_info(creature)->life == Life::alive);
    CHECK(server.npc_info(creature)->health == 300 && kills == 0);
    CHECK(std::count_if(said.begin(), said.end(), [](const std::string& l) {
              return l.find("fell out of the world") != std::string::npos;
          }) == 2);
    // 5 m under, falling: not yet sure; left be.
    MoveState shallow = *server.state_of(creature);
    shallow.position.y = -5;
    shallow.grounded = false;
    server.set_state(creature, shallow);
    run(1);
    CHECK(server.state_of(creature)->position.y < -4);
}

// Fall damage's curve (bug report 216, fall_damage.h): nothing to
// fall_safe_height, then more the higher, to fall_most_damage of most
// health from fall_worst_height up. A higher jumper (Force Jump's 1.8
// times) falls further unhurt.
void test_fall_damage_curve() {
    constexpr double g = 9.8;
    const auto from = [&](double height) { return std::sqrt(2 * g * height); };  // the speed it lands at
    const auto share = [&](double height, double jump = fall_base_jump_height) {
        return fall_damage_share(from(height), g, jump);
    };
    CHECK(std::abs(fall_height(from(12.5), g) - 12.5) < 1e-9 && fall_height(-3, g) == 0);
    CHECK(share(0.5) == 0 && share(5) == 0 && share(9.99) == 0);
    CHECK(std::abs(share(15) - 0.06) < 1e-9);
    CHECK(std::abs(share(20) - 0.12) < 1e-9);
    CHECK(std::abs(share(30) - 0.24) < 1e-9);
    CHECK(std::abs(share(35) - fall_most_damage) < 1e-9);
    CHECK(share(50) == fall_most_damage && share(5000) == fall_most_damage);
    // Force Jump: 18 m unhurt, the most from 63 m.
    const double force_jump = fall_base_jump_height * 1.8;
    CHECK(share(17.9, force_jump) == 0 && share(30, force_jump) > 0 && share(30, force_jump) < share(30));
    CHECK(std::abs(share(63, force_jump) - fall_most_damage) < 1e-9);
    // A lower jumper (a species') is held to the usual heights, no stricter.
    CHECK(share(9.99, 1.0) == 0 && std::abs(share(30, 1.0) - 0.24) < 1e-9);
    static_assert(fall_most_damage < 1);  // so a full-health character never dies of one
}

// Falls on the server: a player dropped from a height lands hurt by the
// curve's share of its most health, straight off its health (its shields
// as they were); not from a low height, into water, through the ground onto
// a cave's floor, or brought back from under the world; in a cave, from its
// ledge to its floor, yes. Only from low health does one kill: a death
// nobody dealt, said as a fall's. From full health, never.
void test_fall_damage() {
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_fall_damage_test.sqlite";
    std::filesystem::remove(db_path);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    // A lake 3 m deep over x 60..100, z -40..40.
    WaterTable lake;
    lake.name = "lake";
    lake.height = 3;
    lake.outline = {{{60, -40}}, {{100, -40}}, {{100, 40}}, {{60, 40}}};
    lake.min_x = 60, lake.min_z = -40, lake.max_x = 100, lake.max_z = 40;
    ground.set_water({lake});
    World world{ground};
    // A cave under the ground: its floor 40 m down over x 30..50, z -10..10,
    // and a ledge 8 m down over x 30..50, z 20..30.
    BuildingCollision cave;
    const auto square = [&](double x0, double x1, double z0, double z1, double y) {
        cave.floors.push_back({{x0, y, z0}, {x0, y, z1}, {x1, y, z1}});
        cave.floors.push_back({{x0, y, z0}, {x1, y, z1}, {x1, y, z0}});
    };
    square(30, 50, -10, 10, -40);
    square(30, 50, 20, 30, -8);
    world.add_building(cave, {});
    CHECK(world.terrain().water_at(80, 0) && !world.fallen_out({40, -30, 0}));
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        config.base_stats.shield_capacity = 150;
        GameServer server(srv_link, world, config, &store);
        std::vector<std::string> said;
        server.log = [&](const std::string& line) { said.push_back(line); };
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Jumper"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const uint32_t me = client.entity_id();
        const double full = server.health_of(me), shield = server.shield_of(me);
        CHECK(full > 0 && shield == 150);
        // Dropped from `at` (from rest), and given time to land.
        const auto drop = [&](Vec3 at) {
            MoveState state = *server.state_of(me);
            state.position = at;
            state.velocity = {};
            state.grounded = false;
            server.set_state(me, state);
            run(std::sqrt(2 * (at.y + 60) / 9.8) + 0.6);
        };
        const auto hurt = [&](double health, double share) { return std::abs(health - full * (1 - share)) < full * 0.01; };
        // 5 m and 9 m: nothing.
        drop({-20, 5, 20});
        drop({-20, 9, 20});
        CHECK(server.state_of(me)->grounded && server.health_of(me) == full);
        // 30 m: the curve's 24%, straight off health; the shield untouched.
        drop({-20, 30, 20});
        const double after_30 = server.health_of(me);
        CHECK(server.state_of(me)->grounded && hurt(after_30, 0.24));
        CHECK(server.shield_of(me) == shield && server.alive(me));
        // 40 m into the lake: nothing.
        drop({80, 40, 0});
        CHECK(server.state_of(me)->grounded && server.state_of(me)->position.y > 1);
        CHECK(server.health_of(me) == after_30);
        // Through the ground (as through a seam in it) onto the cave's floor 40 m down: nothing.
        drop({40, -1, 0});
        CHECK(server.state_of(me)->grounded && std::abs(server.state_of(me)->position.y + 40) < 0.01);
        CHECK(server.health_of(me) == after_30);
        // Off the cave's ledge onto its floor, 32 m: a fall (26.4%).
        MoveState ledge = *server.state_of(me);
        ledge.position = {40, -8, 25};
        ledge.velocity = {};
        ledge.grounded = true;
        server.set_state(me, ledge);
        run(0.3);
        CHECK(server.state_of(me)->grounded && std::abs(server.state_of(me)->position.y + 8) < 0.01);
        drop({40, -8, 5});
        const double after_ledge = server.health_of(me);
        CHECK(std::abs(server.state_of(me)->position.y + 40) < 0.01 && hurt(after_ledge, 0.24 + 0.264));
        // Fallen out of the world (nothing under it): brought back, nothing more lost.
        drop({-20, -20, 20});
        CHECK(server.alive(me) && client.self().deaths == 0 && server.health_of(me) == after_ledge);
        CHECK(server.state_of(me)->position.y > -0.01);
        // 300 m: the most, 30%; still alive at 20% left.
        drop({-20, 300, 20});
        CHECK(server.alive(me) && hurt(server.health_of(me), 0.24 + 0.264 + 0.30));
        CHECK(std::none_of(said.begin(), said.end(), [](const std::string& l) { return l.find(" died") != std::string::npos; }));
        // Again, at 20%: the end of them, by no one.
        drop({-20, 300, 20});
        CHECK(!server.alive(me) && server.health_of(me) == 0 && server.shield_of(me) == 0);
        run(0.3);
        CHECK(client.self().deaths == 1);
        CHECK(std::any_of(said.begin(), said.end(), [](const std::string& l) { return l.find("Jumper died of a fall") != std::string::npos; }));
        CHECK(std::none_of(said.begin(), said.end(), [](const std::string& l) { return l.find(" killed ") != std::string::npos; }));
        // Back at full health: the highest fall leaves 70%.
        run(config.respawn_delay + 1);
        CHECK(server.alive(me) && server.health_of(me) == full && server.shield_of(me) == shield);
        drop({-20, 300, 20});
        CHECK(server.alive(me) && std::abs(server.health_of(me) - full * (1 - fall_most_damage)) < 1e-6);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// A lift (an elevator cell, World::lift_at) between the ground and a floor
// 8 m up: the player rides it up and down, and nowhere past its floors.
void test_lift() {
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_lift_test.sqlite";
    std::filesystem::remove(db_path);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    BuildingCollision upper;
    upper.floors.push_back({{-12, 8, -12}, {-12, 8, 12}, {12, 8, 12}});
    upper.floors.push_back({{-12, 8, -12}, {12, 8, 12}, {12, 8, -12}});
    world.add_building(upper, {});
    const Lift lift{-12, -12, 12, 12, {0, 8}};
    world.add_lift(lift);

    // Saved and loaded as the city export writes it.
    const auto lifts_file = std::filesystem::temp_directory_path() / "swbfo_lift_test.lifts";
    save_lifts({lift, Lift{1.5, -2.25, 4, 3, {-22.6, -14.6, 5.4}}}, lifts_file);
    const std::vector<Lift> loaded = load_lifts(lifts_file);
    CHECK(loaded.size() == 2 && loaded[0] == lift && loaded[1].levels.size() == 3 && loaded[1].levels[0] == -22.6);
    std::filesystem::remove(lifts_file);
    CHECK(world.lift_at({0, 0, 0}) != nullptr && world.lift_at({20, 0, 0}) == nullptr &&
          world.lift_at({0, 12, 0}) == nullptr);
    CHECK(World::lift_stop(loaded[1], -15, 1) == 5.4 && World::lift_stop(loaded[1], -15, -1) == -22.6 &&
          !World::lift_stop(loaded[1], 5, 1));
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Rider"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const auto height = [&] { return server.state_of(client.entity_id())->position.y; };
        CHECK(std::abs(height()) < 0.1);

        // Down from the bottom: nothing.
        client.service(net::ServiceRequest::lift, "", -1, 0);
        run(0.3);
        CHECK(std::abs(height()) < 0.1);
        // Up: on the upper floor, and it holds them there; the client follows.
        client.service(net::ServiceRequest::lift, "", 1, 0);
        run(0.5);
        CHECK(std::abs(height() - 8) < 0.1 && std::abs(client.predicted().position.y - 8) < 0.2);
        client.service(net::ServiceRequest::lift, "", 1, 0);
        run(0.3);
        CHECK(std::abs(height() - 8) < 0.1);
        // And down again.
        client.service(net::ServiceRequest::lift, "", -1, 0);
        run(0.5);
        CHECK(std::abs(height()) < 0.1);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// docs/DUNGEONS.md, E4: a gate is a wall from its outside to whoever it's
// shut to, never from its inside; its panel opens it for the key's holder
// (taking the key) and their group, for its Reset; a client is told which
// gates are shut to it.
void test_gates() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_gates_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    CHECK(catalog.find("deed_civic_cityhall_tatooine") != nullptr);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};

    // The doorway: across x = 10, from z -3 to 3; outside is toward the origin.
    MapGate gate;
    gate.name = "Test Door";
    gate.from = {10, 0, -3};
    gate.to = {10, 0, 3};
    gate.outside = {0, 0, 0};
    gate.has_panel = true;
    gate.panel = {7, std::numeric_limits<double>::quiet_NaN(), 4};
    gate.key = "deed_civic_cityhall_tatooine";
    gate.reset = 60;
    const std::vector<uint64_t> locked{gate_id(0)};
    world.set_gates({gate_doorway(gate.from, gate.to, gate.height, gate.outside, gate_id(0))});
    const auto walk = [&](Vec3 from, Vec3 to, std::span<const uint64_t> shut) {
        Vec3 velocity{};
        return world.resolve_walls(from, to, 0.4, 1.8, 0.4, velocity, blocks_characters, shut);
    };
    // (A step: a tenth of a metre, a sprint's at 60 Hz.)
    CHECK(walk({9.6, 0, 0}, {9.7, 0, 0}, locked).x < 9.61);       // shut: kept off from outside
    CHECK(walk({10.1, 0, 0}, {10.0, 0, 0}, locked).x < 10.01);    // walked out from inside
    CHECK(walk({9.6, 0, 0}, {9.7, 0, 0}, {}).x > 9.69);           // open
    CHECK(walk({9.6, 0, 5}, {9.7, 0, 5}, locked).x > 9.69);       // beside it: nothing there

    {
        SqliteCharacterStore store(db_path);
        const CharacterRecord rook = store.create("Rook", {0, 0, 0}, 0);
        store.grant_item({0, rook.id, "deed_civic_cityhall_tatooine"});
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_gates({gate});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Rook"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const auto shut = [&] { return client.structures().gates.size() == 1 && client.structures().gates[0].shut; };
        const auto keys = [&] {
            return std::count_if(client.items().begin(), client.items().end(),
                                 [](const ItemInstance& i) { return i.def_id == "deed_civic_cityhall_tatooine"; });
        };
        CHECK(shut());
        CHECK(keys() == 1);

        // Too far from the panel: nothing.
        client.use_quest_object("gate:0", 0);
        run(0.3);
        CHECK(shut() && keys() == 1);

        // At the panel with the key: it opens, the key given up.
        MoveState at = *server.state_of(client.entity_id());
        at.position = {7, 0, 3};
        server.set_state(client.entity_id(), at);
        run(0.3);
        client.use_quest_object("gate:0", 0);
        run(0.5);
        CHECK(!shut());
        CHECK(keys() == 0);
        CHECK(client.player_status().notice.find("opens") != std::string::npos);

        // No key now, and no guard to bring: refused; and after its Reset it shuts.
        run(61);
        CHECK(shut());
        client.use_quest_object("gate:0", 0);
        run(0.3);
        CHECK(shut());
        CHECK(client.player_status().notice.find("Access denied") != std::string::npos);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// docs/DUNGEONS.md, E7: a forge room's door opens for its trade's master
// holding one of its Keys (kept) and its Needs (kept); its forge turns a
// Recipe's first item and its Inputs (or its own needs, each one item or a
// choice: the jetpack's parts) into the second, at Exceptional and the
// crafter's top Mk, then sends the crafter out. The first recipe whose item
// is held decides: short of its needs, nothing is taken.
void test_forge() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_forge_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    CHECK(catalog.find("armor_bounty_hunter_chest") != nullptr && catalog.find("armor_mandalorian_chest") != nullptr);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};

    MapGate door;
    door.name = "Forge Door";
    door.from = {10, 0, -3};
    door.to = {10, 0, 3};
    door.outside = {0, 0, 0};
    door.has_panel = true;
    door.panel = {7, std::numeric_limits<double>::quiet_NaN(), 4};
    door.trade = "armorsmith";
    door.trade_level = 85;
    door.key = "armor_bounty_hunter_helmet,armor_bounty_hunter_chest";
    door.keep_key = true;
    door.needs = {"deed_civic_cityhall_tatooine"};
    door.reset = 60;
    MapGate forge;
    forge.name = "Forge";
    forge.has_panel = true;
    forge.panel = {20, std::numeric_limits<double>::quiet_NaN(), 0};
    forge.from = forge.to = forge.outside = {20, 0, 0};
    forge.height = 0;
    forge.trade = "armorsmith";
    forge.trade_level = 85;
    forge.reach = 40;
    // The helmet's recipe wants gloves; the chest's the deed and bracers or boots.
    forge.forge = MapGate::Forge{
        {"deed_civic_cityhall_tatooine"},
        {{"armor_bounty_hunter_helmet", "armor_mandalorian_helmet",
          std::vector<std::vector<std::string>>{{"armor_bounty_hunter_gloves"}}},
         {"armor_bounty_hunter_chest", "armor_mandalorian_chest",
          std::vector<std::vector<std::string>>{{"deed_civic_cityhall_tatooine"},
                                                {"armor_bounty_hunter_bracers", "armor_bounty_hunter_boots"}}}},
        {-50, std::numeric_limits<double>::quiet_NaN(), -50},
        2};
    {
        SqliteCharacterStore store(db_path);
        const CharacterRecord smith = store.create("Smith", {0, 0, 0}, 0);
        store.grant_item({0, smith.id, "deed_civic_cityhall_tatooine"});
        store.grant_item({0, smith.id, "armor_bounty_hunter_chest"});
        store.grant_item({0, smith.id, "armor_bounty_hunter_helmet"});
        store.grant_item({0, smith.id, "armor_bounty_hunter_boots"});
        const std::vector<ProfessionProgress> trades{{"armorsmith", book.xp_for_level(85)}};
        store.save_professions(smith.id, trades);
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
        // Two more doors beside the first: one for a level 100 armorsmith,
        // one keyed by the gloves alone (not held).
        MapGate master = door, helmet = door;
        master.from = {10, 0, 13}, master.to = {10, 0, 19}, master.panel.z = 20, master.trade_level = 100;
        helmet.from = {10, 0, -19}, helmet.to = {10, 0, -13}, helmet.panel.z = -12, helmet.key = "armor_bounty_hunter_gloves";
        server.set_gates({door, forge, master, helmet});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Smith"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const auto shut = [&] { return client.structures().gates.size() == 4 && client.structures().gates[0].shut; };
        const auto count = [&](std::string_view id) {
            return std::count_if(client.items().begin(), client.items().end(),
                                 [&](const ItemInstance& i) { return i.def_id == id; });
        };
        const auto stand = [&](Vec3 at) {
            MoveState moved = *server.state_of(client.entity_id());
            moved.position = at;
            server.set_state(client.entity_id(), moved);
            run(0.3);
        };
        const auto notice = [&] { return client.player_status().notice; };
        // The forge is never shown shut.
        CHECK(shut() && !client.structures().gates[1].shut);

        // Short of its level: refused.
        stand({7, 0, 19});
        client.use_quest_object("gate:2", 0);
        run(0.3);
        CHECK(client.structures().gates[2].shut && notice().find("level 100") != std::string::npos);
        // Without its key: refused, no alarm.
        stand({7, 0, -13});
        client.use_quest_object("gate:3", 0);
        run(0.3);
        CHECK(client.structures().gates[3].shut && notice().find("Access denied") != std::string::npos);
        // With the chest (the first door's second key): open, and everything kept.
        stand({7, 0, 3});
        CHECK(count("armor_bounty_hunter_chest") == 1);
        client.use_quest_object("gate:0", 0);
        run(0.5);
        CHECK(!shut() && notice().find("opens") != std::string::npos);
        CHECK(count("armor_bounty_hunter_chest") == 1 && count("deed_civic_cityhall_tatooine") == 1);

        // The forge, holding the helmet: its recipe (the first) wants gloves,
        // so nothing is made or taken, though the chest's could be.
        stand({20, 0, 2});
        client.use_quest_object("gate:1", 0);
        run(0.5);
        CHECK(notice().find("needs the Bounty Hunter Gloves") != std::string::npos);
        CHECK(count("armor_bounty_hunter_helmet") == 1 && count("armor_bounty_hunter_chest") == 1 &&
              count("armor_bounty_hunter_boots") == 1 && count("deed_civic_cityhall_tatooine") == 1);
        // Without the helmet: the chest, the deed and the boots (for want of
        // bracers) for the Mandalorian chest.
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == "armor_bounty_hunter_helmet") client.destroy_item(i.id);
        }
        run(0.5);
        CHECK(count("armor_bounty_hunter_helmet") == 0);
        client.use_quest_object("gate:1", 0);
        run(0.5);
        CHECK(count("armor_bounty_hunter_chest") == 0 && count("deed_civic_cityhall_tatooine") == 0 &&
              count("armor_bounty_hunter_boots") == 0);
        const auto made = std::find_if(client.items().begin(), client.items().end(),
                                       [](const ItemInstance& i) { return i.def_id == "armor_mandalorian_chest"; });
        CHECK(made != client.items().end() && made->grade == ItemGrade::exceptional &&
              made->mark == craft_max_mark(85));
        CHECK(server.state_of(client.entity_id())->position.x > 15);
        // ...and out they go.
        run(2.5);
        const Vec3 out = server.state_of(client.entity_id())->position;
        CHECK(std::abs(out.x + 50) < 1 && std::abs(out.z + 50) < 1);
        // Nothing left to work: it says so.
        stand({20, 0, 2});
        client.use_quest_object("gate:1", 0);
        run(0.3);
        CHECK(notice().find("Nothing to work on") != std::string::npos &&
              notice().find("takes Bounty Hunter armor") != std::string::npos &&
              notice().find(" or the ") == std::string::npos);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// docs/DUNGEONS.md, D2: a keypad door opens for its number (a wrong one is
// only refused) or its keycard; a switch turns a zone's damage off for a
// while, taking what it needs; a container gives each player its item once
// a refill, and its loot table's roll through on_roll_loot.
void test_keypads() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_keypad_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const double nan = std::numeric_limits<double>::quiet_NaN();

    MapGate door;
    door.name = "Lab Door";
    door.from = {10, 0, -3};
    door.to = {10, 0, 3};
    door.outside = {0, 0, 0};
    door.has_panel = true;
    door.panel = {7, nan, 4};
    door.code = 51892;
    door.key = "deed_civic_cityhall_tatooine";
    door.reset = 60;
    MapGate gas;  // a switch
    gas.name = "Gas Valve";
    gas.has_panel = true;
    gas.panel = {-20, nan, 0};
    gas.from = gas.to = gas.outside = {-20, 0, 0};
    gas.height = 0;
    gas.clears_zone = "the hall";
    gas.clears_minutes = 1;
    gas.clears_text = "You have shut off the gas leak";
    MapGate crate;  // a container
    crate.name = "Armoire";
    crate.has_panel = true;
    crate.panel = {0, nan, -20};
    crate.from = crate.to = crate.outside = {0, 0, -20};
    crate.height = 0;
    crate.gives = "deed_civic_cityhall_tatooine";
    crate.refill = 30;
    MapGate loot = crate;
    loot.name = "Crate";
    loot.panel = {0, nan, 20};
    loot.from = loot.to = loot.outside = {0, 0, 20};
    loot.gives.clear();
    loot.loot_table = "test_table";
    CHECK(gas.panel_alone() && crate.panel_alone() && loot.panel_alone() && !door.panel_alone());
    MapZone hall;
    hall.name = "the hall";
    hall.min_x = -30, hall.max_x = -10, hall.min_z = -10, hall.max_z = 10;
    hall.damage = 0.1;
    hall.damage_every = 1;
    hall.damage_type = DamageType::electro;
    {
        SqliteCharacterStore store(db_path);
        store.create("Tech", {0, 0, 0}, 0);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_gates({door, gas, crate, loot});
        server.set_zones({hall});
        int rolls = 0;
        server.on_roll_loot = [&](const std::string& table, int) {
            ++rolls;
            RolledLoot out;
            if (table == "test_table") out.credits = 77;
            return out;
        };
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Tech"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto stand = [&](Vec3 at) {
            MoveState moved = *server.state_of(client.entity_id());
            moved.position = at;
            server.set_state(client.entity_id(), moved);
            run(0.3);
        };
        const auto notice = [&] { return client.player_status().notice; };
        const auto count = [&](std::string_view id) {
            return std::count_if(client.items().begin(), client.items().end(),
                                 [&](const ItemInstance& i) { return i.def_id == id; });
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const auto& gates = client.structures().gates;
        CHECK(gates.size() == 4 && gates[0].keypad && gates[0].shut && !gates[1].keypad && !gates[1].shut &&
              !gates[2].shut);

        // The keypad: a wrong number, then no number and no keycard: shut.
        stand({7, 0, 3});
        client.use_quest_object("gate:0", 12345);
        run(0.3);
        CHECK(gates[0].shut && notice().find("not a valid code") != std::string::npos);
        client.use_quest_object("gate:0", 0);
        run(0.3);
        CHECK(gates[0].shut && notice().find("Enter the door's code") != std::string::npos);
        // The right one.
        client.use_quest_object("gate:0", 51892);
        run(0.5);
        CHECK(!gates[0].shut && notice().find("opens") != std::string::npos);

        // The armoire: its item once, then empty until it refills.
        stand({0, 0, -19});
        client.use_quest_object("gate:2", 0);
        run(0.3);
        CHECK(count("deed_civic_cityhall_tatooine") == 1 && notice().find("You find") != std::string::npos);
        client.use_quest_object("gate:2", 0);
        run(0.3);
        CHECK(count("deed_civic_cityhall_tatooine") == 1 && notice().find("empty") != std::string::npos);
        // ...which is the keycard after its run out: it opens with no number.
        run(61);
        stand({7, 0, 3});
        CHECK(gates[0].shut);
        client.use_quest_object("gate:0", 0);
        run(0.5);
        CHECK(!gates[0].shut && count("deed_civic_cityhall_tatooine") == 0);
        // The crate's roll: credits.
        const int64_t before = client.player_status().credits;
        stand({0, 0, 19});
        client.use_quest_object("gate:3", 0);
        run(0.3);
        CHECK(rolls == 1 && client.player_status().credits == before + 77);

        // The hall hurts (electro), until its switch is thrown.
        stand({-15, 0, 0});
        const double hurt_from = client.health();
        run(2.5);
        const double hurt_to = client.health();
        CHECK(hurt_to < hurt_from);
        stand({-20, 0, 1});
        client.use_quest_object("gate:1", 0);
        run(0.3);
        CHECK(notice().find("shut off the gas leak") != std::string::npos);
        const double after = client.health();
        run(3);
        CHECK(client.health() >= after);
        client.use_quest_object("gate:1", 0);
        run(0.3);
        CHECK(notice().find("already off") != std::string::npos);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// docs/DUNGEONS.md, D3: consoles. A door disabled until a console sets its
// flag; a computer that wakes its guard at its first use, needs its disk
// once and prints a door's code; settings consoles (fuel highest, then the
// engine lowest, disabled until the fuel's set); a container's guard.
void test_consoles() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_console_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto alone = [&](std::string name, double x, double z) {
        MapGate g;
        g.name = std::move(name);
        g.has_panel = true;
        g.panel = {x, nan, z};
        g.from = g.to = g.outside = {x, 0, z};
        g.height = 0;
        return g;
    };
    MapGate elevator;  // 0
    elevator.name = "Elevator";
    elevator.from = {10, 0, -3};
    elevator.to = {10, 0, 3};
    elevator.outside = {0, 0, 0};
    elevator.has_panel = true;
    elevator.panel = {7, nan, 4};
    elevator.needs_flag = "elevator";
    elevator.locked_text = "This elevator is disabled";
    elevator.reset = 60;
    MapGate control = alone("Elevator Control", -20, 0);  // 1
    control.console = MapGate::Console{.text = "You have reset the locking mechanism", .sets = "elevator"};
    MapGate bridge;  // 2
    bridge.name = "Bridge Door";
    bridge.from = {-10, 0, 17};
    bridge.to = {-10, 0, 23};
    bridge.outside = {-15, 0, 20};
    bridge.has_panel = true;
    bridge.panel = {-12, nan, 24};
    bridge.code = 22222;
    bridge.reset = 60;
    MapGate computer = alone("Computer", 20, 0);  // 3
    computer.console = MapGate::Console{.text = "Bridge code updated:", .tells = "Bridge Door",
                                        .missing_text = "Please insert Operations Disk #4"};
    computer.needs = {"deed_civic_cityhall_tatooine"};
    computer.guards = {{"droid", 1}};
    MapGate fuel = alone("FUEL INTAKE CONTROL", 0, 20);  // 4
    fuel.console = MapGate::Console{.text = "The fuel intake is at full pressure", .sets = "fuel", .choice = "highest",
                                    .values = {30, 50, 80}};
    MapGate engine = alone("ENGINE SETTINGS", 0, -20);  // 5
    engine.console = MapGate::Console{.text = "You have destroyed the engines", .event = "engines", .choice = "lowest",
                                      .values = {41, 76, 31}};
    engine.needs_flag = "fuel, elevator";
    engine.locked_text = "Your calculations must be off...";
    MapGate crate = alone("Tech Chest", 20, 20);  // 6
    crate.gives = "deed_civic_cityhall_tatooine";
    crate.refill = 30;
    crate.guards = {{"droid", 1}};
    CHECK(control.panel_alone() && computer.panel_alone() && !elevator.panel_alone());
    {
        SqliteCharacterStore store(db_path);
        store.create("Tech", {0, 0, 0}, 0);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_gates({elevator, control, bridge, computer, fuel, engine, crate});
        std::vector<std::string> ambushes;
        server.on_spawn_ambush = [&](const std::string& type, int count, Vec3, uint32_t, bool) {
            for (int i = 0; i < count; ++i) ambushes.push_back(type);
            return std::vector<uint32_t>{};
        };
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Tech"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto stand = [&](Vec3 at) {
            MoveState moved = *server.state_of(client.entity_id());
            moved.position = at;
            server.set_state(client.entity_id(), moved);
            run(0.3);
        };
        const auto notice = [&] { return client.player_status().notice; };
        const auto count = [&](std::string_view id) {
            return std::count_if(client.items().begin(), client.items().end(),
                                 [&](const ItemInstance& i) { return i.def_id == id; });
        };
        const auto use = [&](int index, int code = 0) {
            client.use_quest_object("gate:" + std::to_string(index), code);
            run(0.3);
            return notice();
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const auto& gates = client.structures().gates;
        // A settings console: its three in its name, a keypad for one of them.
        CHECK(gates.size() == 7 && gates[0].shut && !gates[0].keypad && gates[4].keypad &&
              gates[4].name.find("30% / 50% / 80%") != std::string::npos && !gates[3].keypad);

        // The elevator: disabled, until its control is used.
        stand({7, 0, 3});
        CHECK(use(0).find("This elevator is disabled") != std::string::npos && gates[0].shut);
        stand({-20, 0, 1});
        CHECK(use(1).find("reset the locking mechanism") != std::string::npos);
        stand({7, 0, 3});
        CHECK(use(0).find("opens") != std::string::npos && !gates[0].shut);

        // The computer: its guard at its first use; no disk, no code.
        stand({20, 0, 1});
        CHECK(use(3).find("Operations Disk #4") != std::string::npos && ambushes.size() == 1);
        CHECK(use(3).find("Operations Disk #4") != std::string::npos && ambushes.size() == 1);
        // The chest's disk (and its guard), then the code; once rebooted, no disk.
        stand({20, 0, 19});
        use(6);
        CHECK(count("deed_civic_cityhall_tatooine") == 1 && ambushes.size() == 2);
        stand({20, 0, 1});
        CHECK(use(3).find("Bridge code updated: 22222") != std::string::npos && count("deed_civic_cityhall_tatooine") == 0);
        CHECK(use(3).find("22222") != std::string::npos);
        stand({-12, 0, 23});
        CHECK(use(2, 22222).find("opens") != std::string::npos && !gates[2].shut);

        // The engine, disabled until the fuel's set; the fuel's wrong one, its
        // right one; the engine's wrong one, its right one.
        stand({0, 0, -19});
        CHECK(use(5, 31).find("calculations must be off") != std::string::npos);
        stand({0, 0, 19});
        CHECK(use(4).find("key in a setting") != std::string::npos);
        CHECK(use(4, 45).find("isn't one of its settings") != std::string::npos);
        CHECK(use(4, 50).find("running normally") != std::string::npos);
        CHECK(use(4, 80).find("full pressure") != std::string::npos);
        stand({0, 0, -19});
        CHECK(use(5, 76).find("running normally") != std::string::npos);
        CHECK(use(5, 31).find("destroyed the engines") != std::string::npos);
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// The rescue beacon is marked NoDestroy: a destroy request for it (as from a
// crafted client) is refused with a notice and it stays; an ordinary item is
// still destroyed. (Bug report 188.)
void test_beacon_not_destroyable() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_beacon_destroy_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const ItemDef* beacon_def = catalog.find(rescue_beacon_item);
    CHECK(beacon_def != nullptr && beacon_def->no_destroy);
    const ItemDef* ordinary_def = catalog.find("doc_antidote");
    CHECK(ordinary_def != nullptr && !ordinary_def->no_destroy);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        const CharacterRecord rec = store.create("Keeper", {0, 0, 0}, 0.0f);
        const ItemInstance ordinary = store.grant_item({0, rec.id, "doc_antidote"});
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Keeper"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto held = [&](uint64_t id) {
            return std::any_of(client.items().begin(), client.items().end(),
                               [&](const ItemInstance& i) { return i.id == id; });
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        uint64_t beacon = 0;
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == rescue_beacon_item) beacon = i.id;
        }
        CHECK(beacon != 0);
        CHECK(held(ordinary.id));

        // The beacon: refused, told so, still in the pack and in the store.
        client.destroy_item(beacon);
        run(0.3);
        CHECK(held(beacon));
        CHECK(client.player_status().notice.find("can't be destroyed") != std::string::npos);
        const auto stored = store.list_items(rec.id);
        CHECK(std::any_of(stored.begin(), stored.end(), [&](const ItemInstance& i) { return i.id == beacon; }));

        // An ordinary item still goes.
        client.destroy_item(ordinary.id);
        run(0.3);
        CHECK(!held(ordinary.id));
        CHECK(held(beacon));
        client.disconnect();
        run(0.2);
    }
    std::filesystem::remove(db_path);
}

// Bug report 189: standard ammo is needed again. A new character starts with
// 2,000 rounds in the Std Ammo slot, and its client knows its pool (protocol
// 145); with none, the open world gives nothing back on respawning, and the
// one-time grant never comes again. A queued battle gives 99 free rounds to
// a player spawning with none (their own stack then reported spent), and
// none to one with rounds left.
void test_standard_ammo() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_standard_ammo_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const auto rounds_left = [](const MoveState* s) {
        return s == nullptr ? -1 : std::max<int>(0, s->combat.weapons[primary_slot].rounds) +
                                       std::max<int>(0, s->combat.weapons[primary_slot].reserve);
    };

    // The open world.
    {
        SqliteCharacterStore store(db_path);
        store.create("Gunner", {0, 0, 0}, 0.0f);  // (no items yet: the starter kit on joining)
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        config.respawn_delay = 0.5;
        GameServer server(srv_link, world, config, &store);
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Gunner"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        uint64_t stack = 0;
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == standard_ammo_item) {
                CHECK(stack == 0 && i.quantity == starting_standard_ammo);
                stack = i.id;
            }
        }
        CHECK(stack != 0);
        CHECK(!client.char_loadouts().empty() && client.char_loadouts()[0].gear_ids.contains("ammo_standard") &&
              client.char_loadouts()[0].gear_ids.at("ammo_standard") == stack);
        CHECK(!client.custom_loadouts().empty() &&
              client.custom_loadouts()[0].unified_standard_ammo == starting_standard_ammo);
        const uint32_t me = client.entity_id();
        CHECK(rounds_left(server.state_of(me)) == starting_standard_ammo);

        // A second loadout set up in a blank slot takes the plain stack (the
        // starter kit filled only the first); once set up, a Std Ammo slot
        // emptied on purpose stays empty.
        if (client.char_loadouts().size() >= 2) {
            CharacterLoadout second = client.char_loadouts()[1];
            second.primary_id = client.char_loadouts()[0].primary_id;
            client.save_loadout(second);
            run(0.3);
            CHECK(client.char_loadouts()[1].primary_id == second.primary_id &&
                  client.char_loadouts()[1].gear_ids.contains("ammo_standard") &&
                  client.char_loadouts()[1].gear_ids.at("ammo_standard") == stack);
            second = client.char_loadouts()[1];
            second.gear_ids.erase("ammo_standard");
            client.save_loadout(second);
            run(0.3);
            CHECK(!client.char_loadouts()[1].gear_ids.contains("ammo_standard"));
            second.name = "Renamed";
            client.save_loadout(second);
            run(0.3);
            CHECK(client.char_loadouts()[1].name == "Renamed" &&
                  !client.char_loadouts()[1].gear_ids.contains("ammo_standard"));
        } else {
            CHECK(client.char_loadouts().size() >= 2);
        }

        // Bug report 227: the client knows what its guns fire (the wire
        // doesn't say), and its E-11, with rounds in its clip, is seen firing.
        const auto fired_for = [&](double seconds) {
            client.take_shots();
            client.set_input({.fire = true});
            size_t shots = 0;
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
                shots += client.take_shots().size();
            }
            client.set_input({});
            run(0.3);
            client.take_shots();
            return shots;
        };
        {
            const std::optional<WeaponDef>& gun = client.custom_loadouts().empty()
                                                      ? std::optional<WeaponDef>{}
                                                      : client.custom_loadouts()[0].weapons[primary_slot];
            CHECK(gun && gun->rounds_per_clip == 50 && gun->heat_per_shot == 0 && gun->ammo_class == AmmoClass::standard);
        }
        CHECK(fired_for(0.5) > 0);

        // None left: keeps firing on infinite 80% backup power (remaining stays 0),
        // and dying doesn't hand out free Standard Tibanna Cells.
        client.destroy_item(stack);
        run(0.3);
        CHECK(!client.custom_loadouts().empty() && client.custom_loadouts()[0].unified_standard_ammo == 0);
        CHECK(rounds_left(server.state_of(me)) == 0);
        CHECK(fired_for(1.0) > 0);
        CHECK(rounds_left(server.state_of(me)) == 0);
        server.npc_melee(0, me, 1e7, DamageType::explosive);
        run(0.2);
        CHECK(!server.alive(me));
        run(1.0);
        CHECK(server.alive(me) && rounds_left(server.state_of(me)) == 0);
        CHECK(fired_for(1.0) > 0);
        CHECK(rounds_left(server.state_of(me)) == 0);
        CHECK(std::none_of(client.items().begin(), client.items().end(),
                           [](const ItemInstance& i) { return i.def_id == standard_ammo_item; }));
        client.disconnect();
        run(0.2);
    }
    // Back again: the one-time grant isn't given twice.
    {
        SqliteCharacterStore store(db_path);
        const auto rec = store.find_by_name("Gunner");
        CHECK(rec.has_value());
        if (rec) {
            CHECK(store.get_extra(rec->id, standard_ammo_grant_key) == "1");
            CHECK(!ensure_standard_ammo_grant(store, rec->id));
            const auto items = store.list_items(rec->id);
            CHECK(std::none_of(items.begin(), items.end(),
                               [](const ItemInstance& i) { return i.def_id == standard_ammo_item; }));
        }
    }
    std::filesystem::remove(db_path);

    // A character made before bug report 189 is told of the grant once, on
    // the join that gives it; a new one (whose starter kit has the rounds) and
    // a second join are not.
    CHECK(standard_ammo_grant_notice() ==
          "You've been issued 2,000 Standard Tibanna Cells: standard guns need them now (Std Ammo slot, U to swap)");
    {
        uint64_t old_id = 0;
        {
            SqliteCharacterStore store(db_path);
            const CharacterRecord old = store.create("Oldtimer", {0, 0, 0}, 0.0f);
            store.grant_item({0, old.id, "wp_rifle_e11", ItemGrade::standard, "", "{}"});  // (has items: no starter kit)
            store.create("Newcomer", {0, 0, 0}, 0.0f);
            old_id = old.id;
        }
        const auto join = [&](const char* name) {
            SqliteCharacterStore store(db_path);
            net::LoopbackHub links;
            net::Endpoint server_ep{1, 1}, client_ep{2, 1};
            net::LoopbackLink srv_link{links, server_ep};
            net::LoopbackLink cli_link{links, client_ep};
            ServerConfig config;
            config.catalog = &catalog;
            config.pvp_enabled = false;
            config.spawn = {0, 0, 0};
            GameServer server(srv_link, world, config, &store);
            GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = name});
            double now = 0;
            for (; now < 0.5; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
            CHECK(client.status() == GameClient::Status::connected);
            const std::string notice = client.player_status().notice;
            client.disconnect();
            for (const double end = now + 0.2; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
            return notice;
        };
        const std::string first = join("Oldtimer");
        std::printf("old character's first join: \"%s\"\n", first.c_str());
        CHECK(first.find(standard_ammo_grant_notice()) != std::string::npos);
        {
            SqliteCharacterStore store(db_path);
            CHECK(store.get_extra(old_id, standard_ammo_grant_key) == "1");
        }
        CHECK(join("Oldtimer").find("Standard Tibanna Cells") == std::string::npos);
        CHECK(join("Newcomer").find("Standard Tibanna Cells") == std::string::npos);
    }
    std::filesystem::remove(db_path);

    // A queued battle.
    {
        Battlefield field;
        field.name = "Ammo Field";
        field.teams[0] = {"Rebellion", {Loadout{}}};
        field.teams[1] = {"Empire", {Loadout{}}};
        field.min_x = -100;
        field.max_x = 100;
        field.min_z = -60;
        field.max_z = 60;
        field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                       {.name = "East", .position = {40, 0, 0}, .owner = 1}};
        field.tickets = 50;
        field.warmup = 0.5;
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink a_link{links, {2, 1}};
        net::LoopbackLink b_link{links, {3, 1}};
        ServerConfig config;
        config.battlefield = field;
        config.respawn_delay = 0.5;
        GameServer server(srv_link, world, config);
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Dry", .battlefield = field, .team = 0});
        GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Stocked", .battlefield = field, .team = 1});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                a.update(now);
                b.update(now);
            }
        };
        run(0.6);
        CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
        // What a hub hands over: an E-11, and none in the Std Ammo slot
        // (require_standard_ammo's 0), or 50 rounds.
        Loadout dry;
        dry.name = "Dry";
        dry.weapons[primary_slot] = catalog.resolve_weapon(*catalog.find("wp_rifle_e11"));
        dry.unified_standard_ammo = 0;
        Loadout stocked = dry;
        stocked.name = "Stocked";
        stocked.unified_standard_ammo = 50;
        server.set_player_loadouts(a.entity_id(), {dry});
        server.set_player_loadouts(b.entity_id(), {stocked});
        std::map<std::string, int> reported;
        server.on_match_progress = [&](const PlayerResult& p) { reported[p.name] = p.remaining_std_ammo; };
        a.request_spawn(0, 0);
        b.request_spawn(0, 1);
        run(1.5);
        CHECK(server.alive(a.entity_id()) && server.alive(b.entity_id()));
        // Free spawn handout retired: Dry spawns at 0 standard rounds (fires
        // on 80% backup power until topped up by a BF2 ammo droid or vendor).
        CHECK(rounds_left(server.state_of(a.entity_id())) == 0);
        CHECK(rounds_left(server.state_of(b.entity_id())) == 50);
        run(2.5);
        CHECK(reported.contains("Dry") && reported["Dry"] == 0);
        CHECK(reported.contains("Stocked") && reported["Stocked"] == 50);
        CHECK(!a.custom_loadouts().empty() && a.custom_loadouts()[0].unified_standard_ammo == 0);

        // Verify 80% backup damage vs 100% Standard Tibanna Cell damage live
        // in GameServer::fire: A (backup) and B (stocked) each land one bolt
        // on the other from close range.
        const double hp_a0 = server.health_of(a.entity_id());
        const double hp_b0 = server.health_of(b.entity_id());
        // Teleport B right in front of A (-Z from A's spawn) and have each shoot once.
        // Instead, check via Battlefield ammo droid resupply on A: place an ammo droid
        // on a fresh match below so we verify both 80% damage and +50 -> 200 droid resupply.
        (void)hp_a0;
        (void)hp_b0;
    }

    // Verify BF2 ammo droid gives +50 Standard Tibanna Cells per recharge up
    // to 200 held AND that 0-ammo backup shots deal exact 80% damage vs stocked shots.
    {
        Battlefield field;
        field.name = "DroidTest";
        field.teams[0] = {"Rebellion", {Loadout{}}};
        field.teams[1] = {"Empire", {Loadout{}}};
        field.min_x = -50;
        field.max_x = 50;
        field.min_z = -50;
        field.max_z = 50;
        field.posts = {{.name = "A", .position = {0, 0, 0}, .owner = 0},
                       {.name = "B", .position = {0, 0, -20}, .owner = 1}};
        field.tickets = 50;
        field.warmup = 0.0;
        PowerupStation ammo_droid;
        ammo_droid.position = {0, 0, 0};
        ammo_droid.radius = 12.0;  // covers post A's spawn ring, stays clear of post B (-20)
        ammo_droid.ammo = 1.0;
        ammo_droid.delay = 2.0;
        field.powerups = {ammo_droid};

        net::LoopbackHub links;
        net::Endpoint server_ep{1, 2};
        net::LoopbackLink srv_link{links, server_ep}, a_link{links, {2, 2}}, b_link{links, {3, 2}};
        ServerConfig config;
        config.catalog = &catalog;
        config.battlefield = field;
        config.pvp_enabled = true;
        config.tick_rate = 30;
        GameServer server(srv_link, world, config);
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Backup", .battlefield = field, .team = 0});
        GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Full", .battlefield = field, .team = 1});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                a.update(now);
                b.update(now);
            }
        };
        run(0.6);
        Loadout dry;
        dry.name = "Backup";
        WeaponDef rifle = catalog.resolve_weapon(*catalog.find("wp_rifle_e11"));
        rifle.yaw_spread = 0;
        rifle.pitch_spread = 0;
        rifle.spread_per_shot = 0;
        rifle.shot_delay = 0.5;
        dry.weapons[primary_slot] = rifle;
        dry.unified_standard_ammo = 0;
        Loadout stocked = dry;
        stocked.name = "Full";
        stocked.unified_standard_ammo = 50;
        server.set_player_loadouts(a.entity_id(), {dry});
        server.set_player_loadouts(b.entity_id(), {stocked});

        // Spawn both and fire 1 shot before the ammo droid's first 2.0s recharge tick.
        a.request_spawn(0, 0);
        b.request_spawn(0, 1);
        run(0.3);
        CHECK(server.alive(a.entity_id()) && server.alive(b.entity_id()));
        CHECK(rounds_left(server.state_of(a.entity_id())) == 0);
        const Vec3 pos_a = server.state_of(a.entity_id())->position;
        const Vec3 pos_b = server.state_of(b.entity_id())->position;
        const double hp_a_before = server.health_of(a.entity_id());
        const double hp_b_before = server.health_of(b.entity_id());
        GameClient::Controls aim_a;
        aim_a.yaw = std::atan2(-(pos_b.x - pos_a.x), -(pos_b.z - pos_a.z));
        aim_a.fire = true;
        GameClient::Controls aim_b;
        aim_b.yaw = std::atan2(-(pos_a.x - pos_b.x), -(pos_a.z - pos_b.z));
        aim_b.fire = true;
        a.set_input(aim_a);
        b.set_input(aim_b);
        run(0.1);
        aim_a.fire = false;
        aim_b.fire = false;
        a.set_input(aim_a);
        b.set_input(aim_b);
        run(0.4);
        const double dmg_from_backup = hp_b_before - server.health_of(b.entity_id());
        const double dmg_from_full = hp_a_before - server.health_of(a.entity_id());
        CHECK(dmg_from_full > 0 && dmg_from_backup > 0);
        CHECK(std::abs(dmg_from_backup - dmg_from_full * backup_standard_ammo_damage) < 0.05);

        // Now let A stand by the BF2 ammo droid (delay=2.0s): +50 Standard
        // Tibanna Cells each recharge, capping at 200.
        std::printf("droid ammo: start=%d", rounds_left(server.state_of(a.entity_id())));
        run(1.0);  // crosses t=2.0s
        const int r1 = rounds_left(server.state_of(a.entity_id()));
        run(2.0);  // crosses t=4.0s
        const int r2 = rounds_left(server.state_of(a.entity_id()));
        run(2.0);  // crosses t=6.0s
        const int r3 = rounds_left(server.state_of(a.entity_id()));
        run(2.0);  // crosses t=8.0s
        const int r4 = rounds_left(server.state_of(a.entity_id()));
        run(2.1);  // crosses t=10.0s: capped at 200
        const int r5 = rounds_left(server.state_of(a.entity_id()));
        std::printf(" -> %d -> %d -> %d -> %d -> %d (dmg backup=%.2f full=%.2f)\n",
                    r1, r2, r3, r4, r5, dmg_from_backup, dmg_from_full);
        CHECK(r1 == 50 && r2 == 100 && r3 == 150 && r4 == 200 && r5 == 200);
    }
}

// The owner, 2026-12-28, report 343: "this second stack of tibanna cells went
// over the 9999 limit" (10,998, grown under Corellian Munitions' old +10%
// carried). On joining, a stack over its cap is split (no round lost, the
// loadout keeps the first), and rounds added past a full stack start a new
// one instead of being lost: Stacker's 9,951 + 10,998 come in as 9,951,
// 9,999 and 999, and 100 bought fill the 9,951 (48) and the 999 (52); Topper's
// one 9,951 stack takes 48 of 100 bought, the other 52 a new stack.
void test_ammo_stack_cap() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const auto rifle_for = [&](PersistentId id) {
        return store.grant_item({0, id, "wp_rifle_e11", ItemGrade::standard, "", "{}"});
    };
    const auto stacker = store.create_character({0, "Stacker", {0, 0, 0}, 0, "human", "male"});
    const auto s_rifle = rifle_for(stacker.id);
    const auto s_a = store.grant_item({0, stacker.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 9951});
    const auto s_b = store.grant_item({0, stacker.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 10998});
    store.set_extra(stacker.id, standard_ammo_grant_key, "1");
    CharacterLoadout sl{.slot_index = 0, .name = "S", .primary_id = s_rifle.id};
    sl.gear_ids["ammo_standard"] = s_a.id;
    store.save_loadout(stacker.id, sl);
    const auto topper = store.create_character({0, "Topper", {0, 0, 0}, 0, "human", "male"});
    const auto t_rifle = rifle_for(topper.id);
    const auto t_a = store.grant_item({0, topper.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 9951});
    store.set_extra(topper.id, standard_ammo_grant_key, "1");
    CharacterLoadout tl{.slot_index = 0, .name = "T", .primary_id = t_rifle.id};
    tl.gear_ids["ammo_standard"] = t_a.id;
    store.save_loadout(topper.id, tl);

    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.catalog = &catalog;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;
    GameServer server{server_link, world, config, &store};
    server.set_vendors({{"Gear Vendor", "gear_vendor", {0, 0, 0}, 6, ""}});
    net::LoopbackLink s_link{hub, {2, 1}}, t_link{hub, {3, 1}};
    GameClient s{s_link, world, ClientConfig{.server = server_at, .name = "Stacker"}};
    GameClient t{t_link, world, ClientConfig{.server = server_at, .name = "Topper"}};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            s.update(now);
            t.update(now);
        }
    };
    run(1.0);
    CHECK(s.status() == GameClient::Status::connected && t.status() == GameClient::Status::connected);
    const auto stacks_of = [&](PersistentId id) {
        std::map<uint64_t, int> out;
        for (const ItemInstance& i : store.list_items(id)) {
            if (i.def_id == standard_ammo_item) out[i.id] = i.quantity;
        }
        return out;
    };
    const auto total = [](const std::map<uint64_t, int>& m) {
        int n = 0;
        for (const auto& [id, q] : m) n += q;
        return n;
    };
    const auto none_over = [](const std::map<uint64_t, int>& m) {
        return std::all_of(m.begin(), m.end(), [](const auto& kv) { return kv.second >= 1 && kv.second <= max_standard_ammo; });
    };
    // Joined: the 10,998 split into 9,999 and 999; the loadout keeps its own.
    auto st = stacks_of(stacker.id);
    CHECK(st.size() == 3 && total(st) == 9951 + 10998 && none_over(st));
    CHECK(st[s_a.id] == 9951 && st[s_b.id] == max_standard_ammo);
    CHECK(!s.char_loadouts().empty() && s.char_loadouts()[0].gear_ids.at("ammo_standard") == s_a.id);
    CHECK(!s.custom_loadouts().empty() && s.custom_loadouts()[0].unified_standard_ammo == 9951);
    // Bought: 100 onto the stacks with room, none lost, none over.
    server.award_credits(s.entity_id(), 1000);
    server.award_credits(t.entity_id(), 1000);
    run(0.3);
    s.buy_item(std::string(standard_ammo_item), false);
    t.buy_item(std::string(standard_ammo_item), false);
    run(0.5);
    st = stacks_of(stacker.id);
    CHECK(st.size() == 3 && total(st) == 9951 + 10998 + 100 && none_over(st));
    CHECK(st[s_a.id] == max_standard_ammo && st[s_b.id] == max_standard_ammo);
    auto tt = stacks_of(topper.id);
    CHECK(tt.size() == 2 && total(tt) == 9951 + 100 && none_over(tt));
    CHECK(tt[t_a.id] == max_standard_ammo);
    for (const auto& [id, q] : tt) {
        if (id != t_a.id) CHECK(q == 52);
    }
    // The client sees the same (the Gear screen's "N / 9999 rounds").
    CHECK(std::all_of(t.items().begin(), t.items().end(), [](const ItemInstance& i) {
        return i.def_id != standard_ammo_item || i.quantity <= max_standard_ammo;
    }));
    s.disconnect();
    t.disconnect();
    run(0.2);
}

// Eyvarr Kresh, 2026-12-27 (follow-up): a battle's ammo goes back to the
// stacks it was fought with. A character with loadout A on one stack (300)
// and B on another (200), A the active one: in the battle they fight with A,
// die, come back with B. B starts with its own 200 (not A's leftovers), A's
// count stays as A left it, and back at the galaxy, A still active, each
// stack is set to its own leftovers (before, the one count in hand went to
// the active loadout's stack, A's, and B's was never spent).
void test_battle_ammo_by_stack() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const auto ch = store.create_character({0, "Eyvarr", {0, 0, 0}, 0, "human", "male"});
    const auto rifle = store.grant_item({0, ch.id, "wp_rifle_e11", ItemGrade::standard, "", "{}"});
    const auto x = store.grant_item({0, ch.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 300});
    const auto y = store.grant_item({0, ch.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 200});
    store.set_extra(ch.id, standard_ammo_grant_key, "1");
    CharacterLoadout la;
    la.slot_index = 0;
    la.name = "A";
    la.primary_id = rifle.id;
    la.gear_ids["ammo_standard"] = x.id;
    CharacterLoadout lb = la;
    lb.slot_index = 1;
    lb.name = "B";
    lb.gear_ids["ammo_standard"] = y.id;
    store.save_loadout(ch.id, la);
    store.save_loadout(ch.id, lb);  // (active_loadout stays 0: A)
    const std::vector<ItemInstance> inv = store.list_items(ch.id);
    const Loadout a = catalog.build_loadout(la, inv, Species::human);
    const Loadout b = catalog.build_loadout(lb, inv, Species::human);
    constexpr size_t std_ac = size_t(AmmoClass::standard);
    CHECK(a.ammo_stack[std_ac] == x.id && a.unified_standard_ammo == 300);
    CHECK(b.ammo_stack[std_ac] == y.id && b.unified_standard_ammo == 200);
    const auto qty = [&](uint64_t id) {
        for (const ItemInstance& inst : store.list_items(ch.id)) {
            if (inst.id == id) return inst.quantity;
        }
        return 0;
    };
    const auto left_of = [](const PlayerResult& p, uint64_t id) {
        for (const StackAmmoLeft& s : p.ammo_left) {
            if (s.stack == id) return s.left;
        }
        return -1;
    };

    Battlefield field;
    field.name = "Stack Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.min_x = -52;
    field.max_x = 100;
    field.min_z = -60;
    field.max_z = 60;
    field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                   {.name = "East", .position = {40, 0, 0}, .owner = 1}};
    field.tickets = 50;
    field.warmup = 0.5;
    field.out_of_bounds_time = 0.5;
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink a_link{links, {2, 1}};
    ServerConfig config;
    config.battlefield = field;
    config.respawn_delay = 0.5;
    GameServer server(srv_link, world, config);
    GameClient me(a_link, world, ClientConfig{.server = server_ep, .name = "Eyvarr", .battlefield = field, .team = 0});
    double now = 0;
    const auto run = [&](double seconds, GameClient::Controls controls) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            me.set_input(controls);
            server.update(now);
            me.update(now);
        }
    };
    run(0.6, {});
    CHECK(me.status() == GameClient::Status::connected);
    server.set_player_loadouts(me.entity_id(), {a, b});
    PlayerResult last;
    server.on_match_progress = [&](const PlayerResult& p) {
        if (p.name == "Eyvarr") last = p;
    };
    const auto rounds_left = [](const MoveState* s) {
        return s == nullptr ? -1 : std::max<int>(0, s->combat.weapons[primary_slot].rounds) +
                                       std::max<int>(0, s->combat.weapons[primary_slot].reserve);
    };
    // With A: some of its 300 fired.
    me.request_spawn(0, 0);
    run(1.5, {});
    CHECK(server.alive(me.entity_id()) && rounds_left(server.state_of(me.entity_id())) == 300);
    run(1.0, {.fire = true});
    run(1.5, {});
    const int a_left = left_of(last, x.id);
    std::printf("stack ammo: A fired down to %d (of 300), B %d\n", a_left, left_of(last, y.id));
    CHECK(a_left > 0 && a_left < 300 && left_of(last, y.id) == 200);
    // Out of bounds (west) till they fall, then back with B.
    for (int i = 0; i < 300 && server.alive(me.entity_id()); ++i) {
        run(1.0 / 30.0, {.forward = 1.0, .yaw = std::numbers::pi / 2});
    }
    CHECK(!server.alive(me.entity_id()));
    run(1.0, {});
    me.request_spawn(1, 0);
    run(1.5, {});
    CHECK(server.alive(me.entity_id()));
    // B's own 200, not A's leftovers.
    CHECK(rounds_left(server.state_of(me.entity_id())) == 200);
    run(0.6, {.fire = true});
    run(1.5, {});
    const int b_left = left_of(last, y.id);
    std::printf("stack ammo: then B fired down to %d (of 200); A still %d\n", b_left, left_of(last, x.id));
    CHECK(b_left > 0 && b_left < 200 && left_of(last, x.id) == a_left);
    CHECK(last.remaining_std_ammo == b_left);  // (the one in hand)

    // Back at the galaxy, A the active loadout: each stack its own.
    net::LoopbackLink galaxy_link{links, {5, 1}};
    ServerConfig galaxy_config;
    galaxy_config.catalog = &catalog;
    GameServer galaxy(galaxy_link, world, galaxy_config, &store);
    CHECK(store.find(ch.id) && store.find(ch.id)->active_loadout == 0);
    galaxy.apply_match_ammo_consumption("Eyvarr", last.ammo_left);
    std::printf("stack ammo: saved A %d, B %d\n", qty(x.id), qty(y.id));
    CHECK(qty(x.id) == a_left && qty(y.id) == b_left);
    // A stack spent in the battle goes, and out of its loadout; the other stays.
    galaxy.apply_match_ammo_consumption("Eyvarr", {{y.id, AmmoClass::standard, 0}});
    CHECK(qty(x.id) == a_left && qty(y.id) == 0);
    const auto slots = store.list_loadouts(ch.id);
    for (const CharacterLoadout& lo : slots) {
        if (lo.slot_index == 1) CHECK(!lo.gear_ids.contains("ammo_standard") || lo.gear_ids.at("ammo_standard") != y.id);
        if (lo.slot_index == 0) CHECK(lo.gear_ids.at("ammo_standard") == x.id);
    }
}

// Bug report 261: Choosing Sides' "spend Faction Points at your side's
// quartermaster" points at the war faction quartermaster of the side the
// player stands best with (the nearest of the tied sides' for a new
// character), never a city's or a token vendor's, follows their standing, and
// counts only a war faction quartermaster's sale.
void test_faction_quartermaster_step() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const std::vector<net::Quartermaster> qms = {
        {"Town Quartermaster", "", {5, 0, 0}, 4, "testtown", "Testtown"},
        {"Imperial Quartermaster", "empire", {60, 0, 0}, 4, "", ""},
        {"Rebel Quartermaster", "rebellion", {-30, 0, 0}, 4, "", ""},
        {"Republic Quartermaster", "republic", {0, 0, 45}, 4, "", ""},
        {"Token Quartermaster", "", {0, 0, -3}, 2, token_vendor_key("heroism"), ""}};
    // Picking one.
    CHECK(best_war_sides({}) == 0b1111);
    CHECK(best_war_sides({{"empire", 500}, {"rebellion", -250}}) == 0b0001);
    CHECK(faction_quartermaster_for(qms, {}, {0, 0, 0}) == 2);  // a tie: the nearest war faction's
    CHECK(faction_quartermaster_for(qms, {{"empire", 500}, {"rebellion", -250}}, {0, 0, 0}) == 1);
    CHECK(faction_quartermaster_for(qms, {{"separatists", 900}}, {0, 0, 0}) == 2);  // none of theirs here
    CHECK(faction_quartermaster_for(qms, {{"rebellion", -100}}, {0, 0, 0}) == 3);  // the nearest of the tied
    CHECK(faction_quartermaster_for({qms[0], qms[4]}, {}, {0, 0, 0}) == -1);
    // What a sale tells the quests.
    CHECK(quartermaster_buy_detail("empire", "x") == "quartermaster,faction_quartermaster,empire,x");
    CHECK(quartermaster_buy_detail("testtown", "x") == "quartermaster,testtown,x");
    QuestBook book;
    {
        QuestDef def;
        def.id = "sides";
        def.title = "Sides";
        def.giver = "Ilsa";
        QuestStep spend;
        spend.kind = QuestStepKind::event;
        spend.target = "buy";
        spend.detail = std::string(faction_quartermaster_tag);
        spend.text = "Spend Faction Points at your side's quartermaster";
        QuestStep back;
        back.kind = QuestStepKind::talk_to;
        back.npc = "Ilsa";
        def.steps = {spend, back};
        book.add(def);
    }
    {
        std::vector<QuestProgress> journal;
        book.accept(journal, *book.find("sides"));
        CHECK(!book.on_event(journal, "buy", quartermaster_buy_detail("testtown", "bp_x")).changed);  // a city's
        CHECK(!book.on_event(journal, "buy", "quartermaster,tokens,x").changed);
        CHECK(!book.on_event(journal, "buy", "gear_vendor,x").changed);
        CHECK(book.on_event(journal, "buy", quartermaster_buy_detail("separatists", "x")).changed && journal[0].step == 1);
    }
    // In a server: the waypoint, then its standing's, then a sale at it.
    MemoryCharacterStore store;
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_quartermasters(qms);
    const uint32_t ilsa = server.add_npc("Ilsa", {3, 0, 0}, 0, 1);
    server.set_quests(&book, {{ilsa, "Ilsa", {3, 0, 0}, true}}, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Recruit"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto sides = [&]() -> const net::QuestInfo* {
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.id == "sides") return &q;
        }
        return nullptr;
    };
    run(0.5);
    CHECK(client.status() == GameClient::Status::connected);
    client.talk_to(ilsa);
    run(0.3);
    client.accept_quest("sides");
    run(0.5);
    // No standing yet: the nearest war faction's (the Rebels', not the town's at 5 m).
    CHECK(sides() && sides()->has_waypoint && sides()->waypoint.x == -30);
    // A battle for the Empire: the Empire's, sent again by itself.
    server.award_battle_rewards("Recruit", "empire", BattleReward{.faction_points = 500});
    run(0.5);
    CHECK(sides() && sides()->has_waypoint && sides()->waypoint.x == 60 && sides()->step == 0);
    // Faction Points spent at the Imperial Quartermaster: done.
    MoveState at = *server.state_of(client.entity_id());
    at.position = {60, 0, 0};
    server.set_state(client.entity_id(), at);
    run(0.3);
    const int64_t fp = client.player_status().faction_points;
    CHECK(fp >= 80);
    client.buy_item("suit_imp_bf_stormtrooper", true);
    run(0.5);
    CHECK(client.player_status().faction_points == fp - 80);
    CHECK(sides() && sides()->step == 1);
    client.disconnect();
    run(0.1);
}

// Admin request 267: Choosing Sides' "take a job from your side's Mission
// Terminal" points at the faction terminal of the side the player stands
// best with (the nearest of the tied sides' for a new character), never a
// general or a trade's, and any of the four sides' terminals' missions count.
void test_faction_terminal_step() {
    const std::vector<net::MissionTerminal> terminals = {
        {"Mission Terminal", {4, 0, 0}, 3, "general"},
        {"Imperial Mission Terminal", {60, 0, 0}, 3, "imperial"},
        {"Rebel Mission Terminal", {-30, 0, 0}, 3, "rebel"},
        {"Republic Mission Terminal", {0, 0, 45}, 3, "republic"},
        {"Separatist Mission Terminal", {0, 0, -50}, 3, "separatist"},
        {"Scout Mission Terminal", {0, 0, 2}, 3, "scout"}};
    CHECK(faction_terminal_for(terminals, {}, {0, 0, 0}) == 2);  // a tie: the nearest faction terminal
    CHECK(faction_terminal_for(terminals, {{"empire", 500}}, {0, 0, 0}) == 1);
    CHECK(faction_terminal_for(terminals, {{"republic", 900}, {"separatists", -450}}, {0, 0, 0}) == 3);
    CHECK(faction_terminal_for(terminals, {{"separatists", 900}, {"republic", -450}}, {0, 0, 0}) == 4);
    CHECK(faction_terminal_for(terminals, {{"rebellion", -100}}, {0, 0, 0}) == 3);  // the nearest of the tied
    CHECK(faction_terminal_for({terminals[1]}, {{"separatists", 900}}, {0, 0, 0}) == 0);  // none of theirs here
    CHECK(faction_terminal_for({terminals[0], terminals[5]}, {}, {0, 0, 0}) == -1);
    for (const char* kind : {"imperial", "rebel", "republic", "separatist"}) CHECK(faction_terminal_side(kind) != nullptr);
    CHECK(faction_terminal_side("general") == nullptr && faction_terminal_side("scout") == nullptr);
    // Any side's terminal's job is a faction one (as terminal_kind_of names it).
    QuestBook book;
    {
        QuestDef def;
        def.id = "sides";
        def.title = "Sides";
        def.giver = "Ilsa";
        QuestStep job;
        job.kind = QuestStepKind::event;
        job.target = "mission";
        job.detail = "faction";
        job.text = "Take a job from your side's Mission Terminal";
        def.steps = {job};
        book.add(def);
    }
    for (const char* kind : {"imperial", "rebel", "republic", "separatist"}) {
        std::vector<QuestProgress> journal;
        book.accept(journal, *book.find("sides"));
        CHECK(!book.on_event(journal, "mission", "general").changed);
        CHECK(book.on_event(journal, "mission", std::string(kind) + ",faction").changed);
    }
}

int main() {
    test_faction_quartermaster_step();
    test_faction_terminal_step();
    test_lift();
    test_trivial_quests_grey();
    test_event_steps();
    test_services();
    test_travel();
    test_rescue_beacon();
    test_beacon_bind();
    test_beacon_not_destroyable();
    test_standard_ammo();
    test_battle_ammo_by_stack();
    test_ammo_stack_cap();
    test_fall_rescue();
    test_npc_fall_rescue();
    test_fall_damage_curve();
    test_fall_damage();
    test_gates();
    test_forge();
    test_keypads();
    test_consoles();
    return swbfo::test::finish("services_test");
}
