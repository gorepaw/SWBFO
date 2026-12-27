// Hubs: hub files, the queue at war terminals, battles launched with bots
// filling the teams, transfers there and back, and admission by ticket.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <thread>
#include <map>
#include <set>
#include <numbers>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>

#include "swbfo/core/bot.h"
#include "swbfo/core/client.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

void test_hub_file() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_hub_test";
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "items");
    std::filesystem::create_directories(dir / "loadouts");
    std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
    std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
    std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                   "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                   "[post]\nPosition = 50 0\nOwner = Rebellion\n";
    // The Rebellion first here, as on most of Battlefront's maps.
    std::ofstream(dir / "fields" / "swamp.ini") << "[battlefield]\nName = Swamp\n"
                                                   "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                   "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                   "[post]\nPosition = 50 0\nOwner = Rebellion\n";
    std::ofstream(dir / "fields" / "clones.ini") << "[battlefield]\nName = Arena\n"
                                                    "[team]\nName = Republic\nLoadout = ../loadouts/trooper.ini\n"
                                                    "[team]\nName = Separatists\nLoadout = ../loadouts/trooper.ini\n"
                                                    "[post]\nPosition = 0 0\nOwner = Republic\n"
                                                    "[post]\nPosition = 50 0\nOwner = Separatists\n";
    std::ofstream(dir / "hub.ini") << "[hub]\nName = Mos Eisley\nSides = rebellion , Empire\n"
                                      "Battlefield = fields/dunes.ini\nBattlefield = fields/swamp.ini\nTeamSize = 4\n"
                                      "QueueTime = 7\n\n[recruiter]\nName = War Terminal\nPosition = 3460 -4835\n"
                                      "Radius = 3\n";
    const HubConfig hub = load_hub(dir / "hub.ini");
    CHECK(hub.name == "Mos Eisley" && hub.team_size == 4 && hub.queue_time == 7);
    CHECK(hub.sides[0] == "rebellion" && hub.sides[1] == "Empire");
    CHECK(hub.battlefields.size() == 2 && hub.battlefields[0].field.name == "Dunes" && hub.battlefields[0].id == "dunes");
    // Each battlefield's teams for the sides, by name.
    CHECK(hub.battlefields[0].teams == (std::array<int, 2>{1, 0}));
    CHECK(hub.battlefields[1].id == "swamp" && hub.battlefields[1].teams == (std::array<int, 2>{0, 1}));
    CHECK(hub.recruiters.size() == 1 && hub.recruiters[0].name == "War Terminal" && hub.recruiters[0].radius == 3);
    CHECK(hub.recruiters[0].position == Vec3(-3460, 0, -4835));
    // Without Sides, the first battlefield's teams; a battlefield without a side's team is refused.
    std::ofstream(dir / "plain.ini") << "[hub]\nBattlefield = fields/swamp.ini\n[recruiter]\nPosition = 0 0\n";
    CHECK(load_hub(dir / "plain.ini").sides == (std::vector<std::string>{"Rebellion", "Empire"}));
    std::ofstream(dir / "mixed.ini") << "[hub]\nBattlefield = fields/swamp.ini\nBattlefield = fields/clones.ini\n"
                                        "[recruiter]\nPosition = 0 0\n";
    bool refused = false;
    try {
        load_hub(dir / "mixed.ini");
    } catch (const std::runtime_error&) {
        refused = true;
    }
    CHECK(refused);

    // Stage 13: a planet's other towns, each a file of its own (Town =), read
    // with the hub's: their [town], people and services the hub's.
    std::ofstream(dir / "far.ini") << "[town]\nName = Far Town\nCenter = 100 200\nRadius = 250\n"
                                      "CloningFacility = 110 190\nCloningFacility = 90 210\n"
                                      "[crowd]\nCount = 3\nArea = 100 200 40\nTemplate = object/mobile/shared_x.iff\n"
                                      "[service]\nName = Far Shuttleport\nType = travel\nPosition = 120 220\n"
                                      "[quartermaster]\nName = Far Town Quartermaster\nPosition = 105 205\n"
                                      "[zone]\nName = The Zone\nArea = 150 260 100 200\nNoVehicles = yes\n"
                                      "Hazard = max_energy * 0.9\nHazardName = Rot\nImmune = Shot\n";
    std::ofstream(dir / "towns.ini") << "[hub]\nName = Home\nSpawn = 10 20\nRadius = 500\nCloningFacility = 5 5\n"
                                        "Town = far.ini\nBattlefield = fields/dunes.ini\n"
                                        "[recruiter]\nPosition = 0 0\n"
                                        "[quartermaster]\nName = Imperial Quartermaster\nFaction = empire\nPosition = 1 1\n"
                                        "[quartermaster]\nName = Home Quartermaster\nPosition = 2 2\n"
                                        "[crowd]\nCount = 5\nArea = 10 20 30\nTemplate = object/mobile/shared_y.iff\n";
    const HubConfig towns = load_hub(dir / "towns.ini");
    CHECK(towns.towns.size() == 2 && towns.towns[0].name == "Home" && towns.towns[0].radius == 500);
    CHECK(towns.towns[0].center == Vec3(-10, 0, 20) && towns.towns[0].cloning.size() == 1);
    CHECK(towns.towns[1].name == "Far Town" && towns.towns[1].center == Vec3(-100, 0, 200) &&
          towns.towns[1].cloning.size() == 2 && towns.towns[1].radius == 250);
    CHECK(towns.crowds.size() == 2 && towns.crowd.count == 5 && towns.crowds[1].count == 3);
    CHECK(towns.vendors.size() == 1 && towns.vendors[0].kind == "travel" && towns.vendors[0].name == "Far Shuttleport");
    // Ids are the files' stems; a quartermaster without a Faction is its town's.
    CHECK(towns.towns[0].id == "towns" && towns.towns[1].id == "far");
    // T9: a town's [zone], its Galaxies box in game space (x negated).
    CHECK(towns.zones.size() == 1);
    if (towns.zones.size() == 1) {
        const MapZone& z = towns.zones[0];
        CHECK(z.name == "The Zone" && z.no_vehicles && z.hazard.size() == 1 && z.hazard_name == "Rot" && z.immune == "Shot");
        CHECK(z.min_x == -150 && z.max_x == -100 && z.min_z == 200 && z.max_z == 260);
        CHECK(z.contains({-120, 0, 230}) && !z.contains({120, 0, 230}));
    }
    CHECK(towns.quartermasters.size() == 3);
    if (towns.quartermasters.size() == 3) {
        CHECK(towns.quartermasters[0].town.empty() && towns.quartermasters[0].faction == "empire");
        CHECK(towns.quartermasters[1].town == "towns" && towns.quartermasters[1].town_name == "Home");
        CHECK(towns.quartermasters[2].town == "far" && towns.quartermasters[2].town_name == "Far Town");
    }
    std::filesystem::remove_all(dir);
}

// Every town of every planet has its city quartermaster, and every city
// blueprint is sold by one (docs/CRAFTING.md, City quartermasters).
void test_city_quartermasters() {
    auto root = std::filesystem::current_path();  // (the repo's, from below it too)
    while (!std::filesystem::exists(root / "game" / "hubs" / "galaxy.ini") && root.parent_path() != root) {
        root = root.parent_path();
    }
    const auto hubs = root / "game" / "hubs";
    std::map<std::string, int> sellers;  // town id -> its city quartermasters
    size_t town_count = 0;
    for (const char* file : {"mos_eisley.ini", "theed.ini", "coronet.ini", "dearic.ini", "narmle.ini",
                             "dantooine_imperial_outpost.ini", "lok_nyms_stronghold.ini", "yavin4_mining_outpost.ini",
                             "endor_research_outpost.ini", "dathomir_science_outpost.ini"}) {
        const HubConfig hub = load_hub(hubs / file);
        for (const HubTown& town : hub.towns) {
            CHECK(!town.id.empty() && !sellers.contains(town.id));
            sellers.try_emplace(town.id, 0);
            ++town_count;
        }
        for (const net::Quartermaster& qm : hub.quartermasters) {
            if (!qm.town.empty()) ++sellers[qm.town];
        }
    }
    CHECK(town_count == 44);
    for (const auto& [town, count] : sellers) {
        if (count != 1) std::printf("%s has %d city quartermasters\n", town.c_str(), count);
        CHECK(count == 1);
    }
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    std::map<std::string, int> stock;
    for (const ItemDef& def : catalog.all()) {
        if (def.town.empty()) continue;
        CHECK(sellers.contains(def.town));
        ++stock[def.town];
    }
    // Every town sells something.
    for (const auto& [town, count] : sellers) {
        if (!stock.contains(town)) std::printf("%s sells no blueprints\n", town.c_str());
        CHECK(stock.contains(town));
    }
}

// Bug report 272 (The Census: "make sure the locations we scout match up
// with the locations we clear"): a go_to step stands on the foes it's about.
//  - One a fight follows straight away (a kill, or a DropFrom collect), no
//    ambush and no area of its own (so its waypoint is the nearest of them):
//    a camp or lair of them within near_enough m; one indoors (a cave's or
//    bunker's, with a height) within indoor_reach m, its way in being the spot.
//  - A survey ("Survey ...", "Scout ...", "Inspect ...", "Count ..."; not one
//    from a vantage point, "... from the west hill"): a camp or lair within
//    near_enough m of one of the kinds the quest, or its chain (Next, or
//    quests requiring it, scouted_depth deep), fights later.
void test_scouted_spots_hold_their_foes() {
    constexpr double near_enough = 40;
    constexpr double indoor_reach = 250;
    constexpr int scouted_depth = 6;
    auto root = std::filesystem::current_path();
    while (!std::filesystem::exists(root / "game" / "hubs" / "galaxy.ini") && root.parent_path() != root) {
        root = root.parent_path();
    }
    const auto hubs = root / "game" / "hubs";
    const auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const auto specific = [&](const std::string& prey) {
        const std::string p = lower(prey);
        return !p.empty() && p != "any" && p != "creature" && p != "bandit" && !p.starts_with("lair");
    };
    const auto fights = [](const QuestStep& step) {
        return step.ambush.empty() && (step.kind == QuestStepKind::kill ||
                                       (step.kind == QuestStepKind::collect && !step.drop_from.empty()));
    };
    int checked = 0;
    const std::pair<const char*, const char*> planets[] = {
        {"mos_eisley.ini", "tatooine"},
        {"theed.ini", "naboo"},
        {"coronet.ini", "corellia"},
        {"dearic.ini", "talus"},
        {"narmle.ini", "rori"},
        {"dantooine_imperial_outpost.ini", "dantooine"},
        {"lok_nyms_stronghold.ini", "lok"},
        {"yavin4_mining_outpost.ini", "yavin4"},
        {"endor_research_outpost.ini", "endor"},
        {"dathomir_science_outpost.ini", "dathomir"}};
    for (const auto& [file, slug] : planets) {
        const HubConfig hub = load_hub(hubs / file);
        CHECK(hub.spawns.has_value());
        if (!hub.spawns) continue;
        const WorldSpawns& spawns = *hub.spawns;
        QuestBook book = hub.quests;
        book.set_planet(slug);
        const auto here = [&](const QuestDef& def, const QuestStep& step) {
            return book.here(step) && step.aboard.empty() &&
                   !(step.planet.empty() && !def.planet.empty() && def.planet != slug);
        };
        // The nearest camp or lair holding any of `prey` to `at`: how far, and
        // whether it's indoors.
        const auto nearest = [&](const std::set<std::string>& prey, Vec3 at) {
            std::pair<double, bool> best{1e9, false};
            const auto holds = [&](const std::string& id) {
                for (const CreatureArchetype& c : spawns.creatures) {
                    if (c.id != id) continue;
                    for (const std::string& p : prey) {
                        if (target_matches(p, {c.id, "", false})) return true;
                    }
                }
                for (const BanditArchetype& b : spawns.bandits) {
                    if (b.id != id) continue;
                    for (const std::string& p : prey) {
                        if (target_matches(p, {b.id, b.gang, true})) return true;
                    }
                }
                return false;
            };
            const auto consider = [&](Vec3 where, bool indoors) {
                const double d = std::hypot(where.x - at.x, where.z - at.z);
                if (d < best.first) best = {d, indoors};
            };
            for (const LairSpawn& lair : spawns.lairs) {
                if (holds(lair.type_id)) consider(lair.position, lair.height.has_value());
            }
            for (const CampSpawn& camp : spawns.camps) {
                if (std::any_of(camp.members.begin(), camp.members.end(), holds)) {
                    consider(camp.position, camp.height.has_value());
                }
            }
            return best;
        };
        const auto stands_on = [&](const std::pair<double, bool>& n) {
            return n.first <= near_enough || (n.second && n.first <= indoor_reach);
        };
        std::map<std::string, const QuestDef*> by_id;
        for (const QuestDef& def : book.quests()) by_id[def.id] = &def;
        const auto chain_after = [&](const QuestDef& def) {
            std::vector<const QuestDef*> out;
            for (const std::string& id : def.next) {
                if (const auto it = by_id.find(id); it != by_id.end()) out.push_back(it->second);
            }
            for (const QuestDef& other : book.quests()) {
                if (std::find(other.prerequisites.begin(), other.prerequisites.end(), def.id) !=
                    other.prerequisites.end()) {
                    out.push_back(&other);
                }
            }
            return out;
        };
        for (const QuestDef& def : book.quests()) {
            for (size_t s = 0; s < def.steps.size(); ++s) {
                const QuestStep& go = def.steps[s];
                if (go.kind != QuestStepKind::go_to || !go.where || !here(def, go)) continue;
                const std::string label = std::format("{} {} step {} ({:.0f} {:.0f})", slug, def.id, s + 1,
                                                      -go.where->x, go.where->z);
                // A fight straight after it, sent to the nearest of them.
                if (s + 1 < def.steps.size()) {
                    const QuestStep& next = def.steps[s + 1];
                    const std::string& prey = quest_step_prey(next);
                    if (fights(next) && specific(prey) && !next.where && here(def, next)) {
                        const auto n = nearest({prey}, *go.where);
                        ++checked;
                        if (!stands_on(n)) {
                            std::printf("  %s: the nearest %s is %.0f m away\n", label.c_str(), prey.c_str(),
                                        n.first);
                        }
                        CHECK(stands_on(n));
                    }
                }
                // A survey: of what the quest or its chain fights later.
                const std::string text = lower(go.text);
                const bool survey = (text.starts_with("survey") || text.starts_with("scout") ||
                                     text.starts_with("inspect") || text.starts_with("count")) &&
                                    text.find(" from ") == std::string::npos;
                if (!survey) continue;
                std::set<std::string> later;
                for (size_t t = s + 1; t < def.steps.size(); ++t) {
                    const QuestStep& step = def.steps[t];
                    if (fights(step) && specific(quest_step_prey(step)) && here(def, step)) {
                        later.insert(quest_step_prey(step));
                    }
                }
                std::set<std::string> seen{def.id};
                std::vector<const QuestDef*> wave = chain_after(def);
                for (int depth = 0; depth < scouted_depth && !wave.empty(); ++depth) {
                    std::vector<const QuestDef*> next_wave;
                    for (const QuestDef* q : wave) {
                        if (!seen.insert(q->id).second) continue;
                        for (const QuestStep& step : q->steps) {
                            if (fights(step) && specific(quest_step_prey(step)) && here(*q, step)) {
                                later.insert(quest_step_prey(step));
                            }
                        }
                        for (const QuestDef* after : chain_after(*q)) next_wave.push_back(after);
                    }
                    wave = std::move(next_wave);
                }
                if (later.empty()) continue;  // nothing fought after it: a look, not a census
                const auto n = nearest(later, *go.where);
                ++checked;
                if (!stands_on(n)) {
                    std::printf("  %s: a survey, the nearest of what's fought after it %.0f m away\n", label.c_str(),
                                n.first);
                }
                CHECK(stands_on(n));
            }
        }
    }
    std::printf("scouted spots: %d checked\n", checked);
    CHECK(checked >= 25);  // (31 when written: The Census's five, Tusken Recon's four, ...)
}

