// Stage 13: planets, each a hub on a world server of its own, and starships
// between their starports; instances (docs/DUNGEONS.md, E1).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/encounter.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/quest_looks.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/terminal_services.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto dir = std::filesystem::current_path();
    for (int i = 0; i < 6 && !std::filesystem::exists(dir / "game" / "items" / "swg_catalog.ini"); ++i) {
        dir = dir.parent_path();
    }
    return dir;
}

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

// A flat square bake, 400 m across around (0, 0), at a height.
void write_bake(const std::filesystem::path& prefix, float height) {
    std::ofstream(prefix.string() + ".json") << "{\"samples\": 101, \"spacing\": 4, \"origin_x\": -200, \"origin_z\": -200}";
    std::vector<float> heights(101 * 101, height);
    std::ofstream(prefix.string() + ".r32", std::ios::binary)
        .write(reinterpret_cast<const char*>(heights.data()), std::streamsize(heights.size() * sizeof(float)));
}

void test_starships_between_planets() {
    const auto root = repo_root();
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_galaxy_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "items");
    std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
    std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
    std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                   "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                   "[post]\nPosition = 50 0\nOwner = Rebellion\n";
    write_bake(dir / "home", 0);
    write_bake(dir / "far", 10);
    std::ofstream(dir / "home.ini") << "[hub]\nName = Home Port\nSpawn = 0 0\nSides = Empire, Rebellion\n"
                                       "Battlefield = fields/dunes.ini\n"
                                       "[recruiter]\nName = Terminal\nPosition = 100 100\n"
                                       "[service]\nName = Home Starport\nType = starport\nPosition = 0 0\nRadius = 6\n";
    // Its battles borrowed from the home hub's file.
    std::ofstream(dir / "far.ini") << "[hub]\nName = Far Town\nSpawn = 50 50\nBattlefieldsFrom = home.ini\n"
                                      "[recruiter]\nName = Terminal\nPosition = 100 100\n"
                                      "[service]\nName = Far Starport\nType = starport\nPosition = 60 60\nRadius = 6\n";
    std::ofstream(dir / "galaxy.ini") << "[planet]\nName = Home\nBake = home\nHub = home.ini\n"
                                         "[planet]\nName = Far\nBake = far\nHub = far.ini\n"
                                         "[fare]\nFrom = Home\nTo = Far\nCredits = 150\n";

    const GalaxyConfig config = load_galaxy(dir / "galaxy.ini");
    CHECK(config.planets.size() == 2 && config.planets[1].stem() == "far" && config.fare("far", "HOME") == 150);
    const HubConfig far_hub = load_hub(dir / "far.ini");
    CHECK(far_hub.battlefields.size() == 1 && far_hub.sides.size() == 2);  // BattlefieldsFrom

    {  // (everything holding the database closed before it's removed)
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const auto db = dir / "galaxy.sqlite";
    SqliteCharacterStore store(db);
    net::LoopbackHub links;
    TestNetwork network(links);
    const uint16_t home_port = 1;
    net::LoopbackLink home_link(links, {1, home_port});
    const auto home_world = load_world(dir / "home");
    ServerConfig base;
    base.catalog = &catalog;
    base.pvp_enabled = false;
    ServerConfig home_config = base;
    home_config.planet = "Home";
    home_config.spawn = {0, 0, 0};
    GameServer home(home_link, *home_world, home_config, &store);
    HubConfig home_hub_config = load_hub(dir / "home.ini");
    home_hub_config.planet = "home";
    Hub home_hub(home, home_port, *home_world, home_hub_config, network);
    Galaxy galaxy(home, home_port, config, base, &store, network);
    CHECK(galaxy.planet_count() == 2 && galaxy.port("far") != 0 && galaxy.server("Far") != nullptr);

    double now = 0;
    const auto session_for = [&](const char* name) {
        auto link = network.open_client();
        auto session = std::make_unique<ClientSession>(
            *link, *home_world, ClientConfig{.server = {1, home_port}, .name = name},
            [](const std::string&) { return std::optional<Battlefield>{}; }, ClientSession::WorldFinder{},
            [&](const std::string& planet) { return load_world(dir / planet); }, "home");
        return std::make_pair(std::move(link), std::move(session));
    };
    const auto run = [&](ClientSession& session, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            session.update(now);
            home.update(now);
            home_hub.update(now);
            galaxy.update(now);
        }
    };

    {
        auto [link, session] = session_for("Pilot");
        run(*session, 0.6);
        CHECK(session->client().status() == GameClient::Status::connected && session->planet().empty());
        // The far planet's starport is on offer here, with its fare.
        bool offered = false;
        for (const net::Vendor& v : session->client().vendors()) {
            offered = offered || (v.kind == "travel_offworld" && v.name == "Far Starport" && v.detail == "Far|150");
        }
        CHECK(offered);
        const int64_t credits = session->client().player_status().credits;
        CHECK(credits >= 150);

        // Passage there: the fare paid, then the far planet's world and server, at its starport.
        session->client().service(net::ServiceRequest::travel, "Far Starport", 0, 0);
        run(*session, 1.5);
        CHECK(session->planet() == "far" && session->generation() == 1);
        CHECK(session->client().status() == GameClient::Status::connected);
        GameServer* far = galaxy.server("Far");
        CHECK(far != nullptr && far->client_count() == 1 && home.client_count() == 0);
        if (far != nullptr && far->client_count() == 1) {
            const Vec3 at = far->state_of(far->entities()[0])->position;
            CHECK(std::hypot(at.x - -60, at.z - 60) < 3 && std::abs(at.y - 10) < 0.5);
        }
        CHECK(session->client().player_status().credits == credits - 150);
        session->client().disconnect();
        run(*session, 0.3);
    }
    {
        // Back another day, at the home server: sent on to the planet they were on.
        auto [link, session] = session_for("Pilot");
        run(*session, 1.5);
        CHECK(session->planet() == "far" && galaxy.server("Far")->client_count() == 1);
        session->client().disconnect();
        run(*session, 0.3);
    }
    }
    std::filesystem::remove_all(dir);
}

