#include "swbfo/core/hub.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <numbers>
#include <format>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <fstream>
#include <future>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/ini.h"
#include "swbfo/core/melee_combo.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

// A hub's people's looks (its towns' people, then its escorts' followers): the
// protocol carries up to net::max_looks, and the companions' looks come after
// the hub's (GameServer::add_companion_looks), so a quarter is kept for them.
constexpr size_t hub_max_looks = net::max_looks - 256;

bool same_name(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
}

std::string trimmed(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t");
    const size_t last = text.find_last_not_of(" \t");
    return first == std::string_view::npos ? std::string() : std::string(text.substr(first, last - first + 1));
}

std::string file_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + path.string());
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// A hub file and its towns' files (Town = <file> in [hub], relative to it)
// after it, read as one (Stage 13).
// `pieces`: each file the text is made of, in order, and how many sections
// it holds (the hub file's, then each Town's).
Ini load_hub_ini(const std::filesystem::path& path,
                 std::vector<std::pair<std::filesystem::path, size_t>>* pieces = nullptr) {
    Ini ini = Ini::load(path);
    const Ini::Section* main = ini.section("hub");
    if (main == nullptr) {
        if (pieces) pieces->emplace_back(path, ini.sections().size() - 1);
        return ini;
    }
    std::string own = file_text(path);
    // BattlefieldsFrom = <hub file>: another planet's hub's battles (its
    // Battlefield, Sides, TeamSize, QueueTime and ReturnDelay), so each
    // planet's hub offers the same ones (Stage 13).
    if (const auto from = main->get("BattlefieldsFrom")) {
        const Ini other = Ini::load(path.parent_path() / *from);
        std::string lines;
        if (const Ini::Section* theirs = other.section("hub")) {
            for (const auto& [key, value] : theirs->values) {
                for (const char* wanted : {"Battlefield", "Sides", "TeamSize", "QueueTime", "ReturnDelay"}) {
                    if (same_name(key, wanted)) {
                        lines += key + " = " + value + "\n";
                    }
                }
            }
        }
        const size_t header = own.find("[hub]");
        const size_t line_end = own.find('\n', header);
        own.insert(line_end == std::string::npos ? own.size() : line_end + 1, lines);
    }
    if (pieces) pieces->emplace_back(path, ini_header_lines(own).size());
    std::string text;
    for (const auto& [key, value] : main->values) {
        if (same_name(key, "Town")) {
            // Its [town] is told its id (the file's stem: its reputation's).
            const std::filesystem::path town_path = path.parent_path() / value;
            std::string town = file_text(town_path);
            const size_t header = town.find("[town]");
            if (header != std::string::npos) {
                const size_t line_end = town.find('\n', header);
                const std::string id_line = "Id = " + town_path.stem().string() + "\n";
                if (line_end == std::string::npos) town += "\n" + id_line;
                else town.insert(line_end + 1, id_line);
            }
            if (pieces) pieces->emplace_back(town_path, ini_header_lines(town).size());
            text += "\n" + town;
        }
    }
    return Ini::parse(own + text);
}

std::string file_key(const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, ec);
    return (ec ? path.lexically_normal() : canonical).generic_string();
}

// A quest file's (or folder's) quests as another planet's (QuestBook::
// elsewhere_of), one copy for every book that knows them while any does.
std::shared_ptr<const QuestBook::Elsewhere> shared_elsewhere(const std::filesystem::path& path,
                                                            const std::string& planet) {
    static std::mutex mutex;
    static std::map<std::string, std::weak_ptr<const QuestBook::Elsewhere>> cache;
    const std::lock_guard lock(mutex);
    std::weak_ptr<const QuestBook::Elsewhere>& kept = cache[file_key(path) + "|" + planet];
    if (auto quests = kept.lock()) return quests;
    QuestBook book;
    book.load(path);
    auto quests = std::make_shared<const QuestBook::Elsewhere>(QuestBook::elsewhere_of(book, planet));
    kept = quests;
    return quests;
}

// Bug report 147: the quests every other planet's hub loads, known to this
// hub's book (QuestBook::add_elsewhere), so a journal's quests from any
// planet show in the quest log here, with their steps and planets. A hub
// only knew its own planet's and the shared ones (the Legacy's), so on Naboo
// Getting Started's were left out of the log (and counted in the wrong
// pool), though kept and saved. The planets are galaxy.ini's beside the hub
// (or, for an instance's, in instances/, a folder up); a file only one
// planet loads is its own, its untagged quests on that planet (Bake's name,
// as Hub's set_planet has it). `own`: the files this hub loaded itself.
void add_galaxy_quests(QuestBook& book, const std::filesystem::path& hub_path,
                       const std::vector<std::filesystem::path>& own) {
    std::filesystem::path galaxy_path = hub_path.parent_path() / "galaxy.ini";
    if (!std::filesystem::exists(galaxy_path)) galaxy_path = hub_path.parent_path().parent_path() / "galaxy.ini";
    if (!std::filesystem::exists(galaxy_path)) return;
    struct Source {
        std::string planet;
        std::vector<std::filesystem::path> files;
    };
    std::vector<Source> sources;
    std::map<std::string, int> planets_loading;  // file_key -> how many planets load it
    const std::string self = file_key(hub_path);
    const Ini galaxy = Ini::load(galaxy_path);
    // What its planets and instances are called, for the quest log's hints
    // ("Yavin 4", not "Yavin4"; "Corellian Corvette" for a step aboard).
    std::map<std::string, std::string> names;
    for (const Ini::Section& s : galaxy.sections()) {
        const auto name = s.get("Name");
        if (!name) continue;
        if (s.name == "planet") {
            names[normalize_planet(*name)] = *name;
            if (const auto bake = s.get("Bake")) names[normalize_planet(std::filesystem::path(*bake).filename().string())] = *name;
        } else if (s.name == "instance") {
            if (const auto id = s.get("Id")) names[normalize_planet(*id)] = *name;
        }
    }
    book.set_place_names(std::move(names));
    for (const Ini::Section& s : galaxy.sections()) {
        const auto hub_file = s.get("Hub");
        const auto bake = s.get("Bake");
        if (s.name != "planet" || !hub_file || !bake) continue;
        const std::filesystem::path other = galaxy_path.parent_path() / *hub_file;
        if (!std::filesystem::exists(other)) continue;
        const Ini other_ini = Ini::load(other);
        const Ini::Section* main = other_ini.section("hub");
        if (main == nullptr) continue;
        Source source{std::filesystem::path(*bake).filename().string(), {}};
        for (const auto& [key, value] : main->values) {
            if (!same_name(key, "Quests")) continue;
            const std::filesystem::path file = other.parent_path() / value;
            ++planets_loading[file_key(file)];
            source.files.push_back(file);
        }
        if (file_key(other) != self) sources.push_back(std::move(source));
    }
    std::set<std::string> known;
    for (const std::filesystem::path& file : own) known.insert(file_key(file));
    for (const Source& source : sources) {
        for (const std::filesystem::path& file : source.files) {
            const std::string key = file_key(file);
            if (!known.insert(key).second) continue;
            book.add_elsewhere(shared_elsewhere(file, planets_loading[key] == 1 ? source.planet : std::string()));
        }
    }
}

// The standard rounds a battle leaves a player, all their stacks together
// (the results line); with none listed (no stack), the loadout in hand's.
int standard_rounds_left(const PlayerResult& player) {
    int sum = -1;
    for (const StackAmmoLeft& s : player.ammo_left) {
        if (s.ammo_class == AmmoClass::standard) sum = std::max(sum, 0) + s.left;
    }
    return sum >= 0 ? sum : player.remaining_std_ammo;
}

} // namespace

std::array<int, 2> teams_for_sides(const Battlefield& field, const std::array<std::string, 2>& sides) {
    std::array<int, 2> teams{};
    for (size_t side = 0; side < 2; ++side) {
        const auto it = std::find_if(field.teams.begin(), field.teams.end(),
                                     [&](const Team& team) { return same_name(team.name, sides[side]); });
        if (it == field.teams.end()) {
            throw std::runtime_error(std::format("{} has no team named {}", field.name, sides[side]));
        }
        teams[side] = int(it - field.teams.begin());
    }
    if (teams[0] == teams[1]) {
        throw std::runtime_error(std::format("{}: both sides are its {}", field.name, sides[0]));
    }
    return teams;
}