// In-memory links: battle servers on address 1 (the hub's), bots elsewhere.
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

// Its teams the other way round from the hub's sides (Empire, Rebellion).
Battlefield small_field() {
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.min_x = -100;
    field.max_x = 100;
    field.min_z = -60;
    field.max_z = 60;
    field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                   {.name = "Middle", .position = {0, 0, 0}},
                   {.name = "East", .position = {40, 0, 0}, .owner = 1}};
    field.tickets = 6;
    field.bleed = 0.5;
    field.warmup = 1;
    field.results = 2;
    return field;
}

void test_queue_battle_and_back() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig hub_config;
    hub_config.spawn = {0, 0, 0};
    GameServer hub_server(hub_link, world, hub_config);
    HubConfig config;
    config.name = "Test Hub";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Empire", "Rebellion"};
    config.battlefields = {{"test_field", small_field(), teams_for_sides(small_field(), std::array<std::string, 2>{"Empire", "Rebellion"})}};
    config.team_size = 2;
    config.queue_time = 2;
    config.return_delay = 2;
    Hub hub(hub_server, 1, world, config, network);
    // The battle is fought in a world of its own: ground 10 m up. The
    // server's and the clients' are loaded separately, as they would be.
    Heightfield battle_ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 10.0f)};
    int worlds_loaded = 0;
    hub.load_battle_world = [&](const Battlefield& field) -> std::shared_ptr<const World> {
        ++worlds_loaded;
        return field.name == "Test Field" ? std::make_shared<World>(battle_ground) : nullptr;
    };
    int battles_started = 0;
    std::string next_battle;
    hub.log = [&](const std::string& line) { battles_started += line.find(": port ") != std::string::npos; };

    // Two players, driven by bots: one queues for each side.
    const auto find = [&](const std::string& name) -> std::optional<Battlefield> {
        return name == "test_field" ? std::optional(small_field()) : std::nullopt;
    };
    int client_worlds = 0;
    const auto find_world = [&](const Battlefield&) -> std::shared_ptr<const World> {
        ++client_worlds;
        return std::make_shared<World>(battle_ground);
    };
    net::LoopbackLink alice_link{links, {10, 1}};
    net::LoopbackLink bob_link{links, {11, 1}};
    ClientSession alice(alice_link, world, ClientConfig{.server = {1, 1}, .name = "alice"}, find, find_world);
    ClientSession bob(bob_link, world, ClientConfig{.server = {1, 1}, .name = "bob"}, find, find_world);
    struct Player {
        ClientSession& session;
        int team;
        std::unique_ptr<Bot> bot;
        int generation = -1;
        bool queued = false, fought = false, left = false;
        double battle_height = -1;  // where it stood in the battle
        std::string notice;
        double next_since = -1;     // when it got into the next battle
        size_t next_alive = 0;      // the most others it saw alive there
    };
    Player players[] = {{alice, 0, nullptr}, {bob, 1, nullptr}};

    // A stranger without a ticket can't get into a battle.
    net::LoopbackLink stranger_link{links, {12, 1}};
    std::optional<GameClient> stranger;
    // The first battle's result, as it ended. The second's two drafted bots
    // fight on after the players leave, until the hub closes it 30 s later;
    // now and then (which bots the hub drafts is random) they win it first,
    // and its result, theirs alone, is the hub's last.
    std::optional<MatchResult> first_result;

    double now = 0;
    for (; now < 400; now += 1.0 / 60) {
        // (A battle set up in the background: this clock waits for it, so how
        // long it takes here doesn't move the battles.)
        while (hub.loading()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        for (Player& p : players) {
            if (p.generation != p.session.generation()) {
                p.generation = p.session.generation();
                p.bot = std::make_unique<Bot>(uint64_t(p.team + 7));
                p.bot->set_queue_team(p.team);
            }
            if (!p.left || p.session.client().match()) {  // (back, they stay: no queueing again)
                p.bot->update(p.session.client(), p.session.world(), now);
            }
            p.session.update(now);
            const GameClient& client = p.session.client();
            p.queued |= client.player_status().queue == net::PlayerStatus::queued;
            if (!client.player_status().battlefield.empty()) {
                next_battle = client.player_status().battlefield;
            }
            p.fought |= client.match().has_value() && client.self().kills + client.self().deaths > 0;
            if (client.match() && client.self().life == Life::alive && client.self().state.grounded) {
                p.battle_height = client.self().state.position.y;  // on the ground (bots hop when stuck)
            }
            if (!client.player_status().notice.empty()) {
                p.notice = client.player_status().notice;
            }
            // At the end they go straight on to the next battle; in it,
            // Leave Match takes them back to the hub.
            if (p.session.generation() == 2 && client.match() && client.status() == GameClient::Status::connected &&
                p.next_since < 0) {
                p.next_since = now;
            }
            if (p.session.generation() == 2 && client.match()) {
                size_t alive = 0;
                for (const auto& r : client.remotes()) alive += r.life == Life::alive;
                p.next_alive = std::max(p.next_alive, alive);
            }
            if (p.session.generation() == 2 && client.match() && client.status() == GameClient::Status::connected &&
                !p.left && now - p.next_since > 15) {
                p.left = true;
                p.session.client().service(net::ServiceRequest::leave_match, "", 0, 0);
            }
        }
        hub_server.update(now);
        hub.update(now);
        if (!first_result && !hub.telemetry().empty() && hub.last_result()) {
            first_result = hub.last_result();
        }
        if (!stranger && hub.battle_count() == 1) {
            stranger.emplace(stranger_link, world, ClientConfig{.server = {1, 100}, .name = "stranger"});
        }
        if (stranger) {
            stranger->update(now);
        }
        if (!alice.client().match() && !bob.client().match() && !players[0].notice.empty() &&
            !players[1].notice.empty() && hub.battle_count() == 0) {
            break;
        }
    }
    std::printf("hub: back after %.0f s; alice: \"%s\", bob: \"%s\"\n", now, players[0].notice.c_str(),
                players[1].notice.c_str());
    // Both queued, went to the same battle, fought, went on to the next
    // together, left it and came back to the hub.
    CHECK(players[0].queued && players[1].queued && battles_started == 2 && next_battle == "Test Field (Conquest)");
    CHECK(players[0].left && players[1].left);
    // In the battles' world, on the server (loaded once) and the clients; back
    // at the hub, in its own.
    CHECK(worlds_loaded == 1 && client_worlds == 4);
    CHECK(std::abs(players[0].battle_height - 10) < 0.01 && std::abs(players[1].battle_height - 10) < 0.01);
    CHECK(&alice.world() == &world && std::abs(alice.client().self().state.position.y) < 0.01);
    CHECK(alice.generation() == 3 && bob.generation() == 3 && alice.error().empty());
    CHECK(players[0].fought && players[1].fought);
    // In the next battle too, the bots come and fight (each sees the other
    // player and the two bots).
    std::printf("hub: in the next battle, alice saw %zu alive, bob %zu\n", players[0].next_alive, players[1].next_alive);
    CHECK(players[0].next_alive >= 3 && players[1].next_alive >= 3);
    CHECK(alice.client().status() == GameClient::Status::connected && !alice.client().match());
    CHECK(alice.client().recruiters().size() == 1 && alice.client().factions()[1] == "Rebellion");
    // Two players and two bots, on their chosen sides (alice the Empire, the
    // battlefield's second team); each greeted with the outcome.
    CHECK(first_result && first_result->players.size() == 4);
    for (const PlayerResult& player : first_result ? first_result->players : std::vector<PlayerResult>{}) {
        if (player.name == "alice" || player.name == "bob") {
            CHECK(player.team == (player.name == "alice" ? 1 : 0));
        }
    }
    CHECK(players[0].notice.find("at Test Field") != std::string::npos);
    CHECK(players[1].notice.find("at Test Field") != std::string::npos);
    CHECK(hub.battle_count() == 0 && stranger && stranger->status() == GameClient::Status::refused);
    // Stage 11: the battle's telemetry: where and how it was fought, who won,
    // the two players (not bots) and the two bots. A second entry only if the
    // bots finished the second battle by themselves (above): no players in it.
    const std::vector<MatchTelemetry>& logged = hub.telemetry();
    CHECK(logged.size() == 1 || (logged.size() == 2 && logged[1].player_count() == 0 && logged[1].bot_count() == 2));
    if (!hub.telemetry().empty() && first_result) {
        const MatchTelemetry& t = hub.telemetry().front();
        CHECK(t.battlefield == "test_field" && t.map == "Test Field" && t.mode == "conquest" && t.era == "gcw");
        CHECK(!t.space && t.teams[0] == first_result->teams[0] && t.winner == first_result->winner);
        CHECK(t.player_count() == 2 && t.bot_count() == 2 && t.duration > 0);
    }
}