// The rescue beacon (admin report 275): Bind Here only in a starport's
// building (the far planet's, from its snapshot; the home planet has none),
// kept with the character; used, it goes to the bound starport, on the same
// planet or across the galaxy; bound to a starport no planet has (Mos Eisley's
// in a galaxy without Tatooine), it goes nowhere and doesn't recharge.
void test_rescue_beacon_starports() {
    const auto root = repo_root();
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_galaxy_beacon_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "far_city");
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "items");
    std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
    std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
    std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                   "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                   "[post]\nPosition = 50 0\nOwner = Rebellion\n";
    write_bake(dir / "home", 0);
    write_bake(dir / "far", 10);
    std::ofstream(dir / "home.ini") << "[hub]\nName = Home Port\nSpawn = 0 0\nSides = Empire, Rebellion\n"
                                       "Battlefield = fields/dunes.ini\n"
                                       "[recruiter]\nName = Terminal\nPosition = 100 100\n"
                                       "[service]\nName = Home Starport\nType = starport\nPosition = 0 0\nRadius = 6\n";
    std::ofstream(dir / "far.ini") << "[hub]\nName = Far Town\nSpawn = 50 50\nBattlefieldsFrom = home.ini\n"
                                      "[recruiter]\nName = Terminal\nPosition = 100 100\n"
                                      "[service]\nName = Far Starport\nType = starport\nPosition = 60 60\nRadius = 6\n";
    std::ofstream(dir / "galaxy.ini") << "[planet]\nName = Home\nBake = home\nHub = home.ini\n"
                                         "[planet]\nName = Far\nBake = far\nHub = far.ini\n"
                                         "[fare]\nFrom = Home\nTo = Far\nCredits = 150\n";
    // The far starport's building round its terminal (game -60, 60), turned a quarter: its
    // floors 40 m by 40 m, from local x -10 to 30, so game z 40 to 80 and x -80 to -40.
    std::ofstream(dir / "far.objects.json")
        << "{\n  \"objects\": [\n"
           "    {\"template\": \"object/building/naboo/shared_cantina_naboo.iff\", \"model\": \"far_city/cantina.gltf\", "
           "\"building\": true, \"position\": [60, 10, -60], \"basis\": [1, 0, 0, 0, 1, 0, 0, 0, 1]},\n"
           "    {\"template\": \"object/building/naboo/shared_starport_naboo.iff\", \"model\": \"far_city/port.gltf\", "
           "\"building\": true, \"position\": [-60, 10, 70], \"basis\": [0, 0, 1, 0, 1, 0, -1, 0, 0]}\n"
           "  ]\n}\n";
    BuildingCollision port;
    port.floors.push_back({{-10, 0, -20}, {30, 0, -20}, {30, 0, 20}, 0});
    port.floors.push_back({{-10, 0, -20}, {30, 0, 20}, {-10, 0, 20}, 1});
    save_building_collision(port, dir / "far_city" / "port.collision");

    {
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    SqliteCharacterStore store(dir / "galaxy.sqlite");
    net::LoopbackHub links;
    TestNetwork network(links);
    const uint16_t home_port = 1;
    net::LoopbackLink home_link(links, {1, home_port});
    const auto home_world = load_world(dir / "home");
    ServerConfig base;
    base.catalog = &catalog;
    base.pvp_enabled = false;
    ServerConfig home_config = base;
    home_config.planet = "Home";
    home_config.spawn = {0, 0, 0};
    GameServer home(home_link, *home_world, home_config, &store);
    HubConfig home_hub_config = load_hub(dir / "home.ini");
    home_hub_config.planet = "home";
    Hub home_hub(home, home_port, *home_world, home_hub_config, network);
    Galaxy galaxy(home, home_port, load_galaxy(dir / "galaxy.ini"), base, &store, network);
    GameServer* far = galaxy.server("Far");
    CHECK(far != nullptr);
    if (far == nullptr) return;
    // The far planet's starport has its building's ground (not the cantina's); the home one, no snapshot, none.
    CHECK(home.starports().empty());
    CHECK(far->starports().size() == 1 && far->starports()[0].name == "Far Starport");
    if (far->starports().size() == 1) {
        const StarportArea& area = far->starports()[0];
        CHECK(area.contains({-60, 10, 60}) && area.contains({-79, 10, 41}) && area.contains({-41, 11, 79}));
        CHECK(!area.contains({-60, 10, 85}) && !area.contains({-60, 10, 36}) && !area.contains({-85, 10, 60}) &&
              !area.contains({-60, 60, 60}));
    }

    double now = 0;
    const auto session_for = [&](const char* name) {
        auto link = network.open_client();
        auto session = std::make_unique<ClientSession>(
            *link, *home_world, ClientConfig{.server = {1, home_port}, .name = name},
            [](const std::string&) { return std::optional<Battlefield>{}; }, ClientSession::WorldFinder{},
            [&](const std::string& planet) { return load_world(dir / planet); }, "home");
        return std::make_pair(std::move(link), std::move(session));
    };
    const auto run = [&](ClientSession& session, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            session.update(now);
            home.update(now);
            home_hub.update(now);
            galaxy.update(now);
        }
    };
    const auto beacon_of = [](GameClient& c) {
        for (const ItemInstance& i : c.items()) {
            if (i.def_id == rescue_beacon_item) return i.id;
        }
        return uint64_t(0);
    };
    const auto far_at = [&]() -> Vec3 {
        return far->client_count() == 1 ? far->state_of(far->entities()[0])->position : Vec3{1e9, 0, 1e9};
    };
    uint64_t character = 0;
    {
        auto [link, session] = session_for("Beacon");
        run(*session, 0.6);
        ClientSession& here = *session;
        const auto client = [&here]() -> GameClient& { return here.client(); };  // (a new one each planet)
        CHECK(client().status() == GameClient::Status::connected);
        character = client().character_id();
        // Mos Eisley's by default; no Tatooine in this galaxy, so it goes nowhere and needn't recharge.
        CHECK(client().beacon_planet() == "Tatooine" && client().beacon_starport() == "Mos Eisley Starport" && client().beacon_here().empty());
        client().use_item(beacon_of(client()));
        run(*session, 0.5);
        CHECK(client().player_status().notice.find("No ship answers your beacon") != std::string::npos);
        CHECK(session->planet().empty() && home.client_count() == 1);
        CHECK(store.get_extra(character, "rescue_beacon_ready").empty());
        // No starport building here: Bind Here is refused.
        client().bind_beacon();
        run(*session, 0.3);
        CHECK(client().player_status().notice.find("Stand in a starport") != std::string::npos);
        CHECK(store.get_extra(character, beacon_bind_extra).empty());

        // To the far planet's starport, in its building: Bind Here works there.
        client().service(net::ServiceRequest::travel, "Far Starport", 0, 0);
        run(*session, 2.5);
        CHECK(session->planet() == "far" && far->client_count() == 1);
        CHECK(client().beacon_here() == "Far Starport");
        client().bind_beacon();
        run(*session, 0.5);
        CHECK(client().beacon_planet() == "Far" && client().beacon_starport() == "Far Starport");
        CHECK(client().player_status().notice.find("Bound to Far Starport") != std::string::npos);
        CHECK(store.get_extra(character, beacon_bind_extra) == "Far\tFar Starport");

        // Out in the far planet's wilds (out of the starport), the beacon brings them back to it.
        if (far->client_count() == 1) {
            MoveState moved = *far->state_of(far->entities()[0]);
            moved.position = {150, 10, -150};
            far->set_state(far->entities()[0], moved);
        }
        run(*session, 1.5);
        CHECK(client().beacon_here().empty());
        const auto generation = session->generation();
        client().use_item(beacon_of(client()));
        run(*session, 0.6);
        CHECK(std::hypot(far_at().x - -60, far_at().z - 60) < 6 && session->generation() == generation);
        CHECK(std::atoll(store.get_extra(character, "rescue_beacon_ready").c_str()) > 0);
        client().disconnect();
        run(*session, 0.3);
    }
    // Home again (a ticket paid for), the beacon recharged: across the galaxy to the far starport.
    store.update_economy(character, 5000, 0, 0, 0);
    store.set_extra(character, "rescue_beacon_ready", "0");
    {
        auto [link, session] = session_for("Beacon");
        run(*session, 1.5);
        ClientSession& here = *session;
        const auto client = [&here]() -> GameClient& { return here.client(); };  // (a new one each planet)
        CHECK(session->planet() == "far" && client().beacon_starport() == "Far Starport");  // (kept)
        client().service(net::ServiceRequest::travel, "Home Starport", 0, 0);
        run(*session, 2.5);
        CHECK(session->planet() != "far" && home.client_count() == 1 && far->client_count() == 0);
        client().use_item(beacon_of(client()));
        run(*session, 2.5);
        CHECK(session->planet() == "far" && far->client_count() == 1 && home.client_count() == 0);
        CHECK(std::hypot(far_at().x - -60, far_at().z - 60) < 6 && std::abs(far_at().y - 10) < 0.5);
        CHECK(std::atoll(store.get_extra(character, "rescue_beacon_ready").c_str()) > 0);
        client().disconnect();
        run(*session, 0.3);
    }
    }
    std::filesystem::remove_all(dir);
}

// Every planet's starports have their building's ground for Bind Here (admin
// report 275), from the real snapshots: each terminal stands in its own
// starport's, and Mos Eisley's town 150 m from its starport isn't in it.
void test_real_starports() {
    const auto hubs = repo_root() / "game" / "hubs";
    const GalaxyConfig galaxy = load_galaxy(hubs / "galaxy.ini");
    size_t checked = 0;
    for (const PlanetConfig& planet : galaxy.planets) {
        if (!std::filesystem::exists(planet.bake.string() + ".objects.json")) {
            std::printf("(%s: no snapshot made here: its starports unchecked)\n", planet.name.c_str());
            continue;
        }
        const HubConfig hub = load_hub(planet.hub);
        std::vector<std::string> said;
        const std::vector<StarportArea> areas =
            load_starport_areas(planet.bake, hub.vendors, [&](const std::string& line) { said.push_back(line); });
        for (const std::string& line : said) std::printf("%s: %s\n", planet.name.c_str(), line.c_str());
        for (const net::Vendor& v : hub.vendors) {
            if (v.kind != "starport") continue;
            const StarportArea* in = starport_area_at(areas, v.position);
            CHECK(in != nullptr && in->name == v.name);
            if (in == nullptr || in->name != v.name) {
                std::printf("%s: %s's terminal at %.1f %.1f (%.1f m) isn't in its starport\n", planet.name.c_str(),
                            v.name.c_str(), -v.position.x, v.position.z, v.position.y);
            }
            ++checked;
        }
        if (planet.name == "Tatooine") {
            const auto mos_eisley = std::find_if(areas.begin(), areas.end(),
                                                 [](const StarportArea& a) { return a.name == "Mos Eisley Starport"; });
            CHECK(mos_eisley != areas.end());
            if (mos_eisley != areas.end()) {
                const Vec3 c = mos_eisley->center;
                CHECK(!mos_eisley->contains({c.x + 150, c.y, c.z}) && !mos_eisley->contains({c.x, c.y, c.z - 150}));
            }
        }
    }
    std::printf("%zu starport terminals checked\n", checked);
}

