// The placement editor (docs/HUB_EDITOR.md): a section's keys rewritten in
// place, every other line kept; points and yaws written as the hub files
// write them; a hub's placed things traced to their sections; and a Game
// Master on a local server moving them, the file and the running hub both.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/hub_edit.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

void test_edit_section() {
    const std::string text =
        "; A town.\r\n"
        "[town]\r\n"
        "Name = Test\r\n"
        "\r\n"
        "; The banker.\r\n"
        "[npc]\r\n"
        "Name = Banker\r\n"
        "Template = object/mobile/shared_banker.iff\r\n"
        "Position   =  10.00 20.00\r\n"
        "Yaw = 90\r\n"
        "\r\n"
        "; Its bank.\r\n"
        "[service]\r\n"
        "Name = Bank\r\n"
        "Position = 10.00 20.00\r\n"
        "Height = 4.00\r\n"
        "[workbench]\r\n"
        "Name = Bench";  // (no ending on the file's last line)
    CHECK(ini_header_lines(text) == (std::vector<int>{2, 6, 13, 17}));

    // A value replaced after its own "Key = " (its spacing kept); the rest as it was.
    {
        const std::vector<IniKeyEdit> edits{{"position", "-3.50 7.25"}, {"Yaw", "180"}};
        const std::string out = edit_ini_section(text, 2, edits);
        CHECK(out.find("Position   =  -3.50 7.25\r\n") != std::string::npos);
        CHECK(out.find("Yaw = 180\r\n") != std::string::npos);
        CHECK(out.find("; The banker.\r\n[npc]\r\nName = Banker\r\n") != std::string::npos);
        // The service's Position untouched.
        CHECK(out.find("[service]\r\nName = Bank\r\nPosition = 10.00 20.00\r\n") != std::string::npos);
        // Read back as the game reads it.
        const Ini ini = Ini::parse(out);
        CHECK(ini.sections()[2].get("Position") == "-3.50 7.25" && ini.sections()[2].get("Yaw") == "180");
        CHECK(ini.sections()[3].get("Position") == "10.00 20.00");
    }
    // A key that isn't there goes in after Position, in the file's line ending;
    // a removed one goes.
    {
        const std::vector<IniKeyEdit> edits{{"Height", "2.50"}, {"Yaw", std::nullopt}};
        const std::string out = edit_ini_section(text, 2, edits);
        CHECK(out.find("Position   =  10.00 20.00\r\nHeight = 2.50\r\n\r\n; Its bank.") != std::string::npos);
        CHECK(out.find("Yaw") == std::string::npos);
        const std::vector<IniKeyEdit> drop{{"Height", std::nullopt}};
        const std::string flat = edit_ini_section(text, 3, drop);
        CHECK(flat.find("Position = 10.00 20.00\r\n[workbench]") != std::string::npos);
    }
    // The last section, its last line without an ending: one put in after it.
    {
        const std::vector<IniKeyEdit> edits{{"Position", "1.00 2.00"}};
        const std::string out = edit_ini_section(text, 4, edits);
        CHECK(out.ends_with("[workbench]\r\nName = Bench\r\nPosition = 1.00 2.00\r\n"));
    }
    // LF files stay LF.
    {
        const std::string lf = "[npc]\nName = A\nPosition = 1 2\n";
        const std::vector<IniKeyEdit> edits{{"Height", "3.00"}};
        CHECK(edit_ini_section(lf, 1, edits) == "[npc]\nName = A\nPosition = 1 2\nHeight = 3.00\n");
    }
    // No such section: refused, nothing written.
    {
        bool threw = false;
        try {
            const std::vector<IniKeyEdit> edits{{"Position", "0 0"}};
            (void)edit_ini_section(text, 9, edits);
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);
    }
}

void test_numbers() {
    // Game x is Galaxies' negated.
    CHECK(galaxies_point_text({115.54, 0, -5259.57}) == "-115.54 -5259.57");
    CHECK(galaxies_point_text({-0.001, 0, 0.004}) == "0.00 0.00");
    // HubPerson: yaw = pi - degrees; written back.
    for (const double degrees : {0.0, 45.0, 90.0, 180.0, 270.0, 359.0, 12.5}) {
        const double yaw = std::numbers::pi - degrees * std::numbers::pi / 180;
        const std::string text = galaxies_yaw_text(yaw);
        CHECK(near(std::stod(text), degrees, 0.051));
    }
    CHECK(galaxies_yaw_text(std::numbers::pi) == "0");
    CHECK(galaxies_yaw_text(std::numbers::pi - std::numbers::pi / 2) == "90");
    CHECK(galaxies_yaw_text(-std::numbers::pi) == "0");  // (360 is 0)
    CHECK(height_text(12.345) == "12.35");
}