// A player queueing while a battle of their queue goes on joins it, in a
// bot's place on their side: the battle keeps its soldiers a side.
void test_late_player_takes_a_bots_place() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig hub_config;
    hub_config.spawn = {0, 0, 0};
    GameServer hub_server(hub_link, world, hub_config);
    HubConfig config;
    config.name = "Test Hub";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Empire", "Rebellion"};
    config.battlefields = {{"test_field", small_field(), teams_for_sides(small_field(), std::array<std::string, 2>{"Empire", "Rebellion"})}};
    config.team_size = 2;
    config.queue_time = 2;
    config.return_delay = 2;
    Hub hub(hub_server, 1, world, config, network);
    Heightfield battle_ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 10.0f)};
    hub.load_battle_world = [&](const Battlefield&) -> std::shared_ptr<const World> {
        return std::make_shared<World>(battle_ground);
    };
    int battles_started = 0;
    bool replaced = false;
    hub.log = [&](const std::string& line) {
        battles_started += line.find(": port ") != std::string::npos;
        replaced |= line.find("bob takes a bot's place") != std::string::npos;
    };
    const auto find = [&](const std::string& name) -> std::optional<Battlefield> {
        return name == "test_field" ? std::optional(small_field()) : std::nullopt;
    };
    const auto find_world = [&](const Battlefield&) -> std::shared_ptr<const World> {
        return std::make_shared<World>(battle_ground);
    };
    net::LoopbackLink alice_link{links, {10, 1}};
    net::LoopbackLink bob_link{links, {11, 1}};
    ClientSession alice(alice_link, world, ClientConfig{.server = {1, 1}, .name = "alice"}, find, find_world);
    ClientSession bob(bob_link, world, ClientConfig{.server = {1, 1}, .name = "bob"}, find, find_world);
    // Both for the Empire; bob only once alice's battle (her and three bots) is on.
    Bot alice_bot(7), bob_bot(8);
    alice_bot.set_queue_team(0);
    bob_bot.set_queue_team(0);
    Bot* alice_driver = &alice_bot;
    int alice_generation = alice.generation();
    double bob_in = -1;
    size_t bob_saw = 0;
    for (double now = 0; now < 200; now += 1.0 / 60) {
        if (alice.generation() != alice_generation) {
            alice_generation = alice.generation();
            alice_driver = nullptr;  // in the battle: she stands still
        }
        if (alice_driver != nullptr) alice_driver->update(alice.client(), alice.world(), now);
        alice.update(now);
        if (alice.client().match()) {
            if (bob.generation() == 0) bob_bot.update(bob.client(), bob.world(), now);
            bob.update(now);
        }
        if (bob.client().match() && bob.client().status() == GameClient::Status::connected) {
            if (bob_in < 0) bob_in = now;
            if (now - bob_in > 3) {
                bob_saw = bob.client().remotes().size();
                break;
            }
        }
        hub_server.update(now);
        hub.update(now);
    }
    std::printf("hub: bob joined alice's battle at %.0f s, saw %zu others; battles started %d\n", bob_in, bob_saw,
                battles_started);
    CHECK(bob_in > 0 && battles_started == 1 && hub.battle_count() == 1);
    // Four a battle (two a side): alice, bob and the two Rebel bots. The
    // Empire's bot made way.
    CHECK(replaced && bob_saw == 3);
}

// A hub's people: parsed from its file, made by the hub's server, walking
// (the crowd wanders, a guard walks his route, a drinker sits), and seen by
// a player with their looks.
void test_people() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_hub_people_test";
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
    std::ofstream(dir / "hub.ini") << "[hub]\nBattlefield = fields/dunes.ini\n[recruiter]\nPosition = 0 20\n"
                                      "[npc]\nName = Guard\nTemplate = object/mobile/shared_guard.iff\n"
                                      "Position = 10 10\nRoute = 10 10; -10 10\nRadius = 1.7\n"
                                      "[npc]\nName = Drinker\nTemplate = object/mobile/shared_commoner.iff\n"
                                      "Position = 0 -10\nYaw = 90\nPose = sit\n"
                                      "[npc]\nName = Body\nTemplate = object/mobile/shared_commoner.iff\n"
                                      "Position = 5 -10\nPose = dead\n"
                                      "[crowd]\nCount = 6\nArea = 0 0 30\nTemplate = object/mobile/shared_commoner.iff\n"
                                      "Template = object/mobile/shared_twilek.iff\n";
    const HubConfig config = load_hub(dir / "hub.ini");
    std::filesystem::remove_all(dir);
    CHECK(config.looks.size() == 3 && config.looks[0] == "object/mobile/shared_guard.iff");
    CHECK(config.people.size() == 3 && config.people[0].route.size() == 2 && config.people[0].route[1] == Vec3(10, 0, 10));
    CHECK(config.people[1].pose == 1 && config.people[1].look == 1);
    CHECK(config.people[2].pose == hub_pose_dead && config.people[2].look == 1);
    CHECK(config.people[0].radius == 1.7 && config.people[1].radius == 0);  // a creature's body; a person's
    // Galaxies' yaw 90 faces its +X, the game's -X: a game yaw of pi/2.
    CHECK(std::abs(config.people[1].yaw - std::numbers::pi / 2) < 1e-9);
    CHECK(config.crowd.count == 6 && config.crowd.looks == (std::vector<int>{1, 2}) && config.crowd.radius == 30);

    Heightfield ground{201, 1.0, -100, -100, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    GameServer server(hub_link, world, server_config);
    Hub hub(server, 1, world, config, network);
    hub.update(0);
    CHECK(hub.people_count() == 9 && server.npcs().size() == 9);

    net::LoopbackLink player_link{links, {10, 1}};
    GameClient player(player_link, world, ClientConfig{.server = {1, 1}, .name = "visitor"});
    std::map<uint32_t, Vec3> first;
    double now = 0;
    for (; now < 40; now += 1.0 / 30) {
        player.update(now);
        server.update(now);
        hub.update(now);
        if (first.empty() && now > 0.5) {
            for (const uint32_t id : server.npcs()) {
                first[id] = server.state_of(id)->position;
            }
        }
    }
    // The crowd and the guard got somewhere; the drinker sat where he was, the body lay.
    int moved = 0;
    for (const auto& [id, at] : first) {
        Vec3 d = server.state_of(id)->position - at;
        d.y = 0;
        moved += d.length() > 2;
    }
    std::printf("hub people: %d of %zu moved in 40 s\n", moved, first.size());
    CHECK(moved >= 5);
    // The player sees them, and how they look.
    CHECK(player.looks().size() == 3 && player.looks()[2] == "object/mobile/shared_twilek.iff");
    int seen = 0, sitting = 0, dead = 0, varied = 0;
    for (const auto& remote : player.remotes()) {
        seen += remote.look > 0;
        sitting += remote.pose == 1;
        dead += remote.pose == hub_pose_dead;
        varied += remote.colors != 0;
    }
    CHECK(seen == 9 && sitting == 1 && dead == 1);
    CHECK(varied == 6);  // the crowd, each in colors of their own; the set pieces in their looks'
}

// A town walker that gets nowhere (bug report 151: a Twi'lek in Anchorhead
// climbing at a step her routes kept leading her back to) remembers the spot
// just past where it stuck, takes routes that keep off it, and after a few
// times in a row gives up rather than trying for ever.
void test_walker_blocks() {
    WalkerBlocks blocks;
    const Vec3 at{0, 2, 0};
    // Nothing remembered: every route goes.
    CHECK(blocks.avoids(at, {{10, 0, 0}}) && !blocks.gave_up());
    // Stuck at the origin making for (5, 0): the spot is a meter on, at (1, 0).
    CHECK(!blocks.stuck(at, {5, 7, 0}));
    CHECK(blocks.spots.size() == 1 && near(blocks.spots[0].x, 1.0) && near(blocks.spots[0].z, 0.0));
    // The same way again, or past the spot further on, doesn't go; back the
    // other way, or off to the side, does (across the ground: heights aside).
    CHECK(!blocks.avoids(at, {{5, 0, 0}}));
    CHECK(!blocks.avoids(at, {{5, 0, 0.5}}));
    CHECK(!blocks.avoids(at, {{-3, 0, 0}, {-3, 0, 3}, {1, 0, 3}, {1, 0, -3}}));  // round and back over it
    CHECK(blocks.avoids(at, {{-5, 0, 0}}));
    CHECK(blocks.avoids(at, {{0, 0, 5}, {5, 0, 5}}));
    CHECK(blocks.avoids(at, {{1, 0, 1}}));  // 45 degrees off: passes 0.71 m from it
    // Nor from somewhere else, ending by it.
    CHECK(!blocks.avoids({-4, 0, 0}, {{1, 0, 0.3}}));
    // Getting there between times isn't stuck in a row; three in a row gives up.
    blocks.got_there();
    CHECK(blocks.in_a_row == 0 && blocks.spots.size() == 1);
    CHECK(!blocks.stuck({0, 0, 10}, {0, 0, 20}));
    CHECK(!blocks.boxed_in());
    CHECK(blocks.stuck({0, 0, 10}, {0, 0, 0}) && blocks.gave_up());
    // Only the newest few spots are kept.
    for (int i = 0; i < 10; ++i) blocks.stuck({double(i) * 10, 0, 50}, {double(i) * 10, 0, 60});
    CHECK(blocks.spots.size() == WalkerBlocks::kept);
    CHECK(near(blocks.spots.back().x, 90.0) && near(blocks.spots.back().z, 51.0));
    CHECK(blocks.avoids(at, {{5, 0, 0}}));  // the first spot's forgotten
    // Making for where it stands already: the spot is where it stands.
    WalkerBlocks still;
    still.stuck({3, 0, 3}, {3, 1, 3});
    CHECK(still.spots.size() == 1 && near(still.spots[0].x, 3.0) && near(still.spots[0].z, 3.0));
}

} // namespace

// A creature's body (add_npc's radius) keeps it further from a wall than a
// person's: both walk east into a wall at x = 10.
void test_creature_body() {
    Heightfield ground{201, 1.0, -100, -100, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MapCollision wall;
    const Vec3 lo{10, 0, -20}, hi{12, 3, 20};
    const auto corner = [&](int i) { return Vec3{i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z}; };
    const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (const auto& f : faces) {
        wall.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1])});
        wall.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2])});
    }
    world.add_map_collision(wall);
    net::LoopbackHub links;
    net::LoopbackLink link{links, {1, 1}};
    ServerConfig config;
    config.npc_sim_radius = 0;  // simulated with no player near (Stage 13 freezes them otherwise)
    GameServer server(link, world, config);
    const uint32_t person = server.add_npc("Citizen", {0, 0, -5}, 0, 1);
    const uint32_t bantha = server.add_npc("Bantha", {0, 0, 5}, 0, 2, 0, 0, 1.7);
    MoveInput east;
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);
    server.steer_npc(person, east);
    server.steer_npc(bantha, east);
    for (double now = 0; now < 10; now += 1.0 / 30) {
        server.update(now);
    }
    const double person_x = server.state_of(person)->position.x, bantha_x = server.state_of(bantha)->position.x;
    std::printf("against the wall: a person at x %.2f, a bantha at %.2f\n", person_x, bantha_x);
    CHECK(person_x > 9.5 && person_x < 10);
    CHECK(std::abs(bantha_x - (10 - 1.7)) < 0.01);
}

void test_wookiee_profile_in_battle() {
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 200.0, -100, -100, flat);
    const World world(ground);

    MemoryCharacterStore store;
    store.create_character(
        {0, "Chewbacca", {0, 0, 0}, 0, "wookiee", "male", "Mos Eisley", R"({"height":1.0})"});

    Battlefield field;
    field.name = "Dunes";
    field.min_x = field.min_z = -90;
    field.max_x = field.max_z = 90;
    Team reb{"Rebellion"}, imp{"Empire"};
    Loadout l;
    l.name = "Trooper";
    reb.loadouts = {l};
    imp.loadouts = {l};
    field.teams = {reb, imp};
    field.posts = {{"North", {0, 0, -20}, 5, 0, true}, {"South", {0, 0, 20}, 5, 1, true}};

    HubConfig hub_cfg;
    hub_cfg.name = "Mos Eisley";
    hub_cfg.sides = {"Rebellion", "Empire"};
    hub_cfg.battlefields = {{"dunes", field, {0, 1}}};
    hub_cfg.recruiters = {{"Terminal", {0, 0, 0}, 10}};
    hub_cfg.team_size = 1;
    hub_cfg.queue_time = 0.05;
    hub_cfg.return_delay = 0.1;

    struct LoopNet : HubNetwork {
        net::LoopbackHub hub;
        uint16_t next_port = 100;
        std::unique_ptr<net::Link> open_server(uint16_t& port) override {
            port = next_port++;
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{1, port});
        }
        std::unique_ptr<net::Link> open_client() override {
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{2, next_port++});
        }
        net::Endpoint local(uint16_t port) const override { return {1, port}; }
    } net;

    uint16_t hub_port = 0;
    auto hub_link = net.open_server(hub_port);
    GameServer hub_server(*hub_link, world, ServerConfig{}, &store);
    Hub hub(hub_server, hub_port, world, hub_cfg, net);
    hub.load_battle_world = [](const Battlefield&) { return std::shared_ptr<const World>{}; };

    auto client_link = net.open_client();
    ClientSession session(*client_link, world, ClientConfig{.server = {1, hub_port}, .name = "Chewbacca"},
                          [&](const std::string&) { return field; });
    bool queued = false;
    bool saw_wookiee_in_battle = false;
    double now = 0;
    // (A millisecond of real time a tick: the hub loads the battle's world on
    // another thread, and a busy machine shouldn't leave it unfinished.)
    for (; now < 5.0; now += 1.0 / 60) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        session.update(now);
        hub_server.update(now);
        hub.update(now);
        if (session.generation() == 0 && session.client().spawned() && !queued) {
            session.client().queue(0);
            queued = true;
        }
        if (session.generation() == 1 && session.client().match() && session.client().spawned()) {
            const auto& c = session.client();
            if (c.self().species == uint8_t(Species::wookiee) && c.self().appearance == R"({"height":1.0})" &&
                c.character_stats().max_health > 100.0) {
                saw_wookiee_in_battle = true;
                break;
            }
        }
    }
    CHECK(saw_wookiee_in_battle);
}