// Bug report 324: Mos Espa's injured miner sat in a chair's pose on thin air
// in empty desert. Every person who sits (an [npc]'s Pose = sit, its
// Galaxies chair-sitting clip; a creature, with a body Radius, kneels on the
// ground instead) sits on a seat: a chair, stool, bench, sofa, couch, cot or
// crate within SEAT_REACH of where he is, from the planet's snapshot export
// (its objects.json) or any hub file's [place] or [ground]. A chair, sofa or
// couch also faces his way (its back behind him: the same Galaxies yaw).
void test_seated_people_have_seats() {
    constexpr double seat_reach = 0.35;
    constexpr double facing_slack = 30.0;  // degrees
    const auto hubs = repo_root() / "game" / "hubs";
    const auto seat_kind = [](const std::string& tmpl) -> int {  // 0 none, 1 any way round, 2 faces its way
        std::string t = tmpl;
        std::transform(t.begin(), t.end(), t.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        t = t.substr(t.rfind('/') == std::string::npos ? 0 : t.rfind('/') + 1);
        for (const char* w : {"chair", "sofa", "couch"}) {
            if (t.find(w) != std::string::npos) return 2;
        }
        for (const char* w : {"stool", "bench", "cot", "crate", "seat"}) {
            if (t.find(w) != std::string::npos) return 1;
        }
        return 0;
    };
    struct Seat {
        double x, z;     // game
        double yaw;      // Galaxies degrees
        int kind;
        std::string tmpl;
    };
    // The numbers in `text`, read past any of "[,]" (a Position's, an objects.json array's).
    const auto numbers = [](std::string text, size_t count) {
        std::replace_if(text.begin(), text.end(), [](char c) { return c == '[' || c == ']' || c == ','; }, ' ');
        std::istringstream in(text);
        std::vector<double> out(count);
        for (double& v : out) {
            if (!(in >> v)) return std::vector<double>{};
        }
        return out;
    };
    // Every hub file's placed seats (Galaxies x z, so game x = -x).
    std::vector<Seat> placed;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(hubs)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".ini") continue;
        const Ini ini = Ini::load(entry.path());
        for (const Ini::Section& s : ini.sections()) {
            if (s.name != "place" && s.name != "ground") continue;
            const std::string tmpl = s.get("Template").value_or("");
            const int kind = seat_kind(tmpl);
            const std::vector<double> xz = numbers(s.get("Position").value_or(""), 2);
            if (kind == 0 || xz.empty()) continue;
            placed.push_back({-xz[0], xz[1], s.number("Yaw", 0), kind, tmpl});
        }
    }
    const auto field = [](const std::string& line, const std::string& key) -> std::string {
        const size_t at = line.find("\"" + key + "\": ");
        return at == std::string::npos ? std::string() : line.substr(at + key.size() + 4);
    };
    size_t checked = 0;
    const GalaxyConfig galaxy = load_galaxy(hubs / "galaxy.ini");
    for (const PlanetConfig& planet : galaxy.planets) {
        const HubConfig hub = load_hub(planet.hub);
        std::vector<Seat> seats = placed;
        const std::filesystem::path snapshot = planet.bake.string() + ".objects.json";
        const bool have_snapshot = std::filesystem::exists(snapshot);
        if (have_snapshot) {
            std::ifstream in(snapshot);
            std::string line;
            while (std::getline(in, line)) {
                std::string tmpl = field(line, "template");
                if (tmpl.size() < 2) continue;
                tmpl = tmpl.substr(1, tmpl.find('"', 1) - 1);
                const int kind = seat_kind(tmpl);
                if (kind == 0) continue;
                std::string p_text = field(line, "position"), b_text = field(line, "basis");
                const std::vector<double> p = numbers(p_text.substr(0, p_text.find(']')), 3);
                const std::vector<double> b = numbers(b_text.substr(0, b_text.find(']')), 9);
                if (p.empty() || b.empty()) continue;
                // (Row-major, game frame: a Galaxies yaw's cos and -sin on the top row.)
                seats.push_back({p[0], p[2], std::atan2(-b[2], b[0]) * 180 / std::numbers::pi, kind, tmpl});
            }
        }
        for (const HubPerson& person : hub.people) {
            if (person.pose != 1 || person.radius > 0) continue;
            const double yaw = (std::numbers::pi - person.yaw) * 180 / std::numbers::pi;  // Galaxies
            const Seat* under = nullptr;
            for (const Seat& seat : seats) {
                if (std::hypot(seat.x - person.position.x, seat.z - person.position.z) > seat_reach) continue;
                const double off = std::abs(std::remainder(seat.yaw - yaw, 360.0));
                if (seat.kind == 1 || off <= facing_slack) {
                    under = &seat;
                    break;
                }
            }
            if (under == nullptr && !have_snapshot) {
                std::printf("(%s: no snapshot made here: %s's seat unchecked)\n", planet.name.c_str(), person.name.c_str());
                continue;
            }
            CHECK(under != nullptr);
            if (under == nullptr) {
                std::printf("%s: %s sits on nothing at %.1f %.1f (yaw %.0f): no seat facing his way within %.2f m\n",
                            planet.name.c_str(), person.name.c_str(), -person.position.x, person.position.z, yaw,
                            seat_reach);
            }
            ++checked;
        }
    }
    CHECK(checked >= 2);  // (Mos Eisley's cantina patron, Mos Espa's injured miner)
    std::printf("%zu seated people checked\n", checked);
}

// The first of `count` UDP ports in a row that are free now: a range for
// test_port_range that another test process (a parallel run) isn't using.
uint16_t free_port_run(int count) {
    using swbfo::core::net::UdpLink;
    for (int attempt = 0; attempt < 100; ++attempt) {
        uint16_t first = 0;
        {
            UdpLink probe;  // the system's pick
            first = probe.port();
        }
        if (first == 0 || int(first) + count > 65535) continue;
        try {
            std::vector<std::unique_ptr<UdpLink>> held;
            for (int i = 0; i < count; ++i) held.push_back(std::make_unique<UdpLink>(uint16_t(first + i)));
            return first;
        } catch (const std::runtime_error&) {
            // one of them taken: try elsewhere
        }
    }
    return 47811;
}

// --ports: planets and battles take the first free port of the range, a
// released one is taken again, and a full range says so.
void test_port_range() {
    const uint16_t first_port = free_port_run(3);
    swbfo::core::UdpHubNetwork network(first_port, uint16_t(first_port + 2));
    uint16_t a = 0, b = 0, c = 0;
    auto first = network.open_server(a);
    auto second = network.open_server(b);
    auto third = network.open_server(c);
    CHECK(a == first_port);
    CHECK(b == first_port + 1);
    CHECK(c == first_port + 2);
    uint16_t d = 0;
    bool full = false;
    try {
        network.open_server(d);
    } catch (const std::runtime_error&) {
        full = true;
    }
    CHECK(full);
    second.reset();
    uint16_t again = 0;
    auto reopened = network.open_server(again);
    CHECK(again == first_port + 1);
    // Without a range: any port.
    swbfo::core::UdpHubNetwork any;
    uint16_t free_port = 0;
    auto link = any.open_server(free_port);
    CHECK(free_port != 0);
}