std::vector<DraftedBot> draft_battle_bots(const std::vector<BotProfileEntry>& roster, const Battlefield& field,
                                          int count, std::array<int, 2> assigned, const ClientConfig& base,
                                          const ItemCatalog* catalog, std::mt19937_64& random,
                                          const std::function<bool(const std::string&)>& name_taken) {
    // Each side's pool in a shuffled order: each bot drafted at random (its
    // every-match bots first: draft_order).
    std::array<std::vector<const BotProfileEntry*>, 2> pools{
        draft_order(roster_for_faction(roster, field.teams[0].name), random),
        draft_order(roster_for_faction(roster, field.teams[1].name), random),
    };
    std::array<size_t, 2> faction_cursor{};
    std::vector<DraftedBot> out;
    out.reserve(size_t(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const int team = assigned[0] <= assigned[1] ? 0 : 1;
        ++assigned[size_t(team)];
        DraftedBot bot;
        bot.config = base;
        bot.config.team = team;
        const auto& pool = pools[size_t(team)];
        if (!pool.empty()) {
            const BotProfileEntry* picked = nullptr;
            std::string chosen_name;
            for (size_t attempt = 0; attempt < pool.size(); ++attempt) {
                const BotProfileEntry* cand = pool[(faction_cursor[size_t(team)] + attempt) % pool.size()];
                const bool name_used =
                    (name_taken && name_taken(cand->name)) ||
                    std::any_of(out.begin(), out.end(),
                                [&](const DraftedBot& existing) { return existing.config.name == cand->name; });
                if (!name_used) {
                    picked = cand;
                    chosen_name = cand->name;
                    faction_cursor[size_t(team)] += attempt + 1;
                    break;
                }
            }
            if (picked == nullptr) {
                picked = pool[faction_cursor[size_t(team)]++ % pool.size()];
                chosen_name = std::format("{} #{}", picked->name, i + 1);
            }
            bot.config.name = std::move(chosen_name);
            bot.entry = picked;
            bot.profile = PlayerProfile{picked->species, picked->gender, picked->appearance};
            bot.loadouts = build_bot_loadouts(*picked, catalog);
            bot.config.loadout_weights = bot_loadout_weights(*picked);
        } else {
            bot.config.name = std::format("Bot {}", i + 1);
        }
        out.push_back(std::move(bot));
    }
    return out;
}

HubConfig load_hub(const std::filesystem::path& path) {
    std::vector<std::pair<std::filesystem::path, size_t>> pieces;
    const Ini ini = load_hub_ini(path, &pieces);
    const std::string where = path.string();
    const Ini::Section* main = ini.section("hub");
    if (main == nullptr) {
        throw std::runtime_error(where + ": no [hub] section");
    }
    HubConfig hub;
    hub.name = main->get("Name").value_or(path.stem().string());
    if (const auto standing = main->get("SpaceStanding")) {
        std::istringstream fields(*standing);
        if (!(fields >> hub.space_standing_group >> hub.space_standing_win >> hub.space_standing_loss)) {
            throw std::runtime_error(where + ": SpaceStanding needs a group, a win's and a loss's standing");
        }
    }
    if (const auto spawn = main->get("Spawn")) {
        std::istringstream fields(*spawn);
        double x = 0, z = 0;
        if (!(fields >> x >> z)) {
            throw std::runtime_error(where + ": Spawn needs x z");
        }
        hub.spawn = Vec3{-x, 0, z};
    }
    if (const auto cloning = main->get("CloningFacility")) {
        std::istringstream fields(*cloning);
        double x = 0, z = 0;
        if (!(fields >> x >> z)) {
            throw std::runtime_error(where + ": CloningFacility needs x z");
        }
        hub.cloning_facility = Vec3{-x, 0, z};
    }
    for (const auto& [key, value] : main->values) {
        if (!same_name(key, "Battlefield")) {
            continue;
        }
        const std::filesystem::path battlefield_path = path.parent_path() / value;
        HubBattlefield battlefield{battlefield_path.stem().string(), load_battlefield(battlefield_path)};
        battlefield.path = battlefield_path;
        hub.battlefields.push_back(std::move(battlefield));
    }
    {
        // An instance's hub (E1) needs no battles: nobody queues from it.
        const std::string instance = main->get("Instance").value_or("no");
        hub.instance = same_name(instance, "yes") || same_name(instance, "true") || instance == "1";
    }
    if (hub.battlefields.empty() && !hub.instance) {
        throw std::runtime_error(where + ": no Battlefield");
    }
    // Sides = Rebellion, Empire [, Republic, Separatists]; by default the first battlefield's teams.
    if (const auto sides = main->get("Sides")) {
        std::string_view rest = *sides;
        while (!rest.empty()) {
            const size_t comma = rest.find(',');
            const std::string side = trimmed(rest.substr(0, comma));
            if (!side.empty()) hub.sides.push_back(side);
            rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
        }
        if (hub.sides.size() != 2 && hub.sides.size() != 4) {
            throw std::runtime_error(where + ": Sides needs 2 or 4 comma-separated names");
        }
    } else if (!hub.battlefields.empty()) {
        hub.sides = {hub.battlefields[0].field.teams[0].name, hub.battlefields[0].field.teams[1].name};
    } else {
        hub.sides = {"Rebellion", "Empire"};
    }
    for (HubBattlefield& battlefield : hub.battlefields) {
        if (hub.sides.size() == 2) {
            try {
                battlefield.teams = teams_for_sides(battlefield.field, {hub.sides[0], hub.sides[1]});
                battlefield.sides = {0, 1};
            } catch (const std::runtime_error& error) {
                throw std::runtime_error(where + ": " + error.what());
            }
        } else {
            // Find which pair of hub sides fights on this battlefield (e.g. GCW or Clone Wars).
            int found_count = 0;
            for (int si = 0; si < int(hub.sides.size()) && found_count < 2; ++si) {
                const auto it = std::find_if(battlefield.field.teams.begin(), battlefield.field.teams.end(),
                                             [&](const Team& team) { return same_name(team.name, hub.sides[size_t(si)]); });
                if (it != battlefield.field.teams.end()) {
                    battlefield.sides[size_t(found_count)] = si;
                    battlefield.teams[size_t(found_count)] = int(it - battlefield.field.teams.begin());
                    ++found_count;
                }
            }
            if (found_count != 2 || battlefield.teams[0] == battlefield.teams[1]) {
                throw std::runtime_error(
                    std::format("{}: {}'s teams ({} / {}) do not match hub Sides", where, battlefield.field.name,
                                battlefield.field.teams[0].name, battlefield.field.teams[1].name));
            }
        }
    }
    hub.team_size = std::clamp(int(main->number("TeamSize", hub.team_size)), 1, 32);
    hub.city_battle_interval = std::max(0.0, main->number("CityBattleInterval", 0));  // docs/CITY_BATTLES.md
    hub.queue_time = std::max(0.0, main->number("QueueTime", hub.queue_time));
    hub.return_delay = std::max(0.0, main->number("ReturnDelay", hub.return_delay));
    // Its people. A look per template, in the order they come.
    const auto look_of = [&](const std::string& template_name) {
        const auto it = std::find(hub.looks.begin(), hub.looks.end(), template_name);
        if (it != hub.looks.end()) {
            return int(it - hub.looks.begin());
        }
        if (hub.looks.size() >= hub_max_looks) {
            throw std::runtime_error(std::format("{}: more than {} kinds of people", where, hub_max_looks));
        }
        hub.looks.push_back(template_name);
        return int(hub.looks.size() - 1);
    };
    const auto point = [&](std::string_view text, const std::string& what) {
        std::istringstream fields{std::string(text)};
        double x = 0, z = 0;
        if (!(fields >> x >> z)) {
            throw std::runtime_error(where + ": " + what + " needs x z");
        }
        return Vec3{-x, 0, z};  // Galaxies to game coordinates
    };
    // BattlePost = x z <name>: a city battle's post placed by hand (docs/CITY_BATTLES.md).
    const auto battle_post = [&](std::string_view text) {
        std::istringstream fields{std::string(text)};
        double x = 0, z = 0;
        if (!(fields >> x >> z)) throw std::runtime_error(where + ": BattlePost needs x z <name>");
        std::string name;
        std::getline(fields >> std::ws, name);
        CommandPost post;
        post.name = "battle_post";
        post.label = name.empty() ? "Command Post" : name;
        post.position = Vec3{-x, 0, z};
        post.radius = 8;
        post.spawn_radius = 5;
        return post;
    };
    // LandingPad = x z yaw large|small: a starport's landing pad placed by
    // hand (docs/CITY_BATTLES.md, Part 3), Galaxies x z and yaw (degrees).
    const auto landing_pad = [&](std::string_view text) {
        std::istringstream fields{std::string(text)};
        double x = 0, z = 0, yaw = 0;
        std::string size;
        if (!(fields >> x >> z >> yaw >> size) || (!same_name(size, "large") && !same_name(size, "small"))) {
            throw std::runtime_error(where + ": LandingPad needs x z yaw large|small");
        }
        return HubTown::LandingPad{Vec3{-x, 0, z}, std::numbers::pi - yaw * std::numbers::pi / 180, same_name(size, "large")};
    };
    const auto shuttleport = [&](std::string_view text) {
        std::istringstream fields{std::string(text)};
        double x = 0, z = 0;
        int quarter = 0;
        if (!(fields >> x >> z)) throw std::runtime_error(where + ": Shuttleport needs x z [quarter turns]");
        fields >> quarter;
        return HubTown::Shuttleport{Vec3{-x, 0, z}, ((quarter % 4) + 4) % 4};
    };
    // Where each placed thing is written (docs/HUB_EDITOR.md): the merged
    // text's section, as its file's own.
    const auto source = [&](HubPlaceKind kind, size_t index, const Ini::Section& s) {
        size_t at = size_t(&s - ini.sections().data());
        for (const auto& [file, count] : pieces) {
            if (at <= count) {
                hub.sources.push_back({kind, uint32_t(index), file, at});
                return;
            }
            at -= count;
        }
    };
    // A town's sections follow its [town] (the hub file's own come first).
    std::string town_id = path.stem().string();
    std::string town_name = hub.name;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name == "town") {
            town_id = s.get("Id").value_or(town_id);
            town_name = s.get("Name").value_or("Town");
        }
        if (s.name == "npc") {
            HubPerson person;
            const auto template_name = s.get("Template");
            if (!template_name) {
                throw std::runtime_error(where + ": an [npc] needs a Template");
            }
            person.look = look_of(*template_name);
            person.name = s.get("Name").value_or("Citizen");
            person.position = point(s.get("Position").value_or(""), "an [npc]'s Position");
            person.position.y = s.number("Height", 0.0);  // a floor's, indoors (absolute)
            // Galaxies' yaw faces +Z at 0 and turns toward +X; the game's faces -Z.
            person.yaw = std::numbers::pi - s.number("Yaw", 0) * std::numbers::pi / 180;
            {
                const std::string pose = s.get("Pose").value_or("stand");
                person.pose = same_name(pose, "sit") ? 1 : same_name(pose, "dead") ? hub_pose_dead : 0;
            }
            person.radius = std::clamp(s.number("Radius", 0), 0.0, 5.0);
            if (const auto route = s.get("Route")) {
                std::string_view rest = *route;
                while (!rest.empty()) {
                    const size_t semicolon = rest.find(';');
                    const std::string_view part = rest.substr(0, semicolon);
                    if (part.find_first_not_of(" \t") != std::string_view::npos) {
                        person.route.push_back(point(part, "a Route's point"));
                    }
                    rest = semicolon == std::string_view::npos ? std::string_view() : rest.substr(semicolon + 1);
                }
            }
            source(HubPlaceKind::person, hub.people.size(), s);
            hub.people.push_back(std::move(person));
        } else if (s.name == "quartermaster") {
            net::Quartermaster qm;
            qm.name = s.get("Name").value_or("Quartermaster");
            qm.faction = s.get("Faction").value_or("neutral");
            // One without a Faction is its town's: it sells the town's
            // blueprints for its reputation (docs/CRAFTING.md). One with a
            // Group is a guild faction's (Jabba's, the RSF's): its name
            // comes from the catalog's [group].
            // One with a TokenVendor sells for heroic tokens (docs/DUNGEONS.md, E5).
            if (const auto group = s.get("Group")) {
                qm.town = group_reputation_key(*group);
            } else if (const auto tokens = s.get("TokenVendor")) {
                qm.town = token_vendor_key(*tokens);
                qm.town_name = qm.name;
            } else if (!s.get("Faction")) {
                qm.town = town_id;
                qm.town_name = town_name;
            }
            qm.position = point(s.get("Position").value_or(""), "a [quartermaster]'s Position");
            qm.position.y = s.number("Height", 0.0);  // a floor's, indoors (absolute)
            qm.radius = s.number("Radius", qm.radius);
            source(HubPlaceKind::quartermaster, hub.quartermasters.size(), s);
            hub.quartermasters.push_back(std::move(qm));
        } else if (s.name == "recruiter") {
            net::Recruiter r;
            r.name = s.get("Name").value_or("War Terminal");
            r.position = point(s.get("Position").value_or(""), "a [recruiter]'s Position");
            r.position.y = s.number("Height", 0.0);
            r.radius = s.number("Radius", r.radius);
            // Type = both (a War Terminal: every mode, ground and space; the
            // default), or ground or space for a test hub's.
            const std::string type = s.get("Type").value_or("");
            if (same_name(type, "space")) {
                r.kind = net::Recruiter::space;
            } else if (same_name(type, "ground")) {
                r.kind = net::Recruiter::ground;
            } else if (type.empty() || same_name(type, "both")) {
                r.kind = net::Recruiter::both;
            } else {
                throw std::runtime_error(where + ": a [recruiter]'s Type is ground, space or both");
            }
            source(HubPlaceKind::recruiter, hub.recruiters.size(), s);
            hub.recruiters.push_back(std::move(r));
        } else if (s.name == "mission_terminal") {
            net::MissionTerminal t;
            t.name = s.get("Name").value_or("Mission Terminal");
            t.kind = s.get("Type").value_or("general");
            t.position = point(s.get("Position").value_or(""), "a [mission_terminal]'s Position");
            t.position.y = s.number("Height", 0.0);
            t.radius = s.number("Radius", 3);
            source(HubPlaceKind::mission_terminal, hub.mission_terminals.size(), s);
            hub.mission_terminals.push_back(std::move(t));
        } else if (s.name == "workbench") {
            net::Workbench wb;
            wb.name = s.get("Name").value_or("Workbench");
            wb.kind = s.get("Type").value_or("general");
            wb.position = point(s.get("Position").value_or(""), "a [workbench]'s Position");
            wb.position.y = s.number("Height", 0.0);
            wb.radius = s.number("Radius", 4);
            source(HubPlaceKind::workbench, hub.workbenches.size(), s);
            hub.workbenches.push_back(std::move(wb));
        } else if (s.name == "vendor") {
            net::Vendor v;
            v.name = s.get("Name").value_or("Vendor");
            v.kind = s.get("Type").value_or("gear_vendor");
            v.position = point(s.get("Position").value_or(""), "a [vendor]'s Position");
            v.position.y = s.number("Height", 0.0);
            v.radius = s.number("Radius", v.radius);
            source(HubPlaceKind::vendor, hub.vendors.size(), s);
            hub.vendors.push_back(std::move(v));
        } else if (s.name == "service") {
            // A service point: Type = trainer (Profession = ids, comma-separated), bank, clinic, cloning,
            // bazaar, newsnet, gambling or data_terminal.
            net::Vendor v;
            v.name = s.get("Name").value_or("Service");
            v.kind = s.get("Type").value_or("bank");
            v.detail = s.get("Profession").value_or(s.get("Detail").value_or(""));
            v.position = point(s.get("Position").value_or(""), "a [service]'s Position");
            v.position.y = s.number("Height", 0.0);
            v.radius = s.number("Radius", v.radius);
            source(HubPlaceKind::vendor, hub.vendors.size(), s);
            hub.vendors.push_back(std::move(v));
        } else if (s.name == "target") {
            HubRangeTarget rt;
            rt.name = s.get("Name").value_or("Target");
            rt.position = point(s.get("Position").value_or(""), "a [target]'s Position");
            rt.patrol_end = s.get("Patrol") ? point(*s.get("Patrol"), "a [target]'s Patrol") : rt.position;
            rt.speed = s.number("Speed", 0.0);
            rt.health = s.number("Health", 400.0);
            rt.mitigation = s.number("Mitigation", 0.0);
            rt.respawn = s.number("Respawn", 2.5);
            hub.range_targets.push_back(std::move(rt));
        } else if (s.name == "crowd") {
            HubCrowd crowd;
            crowd.count = std::clamp(int(s.number("Count", 0)), 0, 200);
            for (const auto& [key, value] : s.values) {
                if (same_name(key, "Template")) {
                    crowd.looks.push_back(look_of(value));
                }
            }
            std::istringstream area(s.get("Area").value_or(""));
            double x = 0, z = 0, radius = 0;
            if (crowd.count > 0 && (!(area >> x >> z >> radius) || radius <= 0 || crowd.looks.empty())) {
                throw std::runtime_error(where + ": a [crowd] needs Area = x z radius and a Template");
            }
            crowd.center = {-x, 0, z};
            crowd.radius = radius;
            if (hub.crowds.empty()) {
                hub.crowd = crowd;
            }
            hub.crowds.push_back(std::move(crowd));
        } else if (s.name == "town") {
            // Another of the planet's towns (Stage 13).
            HubTown town;
            town.id = town_id;
            town.name = s.get("Name").value_or("Town");
            town.center = point(s.get("Center").value_or(""), "a [town]'s Center");
            town.radius = std::max(50.0, s.number("Radius", town.radius));
            for (const auto& [key, value] : s.values) {
                if (same_name(key, "CloningFacility")) {
                    town.cloning.push_back(point(value, "a [town]'s CloningFacility"));
                } else if (same_name(key, "BattlePost")) {
                    town.battle_posts.push_back(battle_post(value));
                } else if (same_name(key, "BattleStaging")) {
                    town.battle_staging.push_back(point(value, "a [town]'s BattleStaging"));
                } else if (same_name(key, "LandingPad")) {
                    town.landing_pads.push_back(landing_pad(value));
                } else if (same_name(key, "Shuttleport")) {
                    town.shuttleport = shuttleport(value);
                } else if (same_name(key, "ShuttleportType")) {
                    town.shuttleport_type = value;
                }
            }
            hub.towns.push_back(std::move(town));
        } else if (s.name == "zone") {
            // A zone with its own rules (docs/THEMEPARKS.md, T9): Area = x0 z0 x1 z1
            // (a Galaxies box; repeated: several), NoVehicles = yes, Hazard = <stat
            // modifier> (repeated), HazardName, HazardMinutes, Immune (an effect's
            // name), ImmuneHint; MinHeight and MaxHeight (Galaxies heights), Damage =
            // <fraction of max health> <seconds>, DamageText, ImmuneWorn = <item id
            // globs> (docs/DUNGEONS.md, D1).
            MapZone zone;
            zone.name = s.get("Name").value_or("Zone");
            bool first = true;
            for (const auto& [key, value] : s.values) {
                if (!same_name(key, "Area")) continue;
                std::istringstream box(value);
                double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
                if (!(box >> x0 >> z0 >> x1 >> z1)) {
                    throw std::runtime_error(where + ": [zone] " + zone.name + ": bad Area '" + value + "' (x0 z0 x1 z1, Galaxies)");
                }
                const MapZone::Box b{std::min(-x0, -x1), std::min(z0, z1), std::max(-x0, -x1), std::max(z0, z1)};
                if (first) {
                    zone.min_x = b.min_x;
                    zone.min_z = b.min_z;
                    zone.max_x = b.max_x;
                    zone.max_z = b.max_z;
                    first = false;
                } else {
                    zone.more.push_back(b);
                }
            }
            if (first) throw std::runtime_error(where + ": a [zone] needs Area = x0 z0 x1 z1 (Galaxies)");
            zone.min_y = s.number("MinHeight", zone.min_y);
            zone.max_y = s.number("MaxHeight", zone.max_y);
            if (const auto damage = s.get("Damage")) {
                std::istringstream in(*damage);
                if (!(in >> zone.damage >> zone.damage_every) || zone.damage <= 0 || zone.damage > 1 ||
                    zone.damage_every < 1) {
                    throw std::runtime_error(where + ": [zone] " + zone.name +
                                             ": Damage = <fraction of max health, 0-1> <seconds, at least 1> [type]");
                }
                std::string type;
                if (in >> type) {
                    const auto named = damage_type_from_name(type);
                    if (!named) throw std::runtime_error(where + ": [zone] " + zone.name + ": no damage type " + type);
                    zone.damage_type = *named;
                }
            }
            zone.damage_text = s.get("DamageText").value_or("");
            {
                std::string item;
                std::istringstream list(s.get("ImmuneWorn").value_or(""));
                while (std::getline(list, item, ',')) {
                    const size_t a = item.find_first_not_of(" \t"), b = item.find_last_not_of(" \t");
                    if (a != std::string::npos) zone.immune_worn.push_back(item.substr(a, b - a + 1));
                }
            }
            zone.no_vehicles = same_name(s.get("NoVehicles").value_or("no"), "yes");
            for (const auto& [key, value] : s.values) {
                if (same_name(key, "Hazard")) zone.hazard.push_back(parse_stat_modifier(value, where + ": " + zone.name));
            }
            zone.hazard_name = s.get("HazardName").value_or(zone.name);
            zone.hazard_minutes = std::max(0.1, s.number("HazardMinutes", zone.hazard_minutes));
            zone.immune = s.get("Immune").value_or("");
            zone.immune_hint = s.get("ImmuneHint").value_or("");
            hub.zones.push_back(std::move(zone));
        } else if (s.name == "gate") {
            MapGate gate;
            gate.name = s.get("Name").value_or("Door");
            const auto pair = [&](const char* key, bool needed) -> std::optional<std::pair<double, double>> {
                std::istringstream in(s.get(key).value_or(""));
                double x = 0, z = 0;
                if (in >> x >> z) return std::pair{x, z};
                if (needed) throw std::runtime_error(where + ": [gate] " + gate.name + " needs " + key + " = x z (Galaxies)");
                return std::nullopt;
            };
            const auto [fx, fz] = *pair("From", true);
            const auto [tx, tz] = *pair("To", true);
            const auto [ox, oz] = *pair("Outside", true);
            const double floor = s.number("Floor", 0);
            gate.from = {-fx, floor, fz};
            gate.to = {-tx, floor, tz};
            gate.outside = {-ox, floor, oz};
            gate.height = std::max(0.5, s.number("Height", gate.height));
            if (const auto panel = s.get("Panel")) {
                std::istringstream in(*panel);
                double x = 0, z = 0, y = std::numeric_limits<double>::quiet_NaN();
                if (!(in >> x >> z)) throw std::runtime_error(where + ": [gate] " + gate.name + ": Panel = x z [y]");
                in >> y;
                gate.has_panel = true;
                gate.panel = {-x, y, z};
            }
            gate.panel_look = s.get("PanelLook").value_or(gate.panel_look);
            gate.trade = s.get("Trade").value_or("");
            if (!gate.trade.empty()) {
                std::istringstream in(gate.trade);
                if (!(in >> gate.trade >> gate.trade_level)) {
                    throw std::runtime_error(where + ": [gate] " + gate.name + ": Trade = <profession> <level>");
                }
            }
            {
                std::string item;
                std::istringstream list(s.get("Needs").value_or(""));
                while (std::getline(list, item, ',')) {
                    std::erase_if(item, [](char c) { return c == ' ' || c == '\t'; });
                    if (!item.empty()) gate.needs.push_back(item);
                }
            }
            gate.quest = s.get("Quest").value_or("");  // (a comma list: any of them)
            std::erase_if(gate.quest, [](char c) { return c == ' ' || c == '\t'; });
            gate.key = s.get("Key").value_or("");  // (a comma list: any of them)
            std::erase_if(gate.key, [](char c) { return c == ' ' || c == '\t'; });
            gate.keep_key = same_name(s.get("KeepKey").value_or("no"), "yes");
            if (same_name(s.get("Code").value_or(""), "random")) {
                gate.code_random = true;  // (picked as the hub starts)
            } else {
                gate.code = int(s.number("Code", 0));
            }
            if (gate.code < 0) throw std::runtime_error(where + ": [gate] " + gate.name + ": Code is a positive number");
            gate.needs_flag = s.get("Requires").value_or("");
            gate.locked_text = s.get("LockedText").value_or("");
            for (const auto& [key, value] : s.values) {
                if (!same_name(key, "Guard")) continue;
                std::istringstream in(value);
                std::string type;
                int count = 1;
                if (!(in >> type)) continue;
                if (!(in >> count)) count = 1;
                gate.guards.emplace_back(type, std::clamp(count, 1, 12));
            }
            gate.key_holder = s.get("KeyHolder").value_or("");
            gate.reset = std::max(10.0, s.number("Reset", gate.reset));
            gate.reach = std::max(2.0, s.number("Reach", gate.reach));
            hub.gates.push_back(std::move(gate));
        } else if (s.name == "forge") {
            // A forge (E7): a panel alone, kept in hub.gates with from, to
            // and outside all at it (no doorway: nothing is shut).
            MapGate gate;
            gate.name = s.get("Name").value_or("Forge");
            std::istringstream panel(s.get("Panel").value_or(""));
            double x = 0, z = 0, y = std::numeric_limits<double>::quiet_NaN();
            if (!(panel >> x >> z)) throw std::runtime_error(where + ": [forge] " + gate.name + " needs Panel = x z [y] (Galaxies)");
            panel >> y;
            gate.has_panel = true;
            gate.panel = {-x, y, z};
            gate.from = gate.to = gate.outside = {-x, std::isnan(y) ? 0.0 : y, z};
            gate.height = 0;
            gate.panel_look = s.get("PanelLook").value_or(gate.panel_look);
            std::istringstream trade(s.get("Trade").value_or(""));
            if (!(trade >> gate.trade >> gate.trade_level)) {
                throw std::runtime_error(where + ": [forge] " + gate.name + " needs Trade = <profession> <level>");
            }
            MapGate::Forge forge;
            std::string item;
            std::istringstream inputs(s.get("Inputs").value_or(""));
            while (std::getline(inputs, item, ',')) {
                std::erase_if(item, [](char c) { return c == ' ' || c == '\t'; });
                if (!item.empty()) forge.inputs.push_back(item);
            }
            for (const auto& [key, value] : s.values) {
                if (!same_name(key, "Recipe")) continue;
                // "<item> <made>", then ": <need>, <a>/<b>, ..." for needs of its own.
                const size_t colon = value.find(':');
                std::istringstream in(value.substr(0, colon));
                MapGate::Forge::Recipe recipe;
                std::string extra;
                if (!(in >> recipe.from >> recipe.made) || (in >> extra)) {
                    throw std::runtime_error(where + ": [forge] " + gate.name +
                                             ": Recipe = <item> <item> [: <need>, <item>/<item>, ...]");
                }
                if (colon != std::string::npos) {
                    std::vector<std::vector<std::string>> needs;
                    std::istringstream list(value.substr(colon + 1));
                    std::string need;
                    while (std::getline(list, need, ',')) {
                        std::erase_if(need, [](char c) { return c == ' ' || c == '\t'; });
                        if (need.empty()) continue;
                        std::vector<std::string> choice;
                        std::istringstream alternatives(need);
                        for (std::string one; std::getline(alternatives, one, '/');) {
                            if (!one.empty()) choice.push_back(one);
                        }
                        if (!choice.empty()) needs.push_back(std::move(choice));
                    }
                    if (needs.empty()) throw std::runtime_error(where + ": [forge] " + gate.name + ": Recipe " + recipe.from + ": nothing after ':'");
                    recipe.needs = std::move(needs);
                }
                forge.recipes.push_back(std::move(recipe));
            }
            if (forge.recipes.empty()) throw std::runtime_error(where + ": [forge] " + gate.name + " has no Recipe");
            std::istringstream exit(s.get("Exit").value_or(""));
            double ex = 0, ez = 0, ey = std::numeric_limits<double>::quiet_NaN();
            if (!(exit >> ex >> ez)) throw std::runtime_error(where + ": [forge] " + gate.name + " needs Exit = x z [y] (Galaxies)");
            exit >> ey;
            forge.exit = {-ex, ey, ez};
            forge.eject_after = std::max(0.0, s.number("EjectAfter", forge.eject_after));
            gate.forge = std::move(forge);
            gate.reach = std::max(2.0, s.number("Reach", 40.0));
            hub.gates.push_back(std::move(gate));
        } else if (s.name == "switch" || s.name == "container" || s.name == "exit" || s.name == "console") {
            // A switch, a container (D2), an exit (E1) or a console (D3): a
            // panel alone, kept in hub.gates as a forge is.
            const bool is_switch = s.name == "switch";
            const bool is_exit = s.name == "exit";
            const bool is_console = s.name == "console";
            MapGate gate;
            gate.name = s.get("Name").value_or(is_switch    ? "Switch"
                                               : is_exit    ? "Exit"
                                               : is_console ? "Console"
                                                            : "Container");
            gate.needs_flag = s.get("Requires").value_or("");
            gate.locked_text = s.get("LockedText").value_or("");
            for (const auto& [key, value] : s.values) {
                // A console's crew at its first use; a container's guard each time it's looted.
                if (!same_name(key, "Guard")) continue;
                std::istringstream in(value);
                std::string type;
                int count = 1;
                if (!(in >> type)) continue;
                if (!(in >> count)) count = 1;
                gate.guards.emplace_back(type, std::clamp(count, 1, 12));
            }
            std::istringstream panel(s.get("Panel").value_or(s.get("Position").value_or("")));
            double x = 0, z = 0, y = std::numeric_limits<double>::quiet_NaN();
            if (!(panel >> x >> z)) {
                throw std::runtime_error(where + ": [" + s.name + "] " + gate.name + " needs Panel = x z [y] (Galaxies)");
            }
            panel >> y;
            gate.has_panel = true;
            gate.panel = {-x, y, z};
            gate.from = gate.to = gate.outside = {-x, std::isnan(y) ? 0.0 : y, z};
            gate.height = 0;
            gate.panel_look = s.get("PanelLook").value_or(s.get("Look").value_or(gate.panel_look));
            {
                std::string item;
                std::istringstream list(s.get("Needs").value_or(""));
                while (std::getline(list, item, ',')) {
                    std::erase_if(item, [](char c) { return c == ' ' || c == '\t'; });
                    if (!item.empty()) gate.needs.push_back(item);
                }
            }
            if (is_exit) {
                gate.exit = true;
            } else if (is_console) {
                MapGate::Console console;
                console.text = s.get("Text").value_or("");
                console.tells = s.get("Tells").value_or("");
                console.sets = s.get("Sets").value_or("");
                console.gives = s.get("Item").value_or("");
                console.event = s.get("Event").value_or("");
                console.missing_text = s.get("MissingText").value_or("");
                console.choice = s.get("Choice").value_or("");
                if (!console.choice.empty() && !same_name(console.choice, "lowest") &&
                    !same_name(console.choice, "highest")) {
                    throw std::runtime_error(where + ": [console] " + gate.name + ": Choice = lowest or highest");
                }
                if (!console.choice.empty()) console.choice = same_name(console.choice, "lowest") ? "lowest" : "highest";
                if (const auto values = s.get("Values")) {
                    std::istringstream in(*values);
                    auto& v = console.values;
                    if (console.choice.empty() || !(in >> v[0] >> v[1] >> v[2]) || v[0] <= 0 || v[1] <= 0 || v[2] <= 0 ||
                        v[0] == v[1] || v[1] == v[2] || v[0] == v[2]) {
                        throw std::runtime_error(where + ": [console] " + gate.name + ": Values = three numbers, with a Choice");
                    }
                }
                gate.console = std::move(console);
            } else if (is_switch) {
                std::istringstream clears(s.get("Clears").value_or(""));
                if (!(clears >> gate.clears_minutes) || gate.clears_minutes <= 0 ||
                    !std::getline(clears >> std::ws, gate.clears_zone) || gate.clears_zone.empty()) {
                    throw std::runtime_error(where + ": [switch] " + gate.name + " needs Clears = <minutes> <zone name>");
                }
                gate.clears_text = s.get("Text").value_or("");
            } else {
                gate.loot_table = s.get("Loot").value_or("");
                gate.gives = s.get("Item").value_or("");
                if (gate.loot_table.empty() == gate.gives.empty()) {
                    throw std::runtime_error(where + ": [container] " + gate.name + " needs Loot = <table> or Item = <item>");
                }
                gate.loot_level = std::clamp(int(s.number("Level", 0)), 0, 100);
                gate.refill = std::max(10.0, s.number("Refill", gate.refill));
            }
            gate.reach = 0;
            hub.gates.push_back(std::move(gate));
        }
    }
    if (hub.recruiters.empty() && !hub.instance) {
        throw std::runtime_error(where + ": no [recruiter] sections");
    }
    // The hub's own town, first: its center (else where players start), its
    // radius and cloning facilities.
    {
        HubTown own;
        own.id = path.stem().string();
        own.name = hub.name;
        if (const auto center = main->get("Center")) {
            own.center = point(*center, "Center");
        } else if (hub.spawn) {
            own.center = *hub.spawn;
        }
        own.radius = std::max(50.0, main->number("Radius", 700));
        for (const auto& [key, value] : main->values) {
            if (same_name(key, "CloningFacility")) {
                own.cloning.push_back(point(value, "CloningFacility"));
            } else if (same_name(key, "BattlePost")) {
                own.battle_posts.push_back(battle_post(value));
            } else if (same_name(key, "BattleStaging")) {
                own.battle_staging.push_back(point(value, "BattleStaging"));
            } else if (same_name(key, "LandingPad")) {
                own.landing_pads.push_back(landing_pad(value));
            }
        }
        hub.towns.insert(hub.towns.begin(), std::move(own));
    }
    // Spawns = repeated: the planet's, then more merged in (the Legacy's
    // enemies and camps: docs/LEGACY.md).
    for (const auto& [key, value] : main->values) {
        if (!same_name(key, "Spawns")) continue;
        WorldSpawns more = load_world_spawns(path.parent_path() / value);
        for (HubSource src : more.sources) {
            if (hub.spawns) {
                src.index += uint32_t(src.kind == HubPlaceKind::lair ? hub.spawns->lairs.size() : hub.spawns->camps.size());
            }
            hub.sources.push_back(std::move(src));
        }
        more.sources.clear();
        if (!hub.spawns) {
            hub.spawns = std::move(more);
            continue;
        }
        for (CreatureArchetype& c : more.creatures) hub.spawns->creatures.push_back(std::move(c));
        for (LairSpawn& l : more.lairs) hub.spawns->lairs.push_back(std::move(l));
        for (BanditArchetype& b : more.bandits) hub.spawns->bandits.push_back(std::move(b));
        for (CampSpawn& c : more.camps) hub.spawns->camps.push_back(std::move(c));
        for (EncounterConfig& e : more.encounters) hub.spawns->encounters.push_back(std::move(e));
        for (WardType& w : more.wards) hub.spawns->wards.push_back(std::move(w));
    }
    if (hub.spawns) {
        // An encounter's foes are the spawns' types (one it can't make would be won at once).
        for (const EncounterConfig& e : hub.spawns->encounters) {
            const auto known = [&](const std::string& type) {
                return std::any_of(hub.spawns->creatures.begin(), hub.spawns->creatures.end(),
                                   [&](const CreatureArchetype& c) { return c.id == type; }) ||
                       std::any_of(hub.spawns->bandits.begin(), hub.spawns->bandits.end(),
                                   [&](const BanditArchetype& b) { return b.id == type; });
            };
            for (const EncounterBoss& b : e.bosses) {
                if (!known(b.type)) throw std::runtime_error(std::format("{}: encounter {}: no type {}", path.string(), e.name, b.type));
            }
            for (const EncounterWave& w : e.waves) {
                if (!known(w.type)) throw std::runtime_error(std::format("{}: encounter {}: no type {}", path.string(), e.name, w.type));
            }
        }
        // Its wards' kinds, filled in (a type the spawns lack is refused).
        for (EncounterConfig& e : hub.spawns->encounters) {
            const auto ward_type = [&](const std::string& type) -> const WardType* {
                for (const WardType& w : hub.spawns->wards) {
                    if (w.id == type) return &w;
                }
                return nullptr;
            };
            for (EncounterWard& w : e.wards) {
                const WardType* def = ward_type(w.type);
                if (def == nullptr) throw std::runtime_error(std::format("{}: encounter {}: no ward type {}", path.string(), e.name, w.type));
                w.def = *def;
            }
            for (const std::string& type : e.must_live) {
                if (ward_type(type) == nullptr) throw std::runtime_error(std::format("{}: encounter {}: MustLive {} isn't a ward type", path.string(), e.name, type));
            }
        }
        // Faction troopers (every planet's): only the faction terminals' squads.
        if (const auto troops = path.parent_path() / "faction_troops.ini"; std::filesystem::exists(troops)) {
            // Brought up to the planet's outlaws' levels (scale_troops_to_planet).
            std::vector<BanditArchetype> squad = load_world_spawns(troops).bandits;
            scale_troops_to_planet(squad, hub.spawns->bandits);
            for (BanditArchetype& b : squad) hub.spawns->bandits.push_back(std::move(b));
        }
        // Their special attacks (every planet's: npc_special.h).
        // (An instance's hub, in instances/, uses the planets'.)
        auto specials = path.parent_path() / "npc_specials.ini";
        if (!std::filesystem::exists(specials)) specials = path.parent_path().parent_path() / "npc_specials.ini";
        if (std::filesystem::exists(specials)) {
            hub.spawns->specials = NpcSpecialBook::load(specials);
        }
        for (const CreatureArchetype& c : hub.spawns->creatures) {
            look_of(c.template_path);
            look_of(c.lair_template);  // its lair's den
        }
        for (const BanditArchetype& b : hub.spawns->bandits) {
            look_of(b.template_path);
        }
        for (const WardType& w : hub.spawns->wards) {
            look_of(w.template_path);
        }
    }
    // Quests = a file or a folder of them, repeated (a planet's own, and the
    // Legacy's, which every planet loads: docs/LEGACY.md).
    std::vector<std::filesystem::path> quest_files;
    for (const auto& [key, value] : main->values) {
        if (same_name(key, "Quests")) {
            hub.quests.load(path.parent_path() / value);
            quest_files.push_back(path.parent_path() / value);
        }
    }
    // And every other planet's, known but not offered here (bug report 147).
    add_galaxy_quests(hub.quests, path, quest_files);
    if (hub.spawns && !hub.instance) {
        // Named foes out in the world made minibosses (admin report 387),
        // before the quests are fitted: a step that needs their escort grows
        // it back. Not a dungeon's (its spawns read from a dungeons folder).
        std::set<std::string> targets;
        for (const QuestDef& quest : hub.quests.quests()) {
            for (const QuestStep& step : quest.steps) {
                if (step.kind == QuestStepKind::kill) targets.insert(step.target);
            }
        }
        std::vector<bool> dungeon_camps(hub.spawns->camps.size(), false);
        std::vector<bool> dungeon_lairs(hub.spawns->lairs.size(), false);
        for (const HubSource& source : hub.spawns->sources) {
            const bool dungeon = std::any_of(source.file.begin(), source.file.end(),
                                             [](const std::filesystem::path& part) { return part == "dungeons"; });
            if (source.kind == HubPlaceKind::camp && source.index < dungeon_camps.size()) {
                dungeon_camps[source.index] = dungeon;
            } else if (source.kind == HubPlaceKind::lair && source.index < dungeon_lairs.size()) {
                dungeon_lairs[source.index] = dungeon;
            }
        }
        hub.minibosses = make_minibosses(*hub.spawns, targets, dungeon_camps, dungeon_lairs);
    }
    if (hub.spawns) {
        hub.quests.fit_spawns(*hub.spawns, &hub.spawns_grown);  // the hub's own (untagged) quests; Hub fits its planet's
    }
    if (const auto loot = main->get("LootTables")) {
        hub.loot_tables.load(path.parent_path() / *loot);
    }
    hub.socials = shared_socials(path.parent_path() /
                                 main->get("Socials").value_or("../imported_assets/chat/socials.tsv"));
    ensure_melee_combos(path.parent_path() / main->get("Combos").value_or("../imported_assets/combos"));
    if (const auto structures =
            path.parent_path() / main->get("Structures").value_or("../structures/structures.ini");
        std::filesystem::exists(structures)) {
        hub.structures = shared_structure_book(
            structures, path.parent_path() / main->get("StructureExport").value_or("../imported_assets/structures"));
    }
    if (const auto cities = path.parent_path() / main->get("Cities").value_or("../structures/cities.ini");
        std::filesystem::exists(cities)) {
        hub.cities = shared_city_rules(cities);
    }
    if (const auto res = main->get("Resources")) {
        hub.crafting.load_resources(path.parent_path() / *res);
    }
    if (const auto sch = main->get("Schematics")) {
        hub.crafting.load_schematics(path.parent_path() / *sch);
    }
    return hub;
}