// An admin (here: no accounts, so everyone) sees the hub's battlefields at a
// terminal and picks where the next battle is fought.
void test_admin_picks_battlefield() {
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 200.0, -100, -100, flat);
    const World world(ground);
    MemoryCharacterStore store;

    Battlefield field;
    field.name = "Dunes";
    field.min_x = field.min_z = -90;
    field.max_x = field.max_z = 90;
    Team reb{"Rebellion"}, imp{"Empire"};
    Loadout l;
    l.name = "Trooper";
    reb.loadouts = {l};
    imp.loadouts = {l};
    field.teams = {reb, imp};
    field.posts = {{"North", {0, 0, -20}, 5, 0, true}, {"South", {0, 0, 20}, 5, 1, true}};
    Battlefield canyon = field;
    canyon.name = "Canyon";

    HubConfig hub_cfg;
    hub_cfg.name = "Mos Eisley";
    hub_cfg.sides = {"Rebellion", "Empire"};
    hub_cfg.battlefields = {{"dunes", field, {0, 1}}, {"canyon", canyon, {0, 1}}};
    hub_cfg.recruiters = {{"Terminal", {0, 0, 0}, 10}};
    hub_cfg.team_size = 1;
    hub_cfg.queue_time = 0.5;
    hub_cfg.return_delay = 0.1;

    struct LoopNet : HubNetwork {
        net::LoopbackHub hub;
        uint16_t next_port = 100;
        std::unique_ptr<net::Link> open_server(uint16_t& port) override {
            port = next_port++;
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{1, port});
        }
        std::unique_ptr<net::Link> open_client() override {
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{2, next_port++});
        }
        net::Endpoint local(uint16_t port) const override { return {1, port}; }
    } net;

    // Every pick, many times over: the hub's own choice would land on Dunes
    // about half of them.
    for (const char* wanted : {"dunes", "canyon", "dunes", "canyon"}) {
        uint16_t hub_port = 0;
        auto hub_link = net.open_server(hub_port);
        GameServer hub_server(*hub_link, world, ServerConfig{}, &store);
        Hub hub(hub_server, hub_port, world, hub_cfg, net);
        hub.load_battle_world = [](const Battlefield&) { return std::shared_ptr<const World>{}; };
        auto client_link = net.open_client();
        std::string sent_to;
        ClientSession session(*client_link, world, ClientConfig{.server = {1, hub_port}, .name = "Admin"},
                              [&](const std::string& id) {
                                  sent_to = id;
                                  return id.starts_with("canyon") ? canyon : field;
                              });
        bool queued = false;
        for (double now = 0; now < 5.0 && sent_to.empty(); now += 1.0 / 60) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            session.update(now);
            hub_server.update(now);
            hub.update(now);
            if (session.generation() == 0 && session.client().spawned() && !queued) {
                const auto& battles = session.client().battles();
                CHECK(battles.size() == 2 && battles[1].id == "canyon" && battles[1].name == "Canyon" &&
                      !battles[1].space && battles[1].sides == 0);
                session.client().queue(0, uint8_t(GameMode::conquest), wanted);
                queued = true;
            }
        }
        CHECK(sent_to.starts_with(wanted));
    }
}

void test_stage4_hub_loop() {
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 200.0, -100, -100, flat);
    const World world(ground);

    const auto cat_path = std::filesystem::temp_directory_path() / "swbfo_stage4_hub_catalog.ini";
    {
        std::ofstream out(cat_path);
        out << "[item]\nId = wp_rifle_e11\nName = E-11\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 100\nModel = weapons/wp_carbine_e11/wp_carbine_e11.gltf\n"
            << "[item]\nId = wp_pistol_dh17\nName = DH-17\nKind = weapon\nArchetype = pistol\nSlot = sidearm\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 80\nModel = weapons/wp_pistol_d18/wp_pistol_d18.gltf\n"
            << "[item]\nId = wp_grenade_c22\nName = C-22\nKind = weapon\nArchetype = grenade\nSlot = secondary\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 60\nModel = weapons/wp_grenade_c22/wp_grenade_c22.gltf\n"
            << "[item]\nId = wp_rifle_t21\nName = T-21\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\n"
            << "Faction = empire\nCostFactionPoints = 0\nCostCredits = 200\nDamageMult = 1.25\n"
            << "Model = weapons/wp_rifle_t21/wp_rifle_t21.gltf\n"
            << "[item]\nId = psg_mark1\nName = PSG Mk I\nKind = deflector_shield\nSlot = deflector_shield\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 100\nModifier = mitigation_laser + 0.08\n"
            << "[item]\nId = cloth_jacket_rebel\nName = Jacket\nKind = clothing\nSlot = chest\nFaction = neutral\n"
            << "[item]\nId = cloth_imp_uniform\nName = Imperial Officer Jacket\nKind = clothing\nSlot = chest\n"
            << "Faction = empire\nCostFactionPoints = 50\nCostCredits = 0\nModel = clothing/imp_uniform_{g}.gltf\n"
            << "[item]\nId = cloth_pants_cargo\nName = Pants\nKind = clothing\nSlot = leggings\nFaction = neutral\n"
            << "[item]\nId = cloth_boots_leather\nName = Boots\nKind = clothing\nSlot = boots\nFaction = neutral\n"
            // The starter kit's standard rounds (bug report 189): without them its guns don't fire.
            << "[item]\nId = ammo_tibanna_standard\nName = Standard Tibanna Cell\nKind = ammo\nAmmoClass = standard\n"
            << "AmmoBatch = 100\nSlot = ammo_standard\nFaction = neutral\nCostFactionPoints = 0\nCostCredits = 25\n"
            // What a city blueprint teaches is a crafter's, not a gear vendor's (docs/CRAFTING.md).
            << "[blueprint]\nTown = mos_eisley\nItems = wp_pistol_dh17\n";
    }
    ItemCatalog catalog;
    catalog.load(cat_path);
    std::filesystem::remove(cat_path);

    MemoryCharacterStore store;
    const auto hero = store.create_character({0, "Luke", {0, 0, 0}, 0, "human", "male"});
    ensure_starter_kit(store, hero.id);
    // Grant a Fine T-21 directly as well as testing quartermaster buy.
    const auto hq_t21 = store.grant_item({0, hero.id, "wp_rifle_t21", ItemGrade::fine, "", "{}"});

    Battlefield field;
    field.name = "Dunes";
    field.min_x = field.min_z = -90;
    field.max_x = field.max_z = 90;
    Team reb{"Rebellion"}, imp{"Empire"};
    Loadout stock;
    stock.name = "Stock";
    reb.loadouts = {stock};
    imp.loadouts = {stock};
    field.teams = {reb, imp};
    field.posts = {{"North", {0, 0, -20}, 5, 0, true}, {"South", {0, 0, 20}, 5, 1, true}};
    field.tickets = 4;
    field.warmup = 0.2;
    field.results = 0.2;

    HubConfig hub_cfg;
    hub_cfg.name = "Mos Eisley";
    hub_cfg.sides = {"Rebellion", "Empire"};
    hub_cfg.battlefields = {{"dunes", field, {0, 1}}};
    hub_cfg.recruiters = {{"Terminal", {0, 0, 0}, 10}};
    hub_cfg.quartermasters = {{"Imperial QM", "empire", {0, 0, 0}, 10}};
    hub_cfg.vendors = {{"Mos Eisley Gear", "gear_vendor", {0, 0, 0}, 10, ""}};
    hub_cfg.range_targets = {{"Range Dummy", {0, 0, -15}, {0, 0, -15}, 0, 100, 0.0, 0.5}};
    hub_cfg.team_size = 1;
    hub_cfg.queue_time = 0.05;
    hub_cfg.return_delay = 0.1;

    struct LoopNet : HubNetwork {
        net::LoopbackHub hub;
        uint16_t next_port = 100;
        std::unique_ptr<net::Link> open_server(uint16_t& port) override {
            port = next_port++;
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{1, port});
        }
        std::unique_ptr<net::Link> open_client() override {
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{2, next_port++});
        }
        net::Endpoint local(uint16_t port) const override { return {1, port}; }
    } net;

    uint16_t hub_port = 0;
    auto hub_link = net.open_server(hub_port);
    ServerConfig hub_scfg;
    hub_scfg.catalog = &catalog;
    GameServer hub_server(*hub_link, world, hub_scfg, &store);
    Hub hub(hub_server, hub_port, world, hub_cfg, net);
    hub.load_battle_world = [](const Battlefield&) { return std::shared_ptr<const World>{}; };

    auto client_link = net.open_client();
    ClientSession session(*client_link, world, ClientConfig{.server = {1, hub_port}, .name = "Luke"},
                          [&](const std::string&) { return field; });

    double now = 0;
    auto step_for = [&](double secs) {
        for (double end = now + secs; now < end; now += 1.0 / 60) {
            session.update(now);
            hub_server.update(now);
            hub.update(now);
        }
    };

    step_for(0.25);
    CHECK(session.client().spawned());
    CHECK(session.client().items().size() >= 8);
    CHECK(session.client().quartermasters().size() == 1);
    CHECK(session.client().targets().size() == 1);

    // Shoot the range target until it's knocked down, then verify it respawns.
    const double start_hp = session.client().targets()[0].health;
    session.client().set_input({.yaw = 0, .pitch = 0.0, .fire = true});
    step_for(0.6);
    session.client().set_input({});
    CHECK(session.client().targets()[0].health < start_hp || !session.client().targets()[0].alive);

    // The quartermaster sells its faction's equipment for Faction Points; the Gear Vendor, gear for Credits.
    const size_t before_buy = session.client().items().size();
    session.client().buy_item("cloth_imp_uniform", true);
    step_for(0.35);
    CHECK(session.client().items().size() == before_buy + 1);
    CHECK(session.client().player_status().faction_points == 50);
    // A weapon that isn't a basic is a crafter's (from a city blueprint), not the vendor's.
    session.client().buy_item("wp_pistol_dh17", false);
    step_for(0.35);
    CHECK(session.client().items().size() == before_buy + 1);
    session.client().buy_item("wp_rifle_t21", false);
    step_for(0.35);
    CHECK(session.client().items().size() == before_buy + 2);
    CHECK(session.client().player_status().credits == 300);

    // Save Loadout 1 with the Fine T-21 and switch to it in the hub (takes 3s).
    CharacterLoadout lo1;
    lo1.slot_index = 1;
    lo1.name = "Heavy";
    lo1.primary_id = hq_t21.id;
    session.client().save_loadout(lo1);
    step_for(0.35);
    // Every slot is there, each at its own place: the unsaved ones empty.
    CHECK(session.client().char_loadouts().size() == size_t(max_character_loadouts));
    CHECK(session.client().char_loadouts()[1].name == "Heavy");
    // A blank slot first given a gun takes the starter kit's standard rounds
    // (bug report 189), so its T-21 fires.
    const uint64_t kit_ammo = session.client().char_loadouts()[0].gear_ids.contains("ammo_standard")
                                  ? session.client().char_loadouts()[0].gear_ids.at("ammo_standard")
                                  : 0;
    const std::map<std::string, uint64_t> only_ammo{{"ammo_standard", kit_ammo}};
    CHECK(kit_ammo != 0 && session.client().char_loadouts()[1].gear_ids == only_ammo);
    CHECK(session.client().char_loadouts()[4].slot_index == 4 && session.client().char_loadouts()[4].primary_id == 0);
    // A slot never saved can be equipped: empty hands (fists).
    session.client().switch_loadout(4);
    step_for(3.2);
    CHECK(session.client().player_status().active_loadout == 4);
    CHECK(session.client().loadout().name == "Loadout 5");
    {
        const auto* fists = weapon_in_slot(session.client().loadout(), primary_slot);
        CHECK(fists != nullptr && fists->name == unarmed_weapon_name);
    }
    session.client().switch_loadout(1);
    step_for(3.2);
    CHECK(session.client().player_status().active_loadout == 1);
    CHECK(session.client().loadout().name == "Heavy");

    // Bug report 187: one loadout copied over another. Every slot comes
    // over (the gear, the cosmetic override), the target keeps its name, and
    // nothing moves: an item can be in any number of loadouts at once, so
    // both refer to the same items.
    {
        // (Read afresh after each step: every sync replaces the list.)
        const auto los = [&]() -> const std::vector<CharacterLoadout>& { return session.client().char_loadouts(); };
        uint64_t uniform_id = 0;
        for (const ItemInstance& inst : session.client().items()) {
            if (inst.def_id == "cloth_imp_uniform") uniform_id = inst.id;
        }
        CHECK(uniform_id != 0);
        CharacterLoadout lo0 = los().at(0);
        CHECK(lo0.primary_id != 0 && !lo0.gear_ids.empty());
        lo0.appearance_ids["chest"] = uniform_id;
        session.client().save_loadout(lo0);
        step_for(0.35);
        CHECK(los().at(0).appearance_ids.count("chest") == 1);
        const size_t carried = session.client().items().size();

        session.client().copy_loadout(0, 3);
        step_for(0.35);
        const CharacterLoadout& from = los().at(0);
        const CharacterLoadout& copied = los().at(3);
        CHECK(copied.slot_index == 3 && copied.name == "Loadout 4");
        CHECK(copied.primary_id == from.primary_id && copied.sidearm_id == from.sidearm_id &&
              copied.secondary_id == from.secondary_id);
        CHECK(copied.gear_ids == from.gear_ids);
        CHECK(copied.appearance_ids == from.appearance_ids && copied.appearance_ids.at("chest") == uniform_id);
        CHECK(from.name == lo0.name && from.primary_id == lo0.primary_id);  // the source is untouched
        CHECK(session.client().items().size() == carried);  // shared, not duplicated
        CHECK(session.client().player_status().notice.find("Copied") != std::string::npos);

        // Over a loadout with gear of its own: its name stays, its gear goes
        // (all but the Std Ammo stack Heavy has too).
        session.client().copy_loadout(1, 3);
        step_for(0.35);
        CHECK(los().at(3).name == "Loadout 4" && los().at(3).primary_id == hq_t21.id);
        CHECK(los().at(3).gear_ids == los().at(1).gear_ids && los().at(3).gear_ids.size() == 1 &&
              los().at(3).appearance_ids.empty());
        CHECK(los().at(1).primary_id == hq_t21.id && los().at(1).name == "Heavy");  // in both now

        // Never onto itself, nor from or to a slot that isn't one (sent
        // as is: the client refuses them before they go).
        session.client().service(net::ServiceRequest::copy_loadout, {}, 3, 3);
        step_for(0.35);
        CHECK(los().at(3).primary_id == hq_t21.id);
        CHECK(session.client().player_status().notice.find("onto itself") != std::string::npos);
        session.client().service(net::ServiceRequest::copy_loadout, {}, 3, uint64_t(max_character_loadouts));
        session.client().service(net::ServiceRequest::copy_loadout, {}, -1, 0);
        step_for(0.35);
        CHECK(los().at(3).primary_id == hq_t21.id && los().at(0).primary_id == lo0.primary_id);
        // The loadout in hand (Heavy) still has its Fine T-21.
        CHECK(session.client().loadout().name == "Heavy");

        // Bug report 318: a hidden Cosmetic Override slot is saved with its
        // loadout and shows nothing, in the worn models every client is sent
        // (others' as well as our own); its override item stays. A name
        // that isn't a worn slot, or the bodysuit's, is dropped.
        CharacterLoadout heavy = los().at(1);
        heavy.appearance_ids["chest"] = uniform_id;
        session.client().save_loadout(heavy);
        step_for(0.35);
        CHECK(session.client().self().worn.find("clothing/imp_uniform_m.gltf") != std::string::npos);
        heavy.appearance_hidden = {"chest", "primary"};
        session.client().save_loadout(heavy);
        step_for(0.35);
        CHECK(los().at(1).appearance_hidden == (std::set<std::string>{"chest"}));
        CHECK(los().at(1).appearance_ids.count("chest") == 1 && los().at(1).appearance_ids.at("chest") == uniform_id);
        CHECK(session.client().self().worn.find("imp_uniform") == std::string::npos);
        CHECK(session.client().loadout().name == "Heavy" &&
              weapon_in_slot(session.client().loadout(), primary_slot) != nullptr);  // (the gear's unchanged)
        // Copied with the rest of the loadout; shown again, the look's back.
        session.client().copy_loadout(1, 2);
        step_for(0.35);
        CHECK(los().at(2).appearance_hidden == (std::set<std::string>{"chest"}));
        heavy = los().at(1);
        heavy.appearance_hidden.clear();
        session.client().save_loadout(heavy);
        step_for(0.35);
        CHECK(los().at(1).appearance_hidden.empty());
        CHECK(session.client().self().worn.find("clothing/imp_uniform_m.gltf") != std::string::npos);
    }

    // Queue -> the match counts its grade: Fine's +8%.
    session.client().queue(0);
    bool checked_gear = false;
    for (double limit = now + 4.0; now < limit; now += 1.0 / 60) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));  // (as above)
        session.update(now);
        hub_server.update(now);
        hub.update(now);
        if (session.generation() == 1 && session.client().spawned() && !checked_gear) {
            CHECK(session.client().custom_loadouts().size() == size_t(max_character_loadouts));
            const auto* w = weapon_in_slot(session.client().custom_loadouts()[1], primary_slot);
            CHECK(w != nullptr && w->damage > 60.0 * 1.25 * 1.05);
            checked_gear = true;
            break;
        }
    }
    CHECK(checked_gear);
}