// Instances (docs/DUNGEONS.md, E1): a quest step sends a player to a ship of
// their own, and their group mate by them is asked along; its exit takes the
// player home past the quest's escape; its time running out sends everyone
// home, their quest back to the step that sent them.
void test_instances() {
    const auto root = repo_root();
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_instance_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "items");
    std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
    std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
    std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                   "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                   "[post]\nPosition = 50 0\nOwner = Rebellion\n";
    write_bake(dir / "home", 0);
    write_bake(dir / "ship", 5);
    // Each run: the shuttle (sends them in), the escape pod, then home. The
    // second's middle step is never done (time runs out first).
    std::ofstream(dir / "quests.ini") << "[quest]\nId = run_one\nTitle = Run One\nGiver = Nobody\n"
                                         "[step]\nKind = go_to\nText = Board\nPosition = 20 0\nRadius = 5\nInstance = ship\n"
                                         "[step]\nKind = event\nText = Escape\nTarget = escape\nDetail = ship\n"
                                         "[step]\nKind = go_to\nText = Report\nPosition = 150 150\nRadius = 5\n"
                                         "[quest]\nId = run_two\nTitle = Run Two\nGiver = Nobody\n"
                                         "[step]\nKind = go_to\nText = Board\nPosition = 100 0\nRadius = 5\nInstance = ship\n"
                                         "[step]\nKind = go_to\nText = Far end\nPosition = 190 190\nRadius = 2\n"
                                         "[step]\nKind = event\nText = Escape\nTarget = escape\nDetail = ship\n"
                                         "[step]\nKind = go_to\nText = Report\nPosition = 150 150\nRadius = 5\n";
    std::ofstream(dir / "home.ini") << "[hub]\nName = Home Port\nSpawn = 0 0\nSides = Empire, Rebellion\n"
                                       "Battlefield = fields/dunes.ini\nQuests = quests.ini\n"
                                       "[recruiter]\nName = Terminal\nPosition = 100 100\n";
    std::ofstream(dir / "ship.ini") << "[hub]\nName = Ship\nInstance = yes\nSpawn = 0 0\nQuests = quests.ini\n"
                                       "[exit]\nName = Escape Pod\nPanel = 2 0\n";
    std::ofstream(dir / "galaxy.ini") << "[planet]\nName = Home\nBake = home\nHub = home.ini\n"
                                         "[instance]\nId = ship\nName = Ship\nBake = ship\nHub = ship.ini\n"
                                         "Minutes = 1\nMaxPlayers = 8\nExit = Home 80 80\n";

    const GalaxyConfig config = load_galaxy(dir / "galaxy.ini");
    CHECK(config.instances.size() == 1 && config.instance("SHIP") != nullptr);
    if (const InstanceConfig* ship = config.instance("ship")) {
        CHECK(ship->exit_planet == "Home" && ship->exit.x == -80 && ship->exit.z == 80 && ship->minutes == 1);
    }
    {  // An exit on no planet is refused.
        std::ofstream(dir / "bad.ini") << "[planet]\nName = Home\nBake = home\nHub = home.ini\n"
                                          "[instance]\nId = x\nName = X\nBake = ship\nHub = ship.ini\nExit = Yavin 4 1 2\n";
        bool refused = false;
        try {
            load_galaxy(dir / "bad.ini");
        } catch (const std::runtime_error&) {
            refused = true;
        }
        CHECK(refused);
    }

    {
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    SqliteCharacterStore store(dir / "galaxy.sqlite");
    net::LoopbackHub links;
    TestNetwork network(links);
    const uint16_t home_port = 1;
    net::LoopbackLink home_link(links, {1, home_port});
    const auto home_world = load_world(dir / "home");
    ServerConfig base;
    base.catalog = &catalog;
    base.pvp_enabled = false;
    ServerConfig home_config = base;
    home_config.planet = "Home";
    home_config.spawn = {0, 0, 0};
    GameServer home(home_link, *home_world, home_config, &store);
    HubConfig home_hub_config = load_hub(dir / "home.ini");
    home_hub_config.planet = "home";
    Hub home_hub(home, home_port, *home_world, home_hub_config, network);
    Galaxy galaxy(home, home_port, config, base, &store, network);

    double now = 0;
    const auto session_for = [&](const char* name) {
        auto link = network.open_client();
        auto session = std::make_unique<ClientSession>(
            *link, *home_world, ClientConfig{.server = {1, home_port}, .name = name},
            [](const std::string&) { return std::optional<Battlefield>{}; }, ClientSession::WorldFinder{},
            [&](const std::string& planet) { return load_world(dir / planet); }, "home");
        return std::make_pair(std::move(link), std::move(session));
    };
    std::vector<ClientSession*> sessions;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            for (ClientSession* s : sessions) s->update(now);
            home.update(now);
            home_hub.update(now);
            galaxy.update(now);
        }
    };
    const auto step_of = [&](const char* name, const char* quest) {
        const auto record = store.find_by_name(name);
        if (!record) return -1;
        for (const QuestProgress& p : store.list_quests(record->id)) {
            if (p.id == quest) return p.step;
        }
        return -1;
    };
    const auto teleport = [&](GameServer& server, const std::string& name, double x, double z) {
        const std::optional<uint32_t> entity = server.entity_named(name);
        if (!entity) return false;
        MoveState state = *server.state_of(*entity);
        state.position = {x, state.position.y, z};
        server.set_state(*entity, state);
        return true;
    };

    // The pilot made, then given both runs.
    {
        auto [link, session] = session_for("Pilot");
        sessions = {session.get()};
        run(0.6);
        CHECK(session->client().status() == GameClient::Status::connected);
        session->client().disconnect();
        run(0.3);
        sessions.clear();
    }
    if (const auto pilot = store.find_by_name("Pilot")) {
        const std::vector<QuestProgress> journal{{.id = "run_one"}, {.id = "run_two"}};
        store.save_quests(pilot->id, journal);
    }

    auto [pilot_link, pilot] = session_for("Pilot");
    auto [mate_link, mate] = session_for("Mate");
    sessions = {pilot.get(), mate.get()};
    run(0.8);
    CHECK(home.client_count() == 2);
    home.group_roster()->invite("Pilot", "Mate", now);
    home.group_roster()->accept("Mate", now);
    CHECK(home.group_roster()->group_of("Mate").has_value());

    // To the shuttle, the mate by them: the pilot's sent in, the mate asked.
    CHECK(teleport(home, "Mate", -14, 0));
    CHECK(teleport(home, "Pilot", -20, 0));
    run(0.5);
    CHECK(galaxy.instance_count() == 1);
    CHECK(mate->client().group().trip == "Ship" && mate->client().group().trip_from == "Pilot");
    mate->client().group_request(net::GroupRequest::trip_accept);
    run(4.0);
    GameServer* ship = galaxy.instance_server("ship");
    CHECK(ship != nullptr && ship->client_count() == 2 && home.client_count() == 0);
    CHECK(pilot->planet() == "ship" && mate->planet() == "ship");
    if (ship != nullptr && ship->entity_named("Pilot")) {
        const Vec3 at = ship->state_of(*ship->entity_named("Pilot"))->position;
        CHECK(std::hypot(at.x, at.z) < 3 && std::abs(at.y - 5) < 0.5);
    }
    // Saved while aboard as if at the exit (the run, as its home planet's
    // saved it, goes back at any planet's join: QuestBook::rewind_instances).
    if (ship != nullptr) ship->save_all();
    if (const auto record = store.find_by_name("Pilot")) {
        CHECK(record->location == "Home" && std::hypot(record->position.x - -80, record->position.z - 80) < 0.1);
    }

    // The escape pod: home, past the escape.
    pilot->client().use_quest_object("gate:0", 0);
    run(4.0);
    CHECK(pilot->planet().empty() && home.client_count() == 1 && ship->client_count() == 1);
    CHECK(step_of("Pilot", "run_one") == 2);
    if (const auto entity = home.entity_named("Pilot")) {
        const Vec3 at = home.state_of(*entity)->position;
        CHECK(std::hypot(at.x - -80, at.z - 80) < 3);
    }

    // A second run (a second ship); the first's time runs out on the mate.
    CHECK(teleport(home, "Pilot", -100, 0));
    run(4.0);
    CHECK(galaxy.instance_count() == 2 && pilot->planet() == "ship" && home.client_count() == 0);
    run(56.0);
    CHECK(mate->planet().empty() && home.client_count() == 1 && galaxy.instance_count() == 2);
    run(12.0);
    // Out of time aboard: home, the run back to its shuttle.
    CHECK(pilot->planet().empty() && home.client_count() == 2);  // (home: no planet named)
    CHECK(step_of("Pilot", "run_two") == 0 && step_of("Pilot", "run_one") == 2);
    run(Galaxy::empty_close_seconds + 2);
    CHECK(galaxy.instance_count() == 0);
    pilot->client().disconnect();
    mate->client().disconnect();
    run(0.3);
    }
    std::filesystem::remove_all(dir);
}

// The game's instances (game/hubs/galaxy.ini): each one's hub loads, has a
// way out, and comes in where it says; with the assets made, its arrival
// and its exits' panels stand on its floors (the Corvette's decks in a void).
void test_game_instances() {
    const auto root = repo_root();
    const GalaxyConfig galaxy = load_galaxy(root / "game" / "hubs" / "galaxy.ini");
    CHECK(galaxy.instance("corvette_neutral") && galaxy.instance("corvette_imperial") && galaxy.instance("corvette_rebel"));
    std::map<std::string, std::shared_ptr<const World>> worlds;
    for (const InstanceConfig& instance : galaxy.instances) {
        const HubConfig hub = load_hub(instance.hub);
        CHECK(hub.instance && hub.spawn && instance.arrival && galaxy.find(instance.exit_planet) != nullptr);
        if (!hub.spawn || !instance.arrival) continue;
        CHECK(std::hypot(hub.spawn->x - instance.arrival->x, hub.spawn->z - instance.arrival->z) < 1);
        const size_t exits = std::count_if(hub.gates.begin(), hub.gates.end(), [](const MapGate& g) { return g.exit; });
        CHECK(exits >= 1);
        if (!std::filesystem::exists(instance.bake.string() + ".json")) {
            std::printf("(%s: no %s yet: its floors unchecked)\n", instance.id.c_str(), instance.stem().c_str());
            continue;
        }
        auto& world = worlds[instance.stem()];
        if (!world) world = load_world(instance.bake);
        const auto on_floor = [&](Vec3 at) {
            return std::abs(world->ground_at(at.x, at.z, at.y + 1.0, 0.5).height - at.y) < 0.3;
        };
        if (!on_floor(*instance.arrival)) std::printf("%s: nothing to stand on where it comes in\n", instance.id.c_str());
        CHECK(on_floor(*instance.arrival));
        for (const MapGate& g : hub.gates) {
            if (!g.exit) continue;
            if (!on_floor(g.panel)) std::printf("%s: %s off the floor\n", instance.id.c_str(), g.name.c_str());
            CHECK(on_floor(g.panel));
        }
        // The Corvette's insides (D3): every panel over a deck (a keypad 1.2 m
        // up, a desktop on its desk), every locked door's outside on one.
        const auto over_floor = [&](Vec3 at) {
            // (A keypad's on a wall: a deck by it, within 0.75 m.)
            for (const auto [dx, dz] : {std::pair{0.0, 0.0}, {0.75, 0.0}, {-0.75, 0.0}, {0.0, 0.75}, {0.0, -0.75}}) {
                const double floor = world->ground_at(at.x + dx, at.z + dz, at.y + 0.5, 0.5).height;
                if (at.y - floor > -0.3 && at.y - floor < 2.0) return true;
            }
            return false;
        };
        for (const MapGate& g : hub.gates) {
            if (!g.has_panel || g.exit) continue;
            if (!over_floor(g.panel)) std::printf("%s: %s's panel not over a deck\n", instance.id.c_str(), g.name.c_str());
            CHECK(over_floor(g.panel));
            if (g.panel_alone()) continue;
            const Vec3 outside{g.outside.x, g.from.y, g.outside.z};
            if (!on_floor(outside)) std::printf("%s: %s's outside off the deck\n", instance.id.c_str(), g.name.c_str());
            CHECK(on_floor(outside));
        }
        for (const HubPerson& person : hub.people) {
            if (!on_floor(person.position)) std::printf("%s: %s off the floor\n", instance.id.c_str(), person.name.c_str());
            CHECK(on_floor(person.position));
        }
        if (instance.id.starts_with("corvette_")) {
            ItemCatalog catalog;
            catalog.load(root / "game" / "items" / "swg_catalog.ini");
            const auto count = [&](auto pred) { return std::count_if(hub.gates.begin(), hub.gates.end(), pred); };
            CHECK(count([](const MapGate& g) { return !g.panel_alone() && (g.code_random || !g.needs_flag.empty()); }) == 7);
            CHECK(count([](const MapGate& g) { return g.console.has_value(); }) >= 13);
            CHECK(count([](const MapGate& g) { return !g.clears_zone.empty(); }) == 1);
            CHECK(count([](const MapGate& g) { return !g.loot_table.empty() || !g.gives.empty(); }) == 6);
            CHECK(hub.people.size() == 2);
            std::set<std::string> flags_set, types;
            for (const MapGate& g : hub.gates) {
                if (g.console && !g.console->sets.empty()) flags_set.insert(g.console->sets);
            }
            CHECK(hub.spawns.has_value() && hub.spawns->camps.size() > 40);
            if (hub.spawns) {
                for (const BanditArchetype& b : hub.spawns->bandits) {
                    types.insert(b.id);
                    CHECK(b.loot_table.empty() || hub.loot_tables.find(b.loot_table) != nullptr);
                }
                for (const CampSpawn& camp : hub.spawns->camps) {
                    for (const std::string& m : camp.members) CHECK(types.contains(m));
                    const Vec3 at{camp.position.x, camp.height.value_or(0), camp.position.z};
                    if (!on_floor(at)) std::printf("%s: %s off the floor (%.2f %.2f %.2f: %.2f / %.2f)\n", instance.id.c_str(), camp.name.c_str(), -at.x, at.z, at.y, world->ground_at(at.x, at.z, at.y + 1.0, 0.5).height, world->ground_at(at.x, at.z, at.y + 3.0, 0.5).height);
                    CHECK(on_floor(at));
                }
            }
            for (const MapGate& g : hub.gates) {
                for (const auto& [type, n] : g.guards) CHECK(types.contains(type) && n == 1);
                for (const std::string& item : g.needs) CHECK(catalog.find(item) != nullptr);
                if (!g.gives.empty()) CHECK(catalog.find(g.gives) != nullptr);
                if (!g.loot_table.empty()) CHECK(hub.loot_tables.find(g.loot_table) != nullptr);
                // A console tells a door with a code; a flag a door wants, a console sets.
                if (g.console && !g.console->tells.empty()) {
                    CHECK(count([&](const MapGate& d) { return d.name == g.console->tells && d.code_random; }) == 1);
                }
                std::string wanted = g.needs_flag;
                for (size_t at = 0; at <= wanted.size();) {
                    size_t end = std::min(wanted.find(',', at), wanted.size());
                    std::string flag = wanted.substr(at, end - at);
                    std::erase(flag, ' ');
                    if (!flag.empty()) CHECK(flags_set.contains(flag));
                    at = end + 1;
                }
            }
        }
    }
}