std::filesystem::path repo_root() {
    std::filesystem::path p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "hubs")) {
        const auto up = p.parent_path();
        if (up == p) break;
        p = up;
    }
    return p;
}

// The section a source names, read again from its own file.
const Ini::Section* section_of(const HubSource& src, std::vector<std::pair<std::filesystem::path, Ini>>& read) {
    auto it = std::find_if(read.begin(), read.end(), [&](const auto& r) { return r.first == src.file; });
    if (it == read.end()) {
        read.emplace_back(src.file, Ini::load(src.file));
        it = read.end() - 1;
    }
    const auto& sections = it->second.sections();
    return src.section < sections.size() ? &sections[src.section] : nullptr;
}

// Every one of a real hub's placed things (Mos Eisley's: its own file's,
// its Town files', its Spawns files') traced to a section of the right kind
// whose Position is where the hub has it.
void test_real_hub_sources() {
    const auto root = repo_root();
    const HubConfig hub = load_hub(root / "game" / "hubs" / "mos_eisley.ini");
    std::vector<std::pair<std::filesystem::path, Ini>> read;
    size_t counts[hub_place_kinds] = {};
    int wrong = 0;
    for (const HubSource& src : hub.sources) {
        ++counts[size_t(src.kind)];
        const Ini::Section* s = section_of(src, read);
        if (s == nullptr) {
            ++wrong;
            continue;
        }
        Vec3 at;
        bool right_kind = s->name == hub_place_kind_name(src.kind);
        switch (src.kind) {
        case HubPlaceKind::person: at = hub.people.at(src.index).position; break;
        case HubPlaceKind::vendor:
            right_kind = s->name == "vendor" || s->name == "service";
            at = hub.vendors.at(src.index).position;
            break;
        case HubPlaceKind::mission_terminal: at = hub.mission_terminals.at(src.index).position; break;
        case HubPlaceKind::workbench: at = hub.workbenches.at(src.index).position; break;
        case HubPlaceKind::quartermaster: at = hub.quartermasters.at(src.index).position; break;
        case HubPlaceKind::recruiter: at = hub.recruiters.at(src.index).position; break;
        case HubPlaceKind::lair: at = hub.spawns->lairs.at(src.index).position; break;
        case HubPlaceKind::camp: at = hub.spawns->camps.at(src.index).position; break;
        }
        double x = 0, z = 0;
        const std::string position = s->get("Position").value_or("");
        std::istringstream fields(position);
        const bool read_ok = static_cast<bool>(fields >> x >> z);
        if (!right_kind || !read_ok || !near(-x, at.x, 1e-6) || !near(z, at.z, 1e-6)) {
            if (++wrong <= 5) {
                std::printf("  wrong source: %s #%u -> %s section %zu [%s] %s\n",
                            std::string(hub_place_kind_name(src.kind)).c_str(), src.index, src.file.string().c_str(),
                            src.section, s->name.c_str(), position.c_str());
            }
        }
    }
    CHECK(wrong == 0);
    // Every one of them has its source (the town files' too).
    CHECK(counts[size_t(HubPlaceKind::person)] == hub.people.size() && !hub.people.empty());
    CHECK(counts[size_t(HubPlaceKind::vendor)] == hub.vendors.size() && !hub.vendors.empty());
    CHECK(counts[size_t(HubPlaceKind::mission_terminal)] == hub.mission_terminals.size());
    CHECK(counts[size_t(HubPlaceKind::workbench)] == hub.workbenches.size());
    CHECK(counts[size_t(HubPlaceKind::quartermaster)] == hub.quartermasters.size());
    CHECK(counts[size_t(HubPlaceKind::recruiter)] == hub.recruiters.size());
    CHECK(hub.spawns && counts[size_t(HubPlaceKind::lair)] > 0 && counts[size_t(HubPlaceKind::camp)] > 0);
    const bool from_towns = std::any_of(hub.sources.begin(), hub.sources.end(),
                                        [](const HubSource& s) { return s.file.filename() == "anchorhead.ini"; });
    CHECK(from_towns);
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

std::string slurp(const std::filesystem::path& p) { return read_file_text(p); }

// A hub in a checkout of its own: its files' sections traced (the hub file's,
// a Town's, two Spawns files' lairs counted on from the first's); an admin on
// this machine lists what's near and moves a person (the file's Position and
// Yaw, the person where it stands) and a service (its Town file's Position,
// every client's vendors); someone on another machine is refused.
void test_editing_a_hub() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_hub_edit_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / ".git");
    std::filesystem::create_directories(dir / "fields");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "items");
    const std::string alpha_text =
        "[hub]\r\nName = Alpha\r\nCenter = 0 0\r\nRadius = 300\r\nBattlefield = fields/dunes.ini\r\nTown = beta.ini\r\n"
        "[recruiter]\r\nPosition = 0 -20\r\n"
        "\r\n"
        "; The banker.\r\n"
        "[npc]\r\nName = Banker\r\nTemplate = object/mobile/shared_dressed_commoner_tatooine_human_male_01.iff\r\n"
        "Position = 10.00 10.00\r\nYaw = 0\r\n";
    const std::string beta_text =
        "[town]\nName = Beta\nCenter = 0 0\nRadius = 60\n"
        "; Its bank.\n[service]\nName = Bank\nType = bank\nPosition = 12.00 10.00\n"
        "[mission_terminal]\nName = Terminal\nPosition = -5 5\n";
    {
        std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
        std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nPrimary = rifle\n";
        std::ofstream(dir / "fields" / "dunes.ini") << "[battlefield]\nName = Dunes\n"
                                                       "[team]\nName = Empire\nLoadout = ../loadouts/trooper.ini\n"
                                                       "[team]\nName = Rebellion\nLoadout = ../loadouts/trooper.ini\n"
                                                       "[post]\nPosition = 0 0\nOwner = Empire\n"
                                                       "[post]\nPosition = 50 0\nOwner = Rebellion\n";
        std::ofstream(dir / "alpha.ini", std::ios::binary) << alpha_text;
        std::ofstream(dir / "beta.ini", std::ios::binary) << beta_text;
        std::ofstream(dir / "wild.ini") << "[hub]\nName = Wild\nBattlefield = fields/dunes.ini\n"
                                           "Spawns = sa.ini\nSpawns = sb.ini\n[recruiter]\nPosition = 0 0\n";
        std::ofstream(dir / "sa.ini") << "[creature_type]\nId = rat\nTemplate = rat.iff\n[lair]\nType = rat\nPosition = 1 2\n";
        std::ofstream(dir / "sb.ini") << "[creature_type]\nId = bat\nTemplate = bat.iff\n[lair]\nType = bat\nPosition = 3 4\n";
    }
    // The sources.
    {
        const HubConfig wild = load_hub(dir / "wild.ini");
        const auto lair = [&](uint32_t index) -> const HubSource* {
            for (const HubSource& s : wild.sources) {
                if (s.kind == HubPlaceKind::lair && s.index == index) return &s;
            }
            return nullptr;
        };
        CHECK(lair(0) && lair(0)->file.filename() == "sa.ini" && lair(0)->section == 2);
        CHECK(lair(1) && lair(1)->file.filename() == "sb.ini" && lair(1)->section == 2);
        CHECK(wild.spawns && wild.spawns->sources.empty());  // (the hub's hold them)
    }
    HubConfig config = load_hub(dir / "alpha.ini");
    const auto source = [&](HubPlaceKind kind) -> const HubSource* {
        for (const HubSource& s : config.sources) {
            if (s.kind == kind && s.index == 0) return &s;
        }
        return nullptr;
    };
    CHECK(source(HubPlaceKind::recruiter) && source(HubPlaceKind::recruiter)->file.filename() == "alpha.ini" &&
          source(HubPlaceKind::recruiter)->section == 2);
    CHECK(source(HubPlaceKind::person) && source(HubPlaceKind::person)->section == 3);
    CHECK(source(HubPlaceKind::vendor) && source(HubPlaceKind::vendor)->file.filename() == "beta.ini" &&
          source(HubPlaceKind::vendor)->section == 2);
    CHECK(source(HubPlaceKind::mission_terminal) && source(HubPlaceKind::mission_terminal)->section == 3);

    // The hub, running.
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub links;
    TestNetwork network(links);
    net::LoopbackLink hub_link{links, {1, 1}};
    ServerConfig server_config;
    server_config.spawn = {0, 0, 0};
    GameServer server(hub_link, world, server_config, &store);
    Hub hub(server, 1, world, config, network);
    net::LoopbackLink me_link{links, {0x7F000001, 5}};
    net::LoopbackLink far_link{links, {0x0A000002, 6}};
    GameClient me(me_link, world, ClientConfig{.server = {1, 1}, .name = "Dev"});
    GameClient far(far_link, world, ClientConfig{.server = {1, 1}, .name = "Friend"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hub.update(now);
            me.update(now);
            far.update(now);
        }
    };
    run(1.5);
    CHECK(me.status() == GameClient::Status::connected && far.status() == GameClient::Status::connected);
    const auto ask = [&](GameClient& who, net::HubEditRequest request) {
        (void)who.take_hub_edit_reply();
        who.send_hub_edit(request);
        std::optional<net::HubEditReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_hub_edit_reply();
        }
        CHECK(reply.has_value());
        return reply.value_or(net::HubEditReply{});
    };
    // Someone on another machine: no.
    net::HubEditReply r = ask(far, {});
    CHECK(!r.ok && r.message.find("local game") != std::string::npos && r.entries.empty());
    // The list: nearest first, each with its file and line.
    r = ask(me, {});
    CHECK(r.ok && r.entries.size() == 4);
    const auto entry = [&](HubPlaceKind kind) -> const net::HubEditEntry* {
        for (const net::HubEditEntry& e : r.entries) {
            if (e.kind == uint8_t(kind)) return &e;
        }
        return nullptr;
    };
    const net::HubEditEntry* banker = entry(HubPlaceKind::person);
    CHECK(banker && banker->name == "Banker" && banker->file == "alpha.ini" && banker->line == 11 && banker->has_yaw);
    CHECK(banker && near(banker->position.x, -10, 1e-6) && near(banker->position.z, 10, 1e-6));
    const net::HubEditEntry* bank = entry(HubPlaceKind::vendor);
    CHECK(bank && bank->name == "Bank" && bank->file == "beta.ini" && bank->line == 6 && !bank->has_yaw);
    const Vec3 me_at = me.predicted().position;
    for (size_t i = 1; i < r.entries.size(); ++i) {
        const auto d = [&](const net::HubEditEntry& e) { return std::hypot(e.position.x - me_at.x, e.position.z - me_at.z); };
        CHECK(d(r.entries[i - 1]) <= d(r.entries[i]) + 1e-6);
    }
    // The banker moved and turned: his file's lines (the rest kept, CRLF and
    // all), and him where he stands now.
    const double east = std::numbers::pi - std::numbers::pi / 2;  // (Galaxies' 90 degrees)
    r = ask(me, {0, net::HubEditRequest::move, uint8_t(HubPlaceKind::person), 0, {-20, 0, 30}, float(east)});
    CHECK(r.ok && r.message.find("Banker moved to 20.00 30.00") != std::string::npos);
    const std::string alpha_after = slurp(dir / "alpha.ini");
    CHECK(alpha_after.find("; The banker.\r\n[npc]\r\nName = Banker\r\n") != std::string::npos);
    CHECK(alpha_after.find("Position = 20.00 30.00\r\nYaw = 90\r\n") != std::string::npos);
    CHECK(alpha_after.find("Height") == std::string::npos);
    CHECK(alpha_after.size() == alpha_text.size() + 1);  // (10.00 10.00 -> 20.00 30.00, 0 -> 90)
    run(0.5);
    const auto remotes = me.remotes();
    const bool there = std::any_of(remotes.begin(), remotes.end(), [](const net::EntityState& e) {
        return e.look > 0 && std::hypot(e.state.position.x + 20, e.state.position.z - 30) < 0.5;
    });
    CHECK(there);
    // Read again, the hub has him there.
    {
        const HubConfig again = load_hub(dir / "alpha.ini");
        CHECK(again.people.size() == 1 && near(again.people[0].position.x, -20, 1e-9) &&
              near(again.people[0].position.z, 30, 1e-9) && near(again.people[0].yaw, east, 1e-9));
    }
    // The bank: its Town file's Position, and every client's list.
    r = ask(me, {0, net::HubEditRequest::move, uint8_t(HubPlaceKind::vendor), 0, {-40, 0, 12.5}, 0});
    CHECK(r.ok);
    run(0.3);
    CHECK(slurp(dir / "beta.ini") ==
          "[town]\nName = Beta\nCenter = 0 0\nRadius = 60\n"
          "; Its bank.\n[service]\nName = Bank\nType = bank\nPosition = 40.00 12.50\n"
          "[mission_terminal]\nName = Terminal\nPosition = -5 5\n");
    for (GameClient* who : {&me, &far}) {
        CHECK(!who->vendors().empty() && near(who->vendors()[0].position.x, -40, 1e-6) &&
              near(who->vendors()[0].position.z, 12.5, 1e-6));
    }
    // Too far, or nothing of that number: no, nothing written.
    r = ask(me, {0, net::HubEditRequest::move, uint8_t(HubPlaceKind::vendor), 0, {-250, 0, 250}, 0});
    CHECK(!r.ok && r.message.find("300 m") != std::string::npos);
    r = ask(me, {0, net::HubEditRequest::move, uint8_t(HubPlaceKind::workbench), 0, {-5, 0, 5}, 0});
    CHECK(!r.ok && r.message.find("isn't written") != std::string::npos);
    CHECK(slurp(dir / "beta.ini").find("Position = 40.00 12.50\n") != std::string::npos);
    std::filesystem::remove_all(dir);
}

} // namespace

int main() {
    test_edit_section();
    test_numbers();
    test_real_hub_sources();
    test_editing_a_hub();
    return swbfo::test::finish("hub_edit_test");
}