void test_stock_bot_roster() {
    auto root = std::filesystem::current_path();
    while (!root.empty() && !std::filesystem::exists(root / "game" / "items" / "swg_catalog.ini")) {
        auto parent = root.parent_path();
        if (parent == root) break;
        root = parent;
    }
    ItemCatalog catalog;
    // (Battlefront's own numbers where they're imported, as the game's: a
    // super battle droid's tactical wrist rocket fires its class's homing
    // missile, bug report 105.)
    const auto bf2_items = root / "game" / "imported_assets" / "items";
    const bool imported = std::filesystem::exists(bf2_items);
    if (imported) {
        catalog.load(root / "game" / "items" / "swg_catalog.ini", bf2_items);
    } else {
        catalog.load(root / "game" / "items" / "swg_catalog.ini");
    }
    const auto roster = build_stock_bot_roster();
    size_t pool_bots = 0;  // (every bot, written out)
    for (const RosterSide& side : stock_roster_def().sides) pool_bots += side.bots.size();
    CHECK(roster.size() == pool_bots);
    std::set<std::string> names;
    for (const BotProfileEntry& b : roster) names.insert(b.name);
    CHECK(names.size() == roster.size());  // every one its own name
    // Battlefront's prefixes: a side's own weapons, and the natives' it fights beside.
    const std::map<std::string, std::vector<std::string>> prefixes{
        {"rebellion", {"all_", "wok_"}},
        {"empire", {"imp_"}},
        {"republic", {"rep_", "gar_", "gun_", "wok_"}},
        {"separatists", {"cis_", "geo_"}},
    };
    for (std::string_view faction : playable_factions) {
        const auto pool = roster_for_faction(roster, faction);
        const RosterSide* side = stock_roster_def().side(faction);
        CHECK(side != nullptr && pool.size() == side->bots.size());
        std::set<std::string> looks;
        int blades = 0;
        for (const BotProfileEntry* b : pool) {
            CHECK(b->plans.size() == size_t(max_character_loadouts));
            const BotLoadouts built = build_bot_loadouts(*b, &catalog);
            CHECK(built.loadouts.size() == size_t(max_character_loadouts));
            CHECK(built.worn.size() == size_t(max_character_loadouts));
            for (size_t i = 0; i < built.worn.size(); ++i) {
                const BotLoadoutPlan& plan = b->plans[i];
                // In its bodysuit, where it has one (its side's).
                if (!plan.suit.empty()) {
                    const ItemDef* suit = catalog.find(plan.suit);
                    CHECK(suit != nullptr && suit->slot == "full_body" && suit->faction == b->faction);
                    CHECK(suit != nullptr && built.worn[i] == "override:" + suit->model_path);
                    looks.insert(plan.suit);
                }
                CHECK(!built.worn[i].empty());
                CHECK(built.loadouts[i].name == plan.name);
                CHECK(built.loadouts[i].unified_standard_ammo < 0);
                CHECK(built.loadouts[i].unified_heavy_ammo < 0);
                // Every weapon there, and its side's.
                for (size_t slot = 0; slot < 3; ++slot) {
                    if (plan.weapons[slot].id.empty()) continue;
                    CHECK(weapon_in_slot(built.loadouts[i], int(slot)) != nullptr);
                    const ItemDef* def = catalog.find(plan.weapons[slot].id);
                    // A melee loadout's blade: Galaxies' own, anyone's (its primary).
                    if (def != nullptr && slot == 0 && is_melee_archetype(def->archetype)) {
                        ++blades;
                        continue;
                    }
                    // One of Battlefront II's (its class, or a mine's models: Bf2Weapon).
                    CHECK(def != nullptr && (!def->bf2_base.empty() || def->battlefront));
                    if (def == nullptr) continue;
                    // Its side's, or anyone's: a neutral Battlefront II weapon by its side's
                    // class prefix, a neutral Galaxies one (not a Battlefront weapon) for anyone,
                    // as the roster check allows (the Roster Editor puts them on bots).
                    bool ours = def->faction == b->faction ||
                                ((def->faction.empty() || def->faction == "neutral") && !def->battlefront);
                    for (const std::string& prefix : prefixes.at(b->faction)) {
                        ours |= def->faction == "neutral" && def->bf2_base.starts_with(prefix);
                    }
                    if (!ours) std::printf("  %s (%s): %s isn't its side's\n", b->name.c_str(), b->faction.c_str(), def->id.c_str());
                    CHECK(ours);
                }
            }
        }
        CHECK(looks.size() >= 4);  // a mix of Battlefront's looks
        CHECK(blades > 0);  // some carry a melee weapon as their main one (the user's, 2026-12-16)
    }
    // A droideka carries its own twin blasters and shield.
    {
        size_t droidekas = 0;
        for (const BotProfileEntry* b : roster_for_faction(roster, "separatists")) {
            for (const BotLoadoutPlan& plan : b->plans) {
                if (plan.suit != "suit_cis_droideka") continue;
                ++droidekas;
                CHECK(plan.weapons[0].id == "wp_bf2_cis_droideka_repeater" && plan.shield.id == "psg_droideka");
            }
        }
        CHECK(droidekas >= 3);
    }
    // Built the same every time.
    const auto again = build_stock_bot_roster();
    CHECK(again.size() == roster.size() && again.back().name == roster.back().name &&
          again.back().plans == roster.back().plans);
    const BotLoadouts first = build_bot_loadouts(roster.back(), &catalog);
    const BotLoadouts second = build_bot_loadouts(again.back(), &catalog);
    CHECK(first.worn == second.worn && first.loadouts[0].gear.size() == second.loadouts[0].gear.size());
    // With no catalog: named, in its side's soldier's look.
    const BotLoadouts bare = build_bot_loadouts(roster.front(), nullptr);
    CHECK(bare.loadouts.size() == size_t(max_character_loadouts) && bare.worn[0].starts_with("override:characters/"));

    // Bug report 65: nearly every bot has a rocket launcher among its five
    // loadouts, its side's own Battlefront II one (only a droideka, which
    // carries nothing but its own blasters, goes without), and its five are
    // all there to spawn with.
    {
        const std::set<std::string> launchers{
            "wp_bf2_all_rocket_launcher", "wp_bf2_all_award_rocket_launcher", "wp_bf2_imp_rocket_launcher",
            "wp_bf2_imp_award_rocket_launcher", "wp_heavy_rocket_launcher", "wp_bf2_rep_award_rocket_launcher",
            "wp_bf2_cis_rocket_launcher", "wp_bf2_cis_award_rocket_launcher", "wp_bf2_cis_wrist_rocket",
            "wp_bf2_wok_torpedo_launcher", "wp_bf2_gar_torpedo_launcher", "wp_bf2_cis_bulldog"};
        for (std::string_view faction : playable_factions) {
            size_t with = 0, without = 0, rocket_loadouts = 0, loadouts = 0;
            for (const BotProfileEntry* b : roster_for_faction(roster, faction)) {
                const BotLoadouts built = build_bot_loadouts(*b, &catalog);
                bool has = false;
                for (size_t i = 0; i < built.loadouts.size(); ++i) {
                    // What the bots take for anti-vehicle (their weighting's):
                    // the launchers, and the jet trooper's EMP launcher (its
                    // ion charges home on vehicles too, though it's no rocket
                    // launcher, so it doesn't count as one here).
                    // (A super battle droid's wrist rocket is tactical since bug
                    // report 105: its secondary.)
                    const std::string& primary = b->plans[i].weapons[0].id;
                    const bool anti_vehicle = anti_vehicle_loadout(built.loadouts[i]);
                    const bool wrist_rocket = b->plans[i].weapons[2].id == "wp_bf2_cis_wrist_rocket";
                    const bool rockets = launchers.contains(primary) || wrist_rocket;
                    if (wrist_rocket && !imported) {  // (its missile is its imported class's)
                        has = true;
                        ++rocket_loadouts;
                        ++loadouts;
                        continue;
                    }
                    if (anti_vehicle != (rockets || primary == "wp_bf2_rep_emp_launcher")) {
                        std::printf("  %s: %s (%s) %s anti-vehicle\n", b->name.c_str(), b->plans[i].name.c_str(),
                                    primary.c_str(), anti_vehicle ? "is" : "isn't");
                    }
                    CHECK(anti_vehicle == (rockets || primary == "wp_bf2_rep_emp_launcher"));
                    has |= rockets;
                    rocket_loadouts += rockets;
                    ++loadouts;
                }
                if (has) {
                    ++with;
                } else {
                    ++without;
                    // A droideka has no launcher. Any other bot without one is a roster choice the
                    // owner made in the Roster Editor (Bimba Mekka's Gungan loadouts, 52a7ff2), so it's
                    // named here, and the share below still holds nearly every bot to having one.
                    if (b->plans.empty() || b->plans[0].suit != "suit_cis_droideka") {
                        std::printf("  note: %s has no rocket loadout\n", b->name.c_str());
                    }
                }
            }
            std::printf("stock bots, %s: %zu of %zu with a rocket launcher; %zu of %zu loadouts\n",
                        std::string(faction).c_str(), with, with + without, rocket_loadouts, loadouts);
            CHECK(with >= without * 5);  // nearly all (the Separatists' droidekas, an eighth of them, aside)
        }
    }
}