// A Corvette's hub run (D3), a player aboard at its arrival: its crew come,
// each on the deck its camp is on (none fallen to the void or a deck below).
void test_corvette_crew() {
    const auto root = repo_root();
    const GalaxyConfig galaxy = load_galaxy(root / "game" / "hubs" / "galaxy.ini");
    const InstanceConfig* instance = galaxy.instance("corvette_rebel");
    if (instance == nullptr || !std::filesystem::exists(instance->bake.string() + ".json")) {
        std::printf("(no dungeon1 yet: the Corvette's crew unchecked)\n");
        return;
    }
    const std::shared_ptr<const World> world = load_world(instance->bake);
    HubConfig config = load_hub(instance->hub);
    std::vector<CampSpawn> camps = config.spawns ? config.spawns->camps : std::vector<CampSpawn>{};
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.catalog = &catalog;
    server_config.spawn = *instance->arrival;
    GameServer server(hub_link, *world, server_config);
    Hub hub(server, 1, *world, std::move(config), network);
    net::LoopbackLink player_link{links, {10, 1}};
    GameClient player(player_link, *world, ClientConfig{.server = {1, 1}, .name = "Boarder"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30) {
            player.update(now);
            server.update(now);
            hub.update(now);
        }
    };
    run(1);
    CHECK(player.status() == GameClient::Status::connected);
    // (Walked through the ship, so every camp's near someone once.)
    const Vec3 stops[] = {*instance->arrival, *instance->arrival + Vec3{0, 0, 60}, *instance->arrival + Vec3{0, -12, 60},
                          *instance->arrival + Vec3{0, -12, 120}, *instance->arrival + Vec3{0, 0, 140}};
    size_t most = 0;
    for (const Vec3& stop : stops) {
        if (const MoveState* state = server.state_of(player.entity_id())) {
            MoveState moved = *state;
            moved.position = stop;
            server.set_state(player.entity_id(), moved);
        }
        run(3);
        size_t bad = 0;
        const std::vector<uint32_t> npcs = server.npcs();
        most = std::max(most, npcs.size());
        for (const uint32_t id : npcs) {
            const MoveState* s = server.state_of(id);
            if (s == nullptr) continue;
            const CampSpawn* near = nullptr;
            double best = 1e9;
            for (const CampSpawn& c : camps) {
                const double d = std::hypot(c.position.x - s->position.x, c.position.z - s->position.z) +
                                 std::abs(c.height.value_or(0) - s->position.y) * 4;
                if (d < best) best = d, near = &c;
            }
            const bool ok = near != nullptr && std::abs(s->position.y - near->height.value_or(0)) < 2.0;  // (a ramp; the next deck is 3 m off)
            if (!ok && bad++ < 5) {
                std::printf("corvette crew at %.1f %.1f %.1f (camp %s at %.1f)\n", -s->position.x, s->position.z,
                            s->position.y, near ? near->name.c_str() : "-", near ? near->height.value_or(0) : 0.0);
            }
        }
        CHECK(bad == 0);
    }
    std::printf("corvette_rebel: %zu crew at most\n", most);
    CHECK(most >= 40);
}


// A heroic's instance, a player at its way in: the first fight waits for
// them, the rest wake one by one as each before is won (its flag), each
// fight's bosses on their room's floor, and the last one sets `done`. Axkva
// Min's (H1): six fights, the last raising axkva_min_defeated for the run's
// quest; Exar Kun's (H3): eight, the Massassi Blade and Exar Kun one room.
void test_heroic(const char* id, size_t count, const char* done) {
    const auto root = repo_root();
    const GalaxyConfig galaxy = load_galaxy(root / "game" / "hubs" / "galaxy.ini");
    const InstanceConfig* instance = galaxy.instance(id);
    CHECK(instance != nullptr);
    if (instance == nullptr || !std::filesystem::exists(instance->bake.string() + ".json")) {
        std::printf("(no terrain yet: %s unchecked)\n", id);
        return;
    }
    const std::shared_ptr<const World> world = load_world(instance->bake);
    HubConfig config = load_hub(instance->hub);
    // Its consoles' flags (Echo Base's supply crates): used when a fight
    // waits on them.
    std::set<std::string> console_flags;
    const Ini hub_file = Ini::load(instance->hub);
    for (const Ini::Section& s : hub_file.sections()) {
        if (s.name == "console" && s.get("Sets")) console_flags.insert(std::string(*s.get("Sets")));
    }
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.catalog = &catalog;
    server_config.spawn = *instance->arrival;
    server_config.base_stats.max_health = 1e9;  // (no wipes: the fights are what's tested)
    GameServer server(hub_link, *world, server_config);
    Hub hub(server, 1, *world, std::move(config), network);
    net::LoopbackLink player_link{links, {10, 1}};
    GameClient player(player_link, *world, ClientConfig{.server = {1, 1}, .name = "Heroine"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30) {
            player.update(now);
            server.update(now);
            hub.update(now);
        }
    };
    run(1);
    CHECK(player.status() == GameClient::Status::connected);
    const auto& fights = hub.encounters();
    CHECK(fights.size() == count);
    if (fights.size() != count) return;
    CHECK(fights[0]->phase() == Encounter::Phase::ready &&
          fights[0]->bosses().size() == fights[0]->config().bosses.size());
    for (size_t i = 1; i < fights.size(); ++i) CHECK(fights[i]->phase() == Encounter::Phase::waiting);
    const auto kill = [&](uint32_t e) { server.npc_melee(player.entity_id(), e, 1e7, DamageType::laser); };
    for (size_t i = 0; i < fights.size(); ++i) {
        Encounter& fight = *fights[i];
        if (fight.phase() == Encounter::Phase::waiting && !console_flags.empty()) {
            for (const std::string& flag : console_flags) {
                if (fight.config().requires_flag.find(flag) != std::string::npos) server.set_flag(flag);
            }
            run(0.5);
        }
        // (Ready; or, sharing the room the last fight was in, under way
        // already: the player's still in it, IG-88's courtyard.)
        const bool same_room =
            i > 0 && (fights[i - 1]->config().center - fight.config().center).length() < 1.0;
        CHECK(fight.phase() == Encounter::Phase::ready || (same_room && fight.phase() == Encounter::Phase::fighting));
        if (fight.phase() != Encounter::Phase::ready && !same_room) {
            std::printf("%s: not ready (phase %d)\n", fight.config().name.c_str(), int(fight.phase()));
        }
        const EncounterConfig& c = fight.config();
        // (Each boss on its floor: its own height's, else its room's; a room
        // with no height, Echo Base's fields, has its bosses' own.)
        for (size_t k = 0; k < fight.bosses().size() && k < c.bosses.size(); ++k) {
            const MoveState* s = server.state_of(fight.bosses()[k]);
            const bool given = c.bosses[k].has_height || c.has_height;
            const double floor = c.bosses[k].has_height ? c.bosses[k].at.y : c.center.y;
            const bool on_it = s != nullptr && (std::abs(s->position.y - floor) < 1.0 ||
                                                (c.has_height && std::abs(s->position.y - c.center.y) < 1.0));
            CHECK(s != nullptr && (!given || on_it));
            if (s != nullptr && given && !on_it) {
                std::printf("%s: a boss at %.2f, its floor %.2f\n", c.name.c_str(), s->position.y, floor);
            }
        }
        // In: it starts; its adds (and its bosses' shields) dealt with, it's won.
        if (const MoveState* state = server.state_of(player.entity_id())) {
            MoveState moved = *state;
            moved.position = c.center;
            server.set_state(player.entity_id(), moved);
        }
        run(0.5);
        CHECK(fight.phase() == Encounter::Phase::fighting);
        // (Then well out of their reach: the fight goes on, its kills land
        // anywhere, and it's won long before an empty room starts it over.
        // One with waves or wards on a timer keeps them there: those come
        // only while someone's in the room.)
        const bool timed = std::any_of(c.waves.begin(), c.waves.end(),
                                       [](const EncounterWave& w) { return w.when == EncounterWave::When::seconds; }) ||
                           std::any_of(c.wards.begin(), c.wards.end(),
                                       [](const EncounterWard& w) { return w.when == EncounterWave::When::seconds; });
        if (const MoveState* state = timed ? nullptr : server.state_of(player.entity_id())) {
            MoveState moved = *state;
            moved.position = *instance->arrival + Vec3{0, 0, 150};
            moved.position.y = world->terrain().height_at(moved.position.x, moved.position.z);
            server.set_state(player.entity_id(), moved);
        }
        // (Its wards walking to safety, and its timed waves, hold it up a
        // while: up to 240 rounds.)
        for (int round = 0; round < 240 && fight.phase() == Encounter::Phase::fighting; ++round) {
            for (const uint32_t add : fight.adds_alive()) kill(add);
            run(0.5);
            for (const uint32_t boss : fight.bosses()) kill(boss);
            run(0.5);
        }
        CHECK(fight.phase() == Encounter::Phase::won);
        // (Its walking wards got through, and it was never lost.)
        const bool walkers = std::any_of(c.wards.begin(), c.wards.end(), [](const EncounterWard& w) { return !w.path.empty(); });
        CHECK(!walkers || fight.wards_saved() > 0);
        CHECK(fight.failures() == 0);
        if (!c.wards.empty()) std::printf("%s: %d ward(s) safe, %d dead\n", c.name.c_str(), fight.wards_saved(), fight.ward_deaths());
        if (fight.phase() != Encounter::Phase::won) {
            std::printf("%s: not won (phase %d, %zu adds alive, %zu wards out, resets %d, lost %d)\n", c.name.c_str(),
                        int(fight.phase()), fight.adds_alive().size(), fight.wards_alive().size(), fight.resets(),
                        fight.failures());
            for (const uint32_t b : fight.bosses()) std::printf("  boss %u alive %d invulnerable %d\n", b, int(server.alive(b)), int(server.npc_invulnerable(b)));
            for (const uint32_t w : fight.wards_alive()) {
                const auto ward = server.npc_info(w);
                if (ward) {
                    std::printf("  ward %s at %.1f %.1f %.1f\n", ward->name.c_str(), -ward->state.position.x,
                                ward->state.position.z, ward->state.position.y);
                }
            }
            return;
        }
        run(1);
    }
    CHECK(server.has_flag(done));
}
} // namespace