std::vector<GroundCircle> load_hub_town_areas(const std::filesystem::path& path) {
    const Ini ini = load_hub_ini(path);
    std::vector<GroundCircle> out;
    const auto point = [](std::string_view text) -> std::optional<Vec3> {
        std::istringstream fields{std::string(text)};
        double x = 0, z = 0;
        if (!(fields >> x >> z)) return std::nullopt;
        return Vec3{-x, 0, z};  // Galaxies to game coordinates
    };
    // (As load_hub reads them: the hub's own town first, its Center, else
    // its Spawn, and its Radius; then each [town]'s.)
    if (const Ini::Section* main = ini.section("hub")) {
        GroundCircle own;
        if (const auto center = main->get("Center")) {
            own.center = point(*center).value_or(Vec3{});
        } else if (const auto spawn = main->get("Spawn")) {
            own.center = point(*spawn).value_or(Vec3{});
        }
        own.radius = std::max(50.0, main->number("Radius", 700));
        out.push_back(own);
    }
    for (const Ini::Section& s : ini.sections()) {
        if (s.name != "town") continue;
        const auto center = point(s.get("Center").value_or(""));
        if (!center) continue;
        out.push_back({*center, std::max(50.0, s.number("Radius", HubTown{}.radius))});
    }
    return out;
}

std::unique_ptr<net::Link> UdpHubNetwork::open_server(uint16_t& port) {
    if (first_ == 0) {
        auto link = std::make_unique<net::UdpLink>(uint16_t(0), true);  // a server: challenges unknown addresses
        port = link->port();
        return link;
    }
    for (uint32_t p = first_; p <= last_; ++p) {
        try {
            auto link = std::make_unique<net::UdpLink>(uint16_t(p), true);
            port = link->port();
            return link;
        } catch (const std::runtime_error&) {
            // taken: try the next
        }
    }
    throw std::runtime_error(std::format("no free UDP port in {}-{}", first_, last_));
}

std::unique_ptr<net::Link> UdpHubNetwork::open_client() {
    return std::make_unique<net::UdpLink>();
}

net::Endpoint UdpHubNetwork::local(uint16_t port) const {
    return {0x7F000001, port};  // 127.0.0.1
}

namespace {

// Where to look for the floor under something a hub places: under its
// Height where the ini gives one (indoors, upstairs); else a little over the
// terrain (at least 7.8 m on Mos Eisley's low ground, for its raised floors),
// so on Deeja Peak's heights or by Kaadara's shore (-192 m) it's the ground
// floor, not a roof.
double floor_reach(const World& world, const Vec3& p) {
    if (p.y != 0.0) {
        return p.y;
    }
    const double terrain = world.terrain().height_at(p.x, p.z);
    return terrain >= 0 && terrain < 6.0 ? 7.8 : terrain + 1.8;
}

} // namespace

BattlePay battle_pay_due(const PlayerResult& player, BattlePaid& paid, std::optional<std::pair<bool, bool>> outcome) {
    // The kills' and captures' share since, as the difference of the whole's
    // (its rounding the whole's, so the parts add up to it); at the end, the
    // outcome's share on top.
    const BattleReward now = compute_left_battle_reward(player.kills, player.captures);
    const BattleReward before = compute_left_battle_reward(paid.kills, paid.captures);
    BattleReward due{0, std::max<int64_t>(0, now.faction_points - before.faction_points),
                     std::max<int64_t>(0, now.credits - before.credits), std::max(0.0, now.units - before.units)};
    // (Only for those who took part: docs/XP_BALANCE.md.)
    if (outcome && !paid.ended && !took_part(player)) paid.ended = true;
    BattlePay pay;
    if (outcome && !paid.ended) {
        paid.ended = true;
        // Its companion's share toward its next Mk (docs/COMPANIONS.md, 1).
        if (player.companion != 0) {
            pay.companion = player.companion;
            pay.companion_units = std::min(companion_battle_units_max, std::floor(player.seconds_alive / 60));
        }
        const BattleReward whole = compute_battle_reward(outcome->first, outcome->second, player.kills, player.captures);
        due.units += std::max(0.0, whole.units - now.units);
        due.faction_points += std::max<int64_t>(0, whole.faction_points - now.faction_points);
        due.credits += std::max<int64_t>(0, whole.credits - now.credits);
    }
    // Progression Inspirations (docs/PROFESSIONS.md).
    due.units *= std::max(0.0, player.xp_gain);
    due.faction_points = int64_t(std::llround(double(due.faction_points) * std::max(0.0, player.faction_gain)));
    // (Kills from a vehicle, weapon_kills' "vehicle:<class>", paid Pilot in
    // the match, as every kill pays its weapon there.)
    uint16_t vehicle_kills = 0;
    for (const auto& [weapon, kills] : player.weapon_kills) {
        if (weapon.starts_with("vehicle")) vehicle_kills = uint16_t(vehicle_kills + kills);
    }
    // What their actions earned their professions since.
    for (const auto& [id, xp] : player.profession_xp) {
        int64_t& given = paid.profession_xp[id];
        if (xp > given) pay.earned[id] += xp - given;
        given = std::max(given, xp);
    }
    pay.routed_units = due.units;
    pay.reward = due;
    // (Figures only grow in a live match: never paid twice for one.)
    paid.kills = std::max(paid.kills, player.kills);
    paid.captures = std::max(paid.captures, player.captures);
    paid.vehicle_kills = std::max(paid.vehicle_kills, vehicle_kills);
    paid.total.units += due.units;
    paid.total.faction_points += due.faction_points;
    paid.total.credits += due.credits;
    return pay;
}