// Bug report 65: which loadout a bot spawns with. Its first most often, the
// rest evenly; killed, its rocket launcher far more often, and more still
// killed by someone in a vehicle. Every one of its five gets used.
void test_bot_spawn_loadouts() {
    WeaponDef rifle;
    rifle.name = "rifle";
    WeaponDef launcher;
    launcher.name = "launcher";
    launcher.projectile = Projectile::missile;
    launcher.lock_on_range = 100;
    launcher.ai_people = false;
    std::vector<Loadout> five(5);
    for (Loadout& lo : five) lo.weapons[0] = rifle;
    five[2].weapons[0] = launcher;
    CHECK(!anti_vehicle_loadout(five[0]) && anti_vehicle_loadout(five[2]));
    // A missile that doesn't home on vehicles, fired at people (a guided
    // rocket for anyone): not for vehicles.
    {
        Loadout lo;
        lo.weapons[0] = launcher;
        lo.weapons[0]->lock_on_range = 0;
        lo.weapons[0]->ai_people = true;
        CHECK(!anti_vehicle_loadout(lo));
    }
    const auto weights = [&](BotDeath last) { return spawn_loadout_weights(five, last); };
    CHECK((weights(BotDeath::none) == std::vector<double>{6, 1, 1, 1, 1}));
    CHECK((weights(BotDeath::killed) == std::vector<double>{6, 1, rocket_weight_after_death, 1, 1}));
    CHECK((weights(BotDeath::by_vehicle) == std::vector<double>{6, 1, rocket_weight_after_vehicle_death, 1, 1}));
    static_assert(rocket_weight_after_vehicle_death >= rocket_weight_after_death && rocket_weight_after_death >= 1);
    CHECK(spawn_loadout_weights(std::span<const Loadout>{}, BotDeath::killed).empty());
    // A roster bot's own weights (its [loadout]s' Weight), its launcher still weighed up when killed.
    {
        const std::vector<double> own = {10, 0, 30, 10, 50};
        CHECK((spawn_loadout_weights(five, BotDeath::none, own) == own));
        CHECK((spawn_loadout_weights(five, BotDeath::killed, own) ==
               std::vector<double>{10, 0, 30 * rocket_weight_after_death, 10, 50}));
        CHECK((spawn_loadout_weights(five, BotDeath::none, std::vector<double>{1, 2}) ==
               std::vector<double>{6, 1, 1, 1, 1}));  // (not one each: its own rule)
    }
    // Its first a launcher too (a Vanguard's): that, weighed up as well.
    {
        std::vector<Loadout> vanguard = five;
        vanguard[0].weapons[0] = launcher;
        CHECK(spawn_loadout_weights(vanguard, BotDeath::killed)[0] == 6 * rocket_weight_after_death);
    }
    // Picked by its weights, every loadout now and then.
    CHECK(pick_weighted(std::vector<double>{}, 0.5) == 0);
    CHECK(pick_weighted(std::vector<double>{6, 1, 1, 1, 1}, 0.0) == 0);
    CHECK(pick_weighted(std::vector<double>{6, 1, 1, 1, 1}, 0.59) == 0);
    CHECK(pick_weighted(std::vector<double>{6, 1, 1, 1, 1}, 0.61) == 1);
    CHECK(pick_weighted(std::vector<double>{6, 1, 1, 1, 1}, 0.999999) == 4);
    CHECK(pick_weighted(std::vector<double>{0, 0, 2}, 0.1) == 2);
    const auto shares = [&](BotDeath last) {
        std::array<double, 5> out{};
        const std::vector<double> w = weights(last);
        constexpr int n = 100000;
        for (int i = 0; i < n; ++i) out[pick_weighted(w, (i + 0.5) / n)] += 1.0 / n;
        return out;
    };
    const auto first = shares(BotDeath::none);
    const auto killed = shares(BotDeath::killed);
    const auto by_vehicle = shares(BotDeath::by_vehicle);
    for (const double share : first) CHECK(share > 0.05);  // all five used
    CHECK(near(first[0], 0.6, 0.01) && near(first[2], 0.1, 0.01));
    CHECK(near(killed[2], 0.25, 0.01));      // 3 of 12
    CHECK(near(by_vehicle[2], 0.4, 0.01));   // 6 of 15
    CHECK(killed[2] > 2 * first[2] && by_vehicle[2] > killed[2]);
    std::printf("bot spawn loadouts: rocket launcher %.0f%% of first spawns, %.0f%% after a death, %.0f%% after a "
                "death to a vehicle\n",
                100 * first[2], 100 * killed[2], 100 * by_vehicle[2]);
}

// A client's bot playing a character (the website's city battle shots): a new
// character's five loadout slots are its starter kit and four blank ones
// (fists, nothing worn). Picked by the stock rule, two lives in five were
// spent in a blank one, drawn as a bare body with no gun; and the spawn
// screen kept the loadout worn, so it stayed bare life after life. A bot
// never takes a blank slot while it has one with a weapon.
void test_bot_skips_blank_loadouts() {
    const auto cat_path = std::filesystem::temp_directory_path() / "swbfo_blank_loadouts_catalog.ini";
    {
        std::ofstream out(cat_path);
        out << "[item]\nId = wp_rifle_e11\nName = E-11\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\n"
            << "Faction = neutral\n"
            << "[item]\nId = wp_pistol_dh17\nName = DH-17\nKind = weapon\nArchetype = pistol\nSlot = sidearm\n"
            << "Faction = neutral\n"
            << "[item]\nId = wp_grenade_c22\nName = C-22\nKind = weapon\nArchetype = grenade\nSlot = secondary\n"
            << "Faction = neutral\n"
            << "[item]\nId = psg_mark1\nName = PSG Mk I\nKind = deflector_shield\nSlot = deflector_shield\n"
            << "Faction = neutral\n"
            << "[item]\nId = cloth_shirt_tunic\nName = Tunic\nKind = clothing\nSlot = chest\nFaction = neutral\n"
            << "[item]\nId = cloth_pants_cargo\nName = Pants\nKind = clothing\nSlot = leggings\nFaction = neutral\n"
            << "[item]\nId = cloth_boots_leather\nName = Boots\nKind = clothing\nSlot = boots\nFaction = neutral\n"
            << "[item]\nId = ammo_tibanna_standard\nName = Standard Tibanna Cell\nKind = ammo\nAmmoClass = standard\n"
            << "AmmoBatch = 100\nSlot = ammo_standard\nFaction = neutral\n";
    }
    ItemCatalog catalog;
    catalog.load(cat_path);
    std::filesystem::remove(cat_path);
    MemoryCharacterStore store;
    const auto hero = store.create_character({0, "Shutterbug", {0, 0, 0}, 0, "human", "male"});
    ensure_starter_kit(store, hero.id);
    const std::vector<ItemInstance> items = store.list_items(hero.id);
    std::vector<Loadout> slots;
    for (const CharacterLoadout& cl : loadout_slots(store, hero.id)) {
        slots.push_back(catalog.build_loadout(cl, items, Species::human));
    }
    CHECK(slots.size() == 5);
    if (slots.size() != 5) return;
    CHECK(!is_unarmed(*weapon_in_slot(slots[0], primary_slot)));
    for (size_t i = 1; i < slots.size(); ++i) CHECK(is_unarmed(*weapon_in_slot(slots[i], primary_slot)));
    for (const BotDeath last : {BotDeath::none, BotDeath::killed, BotDeath::by_vehicle}) {
        const std::vector<double> w = spawn_loadout_weights(slots, last);
        CHECK(w.size() == 5 && w[0] > 0);
        for (size_t i = 1; i < w.size(); ++i) CHECK(w[i] == 0);
        for (int r = 0; r < 100; ++r) CHECK(pick_weighted(w, (r + 0.5) / 100) == 0);
        // (A roster bot's own weights as well.)
        const std::vector<double> own = {10, 20, 30, 40, 50};
        const std::vector<double> wo = spawn_loadout_weights(slots, last, own);
        CHECK(wo.size() == 5 && wo[0] > 0 && wo[1] == 0 && wo[4] == 0);
    }
    // A second slot given a pistol only: taken now and then too.
    slots[3].weapons[sidearm_slot] = slots[0].weapons[sidearm_slot];
    CHECK(spawn_loadout_weights(slots, BotDeath::none)[3] > 0);
    CHECK(spawn_loadout_weights(slots, BotDeath::none)[2] == 0);
    // Nothing but blank ones: its own rule, as before (it has to spawn in something).
    std::vector<Loadout> bare(slots.begin() + 1, slots.begin() + 3);
    CHECK((spawn_loadout_weights(bare, BotDeath::none) == std::vector<double>{3, 1}));
}


// A hub may have more than 255 kinds of people (a look past 255 goes out in two
// bytes), up to a quarter short of the protocol's most, kept for companions.
void test_many_looks() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_hub_many_looks_test";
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
    const auto write_hub = [&](const char* file, int people) {
        std::ofstream out(dir / file);
        out << "[hub]\nBattlefield = fields/dunes.ini\n[recruiter]\nPosition = 0 20\n";
        for (int i = 0; i < people; ++i) {
            out << "[npc]\nName = Person " << i << "\nTemplate = object/mobile/shared_look_" << i << ".iff\nPosition = "
                << i % 50 << ' ' << i / 50 << "\n";
        }
    };
    write_hub("many.ini", 300);
    write_hub("too_many.ini", int(net::max_looks) - 255);
    const HubConfig config = load_hub(dir / "many.ini");
    CHECK(config.looks.size() == 300 && config.people.size() == 300 && config.people[299].look == 299);
    bool refused = false;
    try {
        load_hub(dir / "too_many.ini");
    } catch (const std::exception&) {
        refused = true;
    }
    std::filesystem::remove_all(dir);
    CHECK(refused);
}