// Every planet's and instance world's collision (with the assets made) lies on
// it: each triangle's corners within 16 km of its middle along x and z and
// 8 km of 0 in height, and World::top() under 4 km, so it bounds what's
// built there. A wall Galaxies' Tatooine snapshot placed 3,093 km up, in Mos
// Entha, made Tatooine's top() 3,093,074 m; a Talus bank terminal 35,000 km
// out of its shed's cell put triangles there too.
void test_worlds_in_bounds() {
    const auto root = repo_root();
    const GalaxyConfig galaxy = load_galaxy(root / "game" / "hubs" / "galaxy.ini");
    std::set<std::filesystem::path> bakes;
    for (const PlanetConfig& planet : galaxy.planets) bakes.insert(planet.bake);
    for (const InstanceConfig& instance : galaxy.instances) bakes.insert(instance.bake);
    for (const std::filesystem::path& bake : bakes) {
        const std::filesystem::path file = map_collision_path(bake);
        if (!std::filesystem::exists(file) || !std::filesystem::exists(bake.string() + ".r32")) {
            std::printf("(%s: not made here: unchecked)\n", bake.filename().string().c_str());
            continue;
        }
        size_t off = 0;
        for (const MapCollision::Triangle& t : load_map_collision(file).triangles) {
            for (const Vec3& v : {t.a, t.b, t.c}) {
                if (!(std::abs(v.x) <= 16384 && std::abs(v.z) <= 16384 && std::abs(v.y) <= 8192)) {
                    if (off++ < 3) std::printf("%s: a triangle at (%g, %g, %g)\n", bake.filename().string().c_str(), v.x, v.y, v.z);
                    break;
                }
            }
        }
        if (off > 0) std::printf("%s: %zu triangles off the world\n", bake.filename().string().c_str(), off);
        CHECK(off == 0);
        const double top = load_world(bake)->top();
        if (!(top < 4000)) std::printf("%s: top() %g m\n", bake.filename().string().c_str(), top);
        CHECK(top < 4000);
    }
}

// The Darklighter cave (Tatooine, legacy/sites/tatooine.ini) is closed at
// the back: the outer edge of its rock (its model's r0, placed at Galaxies
// -320 -6762, 43.57 m) stood 1 to 9 m over the hillside all round its south,
// from 3 m west of the mouth to 3 m east of it, and the ground under the
// rock walked straight out there. Now the ground meets the edge everywhere,
// and nothing south of the mouth walks in from behind; the mouth still
// leads in from the guard outside it, to the looters in its first tunnel.
void test_darklighter_cave_closed(const std::filesystem::path& bake) {
    if (!std::filesystem::exists(bake.string() + ".r32") || !std::filesystem::exists(map_collision_path(bake))) {
        std::printf("(%s: not made here: the Darklighter cave unchecked)\n", bake.filename().string().c_str());
        return;
    }
    const auto world = load_world(bake);
    // The edge's corners, west to east round the south (Galaxies x z, height).
    const double edge[][3] = {{-341.1, -6756.0, 37.7}, {-339.6, -6757.2, 39.9}, {-338.2, -6758.3, 42.0},
                              {-337.3, -6760.4, 44.6}, {-336.4, -6762.5, 47.0}, {-335.0, -6763.9, 49.0},
                              {-332.9, -6764.8, 50.5}, {-330.1, -6765.3, 51.4}, {-327.0, -6765.6, 51.8},
                              {-323.7, -6765.7, 51.2}, {-320.3, -6765.7, 50.6}, {-316.9, -6765.6, 50.5},
                              {-313.5, -6765.3, 50.7}, {-310.2, -6764.9, 50.6}, {-307.4, -6764.3, 49.9},
                              {-305.8, -6763.6, 48.0}, {-304.7, -6762.6, 45.6}, {-303.5, -6761.3, 43.6},
                              {-302.3, -6759.6, 41.8}, {-301.0, -6757.5, 40.0}};
    double least = 1e9;
    for (size_t i = 0; i + 1 < std::size(edge); ++i) {
        for (int k = 0; k <= 10; ++k) {
            const double t = k / 10.0;
            const double x = edge[i][0] + (edge[i + 1][0] - edge[i][0]) * t;
            const double z = edge[i][1] + (edge[i + 1][1] - edge[i][1]) * t;
            const double y = edge[i][2] + (edge[i + 1][2] - edge[i][2]) * t;
            least = std::min(least, world->terrain().height_at(-x, z) - y);
        }
    }
    std::printf("Darklighter cave: the ground %.2f m over its rock's back edge at the least\n", least);
    CHECK(least >= -0.05);
    // South of the mouth only (the box stops 4 m short of it): from the
    // hillside behind, no route goes in under the rock (a roof over it) nor
    // to the first room's floor. One went straight in under it to the ground
    // beside that room, 40 m up.
    Battlefield back;
    back.min_x = 280, back.max_x = 380, back.min_z = -6830, back.max_z = -6748;
    const NavGrid behind(*world, back);
    const Vec3 hillside{320, world->terrain().height_at(320, -6790), -6790};
    bool under = false;
    for (const Vec3& c : behind.find_path(hillside, Vec3{325.8, 40.1, -6753.8}, 200000)) {
        under = under || world->floor_between(c.x, c.z, c.y + 0.5, c.y + 60);
    }
    CHECK(!under);
    CHECK(!behind.walks_to(hillside, Vec3{324, 37, -6756}, 200000));
    // The way in: from the guard (anchorhead.ini) through the mouth to the
    // looters' camp in the first tunnel (legacy/spawns/tatooine.ini).
    Battlefield around;
    around.min_x = 250, around.max_x = 400, around.min_z = -6860, around.max_z = -6690;
    const NavGrid cave(*world, around);
    const Vec3 guard{320, world->terrain().height_at(320, -6717), -6717};
    CHECK(cave.walks_to(guard, Vec3{316, 32.38, -6782}, 200000));
    CHECK(cave.walks_to(guard, Vec3{324, 37, -6756}, 200000));
}