Hub::Hub(GameServer& server, uint16_t port, const World& world, HubConfig config, HubNetwork& network)
    : server_(server), port_(port), world_(world), config_(std::move(config)), network_(network),
      bot_roster_(build_stock_bot_roster()) {
    // (What it says while it starts goes to its server's log: its own is set
    // once it's made.)
    log = server_.log;
    // The placement editor (docs/HUB_EDITOR.md): only where the hub files
    // are a git checkout's, so an edit is a diff (its server checks who).
    if (!config_.sources.empty()) {
        if (const auto root = checkout_root(config_.sources.front().file)) {
            edit_root_ = *root;
            server_.set_hub_editor([this](const GameServer::HubEditCaller& caller, const net::HubEditRequest& request) {
                return edit_places(caller, request);
            });
        }
    }
    server_.set_pvp_enabled(false);
    // An admin's /citybattle (docs/CITY_BATTLES.md).
    // "/citybattle city [name]": a player city's (Part 7).
    server_.on_city_battle_request = [this](const std::string& town) {
        if (town == "city" || town.starts_with("city ")) return start_player_city_battle(town.size() > 5 ? town.substr(5) : "");
        return start_city_battle(town);
    };
    if (config_.socials) {
        server_.set_socials(config_.socials);
    }
    server_.set_city_rules(config_.cities);
    // Where the hostiles' lairs and camps are, for jobs that send players
    // somewhere to stay (an Entertainer's gig keeps clear of them).
    if (config_.spawns) {
        std::vector<PlacementKeepout> hostile;
        for (const LairSpawn& lair : config_.spawns->lairs) hostile.push_back({"a creature lair", lair.position, lair.radius});
        for (const CampSpawn& camp : config_.spawns->camps) {
            hostile.push_back({camp.name.empty() ? std::string("a camp") : camp.name, camp.position, camp.radius});
        }
        server_.set_hostile_groups(std::move(hostile));
    }
    if (config_.structures) {
        server_.set_structure_book(config_.structures);
        // Players' structures keep clear of lairs and camps (docs/HOUSING.md).
        if (config_.spawns) {
            std::vector<PlacementKeepout> keepouts;
            for (const LairSpawn& lair : config_.spawns->lairs) {
                keepouts.push_back({"a creature lair", lair.position, lair.radius + site_keepout});
            }
            for (const CampSpawn& camp : config_.spawns->camps) {
                keepouts.push_back({camp.name.empty() ? std::string("a camp") : camp.name, camp.position,
                                    camp.radius + site_keepout});
            }
            server_.set_placement_keepouts(std::move(keepouts));
        }
    }
    if (config_.cloning_facility) {
        server_.set_cloning_facility(*config_.cloning_facility);
    }
    // Its towns, for city reputation.
    {
        std::vector<GameServer::TownArea> areas;
        for (const HubTown& town : config_.towns) areas.push_back({town.id, town.name, town.center, town.radius});
        server_.set_towns(std::move(areas));
    }
    // Every town's cloning facilities: the dead are cloned at the nearest (Stage 13).
    std::vector<std::pair<std::string, Vec3>> facilities;
    for (const HubTown& town : config_.towns) {
        for (const Vec3& at : town.cloning) {
            facilities.push_back({town.name + " Cloning Facility", at});
        }
    }
    if (!facilities.empty()) {
        server_.set_cloning_facilities(std::move(facilities));
    }
    server_.set_zones(config_.zones);  // T9
    // Its keypads' random codes and its consoles' settings (D3): each start
    // (an instance's run) its own.
    for (MapGate& gate : config_.gates) {
        if (gate.code_random) gate.code = std::uniform_int_distribution<int>(10000, 99999)(random_);
        if (gate.console && !gate.console->choice.empty()) {
            // Galaxies' three: a middle one, 35 over it and 10 under it.
            // (Values = its own three, kept: the fuel intake's 30 50 80.)
            if (gate.console->values == std::array<int, 3>{}) {
                const int middle = std::uniform_int_distribution<int>(40, 60)(random_);
                gate.console->values = {middle - 10, middle + 35, middle};
                std::shuffle(gate.console->values.begin(), gate.console->values.end(), random_);
            }
        }
    }
    server_.set_gates(config_.gates);  // docs/DUNGEONS.md, E4
    const auto snap_floor = [&](Vec3& p) {
        const double reach = floor_reach(world_, p);
        p = world_.clamp(p);
        const World::Ground g = world_.ground_at(p.x, p.z, reach, 0.5);
        p.y = g.on_floor ? g.height : world_.terrain().height_at(p.x, p.z);
        // A terminal set against a wall has its middle in the wall, a little
        // past its room's floor (Mos Eisley's Imperial mission terminal, 5 cm
        // past a house's living room, over its cellar 10 m down): where the
        // floor under it is a storey or more down, the floor it's against.
        if (g.on_floor && p.y < reach - 3.0) {
            constexpr double against = 0.5;  // m
            double best = p.y;
            for (int i = 0; i < 8; ++i) {
                const double a = i * std::numbers::pi / 4;
                const World::Ground near =
                    world_.ground_at(p.x + against * std::cos(a), p.z + against * std::sin(a), reach, 0.5);
                if (near.on_floor && near.height > best + 2.5) {
                    best = near.height;
                }
            }
            p.y = best;
        }
    };
    for (net::Recruiter& recruiter : config_.recruiters) {
        snap_floor(recruiter.position);
    }
    server_.set_recruiters(config_.recruiters, config_.sides);
    {
        // Its battlefields, for admins' terminals (picking the next battle).
        std::vector<net::BattleChoice> choices;
        for (const HubBattlefield& bf : config_.battlefields) {
            net::BattleChoice c;
            c.id = bf.id;
            c.name = bf.field.name;
            c.space = bf.field.is_space();
            c.sides = uint8_t(std::min(bf.sides[0], bf.sides[1]) / 2);
            if (c.space) c.modes.push_back(uint8_t(bf.field.mode));
            else for (const GameMode m : bf.field.modes) c.modes.push_back(uint8_t(m));
            choices.push_back(std::move(c));
        }
        server_.set_battle_choices(std::move(choices));
    }
    for (net::Quartermaster& qm : config_.quartermasters) {
        snap_floor(qm.position);
        if (qm.town.starts_with("group:") && qm.town_name.empty()) {
            const ReputationGroup* group = server_.catalog() ? server_.catalog()->group(qm.town.substr(6)) : nullptr;
            qm.town_name = group ? group->name : qm.town.substr(6);
        }
    }
    server_.set_quartermasters(config_.quartermasters);
    for (net::Vendor& v : config_.vendors) {
        snap_floor(v.position);
    }
    server_.set_vendors(config_.vendors);
    // The starports' landing pads (docs/CITY_BATTLES.md, Part 3): by each,
    // on open ground round its travel terminals' middle (one name, one
    // starport), the first large enough for any ship; or, for a starport in
    // a town that places its own (LandingPad), those.
    {
        std::vector<VehicleClass> ships;
        for (const VehicleClass& c : server_.world_vehicle_classes()) {
            if (c.kind == VehicleKind::flyer) ships.push_back(c);
        }
        std::vector<std::pair<std::string, std::vector<Vec3>>> ports;
        for (const net::Vendor& v : ships.empty() ? std::vector<net::Vendor>{} : config_.vendors) {
            if (v.kind != "starport") continue;
            auto found = std::find_if(ports.begin(), ports.end(), [&](const auto& p) { return p.first == v.name; });
            if (found == ports.end()) found = ports.insert(ports.end(), {v.name, {}});
            found->second.push_back(v.position);
        }
        std::vector<ShipPad> pads;
        // (Each starport's on a thread of its own: the planner walks to its
        // spots, a second or so each, and a galaxy starts every planet.)
        std::vector<std::future<std::vector<ShipPad>>> planned;
        for (const auto& [name, at] : ports) {
            Vec3 middle{};
            for (const Vec3& p : at) middle = middle + p * (1.0 / double(at.size()));
            const bool placed = std::any_of(config_.towns.begin(), config_.towns.end(), [&](const HubTown& town) {
                return !town.landing_pads.empty() &&
                       std::hypot(middle.x - town.center.x, middle.z - town.center.z) <= town.radius;
            });
            if (placed) continue;
            planned.push_back(std::async(std::launch::async, [this, middle, &ships] {
                return plan_starport_pads(world_, middle, ships);
            }));
        }
        for (auto& port : planned) {
            for (ShipPad& pad : port.get()) pads.push_back(pad);
        }
        for (const HubTown& town : ships.empty() ? std::vector<HubTown>{} : config_.towns) {
            for (const HubTown::LandingPad& hand : town.landing_pads) {
                ShipPad pad;
                pad.position = world_.clamp(hand.position);
                // (On the terrain or a town's floor, as pad_ground_fault finds it.)
                const double terrain = world_.terrain().height_at(pad.position.x, pad.position.z);
                pad.position.y = world_.ground_at(pad.position.x, pad.position.z, terrain + pad_floor_rise, 0.45).height;
                pad.yaw = hand.yaw;
                starport_pad_size(ships, hand.large, pad.half_width, pad.half_length);
                pad.radius = std::hypot(pad.half_width, pad.half_length);
                pads.push_back(pad);
            }
        }
        if (!pads.empty()) server_.set_world_pads(std::move(pads));
    }
    // Every town holds city battles (docs/CITY_BATTLES.md), so each is on the
    // shuttle network: one without a travel terminal (Wayfar, Mos Taike, the
    // Ewok villages...) gets a civic shuttleport, where its file places it or
    // on open ground nearest its middle, clear of its crowd and people.
    if (config_.structures && !config_.instance) {
        std::vector<std::pair<Vec3, double>> keep_clear;
        for (const HubCrowd& crowd : config_.crowds) keep_clear.emplace_back(crowd.center, crowd.radius + 4);
        for (const HubPerson& person : config_.people) keep_clear.emplace_back(person.position, 3.0);
        for (const net::Vendor& v : config_.vendors) keep_clear.emplace_back(v.position, 6.0);
        for (const HubTown& town : config_.towns) {
            const bool has_travel = std::any_of(config_.vendors.begin(), config_.vendors.end(), [&](const net::Vendor& v) {
                return (v.kind == "travel" || v.kind == "starport" || v.kind == "camp_travel") &&
                       std::hypot(v.position.x - town.center.x, v.position.z - town.center.z) <= town.radius;
            });
            if (has_travel) continue;
            const std::string type =
                !town.shuttleport_type.empty() ? town.shuttleport_type : town_shuttleport_type(config_.planet);
            std::optional<Placement> spot;
            if (town.shuttleport) {
                const Vec3 at = town.shuttleport->position;
                spot = Placement{{at.x, world_.terrain().height_at(at.x, at.z), at.z},
                                 structure_yaw(town.shuttleport->quarter)};
            } else {
                spot = server_.town_structure_spot(type, town.center, std::max(150.0, town.radius), keep_clear);
            }
            std::string why = "no open ground for it";
            if (!spot || server_.add_town_structure(type, *spot, town.name, &why) == 0) {
                say(std::format("{}: no shuttleport ({})", town.name, why));
            }
        }
    }
    // A terminal or crafting station is a Galaxies object with its own
    // collision: the floor under its middle is its own top (a crafting
    // station's 2.1-2.9 m up), so its symbol floated a station's height too
    // high. It stands on the floor around it: where, a little way off on
    // most sides, the floor is lower (by less than a station is tall), that
    // (the highest of those). Its symbol is placed by its model, measured
    // (scenes/hub_ui.gd), so this needn't find its foot exactly.
    const auto snap_object = [&](Vec3& p) {
        snap_floor(p);
        constexpr double off = 1.8;  // m: past a station's or terminal's footprint
        int lower = 0;
        double base = -1e9;
        for (const auto& [dx, dz] : {std::pair{off, 0.0}, {-off, 0.0}, {0.0, off}, {0.0, -off}}) {
            const World::Ground g = world_.ground_at(p.x + dx, p.z + dz, p.y + 0.1, 0.5);
            const double floor = g.on_floor ? g.height : world_.terrain().height_at(p.x + dx, p.z + dz);
            // (No lower than a station is tall: not a cellar under its building.)
            if (floor < p.y - 0.4 && floor > p.y - 3.2) {
                ++lower;
                base = std::max(base, floor);
            }
        }
        if (lower >= 3) {
            p.y = base;
        }
    };
    for (net::MissionTerminal& t : config_.mission_terminals) {
        snap_object(t.position);
    }
    for (net::Workbench& wb : config_.workbenches) {
        snap_object(wb.position);
    }
    server_.set_crafting(&config_.crafting, config_.workbenches);
    // Quests know which planet they're on (tagged ones: the Legacy's).
    config_.quests.set_planet(config_.planet);
    // Quest escorts' people on this planet (their Follower looks:
    // docs/THEMEPARKS.md), among the hub's people's looks.
    for (const QuestDef& def : config_.quests.quests()) {
        for (const QuestStep& step : def.steps) {
            if (step.kind != QuestStepKind::escort || step.look.empty() || !config_.quests.here(step)) continue;
            if (std::find(config_.looks.begin(), config_.looks.end(), step.look) != config_.looks.end()) continue;
            if (config_.looks.size() >= hub_max_looks) {
                say(std::format("{}: no room for another look ({}) for {}", def.id, hub_max_looks, step.npc));
                continue;
            }
            config_.looks.push_back(step.look);
        }
    }
    {
        // What the standings quests need are called.
        std::map<std::string, std::string> names{{"rebellion", "the Rebel Alliance"},
                                                 {"empire", "the Galactic Empire"},
                                                 {"republic", "the Republic"},
                                                 {"separatists", "the Separatists"}};
        if (const ItemCatalog* catalog = server_.catalog()) {
            for (const ReputationGroup& group : catalog->groups()) names[group_reputation_key(group.id)] = group.name;
        }
        config_.quests.set_standing_names(std::move(names));
    }
    if (config_.spawns && !config_.planet.empty()) {
        // Its quest-only foes, seen by those on their steps (admin report
        // 348), first: each step is fitted with those it sees. An instance's
        // are everyone's aboard: its group came for them.
        if (!config_.instance) config_.quests.gate_spawns(*config_.spawns, &config_.sources);
        config_.quests.fit_spawns(*config_.spawns);
    }
    if (config_.spawns) {
        // Fewer but tougher outlaw packs (admin report 380), once the camps
        // hold what the quests need: veterans stand for the rest.
        if (const auto thinned = thin_ranged_packs(*config_.spawns); !thinned.empty()) {
            say(std::format("{} outlaw camps thinned to veterans (thin_ranged_packs)", thinned.size()));
        }
        // ...and big creatures' lairs to alphas (admin report 383).
        if (const auto thinned = thin_big_packs(*config_.spawns); !thinned.empty()) {
            say(std::format("{} big creatures' lairs thinned to alphas (thin_big_packs)", thinned.size()));
        }
    }
    if (config_.spawns) {
        const Vec3 origin = config_.spawn ? *config_.spawn
                            : !config_.recruiters.empty() ? config_.recruiters[0].position
                                                          : Vec3{};
        config_.quests.set_world(&*config_.spawns, origin);
        std::vector<std::pair<std::string, Vec3>> towns;
        for (const HubTown& town : config_.towns) {
            towns.push_back({town.name, town.center});
        }
        config_.quests.set_towns(std::move(towns));
    }
    for (const HubRangeTarget& rt : config_.range_targets) {
        server_.add_range_target(rt.name, rt.position, rt.patrol_end, rt.speed, rt.health, rt.mitigation, rt.respawn);
    }
    load_battle_world = [](const Battlefield& field) { return core::load_battle_world(field); };
    server_.on_queue = [this](uint32_t entity, int team, uint8_t mode, uint8_t terminal,
                              const std::string& battlefield) { queue(entity, team, mode, terminal, battlefield); };
    // One character at a time per account: those off in its battles count too
    // (they came by ticket, with the account the hub checked).
    server_.playing_in_battles = [this](uint64_t account, const std::string& name) {
        for (const auto& battle : battles_) {
            std::lock_guard server_lock(battle->server_mutex);
            if (!battle->server) continue;
            if (std::string other = battle->server->playing_on_account(account, name); !other.empty()) return other;
        }
        return std::string();
    };
    server_.on_join = [this](uint32_t entity, const std::string& name) {
        // A city battle's bot (docs/CITY_BATTLES.md, C4): its roster look and loadouts.
        if (const auto bot = city_bot_profiles_.find(name); bot != city_bot_profiles_.end()) {
            server_.set_player_profile(entity, bot->second.first);
            server_.set_player_loadouts(entity, bot->second.second.loadouts, bot->second.second.worn);
            return;
        }
        if (auto it = notices_.find(name); it != notices_.end()) {
            server_.notify(entity, it->second);
            notices_.erase(it);
        }
        if (auto it = quest_battles_.find(name); it != quest_battles_.end()) {
            const auto fought = std::move(it->second);
            quest_battles_.erase(it);
            for (const auto& [space, won] : fought) server_.quest_battle(name, space, won);
        }
    };
    server_.kill_tags_of = [this](uint32_t npc_entity) {
        return population_ ? population_->kill_tags(npc_entity) : KillTags{};
    };
    server_.npc_kill_xp = [this](uint32_t npc_entity) -> int64_t {
        return population_ ? population_->xp_for(npc_entity) : 0;
    };
    server_.npc_body = [this](uint32_t npc_entity) {
        return population_ ? population_->body_of(npc_entity) : std::vector<BodyResource>{};
    };
    server_.on_npc_killed = [this](uint32_t npc_entity, uint32_t killer_entity) {
        if (!population_ || killer_entity == 0) return;
        if (server_.escortee(npc_entity)) return;  // a quest escort's person: nothing to loot or earn
        const auto info = server_.npc_info(npc_entity);
        // Its killer's group near it shares it (docs/DESIGN.md, Groups): the
        // experience and credits split between them, each a quest's kill.
        const std::vector<uint32_t> party =
            info ? server_.kill_party(killer_entity, info->state.position) : std::vector<uint32_t>{killer_entity};
        const int64_t shares = int64_t(party.size());
        const int64_t xp = population_->xp_for(npc_entity);
        const int64_t xp_each = xp > 0 ? std::max<int64_t>(1, xp / shares) : 0;
        // (Its level for the level-gap rule: docs/XP_BALANCE.md 4.2.)
        const int foe_level = population_->mob_level(npc_entity);
        // What each was paid, level gap and all: the notice quotes that, not
        // the kill's (bug report 226).
        std::map<uint32_t, int64_t> xp_paid;
        for (const uint32_t member : party) {
            xp_paid[member] = server_.award_xp(member, xp_each, {}, foe_level);
        }
        // Toward their companions' Mks (docs/COMPANIONS.md, 1): each member's
        // out, in full; a boss's more, a dungeon's most.
        if (const int enemy = population_->mob_level(npc_entity); enemy > 0) {
            const bool boss = population_->boss_level(npc_entity) > 0;
            const LootTable* table = config_.loot_tables.find(population_->loot_table_for(npc_entity));
            const bool dungeon = config_.instance || (table != nullptr && table->dungeon);
            const double weight = (!boss ? 1.0 : dungeon ? companion_dungeon_boss_units : companion_boss_units) *
                                  double(population_->worth_of(npc_entity));  // (a veteran's two: admin report 380)
            for (const uint32_t member : party) server_.award_companion_kill(member, enemy, weight);
        }
        // Its assists (assists.h, bug report 165): a player outside that party
        // who hurt it enough, lately enough, earns half a member's share, for
        // the profession they hurt it with. (The party has its share already.)
        for (const KillAssist& assist : server_.npc_assists(npc_entity, killer_entity)) {
            if (std::find(party.begin(), party.end(), assist.entity) != party.end()) continue;
            server_.award_xp(assist.entity, assist_xp(xp_each), assist.profession, foe_level);
        }
        // One who gives up (Surrenders) has nothing to loot.
        const bool gave_up = population_->surrenders(npc_entity);
        const std::string table_id = gave_up ? std::string() : population_->loot_table_for(npc_entity);
        // Its gear's Mk follows its level (Mk V from level 50: loot_mark_for_level).
        const int level = population_->mob_level(npc_entity);
        // A veteran (admin report 380) carries what two of its kind would:
        // each rolled and capped on its own.
        // A miniboss (make_minibosses, admin report 387) rolls its table's gear for sure.
        RolledLoot rolled;
        const bool sure_gear = population_->miniboss(npc_entity);
        for (int carried = population_->worth_of(npc_entity); carried > 0; --carried) {
            RolledLoot one =
                table_id.empty() ? RolledLoot{} : config_.loot_tables.roll(table_id, loot_rng_, level, sure_gear);
            if (const ItemCatalog* catalog = gave_up ? nullptr : server_.catalog()) {
                // Its table's jewelry, for anyone (JewelryChance; a boss rolls its own below too).
                if (const LootTable* table = config_.loot_tables.find(table_id)) {
                    if (auto jewel = roll_jewelry_piece(*catalog, level, table->jewelry_chance, loot_rng_)) {
                        one.items.push_back(std::move(*jewel));
                    }
                }
                // An outlaw or trooper may carry a fine Sabacc card (docs/SABACC.md):
                // out in the world Gilded and Prismatic ones half as often (bug
                // report 162), not in an instance or an open-world dungeon.
                const LootTable* card_table = config_.loot_tables.find(table_id);
                const bool dungeon = config_.instance || (card_table != nullptr && card_table->dungeon);
                if (auto card = roll_sabacc_drop(*catalog, population_->bandit_level(npc_entity), loot_rng_,
                                                 dungeon ? 1.0 : open_world_card_finer)) {
                    one.items.push_back(std::move(*card));
                }
                // ...or, rarer, an instrument (docs/PROFESSIONS.md, Instruments).
                if (auto instrument = roll_instrument_drop(*catalog, population_->bandit_level(npc_entity), loot_rng_)) {
                    one.items.push_back(std::move(*instrument));
                }
                // A named elite or lair boss may carry rare jewelry (docs/ARMOR.md, Jewelry).
                if (auto jewel = roll_jewelry_drop(*catalog, population_->boss_level(npc_entity), loot_rng_)) {
                    one.items.push_back(std::move(*jewel));
                }
                // A Force user may carry a Force garb blueprint (docs/TAILORING.md).
                if (auto bp = roll_force_garb_drop(*catalog, population_->force_user_level(npc_entity),
                                                   population_->boss_level(npc_entity) > 0, loot_rng_)) {
                    one.items.push_back(std::move(*bp));
                }
                settle_loot(*catalog, one);
                roll_loot_sockets(*catalog, one, loot_rng_);  // (docs/AUGMENTS.md)
            }
            // At most its table's MostItems in all, the rarer kept (bug report 150).
            if (const LootTable* table = config_.loot_tables.find(table_id)) cap_loot(one, table->most_items);
            rolled.credits += one.credits;
            for (RolledLootItem& item : one.items) rolled.items.push_back(std::move(item));
        }
        // (Credits split evenly; what doesn't split is the killer's.)
        const int64_t credits_each = rolled.credits > 0 ? rolled.credits / shares : 0;
        const int64_t killer_credits = rolled.credits - credits_each * (shares - 1);
        for (const uint32_t member : party) {
            server_.award_credits(member, member == killer_entity ? killer_credits : credits_each);
        }
        if (info && !rolled.items.empty()) {
            std::vector<net::LootItemEntry> entries;
            entries.reserve(rolled.items.size());
            for (size_t i = 0; i < rolled.items.size() && i < 250; ++i) {
                entries.push_back({uint8_t(i), rolled.items[i].def_id, rolled.items[i].grade,
                                   uint8_t(rolled.items[i].mark), uint8_t(rolled.items[i].sockets)});
            }
            server_.drop_loot(npc_entity, party, info->name, info->state.position, std::move(entries));
        }
        if (info) {
            const std::string killer_name = server_.name_of(killer_entity);
            const KillTags tags = population_->kill_tags(npc_entity);
            for (const uint32_t member : party) {
                const bool killer = member == killer_entity;
                std::string msg = gave_up ? std::format("{} gives up", info->name)
                                  : killer ? std::format("Defeated {}", info->name)
                                           : std::format("{} defeated {}", killer_name, info->name);
                const int64_t credits = killer ? killer_credits : credits_each;
                const int64_t paid = xp_paid[member];
                if (paid > 0 && credits > 0) {
                    msg += std::format(" (+{} XP, +{} Cr)", paid, credits);
                } else if (paid > 0) {
                    msg += std::format(" (+{} XP)", paid);
                } else if (credits > 0) {
                    msg += std::format(" (+{} Cr)", credits);
                }
                if (!rolled.items.empty() && party.size() == 1) {
                    msg += " — Press E on corpse to loot";
                }
                server_.notify(member, msg);
                if (!tags.type_id.empty()) {
                    server_.quest_kill(member, tags, info->state.position);
                }
            }
        }
    };
}