// Bug report 76: a battle pays as it's earned. Each kill, capture and bit of
// profession experience is paid once, however often the same figures come;
// the outcome's share comes at the end; and the parts add up to the one
// payment at the end a battle used to make.
void test_battle_pays_as_earned() {
    BattlePaid paid;
    PlayerResult p;
    p.name = "alice";
    p.team = 0;
    p.xp_gain = 2.0;  // (whole multiples: the parts' rounding is the whole's)
    p.faction_gain = 1.0;
    BattleReward sum;
    std::map<std::string, int64_t> earned;
    double routed = 0;
    const auto take = [&](std::optional<std::pair<bool, bool>> outcome) {
        const BattlePay pay = battle_pay_due(p, paid, outcome);
        sum.units += pay.reward.units;
        sum.faction_points += pay.reward.faction_points;
        sum.credits += pay.reward.credits;
        for (const auto& [id, xp] : pay.earned) earned[id] += xp;
        routed += pay.routed_units;
        return pay;
    };
    CHECK(take(std::nullopt).empty());  // nothing done yet
    p.kills = 1;
    p.profession_xp["rifleman"] = 40;
    const BattlePay first = take(std::nullopt);
    // (A kill's experience is the match's, paid there: none in the reward.)
    CHECK(first.reward.credits == compute_left_battle_reward(1, 0).credits && first.reward.units == 0 &&
          first.earned.size() == 1 && first.earned.at("rifleman") == 40 && first.routed_units == first.reward.units);
    CHECK(take(std::nullopt).empty());  // the same figures again: nothing twice
    p.kills = 3;
    p.captures = 1;
    p.weapon_kills["vehicle:AT-ST"] = 2;  // two of the kills from a walker: Pilot's, in the match
    p.profession_xp["rifleman"] = 100;
    p.profession_xp["pilot"] = 15;
    const BattlePay second = take(std::nullopt);
    CHECK(second.earned.at("rifleman") == 60 && second.earned.at("pilot") == 15 &&
          second.reward.units == 2 * battle_capture_units);
    p.kills = 5;
    p.captures = 2;
    p.profession_xp["rifleman"] = 130;
    take(std::nullopt);
    p.seconds_alive = 600;  // (took part: below, those who didn't)
    const BattlePay end = take(std::pair{true, false});  // the end: the outcome's share
    const BattleReward whole = compute_battle_reward(true, false, 5, 2);
    const BattleReward left = compute_left_battle_reward(5, 2);
    CHECK(end.reward.credits == whole.credits - left.credits && end.earned.empty());
    CHECK(take(std::pair{true, false}).empty());  // (the end's twice: nothing more)
    CHECK(sum.units == 2 * whole.units && sum.faction_points == whole.faction_points && sum.credits == whole.credits);
    CHECK(paid.total == sum);
    CHECK(earned.size() == 2 && earned["rifleman"] == 130 && earned["pilot"] == 15);
    CHECK(routed == sum.units && sum.xp == 0);

    // The outcome pays only those who took part (docs/XP_BALANCE.md): 3
    // minutes alive, and a kill, capture, assist, vehicle or 300 damage.
    PlayerResult idle;
    idle.name = "bob";
    idle.seconds_alive = 1200;
    BattlePaid idle_paid;
    CHECK(!took_part(idle) && battle_pay_due(idle, idle_paid, std::pair{true, false}).empty());
    PlayerResult shooter = idle;
    shooter.damage = battle_part_damage;
    BattlePaid shooter_paid;
    CHECK(took_part(shooter) && battle_pay_due(shooter, shooter_paid, std::pair{true, false}).reward.xp ==
                                    compute_battle_reward(true, false, 0, 0).xp);
    // Its loadout's companion: a unit a minute alive toward its Mk, at most 20,
    // only at the end and only for one who took part (docs/COMPANIONS.md, 1).
    PlayerResult tamer = shooter;
    tamer.companion = 7;
    tamer.seconds_alive = 15 * 60 + 30;
    BattlePaid tamer_paid;
    CHECK(battle_pay_due(tamer, tamer_paid, std::nullopt).companion_units == 0);
    const BattlePay tamer_end = battle_pay_due(tamer, tamer_paid, std::pair{false, false});
    CHECK(tamer_end.companion == 7 && tamer_end.companion_units == 15);
    tamer.seconds_alive = 3600;
    BattlePaid long_paid;
    CHECK(battle_pay_due(tamer, long_paid, std::pair{true, false}).companion_units == companion_battle_units_max);
    PlayerResult idle_tamer = idle;
    idle_tamer.companion = 7;
    BattlePaid idle_tamer_paid;
    CHECK(battle_pay_due(idle_tamer, idle_tamer_paid, std::pair{true, false}).companion_units == 0);
    PlayerResult brief = shooter;
    brief.seconds_alive = battle_part_seconds - 1;
    brief.kills = 2;
    CHECK(!took_part(brief));
    PlayerResult helper = idle;
    helper.assists = 1;
    CHECK(took_part(helper));
}

// Bug report 76, through a hub: a queued battle's rewards are saved to the
// character while it's fought, and shown in it as they come (credits, Faction
// Points, experience and the professions' XP, from which the game shows
// "+N XP"); at the end the outcome's share comes, and all of it adds up to
// what the battle's figures earn, not more.
void test_battle_rewards_saved_as_earned() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    MemoryCharacterStore store;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig hub_config;
    hub_config.spawn = {0, 0, 0};
    hub_config.professions = &book;
    GameServer hub_server(hub_link, world, hub_config, &store);
    HubConfig config;
    config.name = "Test Hub";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Empire", "Rebellion"};
    // Rifles, so their kills earn a profession (Rifleman) experience too.
    Battlefield field = small_field();
    for (auto& team : field.teams) {
        for (Loadout& loadout : team.loadouts) loadout.weapons[0]->archetype = "rifle_auto";
    }
    config.battlefields = {{"test_field", field, teams_for_sides(field, std::array<std::string, 2>{"Empire", "Rebellion"})}};
    config.team_size = 2;
    config.queue_time = 2;
    config.return_delay = 2;
    Hub hub(hub_server, 1, world, config, network);
    hub.load_battle_world = [](const Battlefield&) { return std::shared_ptr<const World>{}; };
    const auto find = [&](const std::string& name) -> std::optional<Battlefield> {
        return name == "test_field" ? std::optional(field) : std::nullopt;
    };
    net::LoopbackLink alice_link{links, {10, 1}};
    net::LoopbackLink bob_link{links, {11, 1}};
    ClientSession alice(alice_link, world, ClientConfig{.server = {1, 1}, .name = "alice"}, find);
    ClientSession bob(bob_link, world, ClientConfig{.server = {1, 1}, .name = "bob"}, find);
    ClientSession* sessions[] = {&alice, &bob};
    std::unique_ptr<Bot> drivers[2];
    int generations[2] = {-1, -1};
    const auto total_xp = [](const std::vector<ProfessionProgress>& professions) {
        int64_t sum = 0;
        for (const ProfessionProgress& p : professions) sum += p.xp;
        return sum;
    };
    std::optional<CharacterRecord> start;  // alice's, as she went into the battle
    int64_t start_xp = 0;
    bool saved_live = false, shown_live = false, xp_saved_live = false, xp_shown_live = false;
    for (double now = 0; now < 400 && !hub.last_result(); now += 1.0 / 60) {
        while (hub.loading()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        for (int i = 0; i < 2; ++i) {
            ClientSession& s = *sessions[i];
            if (generations[i] != s.generation()) {
                generations[i] = s.generation();
                drivers[i] = std::make_unique<Bot>(uint64_t(i + 7));
                drivers[i]->set_queue_team(i);
            }
            drivers[i]->update(s.client(), s.world(), now);
            s.update(now);
        }
        hub_server.update(now);
        hub.update(now);
        if (!start && alice.generation() == 1 && alice.client().match()) {
            start = store.find_by_name("alice");
            if (start) start_xp = total_xp(store.list_professions(start->id));
        }
        const auto saved = start ? store.find_by_name("alice") : std::nullopt;
        if (saved && !hub.last_result() && alice.client().match() &&
            alice.client().match()->phase == Phase::live) {
            saved_live |= saved->credits > start->credits && saved->faction_points > start->faction_points &&
                          saved->experience > start->experience;
            shown_live |= alice.client().player_status().credits > start->credits;
            xp_saved_live |= total_xp(store.list_professions(saved->id)) > start_xp;
            xp_shown_live |= total_xp(alice.client().professions().professions) > start_xp;
        }
    }
    CHECK(start.has_value() && hub.last_result().has_value());
    if (!start || !hub.last_result()) return;
    std::printf("hub: live pay: saved %d, shown %d; profession xp saved %d, shown %d\n", saved_live, shown_live,
                xp_saved_live, xp_shown_live);
    CHECK(saved_live && shown_live && xp_saved_live && xp_shown_live);
    // What the battle's figures earn, once: no more, no less.
    const MatchResult& result = *hub.last_result();
    const auto it = std::find_if(result.players.begin(), result.players.end(),
                                 [](const PlayerResult& p) { return p.name == "alice"; });
    CHECK(it != result.players.end());
    if (it == result.players.end()) return;
    // (Its reward's share for the rifle they fought with: bug report 85.)
    CHECK(std::find(it->routed.begin(), it->routed.end(), "rifles") != it->routed.end());
    // (The outcome's share only if they took part: took_part, docs/XP_BALANCE.md.)
    const BattleReward whole = took_part(*it) ? compute_battle_reward(result.winner == it->team, result.winner < 0,
                                                                      it->kills, it->captures)
                                              : compute_left_battle_reward(it->kills, it->captures);
    const auto saved = store.find_by_name("alice");
    std::printf("hub: alice %.0f s alive, %d assists, %.0f damage: took part %d\n", it->seconds_alive, it->assists,
                it->damage, took_part(*it));
    std::printf("hub: alice %d kills, %d captures: +%lld Cr, +%lld FP, +%lld XP\n", it->kills, it->captures,
                (long long)(saved->credits - start->credits), (long long)(saved->faction_points - start->faction_points),
                (long long)(saved->experience - start->experience));
    CHECK(saved->credits - start->credits == whole.credits);
    CHECK(saved->faction_points - start->faction_points ==
          int64_t(std::llround(double(whole.faction_points) * it->faction_gain)));
    // (Its character experience: what the battle paid the professions, the
    // reward's own xp being 0 now that battles pay in u; docs/XP_BALANCE.md.)
    CHECK(whole.xp == 0);
    CHECK(saved->experience - start->experience == total_xp(store.list_professions(saved->id)) - start_xp);
}