// Admin report 282: in the Darklighter cave's first tunnel (Galaxies
// -320.9 21.6 -6798.4) a player walked north off the floor up the cave's
// 48-degree drawn rock, past a floor-edge wall's back panel that faced out,
// and stood wedged: the panel stopped him going back, the earth any other
// way. Floor-edge walls now stay before rock that gentle (city_export's
// drawn_fit_wall_slope), so walking north off that floor anywhere along the
// tunnel's edge leaves a body free to walk on; and if one ever is wedged,
// unstuck_spot finds the floor again (/unstuck).
void test_darklighter_tunnel_edge(const std::filesystem::path& bake) {
    if (!std::filesystem::exists(bake.string() + ".r32") || !std::filesystem::exists(map_collision_path(bake))) {
        std::printf("(%s: not made here: the Darklighter tunnel's edge unchecked)\n", bake.filename().string().c_str());
        return;
    }
    const auto world = load_world(bake);
    const MoveParams params;
    int wedged = 0;
    for (double gx = -324; gx <= -317; gx += 0.25) {
        MoveState s;
        s.position = {-gx, 0, -6799.9};
        s.position.y = world->support_at(s.position.x, s.position.z, 22.1, params.step_up).height;
        if (s.position.y < 19 || s.position.y > 23) continue;  // (not on the tunnel's floor there)
        MoveInput north;  // facing +z
        north.forward = 127;
        north.yaw = float(std::numbers::pi);
        for (int t = 0; t < 180; ++t) s = simulate_move(s, north, *world, params, 1.0 / 60);
        if (walk_reach(*world, params, s, 1.5) >= 2) continue;
        ++wedged;
        std::printf("Darklighter tunnel: wedged walking north from Galaxies x %.2f, at %.2f %.2f %.2f\n", gx,
                    -s.position.x, s.position.y, s.position.z);
        const std::optional<Vec3> out = unstuck_spot(*world, params, s.position);
        CHECK(out && std::abs(out->y - s.position.y) < 3 &&
              std::hypot(out->x - s.position.x, out->z - s.position.z) < 5);
    }
    CHECK(wedged == 0);
}

// Admin report 287: "invisible wall in front of me", on the open sand at
// Wayfar's south-west edge (Galaxies -5234.1 74.0 -6625.7), walking east.
// The 64 x 32 filler block there (no rooms: a model, not a building) has a
// level yard floor at 75 m reaching 12 m past it, out over sand that falls
// away to 72.6 m, with nothing drawn on it: its edge a ledge 0.95 m high
// that nobody saw and nobody could step onto (MoveParams::step_up 0.5).
// A model's outside floor now goes, as a building's does, where it stands
// in the air over the terrain (city_export's outside_floor_grounded), so
// walking across that edge from the sand, north-west to east, gets past it.
void test_wayfar_yard_edge(const std::filesystem::path& bake) {
    if (!std::filesystem::exists(bake.string() + ".r32") || !std::filesystem::exists(map_collision_path(bake))) {
        std::printf("(%s: not made here: Wayfar's yard edge unchecked)\n", bake.filename().string().c_str());
        return;
    }
    const auto world = load_world(bake);
    const MoveParams params;
    // The yard's south edge, Galaxies (-5286.35 -6602.35) to (-5222.44 -6630.89),
    // and the way across it, to the yard (Galaxies x z).
    const double ax = -5286.35, az = -6602.35, ex = 63.91, ez = -28.54;
    const double el = std::hypot(ex, ez), nx = -ez / el, nz = ex / el;
    int stopped = 0;
    for (double t = 0.55; t <= 0.9; t += 0.05) {
        const double gx = ax + ex * t - nx * 1.5, gz = az + ez * t - nz * 1.5;  // 1.5 m out, on the sand
        for (const double heading : {-0.25, 0.0, 0.25, 0.5}) {  // turns right of north: north-west to east
            MoveState s;
            s.position = {-gx, 0, gz};
            s.position.y = world->terrain().height_at(s.position.x, s.position.z);
            MoveInput walk;
            walk.forward = 127;
            walk.yaw = float(std::numbers::pi * (1 - heading));  // pi faces +z (north), pi / 2 Galaxies +x (east)
            for (int i = 0; i < 180; ++i) s = simulate_move(s, walk, *world, params, 1.0 / 60);
            const double past = (-s.position.x - (ax + ex * t)) * nx + (s.position.z - (az + ez * t)) * nz;
            if (past >= 0.5) continue;
            ++stopped;
            std::printf("Wayfar yard: walking %.2f turns from Galaxies %.2f %.2f stopped %.2f m past the edge, at %.2f %.2f %.2f\n",
                        heading, gx, gz, past, -s.position.x, s.position.y, s.position.z);
        }
    }
    CHECK(stopped == 0);
}

// Dathomir's Trade Outpost has room for two landing pads by its starport,
// both walked to from it: the valley floor south of the outpost, levelled
// and cleared of its trees (dathomir_trade_outpost.ini's [trail], Flora =
// no), takes the large one, and a small one stays 400 m out west. Before,
// the mountainside, the water, the valley's trees and the outpost's own slab
// left one spot in reach (plan_starport_pads).
void test_trade_outpost_pads(const std::filesystem::path& bake) {
    if (!std::filesystem::exists(bake.string() + ".r32") || !std::filesystem::exists(map_collision_path(bake))) {
        std::printf("(%s: not made here: the Trade Outpost's pads unchecked)\n", bake.filename().string().c_str());
        return;
    }
    const std::vector<VehicleClass> ships = load_world_ships(repo_root() / "game" / "imported_assets" / "vehicles");
    if (ships.empty()) {
        std::printf("(no world ships made here: the Trade Outpost's pads unchecked)\n");
        return;
    }
    const auto world = load_world(bake);
    // Its starport's terminal (dathomir_trade_outpost.ini: 608.56 3099.92, 6.19 m).
    const Vec3 starport{-608.56, 6.19, 3099.92};
    const std::vector<ShipPad> pads = plan_starport_pads(*world, starport, ships);
    double large_w = 0, large_l = 0;
    starport_pad_size(ships, true, large_w, large_l);
    for (const ShipPad& pad : pads) {
        std::printf("Trade Outpost pad at %.0f %.0f (%.1f m), %.0f m out, %s\n", -pad.position.x, pad.position.z,
                    pad.position.y, std::hypot(pad.position.x - starport.x, pad.position.z - starport.z),
                    pad.half_width >= large_w - 1e-6 ? "large" : "small");
    }
    CHECK(pads.size() >= 2);
    Battlefield around;
    around.min_x = starport.x - 500, around.max_x = starport.x + 500;
    around.min_z = starport.z - 500, around.max_z = starport.z + 500;
    const NavGrid walk(*world, around);
    bool levelled = false;
    for (const ShipPad& pad : pads) {
        CHECK(pad_walked_to(walk, starport, pad, 200000));
        levelled = levelled || (std::hypot(-pad.position.x - 614, pad.position.z - 2950) < 25 && pad.half_width >= large_w - 1e-6);
    }
    CHECK(levelled);
}

// Every quest object is drawn at a sane size (admin reports 345-347, the
// owner, 2026-12-28: Pod Retrieval's droid motivator was the Lucky Despot's
// 29 m engine, the player inside it; "weve seen this before. deal with it
// systematically"): each planet's and instance's use step objects and
// panels, the model the client draws each with (the bake's .objects.json),
// no bigger than 10 m, no smaller than 0.15 m, and used from outside it
// (quest_object_size_fault; swbfo_hub_audit --objects lists them all).
void test_quest_object_sizes() {
    // The rule itself.
    const ModelBounds engine{{-10.01, -15, -11.37}, {11.33, 14, 11.37}};  // the Lucky Despot's engine
    CHECK(quest_object_size_fault(engine, 3).starts_with("giant"));
    const double fit = quest_object_fit_scale(engine, 3);
    CHECK(fit < 1 && engine.largest() * fit <= quest_object_most && 10.01 * fit <= 3 - quest_object_body + 1e-9);
    const ModelBounds disk{{-0.04, 0, -0.04}, {0.04, 0.01, 0.04}};
    CHECK(quest_object_size_fault(disk, 3).starts_with("tiny"));
    CHECK(swbfo::test::near(disk.largest() * quest_object_fit_scale(disk, 3), quest_object_least));
    const ModelBounds hut{{-4.1, 0, -4.8}, {4.1, 7.9, 4.8}};
    CHECK(quest_object_size_fault(hut, 3).starts_with("used from inside it"));
    CHECK(quest_object_size_fault(hut, 5).empty() && swbfo::test::near(quest_object_fit_scale(hut, 5), 1));
    const ModelBounds crate{{-0.5, 0, -0.5}, {0.5, 1, 0.5}};
    CHECK(quest_object_size_fault(crate, 3).empty() && swbfo::test::near(quest_object_fit_scale(crate, 3), 1));

    // The game's.
    const std::filesystem::path hubs = repo_root() / "game" / "hubs";
    const GalaxyConfig galaxy = load_galaxy(hubs / "galaxy.ini");
    int measured = 0;
    bool motivator = false;
    const auto check_hub = [&](const std::string& where, const HubConfig& hub, const std::filesystem::path& bake,
                               const std::string& planet, const std::string& instance) {
        const LookModels models(bake);
        if (models.empty()) {
            std::printf("(%s: no %s.objects.json here: its quest objects unmeasured)\n", where.c_str(),
                        bake.filename().string().c_str());
            return;
        }
        std::map<std::filesystem::path, std::optional<ModelBounds>> bounds;
        for (const QuestObjectSpot& spot : quest_object_spots(hub, planet, instance)) {
            const std::filesystem::path model = models.model_for(spot.look);
            if (model.empty()) continue;  // (a hologram)
            auto it = bounds.find(model);
            if (it == bounds.end()) it = bounds.emplace(model, gltf_bounds(model)).first;
            CHECK(it->second.has_value());
            if (!it->second) continue;
            ++measured;
            const std::string fault = quest_object_size_fault(*it->second, spot.reach);
            if (!fault.empty()) {
                std::printf("FAIL %s: %s (%s), %s: %s\n", where.c_str(), spot.name.c_str(), spot.where.c_str(),
                            model.filename().string().c_str(), fault.c_str());
                ++swbfo::test::failures;
            }
            if (spot.name == "Droid Motivator" && spot.where.starts_with("legacy_2_pod_retrieval")) motivator = true;
        }
    };
    for (const PlanetConfig& planet : galaxy.planets) {
        const HubConfig hub = load_hub(planet.hub);
        check_hub(planet.name, hub, planet.bake, normalize_planet(hub.planet.empty() ? planet.name : hub.planet), "");
    }
    for (const InstanceConfig& instance : galaxy.instances) {
        check_hub(instance.id, load_hub(instance.hub), instance.bake, instance.stem(), instance.id);
    }
    std::printf("%d quest objects measured\n", measured);
    if (std::filesystem::exists(repo_root() / "game" / "imported_assets" / "terrain" / "tatooine.objects.json")) {
        CHECK(motivator);  // (Pod Retrieval's, drawn as a model and measured)
        CHECK(measured > 500);
    }
}