namespace {

constexpr int8_t walking = 25;        // of 127: about 1.4 m/s, a walk
constexpr double arrived = 0.6;       // meters from a corner
constexpr double stuck_after = 4;     // seconds without getting anywhere
// Surfaces a walker's route may look at (NavGrid::find_path's `most`). Across
// Mos Eisley, 150 m, takes about 13000; a spot the streets have no quick way
// to took all 300000 a search may, 140-550 ms of the loop every planet and
// battle shares, a few times a minute with anyone in town. Without a way in
// that many, a walker goes as near as it found, and on from there.
constexpr size_t walker_route_budget = 20000;
// A walker that remembers where it stuck (WalkerBlocks) looks at this many
// goals for one whose route goes some other way.
constexpr int walker_goal_tries = 4;
// New routes are worked out for this long a tick (a tick's first, however
// long it takes); the walkers still wanting one stand till the next tick,
// first in line then. A player arriving wakes a town whose every walker
// wants a route at once, and in one pass Mos Eisley's took 3.5 s and Theed's
// 4.3 s, the streets' ground worked out as they went: every planet's loop
// stood still that long, near or past what a client waits
// (ClientConfig::timeout, 5 s), so one arriving by starship or logging in was
// dropped as it came. Now a pass takes 1.4 s at most then (one route over
// ground not yet worked out), the walkers off over a second or two.
constexpr auto walker_routes_per_tick = std::chrono::milliseconds(10);
// Given up (WalkerBlocks::give_up_after), it stands this long before it
// tries again (still keeping off where it stuck).
constexpr double walker_give_up_wait = 60;  // s

double yaw_to(Vec3 d) {
    return std::atan2(-d.x, -d.z);  // 0 faces -Z, positive turns left
}

// How near the segment a-b passes p, across the ground.
double ground_distance_to_segment(Vec3 p, Vec3 a, Vec3 b) {
    const double dx = b.x - a.x, dz = b.z - a.z;
    const double length2 = dx * dx + dz * dz;
    double t = length2 > 1e-12 ? ((p.x - a.x) * dx + (p.z - a.z) * dz) / length2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(a.x + t * dx - p.x, a.z + t * dz - p.z);
}

} // namespace

bool WalkerBlocks::stuck(Vec3 at, Vec3 toward) {
    Vec3 way = toward - at;
    way.y = 0;
    const double length = way.length();
    // (Making for nowhere in particular: where it stands is as good a guess.)
    const Vec3 spot = length > 1e-6 ? at + way * (ahead / length) : at;
    spots.push_back(spot);
    if (spots.size() > kept) spots.erase(spots.begin());
    return ++in_a_row >= give_up_after;
}

bool WalkerBlocks::avoids(Vec3 from, const std::vector<Vec3>& path) const {
    for (const Vec3& spot : spots) {
        Vec3 a = from;
        for (const Vec3& b : path) {
            if (ground_distance_to_segment(spot, a, b) < reach) return false;
            a = b;
        }
    }
    return true;
}

void Hub::add_people() {
    if (config_.people.empty() && config_.crowds.empty() && !config_.spawns) {
        // Nobody here, but quests' steps may still be (an instance's escape).
        if (!config_.quests.quests().empty() || !config_.quests.elsewhere().empty() ||
            !config_.mission_terminals.empty()) {
            server_.set_quests(&config_.quests, {}, config_.mission_terminals);
        }
        return;
    }
    server_.set_looks(config_.looks);
    // Where they walk: the streets around the crowd's area, every route, and camps/lairs.
    Battlefield streets;
    streets.name = config_.name + " streets";
    double lo_x = 1e30, lo_z = 1e30, hi_x = -1e30, hi_z = -1e30;
    const auto grow = [&](Vec3 p, double r) {
        lo_x = std::min(lo_x, p.x - r), hi_x = std::max(hi_x, p.x + r);
        lo_z = std::min(lo_z, p.z - r), hi_z = std::max(hi_z, p.z + r);
    };
    for (const HubCrowd& crowd : config_.crowds) {
        if (crowd.count > 0) {
            grow(crowd.center, crowd.radius + 20);
        }
    }
    for (const HubPerson& person : config_.people) {
        grow(person.position, 20);
        for (const Vec3& p : person.route) {
            grow(p, 20);
        }
    }
    if (config_.spawns) {
        for (const LairSpawn& l : config_.spawns->lairs) grow(l.position, l.radius + 100);
        for (const CampSpawn& c : config_.spawns->camps) grow(c.position, c.radius + 100);
        // (an instance's fights: their rooms, and the ways their wards walk)
        for (const EncounterConfig& e : config_.spawns->encounters) {
            grow(e.center, e.radius + 40);
            for (const EncounterWard& w : e.wards) {
                grow(w.at, 20);
                for (const Vec3& p : w.path) grow(p, 20);
            }
        }
    }
    if (lo_x > hi_x) {
        lo_x = lo_z = -500;
        hi_x = hi_z = 500;
    }
    streets.min_x = lo_x, streets.max_x = hi_x, streets.min_z = lo_z, streets.max_z = hi_z;
    streets_ = std::make_unique<NavGrid>(world_, streets);
    server_.set_companion_navigation(streets_.get());  // (companions find their way over the same ground)

    // Who quests send players to talk to: their givers and the people in their steps.
    std::vector<std::string> quest_people = config_.quests.givers();
    for (const QuestDef& def : config_.quests.quests()) {
        for (const QuestStep& step : def.steps) {
            if (!step.npc.empty() && config_.quests.here(step)) quest_people.push_back(step.npc);
            if (step.kind == QuestStepKind::emote && config_.quests.here(step)) {  // (all its people)
                quest_people.insert(quest_people.end(), step.spot_names.begin(), step.spot_names.end());
            }
        }
    }
    const std::vector<std::string> givers = config_.quests.givers();
    std::vector<net::QuestNpc> quest_npcs;
    for (const HubPerson& person : config_.people) {
        Vec3 at = person.position;
        const double reach = floor_reach(world_, at);
        const World::Ground g = world_.ground_at(at.x, at.z, reach, 0.5);
        at.y = g.on_floor ? g.height : world_.terrain().height_at(at.x, at.z);
        const uint32_t entity =
            server_.add_npc(person.name, at, person.yaw, uint16_t(person.look + 1), person.pose, 0, person.radius);
        const auto named = [&](const std::string& name) { return name == person.name; };
        if (std::any_of(quest_people.begin(), quest_people.end(), named) &&
            std::none_of(quest_npcs.begin(), quest_npcs.end(),
                         [&](const net::QuestNpc& n) { return n.name == person.name; })) {
            quest_npcs.push_back({entity, person.name, at, std::any_of(givers.begin(), givers.end(), named)});
        }
        people_entities_.push_back(entity);
        if (person.route.size() >= 1) {
            walkers_.push_back({.entity = entity, .route = person.route});
        } else {
            ++standing_;
        }
    }
    for (size_t c = 0; c < config_.crowds.size(); ++c)
    for (int i = 0; i < config_.crowds[c].count; ++i) {
        const HubCrowd& crowd = config_.crowds[c];
        const auto at = wander_point(c);
        if (!at) {
            break;
        }
        const int look = crowd.looks[size_t(i) % crowd.looks.size()];
        const double yaw = std::uniform_real_distribution<double>(-std::numbers::pi, std::numbers::pi)(random_);
        // Each in colors of their own (the set pieces keep their looks').
        const auto colors = uint16_t(std::uniform_int_distribution<int>(1, 65535)(random_));
        const uint32_t entity = server_.add_npc("Citizen", *at, yaw, uint16_t(look + 1), 0, colors);
        people_entities_.push_back(entity);
        // Some linger a while before they set off.
        Walker walker{.entity = entity, .crowd = c};
        walker.pause_until = std::uniform_real_distribution<double>(0, 10)(random_);
        walkers_.push_back(walker);
    }
    say(std::format("{} people in {}: {} walking", walkers_.size() + standing_, config_.name, walkers_.size()));
    for (const std::string& name : quest_people) {
        if (std::none_of(quest_npcs.begin(), quest_npcs.end(), [&](const net::QuestNpc& n) { return n.name == name; })) {
            say(std::format("quests name {}, who isn't one of {}'s people", name, config_.name));
        }
    }
    if (!config_.quests.quests().empty() || !config_.mission_terminals.empty()) {
        say(std::format("{} quest(s), {} quest people, {} mission terminal(s)", config_.quests.quests().size(),
                        quest_npcs.size(), config_.mission_terminals.size()));
        server_.set_quests(&config_.quests, std::move(quest_npcs), config_.mission_terminals);
        server_.set_space_standing(config_.space_standing_group, config_.space_standing_win,
                                   config_.space_standing_loss);
    }
    if (config_.spawns) {
        std::map<std::string, uint16_t> look_map;
        for (size_t i = 0; i < config_.looks.size(); ++i) {
            look_map[config_.looks[i]] = uint16_t(i + 1);
        }
        population_ = std::make_unique<WorldPopulation>(server_, world_, streets_.get(), *config_.spawns,
                                                        server_.catalog(), look_map);
        // (An instance's rooms keep its types' own leashes: bug report 299's
        // longer chase is the open world's.)
        if (config_.instance) population_->set_chase_leash(0);
        population_->spawn_all();
        {
            // The creatures a player city's quest may send hunters after (H12):
            // the kinds whose lairs stand here, by name.
            std::vector<net::CityQuestSync::Choice> hunted;
            for (const CreatureArchetype& c : config_.spawns->creatures) {
                const bool here = std::any_of(config_.spawns->lairs.begin(), config_.spawns->lairs.end(),
                                              [&](const LairSpawn& l) { return l.type_id == c.id; });
                if (here) hunted.push_back({c.id, c.name, uint16_t(std::clamp(c.level, 0, 65535)), {}});
            }
            std::sort(hunted.begin(), hunted.end(), [](const auto& a, const auto& b) {
                return a.level != b.level ? a.level < b.level : a.name < b.name;
            });
            server_.set_city_quest_creatures(std::move(hunted));
        }
        for (EncounterConfig e : config_.spawns->encounters) {
            for (EncounterWard& w : e.wards) {
                if (const auto it = look_map.find(w.def.template_path); it != look_map.end()) w.def.look = it->second;
            }
            encounters_.push_back(std::make_unique<Encounter>(server_, *population_, world_, std::move(e)));
        }
        if (!encounters_.empty()) say(std::format("{} encounter(s)", encounters_.size()));
        say(std::format("populated world with {} creature(s) and {} bandit(s)", population_->creature_count(),
                        population_->bandit_count()));
        // Bounty marks: outlaws of the population's, with its gangs' wits.
        server_.on_spawn_mark = [this](const std::string& name, Vec3 at, int tier, int guards) {
            return population_->spawn_mark(name, at, tier, guards);
        };
        server_.on_retire_mark = [this](const std::vector<uint32_t>& entities) { population_->retire_mark(entities); };
        // A faction terminal's destroy mission: a squad of the other side's troopers.
        server_.on_spawn_squad = [this](const std::string& faction, Vec3 at, int tier, int count) {
            return population_->spawn_mark("", at, tier, count, faction);
        };
        server_.on_spawn_quarry = [this](const std::string& name, Vec3 at, int level) {
            return population_->spawn_quarry(name, at, level);
        };
        // A quest's ambush.
        server_.on_spawn_ambush = [this](const std::string& type, int count, Vec3 at, uint32_t target, bool on_spot) {
            return population_->spawn_ambush(type, count, at, target, on_spot);
        };
    }
    // A dungeon's container (D2): a roll of its loot table, as a kill's.
    server_.on_roll_loot = [this](const std::string& table, int level) {
        RolledLoot rolled = config_.loot_tables.roll(table, loot_rng_, level);
        if (const ItemCatalog* catalog = server_.catalog()) {
            settle_loot(*catalog, rolled);
            roll_loot_sockets(*catalog, rolled, loot_rng_);  // (docs/AUGMENTS.md)
        }
        return rolled;
    };
}