// Bug report 76: a battle's profession experience, saved by the hub while
// its player is away in the battle, is worth what it is to a player on the
// hub's own server: their perks add to it (Seasoned Prospector's 25%), at
// the BattlePace, and a profession they hold no licence for (Doctor, with no
// level-1 perk) gets none.
void test_battle_pay_keeps_perks_and_licences() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    // (A catalog: a server without one doesn't load its players' characters.)
    const auto catalog_path = std::filesystem::temp_directory_path() / "swbfo_hub_battle_pay_catalog.ini";
    {
        std::ofstream out(catalog_path);
        out << "[item]\nId = wp_rifle_e11\nName = E-11\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 100\n"
            << "[item]\nId = wp_carbine_e5\nName = E-5\nKind = weapon\nArchetype = carbine_burst\nSlot = primary\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 100\n";
    }
    ItemCatalog catalog;
    catalog.load(catalog_path);
    std::filesystem::remove(catalog_path);
    MemoryCharacterStore store;
    net::LoopbackHub links;
    net::LoopbackLink server_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    server_config.professions = &book;
    server_config.catalog = &catalog;
    GameServer server(server_link, world, server_config, &store);
    const int64_t surveyed = book.xp_for_level(65);
    const std::vector<ProfessionProgress> start{
        {.id = "surveying", .xp = surveyed, .perks = {"survey_prospectors_scanner", "survey_seasoned_prospector"}},
        {.id = "doctor", .xp = 0}};
    for (const char* name : {"away", "here"}) {
        const CharacterRecord record = store.create(name, {0, 0, 0}, 0);
        store.save_professions(record.id, start);
    }
    net::LoopbackLink here_link{links, {10, 1}};
    GameClient here(here_link, world, ClientConfig{.server = {1, 1}, .name = "here"});
    for (double now = 0; now < 2.0; now += 1.0 / 30) {
        here.update(now);
        server.update(now);
    }
    CHECK(here.status() == GameClient::Status::connected);
    const auto loaded = server.saved_progress("here");  // (theirs on the server)
    CHECK(loaded && loaded->professions == start);
    const std::map<std::string, int64_t> earned{{"surveying", 100}, {"doctor", 100}};
    std::vector<std::string> level_ups;
    const int64_t away = server.award_profession_xp("away", earned, 0, true, &level_ups);  // (a battle's player)
    const int64_t on = server.award_profession_xp("here", earned, 0, true);                // (one on this server)
    const int64_t due = std::llround(100 * 1.25);
    std::printf("battle pay: away %lld, here %lld, due %lld\n", (long long)away, (long long)on, (long long)due);
    CHECK(away == due && on == due);
    for (const char* name : {"away", "here"}) {
        const auto record = store.find_by_name(name);
        CHECK(record.has_value());
        if (!record) continue;
        const std::vector<ProfessionProgress> saved = store.list_professions(record->id);
        CHECK(profession_xp(saved, "surveying") == surveyed + due);
        CHECK(profession_xp(saved, "doctor") == 0);  // no licence: nothing
    }
    // A level reached while away: its line, for the battle to tell them.
    CHECK(level_ups.empty());
    const auto enough = book.xp_to_next(65) + 1;
    server.award_profession_xp("away", {{"surveying", enough}}, 0, true, &level_ups);
    CHECK(level_ups.size() == 1 && level_ups[0].starts_with("Surveying & Mining reached level 6"));

    // Bug report 192: a real (SQLite) store keeps only the experience; the
    // perks are in the character's extras ("perks:<id>"), so one away in a
    // battle had no licence the hub knew of and a Doctor's healing (any
    // licensed profession's experience) was dropped. Their perks only there,
    // as every real character's are: the licence (the Doctor's level-1 perk)
    // and the xp perks (Seasoned Prospector's) count, as for one on here.
    const CharacterRecord stored = store.create("stored", {0, 0, 0}, 0);
    store.save_professions(stored.id, std::vector<ProfessionProgress>{{.id = "surveying", .xp = surveyed},
                                                                      {.id = "doctor", .xp = 0}});
    store.set_extra(stored.id, "perks:surveying", "survey_prospectors_scanner,survey_seasoned_prospector");
    store.set_extra(stored.id, "perks:doctor", "doc_perk_heal_dart");
    const int64_t doctor_due = 100;  // (no xp perk)
    const int64_t stored_got = server.award_profession_xp("stored", earned, 0, true);
    std::printf("battle pay (perks in extras): %lld, due %lld + %lld\n", (long long)stored_got, (long long)due,
                (long long)doctor_due);
    CHECK(doctor_due > 0 && stored_got == due + doctor_due);
    {
        const std::vector<ProfessionProgress> saved = store.list_professions(stored.id);
        CHECK(profession_xp(saved, "surveying") == surveyed + due);
        CHECK(profession_xp(saved, "doctor") == doctor_due);
    }
    // ... and the battle is shown their progress with those perks (its
    // perks' switches, Triage and the rest, go by what it's shown).
    const auto shown = server.saved_progress("stored");
    bool shown_licence = false;
    if (shown) {
        for (const ProfessionProgress& p : shown->professions) {
            for (const std::string& perk : p.perks) shown_licence = shown_licence || (p.id == "doctor" && perk == "doc_perk_heal_dart");
        }
    }
    CHECK(shown_licence);
    // Without the licence perk (only another profession's in its extras): still nothing.
    const CharacterRecord unlicensed = store.create("unlicensed", {0, 0, 0}, 0);
    store.save_professions(unlicensed.id, std::vector<ProfessionProgress>{{.id = "doctor", .xp = 0}});
    store.set_extra(unlicensed.id, "perks:surveying", "survey_prospectors_scanner");
    CHECK(server.award_profession_xp("unlicensed", {{"doctor", 100}}, 0, true) == 0);
    CHECK(profession_xp(store.list_professions(unlicensed.id), "doctor") == 0);

    // Bug report 85: a battle's reward experience goes to the loadout they
    // fought with (PlayerResult::routed: a rifle's, unarmored), not their
    // active loadout's at the hub (a carbine's), which got it before.
    for (const char* name : {"away", "here"}) {
        const auto record = store.find_by_name(name);
        CHECK(record.has_value());
        if (!record) continue;
        const ItemInstance carbine = store.grant_item(ItemInstance{.owner_id = record->id, .def_id = "wp_carbine_e5"});
        store.save_loadout(record->id, CharacterLoadout{.slot_index = 0, .name = "Carbine", .primary_id = carbine.id});
    }
    const auto routed_xp = [&](const char* name, const char* id) {
        const auto record = store.find_by_name(name);
        return record ? profession_xp(store.list_professions(record->id), id) : -1;
    };
    // (Without the battle's loadout, the active one's: the carbine's.)
    const int64_t carbines_before = routed_xp("away", "carbines");
    server.award_profession_xp("away", {}, 100, true);
    CHECK(routed_xp("away", "carbines") > carbines_before);
    const std::vector<std::string> fought_with{"rifles", "unarmored"};
    for (const char* name : {"away", "here"}) {
        const int64_t carbines = routed_xp(name, "carbines"), rifles = routed_xp(name, "rifles");
        const int64_t got = server.award_profession_xp(name, {}, 100, true, nullptr, &fought_with);
        const int64_t share = 50;
        std::printf("battle pay routed (%s): +%lld, rifles +%lld, carbines +%lld\n", name, (long long)got,
                    (long long)(routed_xp(name, "rifles") - rifles), (long long)(routed_xp(name, "carbines") - carbines));
        CHECK(got == 2 * share);
        CHECK(routed_xp(name, "rifles") == rifles + share && routed_xp(name, "carbines") == carbines);
    }
}

// Eyvarr Kresh, 2026-12-27: "went into a battle with loads on ammo, left the
// battle with ammo still and now i have none". Players going straight on from
// one queued battle to the next took the loadouts they first brought, pools
// and all: the next battle started back at the first count (or, after one
// that spent their stack, with rounds from a stack no longer there), and what
// it left was saved over the first's (or onto nothing). Now the next starts
// from what the last left, the inventory's stack keeps what the last one
// left, and the results line says how many that is.
void test_chained_battles_carry_ammo() {
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    const auto cat_path = std::filesystem::temp_directory_path() / "swbfo_chained_ammo_catalog.ini";
    {
        std::ofstream out(cat_path);
        out << "[item]\nId = wp_rifle_e11\nName = E-11\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\n"
            << "Faction = neutral\nCostFactionPoints = 0\nCostCredits = 100\n"
            << "[item]\nId = ammo_tibanna_standard\nName = Standard Tibanna Cell\nKind = ammo\nAmmoClass = standard\n"
            << "AmmoBatch = 100\nSlot = ammo_standard\nFaction = neutral\nCostFactionPoints = 0\nCostCredits = 25\n";
    }
    ItemCatalog catalog;
    catalog.load(cat_path);
    std::filesystem::remove(cat_path);
    MemoryCharacterStore store;
    constexpr int brought = 3000;
    std::map<std::string, PersistentId> ids;
    for (const char* name : {"alice", "bob"}) {
        const auto ch = store.create_character({0, name, {0, 0, 0}, 0, "human", "male"});
        const auto rifle = store.grant_item({0, ch.id, "wp_rifle_e11", ItemGrade::standard, "", "{}"});
        const auto ammo = store.grant_item({0, ch.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", brought});
        store.set_extra(ch.id, standard_ammo_grant_key, "1");  // (no one-time 2,000 on top)
        CharacterLoadout lo;
        lo.slot_index = 0;
        lo.name = "Standard Issue";
        lo.primary_id = rifle.id;
        lo.gear_ids["ammo_standard"] = ammo.id;
        store.save_loadout(ch.id, lo);
        ids[name] = ch.id;
    }
    const auto stack = [&](const std::string& name) {
        for (const ItemInstance& inst : store.list_items(ids[name])) {
            if (inst.def_id == standard_ammo_item) return inst.quantity;
        }
        return 0;
    };

    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig hub_config;
    hub_config.spawn = {0, 0, 0};
    hub_config.catalog = &catalog;
    GameServer hub_server(hub_link, world, hub_config, &store);
    HubConfig config;
    config.name = "Test Hub";
    config.recruiters = {{"Terminal", {0, 0, 20}, 4}};
    config.sides = {"Empire", "Rebellion"};
    config.battlefields = {{"test_field", small_field(), teams_for_sides(small_field(), std::array<std::string, 2>{"Empire", "Rebellion"})}};
    config.team_size = 2;
    config.queue_time = 2;
    config.return_delay = 2;
    Hub hub(hub_server, 1, world, config, network);
    hub.load_battle_world = [](const Battlefield&) { return std::shared_ptr<const World>{}; };
    const auto find = [&](const std::string& name) -> std::optional<Battlefield> {
        return name == "test_field" ? std::optional(small_field()) : std::nullopt;
    };
    net::LoopbackLink alice_link{links, {10, 1}};
    net::LoopbackLink bob_link{links, {11, 1}};
    ClientSession alice(alice_link, world, ClientConfig{.server = {1, 1}, .name = "alice"}, find);
    ClientSession bob(bob_link, world, ClientConfig{.server = {1, 1}, .name = "bob"}, find);
    struct Player {
        ClientSession& session;
        std::string name;
        int team;
        std::unique_ptr<Bot> bot;
        int generation = -1;
        int first_pool = -1;      // their pool in the first battle, at its start
        int next_pool = -1;       // and in the next, at its start
        int saved_at_next = -1;   // their stack as the next began (the first's left, saved)
        double next_since = -1;
        bool left = false;
        std::string notice;
    };
    Player players[] = {{alice, "alice", 0, nullptr}, {bob, "bob", 1, nullptr}};
    double now = 0;
    for (; now < 400; now += 1.0 / 60) {
        while (hub.loading()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        for (Player& p : players) {
            if (p.generation != p.session.generation()) {
                p.generation = p.session.generation();
                p.bot = std::make_unique<Bot>(uint64_t(p.team + 7));
                p.bot->set_queue_team(p.team);
            }
            if (!p.left || p.session.client().match()) p.bot->update(p.session.client(), p.session.world(), now);
            p.session.update(now);
            const GameClient& client = p.session.client();
            if (!client.player_status().notice.empty()) p.notice = client.player_status().notice;
            const bool in_battle = client.match() && client.status() == GameClient::Status::connected &&
                                   !client.custom_loadouts().empty();
            if (in_battle && p.session.generation() == 1 && p.first_pool < 0) {
                p.first_pool = client.custom_loadouts()[0].unified_standard_ammo;
            }
            if (in_battle && p.session.generation() == 2 && p.next_pool < 0) {
                p.next_pool = client.custom_loadouts()[0].unified_standard_ammo;
                p.saved_at_next = stack(p.name);
                p.next_since = now;
            }
            // In the next one a while (firing at the other), then Leave Match.
            if (in_battle && p.session.generation() == 2 && !p.left && now - p.next_since > 15) {
                p.left = true;
                p.session.client().service(net::ServiceRequest::leave_match, "", 0, 0);
            }
        }
        hub_server.update(now);
        hub.update(now);
        if (players[0].left && players[1].left && !alice.client().match() && !bob.client().match() &&
            hub.battle_count() == 0 && !players[0].notice.empty() && !players[1].notice.empty()) {
            break;
        }
    }
    for (const Player& p : players) {
        std::printf("hub: %s brought %d rounds, the next battle began with %d (saved %d), %d left: \"%s\"\n",
                    p.name.c_str(), p.first_pool, p.next_pool, p.saved_at_next, stack(p.name), p.notice.c_str());
        CHECK(p.first_pool == brought && p.left);
        // The first battle's fighting spent some, saved as it ended ...
        CHECK(p.saved_at_next >= 0 && p.saved_at_next < brought);
        // ... and the next began from that, not from what they first brought.
        CHECK(p.next_pool == p.saved_at_next);
        // Left with rounds still: the stack keeps them, no more than that.
        CHECK(stack(p.name) > 0 && stack(p.name) <= p.next_pool);
        CHECK(p.notice.find(std::format("; {} standard rounds left", stack(p.name))) != std::string::npos);
    }
}

int main() {
    test_hub_file();
    test_city_quartermasters();
    test_scouted_spots_hold_their_foes();
    test_creature_body();
    test_queue_battle_and_back();
    test_late_player_takes_a_bots_place();
    test_people();
    test_walker_blocks();
    test_wookiee_profile_in_battle();
    test_admin_picks_battlefield();
    test_stage4_hub_loop();
    test_stock_bot_roster();
    test_bot_spawn_loadouts();
    test_bot_skips_blank_loadouts();
    test_many_looks();
    test_battle_pays_as_earned();
    test_battle_rewards_saved_as_earned();
    test_battle_pay_keeps_perks_and_licences();
    test_chained_battles_carry_ammo();
    return swbfo::test::finish("hub_test");
}