// Every Galaxies service terminal is the service it was in Galaxies (admin
// report 350, the owner, 2026-12-29: "why is this structure the bazaar?
// shouldnt it be the bank? or is it mos eisley thats wrong?"): the world
// snapshot's terminal_bazaar.iff a Galactic Bazaar, terminal_bank.iff a bank,
// terminal_mission_*.iff its kind's mission terminal, on every planet. Mos
// Eisley's four bazaar terminals round its bank building were the hub's bank;
// now they're the bazaar, and Mos Eisley and Mos Espa each have a bank
// terminal (Galaxies' model) at their bank building. swbfo_hub_audit
// --terminals lists them all.
void test_terminal_services() {
    // The rule.
    CHECK(galaxies_terminal_service("object/tangible/terminal/shared_terminal_bank.iff")->kind == "bank");
    CHECK(galaxies_terminal_service("object/tangible/terminal/terminal_bazaar.iff")->kind == "bazaar");
    const auto artisan = galaxies_terminal_service("object/tangible/terminal/shared_terminal_mission_artisan.iff");
    CHECK(artisan && artisan->section == "mission_terminal" && artisan->kind == "artisan");
    CHECK(galaxies_terminal_service("object/tangible/terminal/shared_terminal_space.iff")->optional);
    CHECK(!galaxies_terminal_service("object/tangible/terminal/shared_terminal_elevator.iff"));

    // A made-up town: a bank on a bazaar terminal is wrong; a bazaar entry
    // beside a pair serves both; a bank terminal with nothing on it is unserved.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "swbfo_terminal_services";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "town.objects.json")
        << "{\n  \"objects\": [\n"
           "    {\"template\": \"object/tangible/terminal/shared_terminal_bazaar.iff\", \"model\": \"t/b.gltf\", "
           "\"position\": [10, 5, 10], \"basis\": [1, 0, 0, 0, 1, 0, 0, 0, 1]},\n"
           "    {\"template\": \"object/tangible/terminal/shared_terminal_bazaar.iff\", \"model\": \"t/b.gltf\", "
           "\"position\": [30, 5, 30], \"basis\": [1, 0, 0, 0, 1, 0, 0, 0, 1]},\n"
           "    {\"template\": \"object/tangible/terminal/shared_terminal_bazaar.iff\", \"model\": \"t/b.gltf\", "
           "\"position\": [33, 5, 30], \"basis\": [1, 0, 0, 0, 1, 0, 0, 0, 1]},\n"
           "    {\"template\": \"object/tangible/terminal/shared_terminal_bank.iff\", \"model\": \"t/k.gltf\", "
           "\"position\": [-50, 5, 50], \"basis\": [1, 0, 0, 0, 1, 0, 0, 0, 1]}\n"
           "  ]\n}\n";
    HubConfig town;
    town.towns.push_back({});
    town.towns[0].name = "Town";
    town.towns[0].center = {0, 0, 0};
    town.towns[0].radius = 200;
    town.vendors = {{"Town Bank", "bank", {10, 0, 10}, 4, ""}, {"Galactic Bazaar", "bazaar", {30, 0, 30}, 3.5, ""}};
    const auto verdicts = [&](const HubConfig& hub) {
        std::map<TerminalCheck::Verdict, int> n;
        for (const TerminalCheck& c : check_terminal_services(hub, dir / "town")) {
            ++n[c.verdict];
            CHECK(c.town == "Town");
        }
        return n;
    };
    std::map<TerminalCheck::Verdict, int> n = verdicts(town);
    CHECK(n[TerminalCheck::Verdict::wrong] == 1 && n[TerminalCheck::Verdict::ok] == 1 &&
          n[TerminalCheck::Verdict::covered] == 1 && n[TerminalCheck::Verdict::unserved] == 1);
    town.vendors[0].kind = "bazaar";
    town.vendors.push_back({"Town Bank", "bank", {-50, 0, 50}, 4, ""});
    n = verdicts(town);
    CHECK(n[TerminalCheck::Verdict::ok] == 3 && n[TerminalCheck::Verdict::covered] == 1 &&
          n[TerminalCheck::Verdict::wrong] == 0 && n[TerminalCheck::Verdict::unserved] == 0);
    std::filesystem::remove_all(dir);

    // The game's: none wrong, none unserved in a town.
    const auto hubs = repo_root() / "game" / "hubs";
    const GalaxyConfig galaxy = load_galaxy(hubs / "galaxy.ini");
    size_t checked = 0;
    for (const PlanetConfig& planet : galaxy.planets) {
        const HubConfig hub = load_hub(planet.hub);
        const std::vector<TerminalCheck> checks = check_terminal_services(hub, planet.bake);
        if (checks.empty()) {
            std::printf("(%s: no snapshot made here: its terminals unchecked)\n", planet.name.c_str());
            continue;
        }
        for (const TerminalCheck& c : checks) {
            ++checked;
            const bool bad = c.verdict == TerminalCheck::Verdict::wrong ||
                             (c.verdict == TerminalCheck::Verdict::unserved && !c.service.optional && !c.town.empty());
            if (!bad) continue;
            std::printf("FAIL %s: %s at %.2f %.2f is a %s %s, the hub has %s (%s)\n", planet.name.c_str(),
                        c.template_name.c_str(), -c.position.x, c.position.z, c.service.section.c_str(),
                        c.service.kind.c_str(), c.placed_name.empty() ? "nothing" : c.placed_name.c_str(),
                        c.placed_kind.c_str());
            ++swbfo::test::failures;
        }
        if (planet.name == "Tatooine") {
            // Mos Eisley's and Mos Espa's bank buildings: the bazaar round them, a bank beside them.
            for (const auto& [town_name, building] : {std::pair{"Mos Eisley", Vec3{-3499.14, 5, -4944.29}},
                                                      std::pair{"Mos Espa", Vec3{2993.12, 5, 2336.85}}}) {
                int bazaars = 0, banks = 0;
                for (const TerminalCheck& c : checks) {
                    if (std::hypot(c.position.x - building.x, c.position.z - building.z) > 30) continue;
                    bazaars += c.service.kind == "bazaar" && c.verdict == TerminalCheck::Verdict::ok;
                }
                for (const net::Vendor& v : hub.vendors) {
                    if (v.kind == "bank" && std::hypot(v.position.x - building.x, v.position.z - building.z) < 10) ++banks;
                }
                CHECK(bazaars == 4 && banks == 1);
                if (bazaars != 4 || banks != 1) {
                    std::printf("%s's bank building: %d bazaar terminals served, %d banks beside it\n", town_name, bazaars, banks);
                }
            }
        }
    }
    std::printf("%zu Galaxies service terminals checked\n", checked);
    if (std::filesystem::exists(repo_root() / "game" / "imported_assets" / "terrain" / "tatooine.objects.json")) {
        CHECK(checked > 1000);
    }
}

int main() {
    try {
        test_terminal_services();
        test_worlds_in_bounds();
        test_darklighter_cave_closed(repo_root() / "game" / "imported_assets" / "terrain" / "tatooine");
        test_darklighter_tunnel_edge(repo_root() / "game" / "imported_assets" / "terrain" / "tatooine");
        test_wayfar_yard_edge(repo_root() / "game" / "imported_assets" / "terrain" / "tatooine");
        test_trade_outpost_pads(repo_root() / "game" / "imported_assets" / "terrain" / "dathomir");
        test_quest_object_sizes();
        test_port_range();
        test_starships_between_planets();
        test_rescue_beacon_starports();
        test_real_starports();
        test_seated_people_have_seats();
        test_instances();
        test_game_instances();
        test_corvette_crew();
        test_heroic("axkva_min", 6, "axk_done");
        test_heroic("exar_kun", 8, "ek_done");
        test_heroic("tusken_king", 11, "tk_done");
        test_heroic("ig88", 4, "ig_done");
        test_heroic("echo_base_imperial", 10, "eb_done");
        test_heroic("echo_base_rebel", 6, "eb_done");
        test_heroic("lsd", 10, "lsd_done");
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        return 1;
    }
    return swbfo::test::finish("galaxy_test");
}