// Somewhere in the crowd's area to walk to: on the ground, and on its
// streets, not shut in a prop (the ground inside a harvester's skirt is open
// to the grid, but no one gets in: one put there would stand in it).
std::optional<Vec3> Hub::wander_point(size_t crowd_index) {
    if (crowd_index >= config_.crowds.size()) {
        return std::nullopt;
    }
    // Shut in: a search from it toward somewhere else on the crowd's ground
    // (found once) sees all it can reach in a few surfaces. Only small
    // pockets are looked for, so it's cheap, and a far or unreachable
    // somewhere else is no matter: the streets lead on past the budget.
    constexpr size_t pocket_surfaces = 300;  // 75 m2 of the grid's half-meter cells: a prop's, not a room's
    crowd_streets_.resize(config_.crowds.size());
    std::optional<Vec3>& toward = crowd_streets_[crowd_index];
    if (!toward) {
        toward = ground_point(crowd_index);
    }
    for (int attempt = 0; attempt < 20; ++attempt) {
        const std::optional<Vec3> p = ground_point(crowd_index);
        if (!p || !toward || streets_->leads_back(*toward, *p, pocket_surfaces)) {
            return p;
        }
    }
    return std::nullopt;
}

// Somewhere in the crowd's area on the ground (not a roof), where a soldier
// could stand.
std::optional<Vec3> Hub::ground_point(size_t crowd_index) {
    const HubCrowd& crowd = config_.crowds[crowd_index];
    const MoveParams params;
    std::uniform_real_distribution<double> unit(0, 1);
    for (int attempt = 0; attempt < 60; ++attempt) {
        const double angle = unit(random_) * 2 * std::numbers::pi;
        const double r = crowd.radius * std::sqrt(unit(random_));
        Vec3 p{crowd.center.x + r * std::cos(angle), 0, crowd.center.z + r * std::sin(angle)};
        const double ground = world_.terrain().height_at(p.x, p.z);
        p.y = world_.support_at(p.x, p.z, ground + 1, params.step_up).height;
        if (p.y > ground - 0.5 && p.y < ground + 1 && streets_->walkable(p)) {
            return p;
        }
    }
    return std::nullopt;
}

void Hub::walk_people() {
    const auto routes_until = std::chrono::steady_clock::now() + walker_routes_per_tick;
    bool routed = false;
    const size_t count = walkers_.size();
    const size_t first = count > 0 ? walker_turn_ % count : 0;
    std::optional<size_t> waiting;  // the first left wanting a route
    for (size_t k = 0; k < count; ++k) {
        const size_t index = (first + k) % count;
        Walker& walker = walkers_[index];
        const MoveState* state = server_.state_of(walker.entity);
        if (state == nullptr) continue;
        if (city_run_ && city_run_->hidden.contains(walker.entity)) {
            // Gone for a city battle (not stuck: back, it's checked from then).
            walker.checked = state->position;
            walker.checked_at = now_;
            continue;
        }
        if (!server_.npc_awake_at(state->position)) {
            // No one near: it stands where it is (unsimulated), and isn't stuck.
            // One that gave up somewhere it couldn't get on from is put
            // somewhere new, with no one to see it go: anywhere in its
            // crowd's area, or a route's next point.
            if (walker.blocks.gave_up()) {
                std::optional<Vec3> fresh;
                if (walker.route.empty()) {
                    fresh = wander_point(walker.crowd);
                } else {
                    fresh = walker.route[walker.route_index % walker.route.size()];
                }
                if (fresh) server_.respawn_npc(walker.entity, *fresh, state->yaw);
                walker.blocks = {};
                walker.path.clear();
                walker.next = 0;
                walker.pause_until = 0;
                state = server_.state_of(walker.entity);
                if (state == nullptr) continue;
            }
            walker.checked = state->position;
            walker.checked_at = now_;
            continue;
        }
        MoveInput input;
        input.yaw = state->yaw;
        if (now_ < walker.pause_until) {
            server_.steer_npc(walker.entity, input);
            continue;
        }
        // Somewhere to go: the crowd anywhere in its area, a route its next
        // point. Not the way it last got nowhere (WalkerBlocks): of a few
        // goals, the first whose route goes some other way.
        if (walker.next >= walker.path.size()) {
            // This tick's time for routes used up (walker_routes_per_tick):
            // it stands, and is first to have one next tick.
            if (routed && std::chrono::steady_clock::now() >= routes_until) {
                if (!waiting) waiting = index;
                server_.steer_npc(walker.entity, input);
                continue;
            }
            routed = true;
            // Waited after giving up: it tries again, giving up again the
            // next time it gets nowhere.
            if (walker.blocks.gave_up()) walker.blocks.in_a_row = WalkerBlocks::give_up_after - 1;
            const int tries = walker.blocks.spots.empty() ? 1 : walker_goal_tries;
            bool found = false, blocked = false;
            for (int attempt = 0; attempt < tries && !found; ++attempt) {
                std::optional<Vec3> goal;
                if (walker.route.empty()) {
                    goal = wander_point(walker.crowd);
                } else {
                    goal = walker.route[walker.route_index % walker.route.size()];
                    ++walker.route_index;
                }
                walker.path = goal ? streets_->find_path(state->position, *goal, walker_route_budget)
                                   : std::vector<Vec3>{};
                if (walker.path.empty()) continue;
                if (walker.blocks.avoids(state->position, walker.path)) {
                    found = true;
                } else {
                    blocked = true;
                    walker.path.clear();
                }
            }
            walker.next = 0;
            walker.checked = state->position;
            walker.checked_at = now_;
            walker.checked_next = 0;
            if (!found) {
                // Nowhere to go; or every way on goes where it stuck (shut
                // in by it): that's getting nowhere too.
                const bool gave_up = blocked && walker.blocks.boxed_in();
                walker.pause_until = now_ + (gave_up ? walker_give_up_wait : 2);
                server_.steer_npc(walker.entity, input);
                continue;
            }
        }
        Vec3 to = walker.path[walker.next] - state->position;
        to.y = 0;
        if (to.length() < arrived) {
            if (++walker.next >= walker.path.size()) {
                // There: linger (the crowd longer than a route's walker).
                walker.blocks.got_there();
                const double low = walker.route.empty() ? 4 : 2, high = walker.route.empty() ? 15 : 5;
                walker.pause_until = now_ + std::uniform_real_distribution<double>(low, high)(random_);
                server_.steer_npc(walker.entity, input);
                continue;
            }
            to = walker.path[walker.next] - state->position;
            to.y = 0;
        }
        // Not getting anywhere (someone in the way, or a step it can't climb
        // that the streets say it can): no nearer the corner it's making
        // for. It tries somewhere else soon, keeping off that way; stuck
        // again and again, it gives up a while.
        if (now_ - walker.checked_at > stuck_after) {
            const Vec3 corner = walker.path[walker.next];
            const auto across = [&](Vec3 p) { return std::hypot(corner.x - p.x, corner.z - p.z); };
            const bool nearer =
                walker.next != walker.checked_next || across(state->position) < across(walker.checked) - 0.5;
            walker.checked = state->position;
            walker.checked_at = now_;
            walker.checked_next = walker.next;
            if (!nearer) {
                const bool gave_up = walker.blocks.stuck(state->position, corner);
                walker.path.clear();
                walker.next = 0;
                walker.pause_until = now_ + (gave_up ? walker_give_up_wait : 1);
                server_.steer_npc(walker.entity, input);
                continue;
            }
        }
        input.yaw = float(yaw_to(to));
        input.forward = walking;
        server_.steer_npc(walker.entity, input);
    }
    walker_turn_ = waiting.value_or(first);
}

Hub::~Hub() {
    server_.set_companion_navigation(nullptr);
    server_.set_hub_editor(nullptr);
    server_.on_queue = nullptr;
    server_.playing_in_battles = nullptr;
    server_.on_join = nullptr;
    server_.on_spawn_mark = nullptr;
    server_.on_spawn_squad = nullptr;
    server_.on_retire_mark = nullptr;
    server_.on_spawn_quarry = nullptr;
    server_.on_spawn_ambush = nullptr;
    server_.on_roll_loot = nullptr;
    for (auto& battle : battles_) {
        battle->stop_bots();
        battle->bots->disconnect();
        battle->stop_server();
        // What its server left for this thread (a reward for a battle that
        // ended as the server shut down).
        for (const auto& work : battle->later) {
            try {
                work();
            } catch (const std::exception&) {
            }
        }
        battle->later.clear();
    }
}

std::string town_shuttleport_type(const std::string& planet) {
    const std::string p = normalize_planet(planet);
    if (p == "tatooine" || p == "lok" || p == "dathomir") return "civic_shuttleport_tatooine";
    if (p == "naboo" || p == "rori" || p == "endor" || p == "yavin4") return "civic_shuttleport_naboo";
    return "civic_shuttleport_corellia";
}

void Hub::say(const std::string& text) const {
    if (log) {
        log(text);
    }
}

std::pair<int, int> Hub::queue_pair_for_side(int side) const {
    for (const HubBattlefield& bf : config_.battlefields) {
        if (bf.sides[0] == side || bf.sides[1] == side) {
            return {std::min(bf.sides[0], bf.sides[1]), std::max(bf.sides[0], bf.sides[1])};
        }
    }
    if (config_.sides.size() >= 4 && side >= 2) {
        return {2, 3};
    }
    return {0, 1};
}

void Hub::queue(uint32_t entity, int team, uint8_t mode, uint8_t terminal, const std::string& battlefield) {
    for (auto& [key, q] : queues_) {
        std::erase_if(q, [&](const Queued& entry) { return entry.entity == entity; });
    }
    // (A client repeats its request until its status shows it: a pick it
    // already made isn't news.)
    std::optional<std::pair<QueueKey, std::string>> had_pick;
    for (const auto& [key, pick] : picks_) {
        if (pick.second == entity) had_pick = {key, pick.first};
    }
    std::erase_if(picks_, [&](const auto& pick) { return pick.second.second == entity; });
    if (net::PlayerStatus* status = server_.status(entity)) {
        status->queue = net::PlayerStatus::none;
        status->team = -1;
        status->in_queue = 0;
        status->starts_in = 0;
        status->battlefield.clear();
    }
    const std::string name = server_.name_of(entity);
    const int max_side = std::max(0, int(config_.sides.size()) - 1);
    if (team >= 0 && !config_.sides.empty()) {
        const int side = std::clamp(team, 0, max_side);
        QueueKey key;
        key.sides = queue_pair_for_side(side);
        // A War Terminal queues for space battles or ground ones by the mode
        // asked for (a test hub's ground or space terminal, its own).
        key.space = net::Recruiter::queues_space(terminal, mode);
        // Either flag mode queues for Capture the Flag (queue_mode).
        key.mode = key.space ? uint8_t(GameMode::space_assault)
                   : mode == uint8_t(GameMode::space_assault) ? uint8_t(GameMode::conquest)
                                                              : uint8_t(queue_mode(GameMode(mode)));
        const bool offered = std::any_of(config_.battlefields.begin(), config_.battlefields.end(),
                                         [&](const HubBattlefield& bf) { return offers(bf, key); });
        if (!offered) {
            const std::string what =
                key.mode == net::QueueRequest::any_mode ? std::string("battles")
                                                        : std::string(game_mode_name(GameMode(key.mode)));
            server_.notify(entity, std::format("No {} {} for the {} here", key.space ? "space" : "ground", what,
                                               config_.sides[size_t(side)]));
            say(std::format("{} can't queue: no {} {} for the {}", name, key.space ? "space" : "ground", what,
                            config_.sides[size_t(side)]));
            return;
        }
        // An admin's pick of battlefield (net::QueueRequest::battlefield): the
        // queue's next battle is fought there.
        if (!battlefield.empty()) {
            const auto it = std::find_if(config_.battlefields.begin(), config_.battlefields.end(),
                                         [&](const HubBattlefield& bf) { return bf.id == battlefield; });
            if (it == config_.battlefields.end() || !offers(*it, key)) {
                server_.notify(entity, std::format("{} isn't fought for the {} at this terminal in that mode",
                                                   it == config_.battlefields.end() ? battlefield : it->field.name,
                                                   config_.sides[size_t(side)]));
                return;
            }
            picks_[key] = {battlefield, entity};
            const bool news = !had_pick || had_pick->first != key || had_pick->second != battlefield;
            if (const auto nit = next_.find(key);
                nit != next_.end() && config_.battlefields[nit->second.battlefield].id != battlefield) {
                if (awaited(key)) {
                    if (news) {
                        server_.notify(entity, std::format("The next battle here is already set: {} comes after it",
                                                           it->field.name));
                    }
                } else {
                    abandoned_.push_back(std::move(nit->second.loaded));
                    next_.erase(nit);
                }
            }
            if (news) {
                server_.notify(entity, std::format("Next battle here: {}", it->field.name));
                say(std::format("{} (admin) picked {} for the next battle", name, it->field.name));
            }
        }
        queues_[key].push_back({entity, name, side, now_, battlefield,
                                server_.credentials_of(entity).value_or(GameServer::Credentials{})});
        say(std::format("{} queued for the {} ({}, {})", name, config_.sides[size_t(side)],
                        key.space ? "space" : "ground",
                        key.mode == net::QueueRequest::any_mode ? std::string_view("any mode")
                                                                : game_mode_name(GameMode(key.mode))));
    } else {
        say(std::format("{} left the queue", name));
    }
}

bool Hub::has_room(const Battle& battle, int side) const {
    std::lock_guard server_lock(battle.server_mutex);
    const MatchState& match = battle.server->match()->state();
    int team = -1;
    if (battle.field.sides[0] == side) team = battle.field.teams[0];
    else if (battle.field.sides[1] == side) team = battle.field.teams[1];
    if (team < 0) return false;
    return battle.over_since < 0 && match.phase != Phase::ended &&
           battle.players[size_t(team)] < battle.team_size;
}

bool Hub::players_connected(const Battle& battle) const {
    std::lock_guard server_lock(battle.server_mutex);
    for (const uint32_t entity : battle.server->entities()) {
        const std::string name = battle.server->name_of(entity);
        for (const auto& [ticket, player] : battle.tickets) {
            if (player.name == name) {
                return true;
            }
        }
    }
    return false;
}

void Hub::send(Battle& battle, const Queued& player, Battle* from) {
    // (Only this thread holds two battles' at once.)
    std::lock_guard server_lock(battle.server_mutex);
    std::unique_lock<std::recursive_mutex> from_lock;
    if (from != nullptr) {
        from_lock = std::unique_lock(from->server_mutex);
    }
    uint64_t ticket = 0;
    while (ticket == 0 || ticket == battle.bot_ticket || battle.tickets.contains(ticket)) {
        ticket = random_();
    }
    const int team = player.team == battle.field.sides[1] ? battle.field.teams[1] : battle.field.teams[0];
    battle.tickets[ticket] = {player.name, team, player.credentials};
    // What their character has, shown in the battle from the start (bug report 76).
    if (auto progress = server_.saved_progress(player.name)) {
        battle.progress[player.name] = std::move(*progress);
    }
    ++battle.soldiers[size_t(team)];
    ++battle.players[size_t(team)];
    // Into a battle going on: they take a bot's place on their side, as many
    // soldiers a side as it began with (has_room: no more players than that).
    if (battle.bots != nullptr) {
        std::lock_guard lock(battle.bots_mutex);
        if (battle.bots->retire(team)) {
            --battle.soldiers[size_t(team)];
            say(std::format("battle {}: {} takes a bot's place", battle.id, player.name));
        }
    }
    if (from != nullptr) {
        // Straight on from the battle that's over, as they went into it.
        if (const auto it = from->profiles.find(player.name); it != from->profiles.end()) {
            battle.profiles[player.name] = it->second;
        }
        if (const auto ships = from->player_ships.find(player.name); ships != from->player_ships.end()) {
            battle.player_ships[player.name] = ships->second;  // docs/SHIPS.md
        }
        if (const auto it = from->player_loadouts.find(player.name); it != from->player_loadouts.end()) {
            battle.player_loadouts[player.name] = it->second;
            const auto worn = from->player_worn.find(player.name);
            battle.player_worn[player.name] = worn != from->player_worn.end() ? worn->second : std::vector<std::string>{};
        }
        from->server->transfer(player.entity, net::Transfer{0, battle.port, ticket, battle.field.id});
        say(std::format("sent {} on from battle {} to battle {} on {} for the {}", player.name, from->id, battle.id,
                        battle.field.field.name, config_.sides[size_t(player.team)]));
        return;
    }
    if (const auto prof = server_.profile_of(player.entity)) {
        battle.profiles[player.name] = *prof;
    }
    std::vector<std::string> worn;
    battle.player_ships[player.name] = server_.build_player_ships(player.entity);  // docs/SHIPS.md
    auto loadouts = server_.build_player_loadouts(player.entity, &worn);
    if (!loadouts.empty()) {
        battle.player_loadouts[player.name] = std::move(loadouts);
        battle.player_worn[player.name] = std::move(worn);
    }
    server_.transfer(player.entity, net::Transfer{0, battle.port, ticket, battle.field.id});
    if (net::PlayerStatus* status = server_.status(player.entity)) {
        status->queue = net::PlayerStatus::none;
        status->team = -1;
        status->in_queue = 0;
        status->starts_in = 0;
        status->battlefield.clear();
    }
    say(std::format("sent {} to battle {} on {} for the {}", player.name, battle.id, battle.field.field.name,
                    config_.sides[size_t(player.team)]));
}

bool Hub::offers(const HubBattlefield& bf, const QueueKey& key) {
    const auto& sides = bf.sides;
    const std::pair<int, int> pair{std::min(sides[0], sides[1]), std::max(sides[0], sides[1])};
    if (pair != key.sides || bf.field.is_space() != key.space) {
        return false;
    }
    return key.space || key.mode == net::QueueRequest::any_mode ||
           std::any_of(bf.field.modes.begin(), bf.field.modes.end(),
                       [&](GameMode m) { return uint8_t(queue_mode(m)) == key.mode; });
}

void Hub::choose_next(const QueueKey& key) {
    std::vector<size_t> choices;
    // An admin's pick, if it still stands.
    if (const auto pit = picks_.find(key); pit != picks_.end()) {
        for (size_t i = 0; i < config_.battlefields.size(); ++i) {
            if (config_.battlefields[i].id == pit->second.first && offers(config_.battlefields[i], key)) {
                choices.push_back(i);
            }
        }
        if (choices.empty()) picks_.erase(pit);
    }
    const bool picked = !choices.empty();
    for (size_t i = 0; !picked && i < config_.battlefields.size(); ++i) {
        if (offers(config_.battlefields[i], key) && config_.battlefields[i].id != last_battlefield_) {
            choices.push_back(i);
        }
    }
    if (choices.empty()) {
        for (size_t i = 0; i < config_.battlefields.size(); ++i) {
            if (offers(config_.battlefields[i], key)) {
                choices.push_back(i);
            }
        }
    }
    while (!choices.empty()) {
        const size_t pick = std::uniform_int_distribution<size_t>(0, choices.size() - 1)(random_);
        const size_t index = choices[pick];
        const HubBattlefield& bf = config_.battlefields[index];
        GameMode mode = bf.field.mode;
        if (!key.space) {
            // The battlefield's modes played from this queue (Capture the
            // Flag's: its two-flag or one-flag layout, whichever it has).
            std::vector<GameMode> fits;
            // (Any Mode never picks Orbital Assault: nobody lands in it by accident.)
            for (const GameMode m : bf.field.modes) {
                const bool any = key.mode == net::QueueRequest::any_mode && m != GameMode::orbital_assault;
                if (any || uint8_t(queue_mode(m)) == key.mode) fits.push_back(m);
            }
            mode = fits[std::uniform_int_distribution<size_t>(0, fits.size() - 1)(random_)];
        }
        Next next;
        next.battlefield = index;
        next.chosen = bf;
        next.chosen.id = battlefield_id(bf.id, mode);
        next.chosen.field.mode = mode;  // (for the queue's status until it's set up)
        // (A battlefield's modes share its world, but Orbital Assault's has
        // its capital ships' collision too.)
        std::shared_ptr<const World> cached;
        if (const auto it = worlds_.find(world_key(bf.id, mode)); it != worlds_.end()) {
            cached = it->second.lock();
        }
        // Setting up another mode and loading a map take seconds: in the
        // background, not in the loop every player's ticks share.
        next.loaded = std::async(std::launch::async,
                                 [field = bf.field, path = bf.path, mode, cached, load = load_battle_world,
                                  hub_world = &world_] {
                                     Next::Loaded out;
                                     out.field = mode != field.mode ? load_battlefield(path, mode) : field;
                                     out.world = cached ? cached : load(out.field);
                                     // Its bots' ways too (BotNavigation: on the loop, 13 s once).
                                     out.navigation = prepare_bot_navigation(out.world ? *out.world : *hub_world, out.field);
                                     return out;
                                 })
                          .share();
        say(std::format("next battle on {} ({})", bf.field.name, game_mode_name(mode)));
        next_[key] = std::move(next);
        return;
    }
}

bool Hub::loading() const {
    return std::any_of(next_.begin(), next_.end(), [](const auto& entry) {
        const auto& loaded = entry.second.loaded;
        return loaded.valid() && loaded.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    });
}

bool Hub::next_ready(const QueueKey& key) {
    const auto nit = next_.find(key);
    if (nit == next_.end() || nit->second.loaded.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return false;
    }
    try {
        nit->second.loaded.get();
        return true;
    } catch (const std::exception& error) {
        // Off the list; the queue waits for another.
        say(std::format("can't load {}: {}", config_.battlefields[nit->second.battlefield].field.name, error.what()));
        config_.battlefields.erase(config_.battlefields.begin() + std::ptrdiff_t(nit->second.battlefield));
        next_.erase(nit);
        return false;
    }
}

void Hub::start_battle(const QueueKey& key) {
    auto nit = next_.find(key);
    if (nit == next_.end()) return;
    auto& queue = queues_[key];
    auto battle = std::make_unique<Battle>();
    Battle* b = battle.get();
    b->field = nit->second.chosen;
    b->field.field = nit->second.loaded.get().field;
    b->world = nit->second.loaded.get().world;
    const BotNavigation navigation = nit->second.loaded.get().navigation;
    const std::string file_id = config_.battlefields[nit->second.battlefield].id;
    next_.erase(nit);
    picks_.erase(key);  // an admin's pick is this battle
    last_battlefield_ = file_id;
    if (b->world) {
        worlds_[world_key(file_id, b->field.field.mode)] = b->world;
    }
    b->key = key;
    b->team_size = b->field.field.team_size > 0 ? b->field.field.team_size : config_.team_size;
    b->started = now_;
    b->perf_since = now_;
    const World& world = b->world ? *b->world : world_;
    b->id = next_battle_++;
    b->link = network_.open_server(b->port);
    b->bot_ticket = random_() | 1;
    b->last_player = now_;
    b->looked_at = now_;
    // Its server on a thread of its own: what its callbacks have for the
    // hub (its log, its store, the characters) is done by the hub's thread,
    // the next time its loop looks in (Battle::later; the callbacks run with
    // server_mutex held). In the hub's loop: there and then.
    b->apart = network_.independent_links();
    const auto later = [b](std::function<void()> work) {
        if (b->apart) {
            b->later.push_back(std::move(work));
        } else {
            work();
        }
    };
    ServerConfig config;
    config.battlefield = b->field.field;
    config.single_match = true;
    // Patient with its bots: their first routes (all of them at once, on a
    // big map or in space) took up to 13 s once, and at 5 s of silence every
    // bot was dropped, leaving the players alone on the battlefield.
    config.client_timeout = 15;
    config.professions = server_.profession_book();
    config.specialists = server_.specialist_book();  // Stage 12: abilities and companions in battle
    config.chat = server_.chat_channel();  // the hub's chat in its battles too
    config.groups = server_.group_roster();  // and its groups
    config.socials = server_.socials();    // and its emotes
    config.bug_shot_dir = server_.config().bug_shot_dir;  // its bug reports' screenshots, the hub's
    config.site_shot_dir = server_.config().site_shot_dir;  // and the website's (F11)
    b->server = std::make_unique<GameServer>(*b->link, world, config);
    b->server->log = [this, id = b->id, later](const std::string& line) {
        later([this, id, line] { say(std::format("battle {}: {}", id, line)); });
    };
    b->server->on_join = [b](uint32_t entity, const std::string& name) {
        if (const auto it = b->profiles.find(name); it != b->profiles.end()) {
            b->server->set_player_profile(entity, it->second);
        }
        if (const auto sit = b->player_ships.find(name); sit != b->player_ships.end()) {
            b->server->set_player_ships(entity, sit->second);
        }
        if (const auto lit = b->player_loadouts.find(name); lit != b->player_loadouts.end()) {
            const auto wit = b->player_worn.find(name);
            b->server->set_player_loadouts(entity, lit->second, wit != b->player_worn.end() ? wit->second : std::vector<std::string>{});
        }
        if (const auto pit = b->progress.find(name); pit != b->progress.end()) {
            b->server->set_player_progress(entity, pit->second);
        }
    };
    // On the chat: its players (their tickets'), not its bots.
    b->server->chat_member = [b](const std::string& name) {
        return std::any_of(b->tickets.begin(), b->tickets.end(),
                           [&](const auto& ticket) { return ticket.second.name == name; });
    };
    // Players with their ticket, on their side; bots wherever there's room.
    b->server->bot_ticket = b->bot_ticket;
    // ... each in a seat at it (BotSeat): shown its snapshots as built, and
    // moved with the controls it holds, every tick.
    b->server->bot_seats = std::make_shared<BotSeats>();
    // A player comes in as the hub checked them (their ticket's account and
    // rights), once; a bot as nobody.
    b->server->admit = [b](const std::string& name, uint64_t ticket,
                           int asked) -> std::optional<GameServer::Admission> {
        if (ticket == b->bot_ticket && asked == natives_team) {
            return GameServer::Admission{natives_team};  // a native: not a side's soldier
        }
        if (ticket == b->bot_ticket) {
            const int team = (asked == 0 || asked == 1) ? asked : (b->soldiers[0] <= b->soldiers[1] ? 0 : 1);
            ++b->soldiers[size_t(team)];
            return GameServer::Admission{team};
        }
        const auto it = b->tickets.find(ticket);
        if (it != b->tickets.end() && it->second.name == name && !it->second.used) {
            it->second.used = true;
            return GameServer::Admission{it->second.team, it->second.credentials};
        }
        return std::nullopt;
    };
    // Leave Match (the pause menu): back here at once, the match going on without them.
    b->server->on_leave_match = [this, b, later](uint32_t entity) {
        const std::string name = b->server->name_of(entity);
        if (std::any_of(b->tickets.begin(), b->tickets.end(),
                        [&](const auto& t) { return t.second.name == name; })) {
            b->server->transfer(entity, net::Transfer{0, port_, 0, "", config_.planet});
            later([this, name, id = b->id] { say(std::format("{} left battle {}", name, id)); });
        }
    };
    // Bug report 76: a player's rewards as they earn them. What their figures
    // earn since they were last paid (at the end, the outcome's share too) is
    // saved to their character at once (battle_pay_due); true if anything was.
    const auto pay = [this, b](const PlayerResult& player, std::optional<std::pair<bool, bool>> outcome) {
        const BattlePay due = battle_pay_due(player, b->paid[player.name], outcome);
        if (due.empty()) return false;
        const std::string fought_faction =
            (player.team == 0 || player.team == 1) ? b->field.field.teams[size_t(player.team)].name : std::string();
        // (What reached their professions, for the line at the end and their
        // character's experience; a level reached, told in the battle, as it
        // would be here.)
        std::vector<std::string> level_ups;
        const int64_t got = server_.award_profession_xp(player.name, due.earned, 0, true, &level_ups,
                                                        player.routed.empty() ? nullptr : &player.routed,
                                                        due.routed_units);
        b->paid[player.name].profession_total += got;
        if (due.companion_units > 0) server_.award_companion_battle(player.name, due.companion, due.companion_units);
        BattleReward reward = due.reward;
        reward.xp = got;  // (what it paid: battles pay in u, docs/XP_BALANCE.md, Part 8)
        server_.award_battle_rewards(player.name, fought_faction, reward);
        if (!level_ups.empty()) {
            std::lock_guard server_lock(b->server_mutex);
            for (const std::string& line : level_ups) b->server->notify_player(player.name, line);
        }
        return true;
    };
    // ... and shown to them in the battle as saved: their credits, Faction
    // Points and professions, which their game shows the gains of as it does
    // in the world ("+N <profession> XP").
    const auto show = [this, b](const std::string& name) {
        if (const auto progress = server_.saved_progress(name)) {
            std::lock_guard server_lock(b->server_mutex);
            b->server->set_player_progress(name, *progress);
        }
    };
    // A player's last pay for a battle (at its end, with the outcome's share;
    // or leaving early, only what's left of their kills' and captures'), the
    // ammo they spent, and a line with all it paid for them when they're back
    // (or now, if they are).
    const auto reward_player = [this, b, pay](const PlayerResult& player, std::optional<std::pair<bool, bool>> result,
                                              std::string_view outcome) {
        pay(player, result);
        const BattlePaid paid = b->paid[player.name];
        b->paid.erase(player.name);
        server_.apply_match_ammo_consumption(player.name, player.ammo_left);
        server_.apply_match_inspiration(player.name, player.inspiration);
        // Their career (Statistics): the battle's figures and medals.
        const CareerMatch::Outcome career_outcome = outcome == "Victory"  ? CareerMatch::victory
                                                    : outcome == "Defeat" ? CareerMatch::defeat
                                                    : outcome == "Draw"   ? CareerMatch::draw
                                                                          : CareerMatch::left;
        server_.record_career(player.name, career_match(player, career_outcome));
        const auto count = [](int n, const char* one, const char* many) {
            return std::format("{} {}", n, n == 1 ? one : many);
        };
        const std::string line = std::format("{} at {}: {}, {}, {} (+{} FP, +{} Cr, +{} profession XP){}", outcome,
                                             b->field.field.name, count(player.kills, "kill", "kills"),
                                             count(player.deaths, "death", "deaths"),
                                             count(player.captures, "capture", "captures"),
                                             paid.total.faction_points, paid.total.credits, paid.profession_total,
                                             battle_ammo_left_text(standard_rounds_left(player)));
        if (!server_.notify_player(player.name, line)) {
            notices_[player.name] = line;
        }
    };
    const auto sent_here = [b](const std::string& name) {
        return std::any_of(b->tickets.begin(), b->tickets.end(), [&](const auto& t) { return t.second.name == name; });
    };
    // While the battle is live: paid every second for what they've earned.
    b->server->on_match_progress = [pay, show, sent_here, later](const PlayerResult& player) {
        later([pay, show, sent_here, player] {
            if (sent_here(player.name) && pay(player, std::nullopt)) show(player.name);
        });
    };
    // Leaving before the end (Leave Match, quitting): the ammo spent is spent,
    // and the kills and captures (and the professions' xp) are kept.
    b->server->on_left_match = [reward_player, sent_here, later](const PlayerResult& player) {
        later([reward_player, sent_here, player] {
            if (sent_here(player.name)) {
                reward_player(player, std::nullopt, "Left the battle");
            }
        });
    };
    // A battle keeps nothing: its players' bug reports go in the hub's store,
    // marked as this server's. (Their account is their ticket's; one it
    // lacks, the hub's server knows by name.)
    b->server->on_bug_report = [this, b, later](const BugReport& report) -> int64_t {
        CharacterStore* store = server_.store();
        if (store == nullptr) return -1;  // nowhere to keep it: the log is its record
        BugReport stamped = report;
        stamped.server = server_.config().server_id.empty() ? "local" : server_.config().server_id;
        if (!b->apart) {
            if (stamped.account == 0) stamped.account = server_.account_of(stamped.reporter);
            return store->record_bug(stamped);
        }
        // Kept as the hub's loop comes round (the store and its accounts are
        // its thread's).
        later([this, store, stamped, id = b->id]() mutable {
            if (stamped.account == 0) stamped.account = server_.account_of(stamped.reporter);
            try {
                say(std::format("battle {}: its bug report from {} is number {}", id, stamped.reporter,
                                store->record_bug(stamped)));
            } catch (const std::exception& error) {
                say(std::format("battle {}: can't record {}'s bug report: {}", id, stamped.reporter, error.what()));
            }
        });
        return -1;
    };
    // Likewise its players' reports on players, kept in the hub's store: the
    // reporter's account their ticket's, a target's it doesn't know (one not
    // in the battle) the hub's server's.
    b->server->on_player_report = [this, b, later](const PlayerReport& report) -> int64_t {
        CharacterStore* store = server_.store();
        if (store == nullptr) return -1;  // nowhere to keep it: the log is its record
        PlayerReport stamped = report;
        stamped.server = server_.config().server_id.empty() ? "local" : server_.config().server_id;
        const auto stamp = [this](PlayerReport& r) {
            if (r.account == 0) r.account = server_.account_of(r.reporter);
            if (r.target_account == 0) r.target_account = server_.account_of(r.target);
        };
        // (A day's most reports an account makes holds across the servers: the hub's store counts them.)
        const auto over_the_day = [store](const PlayerReport& r) {
            return r.account != 0 && store->count_player_reports_by(r.account, r.reported_at - 86400) >= 20;
        };
        if (!b->apart) {
            stamp(stamped);
            return over_the_day(stamped) ? 0 : store->record_player_report(stamped);
        }
        later([this, store, stamped, stamp, over_the_day, id = b->id]() mutable {
            stamp(stamped);
            if (over_the_day(stamped)) return;
            try {
                say(std::format("battle {}: its player report from {} on {} is number {}", id, stamped.reporter,
                                stamped.target, store->record_player_report(stamped)));
            } catch (const std::exception& error) {
                say(std::format("battle {}: can't record {}'s player report: {}", id, stamped.reporter, error.what()));
            }
        });
        return -1;
    };
    b->server->on_match_ended = [this, b, reward_player, show, sent_here, later](const MatchResult& ended) {
      // Its players going straight on to the next battle (carry_on) take
      // their loadouts as they went into this one, with the ammo it left
      // them: not what they first brought, nor rounds from a stack it spent
      // (Eyvarr Kresh, 2026-12-27: "went into a battle with loads on ammo,
      // left the battle with ammo still and now i have none"). (Here, with
      // server_mutex held, as send() reads them.)
      // Each stack its own leftovers (the loadouts on another stack keep theirs).
      for (const PlayerResult& player : ended.players) {
          if (const auto it = b->player_loadouts.find(player.name); it != b->player_loadouts.end()) {
              for (Loadout& lo : it->second) carry_stack_ammo_left(lo, player.ammo_left);
          }
      }
      later([this, b, reward_player, show, sent_here, result = ended] {
        last_result_ = result;
        record_telemetry(*b, result);
        for (const PlayerResult& player : result.players) {
            if (!sent_here(player.name)) {
                continue;  // a bot
            }
            const char* outcome = result.winner < 0 ? "Draw" : result.winner == player.team ? "Victory" : "Defeat";
            // Quests' battle steps (Legacy 1d): now if they're back already.
            const bool space = b->field.field.is_space();
            if (!server_.quest_battle(player.name, space, result.winner == player.team)) {
                quest_battles_[player.name].emplace_back(space, result.winner == player.team);
            }
            // The outcome's share (and what's left of the rest), shown on the
            // results screen as it is saved.
            reward_player(player, std::pair{result.winner == player.team, result.winner < 0}, outcome);
            show(player.name);
        }
      });
    };

    // The players of a battle of this queue that's over first (they keep
    // playing), then the queue, up to the team size per side.
    for (const auto& old : battles_) {
        if (old->key != key) continue;
        std::lock_guard old_lock(old->server_mutex);
        for (const Queued& player : old->carry) {
            if (has_room(*b, player.team)) {
                send(*b, player, old.get());
            } else {
                old->server->transfer(player.entity, net::Transfer{0, port_, 0, "", config_.planet});
            }
        }
        if (!old->carry.empty()) old->over_since = now_;  // (it closes a little after they've gone)
        old->carry.clear();
    }
    std::vector<Queued> waiting;
    std::swap(waiting, queue);
    for (const Queued& player : waiting) {
        if (has_room(*b, player.team)) {
            send(*b, player);
        } else {
            queue.push_back(player);
        }
    }
    const int bots = std::max(0, 2 * b->team_size - b->players[0] - b->players[1]);
    ClientConfig bot_config;
    bot_config.server = network_.local(b->port);
    bot_config.battlefield = b->field.field;
    bot_config.ticket = b->bot_ticket;
    std::vector<DraftedBot> drafted =
        draft_battle_bots(bot_roster_, b->field.field, bots, b->soldiers, bot_config, server_.catalog(), random_,
                          [b](const std::string& name) { return b->profiles.contains(name); });
    std::vector<ClientConfig> bot_configs;
    bot_configs.reserve(drafted.size());
    for (DraftedBot& bot : drafted) {
        if (bot.entry != nullptr) {
            const std::string& name = bot.config.name;
            b->profiles[name] = bot.profile;
            b->player_loadouts[name] = std::move(bot.loadouts.loadouts);
            b->player_worn[name] = std::move(bot.loadouts.worn);
        }
        bot_configs.push_back(std::move(bot.config));
    }
    b->bots = std::make_unique<BotPlayers>(bot_configs, world, bot_config, [this] { return network_.open_client(); },
                                           config_.bot_skill, &navigation);
    b->bots->set_seats(b->server->bot_seats);
    if (network_.independent_links()) {
        // On threads of their own. Their routes apart from their thinking
        // (one long search held every bot up: all of them running on blind,
        // then pulled round, most ten-second stretches of a battle), and
        // the thinking of a full battle's sixty-odd dealt out among a few.
        const int count = int(b->bots->size());
        b->bots->plan_routes_apart(count > 24 ? 2 : 1);
        b->bots->think_on(std::clamp((count + 19) / 20, 1, 4));
        // Their own clock from the hub's now, as the loop would have given
        // them. They think once for each tick the server shows them (it
        // reads their controls once a tick), woken as it does; until they
        // sit (joining), 120 times a second.
        b->bots_thread = std::thread([b, began = now_, seats = b->server->bot_seats] {
            using clock = std::chrono::steady_clock;
            constexpr auto period = std::chrono::microseconds(8333);
            const auto start = clock::now();
            uint32_t seen = 0;
            while (!b->bots_stop) {
                {
                    std::lock_guard lock(b->bots_mutex);
                    try {
                        b->bots->update(began + std::chrono::duration<double>(clock::now() - start).count());
                    } catch (const std::exception& error) {
                        b->bots_error = error.what();  // the hub says so
                        b->bots_stop = true;
                        return;
                    }
                }
                seen = seats->wait(seen, period);
            }
        });
        // Its server's passes, as the hub's loop made them: about a
        // thousand a second, a tick when one's due.
        b->server_thread = std::thread([b, began = now_] {
            using clock = std::chrono::steady_clock;
            const auto start = clock::now();
            while (!b->server_stop) {
                {
                    std::lock_guard lock(b->server_mutex);
                    const auto pass_start = clock::now();
                    try {
                        b->server->update(began + std::chrono::duration<double>(pass_start - start).count());
                    } catch (const std::exception& error) {
                        b->server_error = error.what();  // the hub says so, and closes it
                        b->server_stop = true;
                        return;
                    }
                    const double took = std::chrono::duration<double>(clock::now() - pass_start).count();
                    b->server_seconds += took;
                    b->worst_pass = std::max(b->worst_pass, took);
                    ++b->passes;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
    }
    say(std::format("battle {} on {} ({}): port {}, {} players, {} bots", b->id, b->field.field.name,
                    game_mode_name(b->field.field.mode), b->port, b->players[0] + b->players[1], bots));
    battles_.push_back(std::move(battle));
}

void Hub::record_telemetry(const Battle& battle, const MatchResult& result) {
    MatchTelemetry t;
    t.battlefield = battle.field.id;
    t.map = result.battlefield;
    t.mode = std::string(game_mode_id(result.mode));
    t.teams = result.teams;
    t.era = era_of(result.teams);
    t.space = battle.field.field.is_space();
    t.winner = result.winner;
    t.tickets = result.tickets;
    t.scores = result.scores;
    t.duration = result.duration;
    t.captures = result.captures;
    t.space_monitored = result.space_monitored;
    t.space_sides = result.space;
    for (const PlayerResult& player : result.players) {
        MatchParticipant p;
        p.name = player.name;
        p.team = player.team;
        p.bot = !std::any_of(battle.tickets.begin(), battle.tickets.end(),
                             [&](const auto& ticket) { return ticket.second.name == player.name; });
        p.kills = player.kills;
        p.deaths = player.deaths;
        p.captures = player.captures;
        p.primary_weapon = player.primary_weapon;
        p.weapon_kills = player.weapon_kills;
        t.participants.push_back(std::move(p));
    }
    telemetry_.push_back(t);
    if (telemetry_.size() > 64) {
        telemetry_.erase(telemetry_.begin());
    }
    if (CharacterStore* store = server_.store()) {
        try {
            store->record_match(t);
        } catch (const std::exception& error) {
            say(std::format("can't record match telemetry: {}", error.what()));
        }
    }
    say(std::format("telemetry: {} {} {} ({}), winner {}, {:.0f} s, {} players, {} bots", t.map, t.era, t.mode,
                    t.battlefield, t.winner < 0 ? std::string("draw") : t.teams[size_t(t.winner)], t.duration,
                    t.player_count(), t.bot_count()));
}

void Hub::update(double now) {
    now_ = now;
    if (!people_added_) {
        people_added_ = true;  // on the first update, so the log says so
        add_people();
    }
    update_city_battle();  // docs/CITY_BATTLES.md
    // People and creatures are steered once a server tick (Stage 13): the
    // server only reads their input when it ticks, and this is called far
    // more often than that (every pass of the server's loop).
    if (server_.tick() != steered_tick_) {
        steered_tick_ = server_.tick();
        walk_people();
        if (population_) {
            population_->update(now);
            for (const auto& e : encounters_) e->update(now);
        }
    }
    // Player structures placed or taken away: routes over them worked out anew.
    if (const auto changed = server_.take_structure_changes(); changed && streets_) {
        streets_->forget(changed->min_x - 2, changed->max_x + 2, changed->min_z - 2, changed->max_z + 2);
    }
    // Players who left the hub leave the queue.
    std::vector<QueueKey> active_keys;
    for (auto& [key, queue] : queues_) {
        std::erase_if(queue, [&](const Queued& q) { return server_.name_of(q.entity) != q.name; });
        std::vector<Queued> waiting;
        std::swap(waiting, queue);
        for (const Queued& player : waiting) {
            auto open = std::find_if(battles_.begin(), battles_.end(), [&](const auto& b) {
                return b->key == key && has_room(*b, player.team) &&
                       (player.pick.empty() || b->field.id == battlefield_id(player.pick, b->field.field.mode));
            });
            if (open != battles_.end()) {
                send(**open, player);
            } else {
                queue.push_back(player);
            }
        }
        if (!queue.empty()) {
            active_keys.push_back(key);
        } else if (const auto nit = next_.find(key); nit != next_.end() && !awaited(key)) {
            abandoned_.push_back(std::move(nit->second.loaded));
            next_.erase(nit);
        }
    }
    std::erase_if(abandoned_, [](const std::shared_future<Next::Loaded>& loading) {
        return !loading.valid() || loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    });
    for (const QueueKey& key : active_keys) {
        auto& queue = queues_[key];
        if (!next_.contains(key)) {
            choose_next(key);
        }
        if (!queue.empty() && now - queue.front().since >= config_.queue_time && next_ready(key)) {
            start_battle(key);
        }
        const auto nit = next_.find(key);
        for (const Queued& player : queue) {
            if (net::PlayerStatus* status = server_.status(player.entity)) {
                status->queue = net::PlayerStatus::queued;
                status->team = int8_t(player.team);
                status->in_queue = uint16_t(queue.size());
                status->starts_in = float(std::max(0.0, config_.queue_time - (now - queue.front().since)));
                status->battlefield =
                    nit != next_.end() ? std::format("{} ({})", nit->second.chosen.field.name,
                                                     game_mode_name(nit->second.chosen.field.mode))
                                       : std::string();
            }
        }
    }

    for (auto& battle : battles_) {
        // Its server on a thread of its own: looked in on between its
        // passes. In one now (a tick), this loop doesn't wait for it: the
        // next pass will do, a quarter second on at most.
        const bool apart = battle->server_thread.joinable();
        std::unique_lock server_lock(battle->server_mutex, std::defer_lock);
        if (!server_lock.try_lock()) {
            if (now - battle->looked_at < 0.25) {
                continue;
            }
            server_lock.lock();
        }
        battle->looked_at = now;
        const auto pass_start = std::chrono::steady_clock::now();
        if (!apart) {
            battle->server->update(now);
        }
        const auto server_done = std::chrono::steady_clock::now();
        const bool threaded = battle->bots_thread.joinable();
        if (!threaded) {
            battle->bots->update(now);
        }
        if (!apart) {
            battle->server_seconds += std::chrono::duration<double>(server_done - pass_start).count();
            battle->worst_pass = std::max(
                battle->worst_pass,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - pass_start).count());
            ++battle->passes;
        }
        if (apart && battle->server_stop && !battle->server_error.empty()) {
            say(std::format("battle {}: its server stopped: {}", battle->id, battle->server_error));
            battle->server_error.clear();
            battle->failed = true;  // closed below
        }
        if (threaded && battle->bots_stop) {
            std::lock_guard lock(battle->bots_mutex);
            if (!battle->bots_error.empty()) {
                say(std::format("battle {}: the bots stopped: {}", battle->id, battle->bots_error));
                battle->bots_error.clear();
            }
        }
        // A battle shares the hub's loop: when it's slow, everyone's is.
        // Never waiting for the bots' thread: in a pass of theirs (seconds:
        // their first routes, as a battle starts) that held up every planet's
        // loop once, long enough to drop a player in a space battle's warmup.
        // Busy, the report waits for the next pass.
        std::unique_lock perf_lock(battle->bots_mutex, std::defer_lock);
        if (now - battle->perf_since >= 10 && (!threaded || perf_lock.try_lock())) {
            const BotPlayers::Perf bots = battle->bots->take_perf();
            if (perf_lock.owns_lock()) perf_lock.unlock();
            const uint32_t tick = battle->server->tick();
            // (Bots on their own thread: their seconds over the window, not per pass of the loop.)
            const double per = threaded ? 1.0 / std::max(1e-6, now - battle->perf_since) : 1.0 / std::max(1, battle->passes);
            say(std::format("battle {} perf: {} ticks in {:.1f} s; {:.2f} ms server per pass; bots {} {:.2f} ms "
                            "thinking, {:.2f} ms clients; worst pass {:.0f} ms, bots' worst update {:.0f} ms (one bot's {:.0f} ms)",
                            battle->id, tick - battle->perf_tick, now - battle->perf_since,
                            1000 * battle->server_seconds / std::max(1, battle->passes),
                            threaded ? "(own threads) per second:" : "per pass:", 1000 * bots.thinking * per,
                            1000 * bots.clients * per, 1000 * battle->worst_pass, 1000 * bots.worst,
                            1000 * bots.worst_bot));
            if (bots.routes > 0 || bots.tiles > 0 || bots.drops > 0) {
                say(std::format("battle {} bots' routes (apart): {} in {:.0f} ms, the longest {:.0f} ms, the longest "
                                "wait for one {:.0f} ms; {} tiles of the ground in {:.0f} ms; {} drops looked into "
                                "in {:.0f} ms",
                                battle->id, bots.routes, 1000 * bots.route_seconds, 1000 * bots.worst_route,
                                1000 * bots.worst_route_wait, bots.tiles, 1000 * bots.tile_seconds, bots.drops,
                                1000 * bots.drop_seconds));
            }
            const ServerPerf inputs = battle->server->take_perf(now);
            say(std::format("battle {} bots' inputs: {} carried, {} stood, {} dropped", battle->id,
                            inputs.bot_carried, inputs.bot_stood, inputs.bot_dropped));
            battle->server_seconds = battle->worst_pass = 0;
            battle->passes = 0;
            battle->perf_tick = tick;
            battle->perf_since = now;
        }
        if (players_connected(*battle)) {
            battle->last_player = now;
        }
        // The results: the next battle of its queue is chosen and loads while
        // they read them, for its players to go straight on to.
        if (!battle->next_asked && battle->server->match()->state().phase == Phase::ended &&
            players_connected(*battle)) {
            battle->next_asked = true;
            if (!next_.contains(battle->key)) {
                choose_next(battle->key);
            }
        }
        if (battle->over_since < 0 && battle->server->match_over()) {
            battle->over_since = now;
            for (const uint32_t entity : battle->server->entities()) {
                const std::string name = battle->server->name_of(entity);
                const auto ticket = std::find_if(battle->tickets.begin(), battle->tickets.end(),
                                                 [&](const auto& t) { return t.second.name == name; });
                if (ticket == battle->tickets.end()) continue;  // a bot
                const int team = ticket->second.team;
                const int side = battle->field.teams[1] == team ? battle->field.sides[1] : battle->field.sides[0];
                battle->carry.push_back({entity, name, side, now, {}, ticket->second.credentials});
            }
            say(std::format("battle {} is over: {} player(s) on to the next", battle->id, battle->carry.size()));
        }
        // What its server's callbacks left for this thread (rewards, its
        // log's lines), its server free to go on meanwhile.
        std::vector<std::function<void()>> later;
        std::swap(later, battle->later);
        server_lock.unlock();
        for (const auto& work : later) {
            work();
        }
    }
    carry_on(now);
    std::erase_if(battles_, [&](const std::unique_ptr<Battle>& battle) {
        const bool done = battle->over_since >= 0 && now - battle->over_since >= config_.return_delay &&
                          battle->carry.empty();
        const bool abandoned = battle->failed || now - battle->last_player > 30;
        if (done || abandoned) {
            say(std::format("battle {} closed{}", battle->id,
                            battle->failed ? " (its server stopped)" : abandoned && !done ? " (no players left)" : ""));
            battle->stop_bots();
            battle->bots->disconnect();
            battle->stop_server();
            // (What its last pass left for this thread.)
            for (const auto& work : battle->later) {
                work();
            }
            battle->later.clear();
        }
        return done || abandoned;
    });
}

bool Hub::awaited(const QueueKey& key) const {
    return std::any_of(battles_.begin(), battles_.end(), [&](const auto& b) {
        return b->key == key && ((b->next_asked && b->over_since < 0) || !b->carry.empty());
    });
}

// A finished battle's players: into a battle of its queue with room, or the
// next one once it's loaded; back here if it doesn't come (Leave Match on the
// results sends them back before).
void Hub::carry_on(double now) {
    std::vector<QueueKey> starting;
    for (const auto& battle : battles_) {
        if (battle->carry.empty()) continue;
        std::lock_guard server_lock(battle->server_mutex);
        std::erase_if(battle->carry, [&](const Queued& c) { return battle->server->name_of(c.entity) != c.name; });
        if (battle->carry.empty()) continue;
        std::vector<Queued> carried;
        std::swap(carried, battle->carry);
        for (const Queued& player : carried) {
            const auto open = std::find_if(battles_.begin(), battles_.end(), [&](const auto& b) {
                return b.get() != battle.get() && b->key == battle->key && has_room(*b, player.team);
            });
            if (open != battles_.end()) {
                send(**open, player, battle.get());
            } else {
                battle->carry.push_back(player);
            }
        }
        if (battle->carry.size() < carried.size()) battle->over_since = now;  // (it closes a little after)
        if (battle->carry.empty()) continue;
        if (now - battle->over_since > config_.carry_wait) {
            for (const Queued& player : battle->carry) {
                battle->server->transfer(player.entity, net::Transfer{0, port_, 0, "", config_.planet});
            }
            say(std::format("battle {}: no next battle came; sending its players back", battle->id));
            battle->carry.clear();
            continue;
        }
        if (!next_.contains(battle->key)) {
            choose_next(battle->key);
        }
        if (next_ready(battle->key) &&
            std::find(starting.begin(), starting.end(), battle->key) == starting.end()) {
            starting.push_back(battle->key);
        }
    }
    for (const QueueKey& key : starting) {
        start_battle(key);
    }
}

void Hub::set_bot_skill(BotSkill skill) {
    config_.bot_skill = skill;
    for (const auto& battle : battles_) {
        if (battle->bots) {
            std::lock_guard lock(battle->bots_mutex);
            battle->bots->set_skill(skill);
        }
    }
}

} // namespace swbfo::core
