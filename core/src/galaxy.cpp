#include "swbfo/core/galaxy.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/groups.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

// The next "time left" notice after one at `seconds` left: every 5 minutes,
// then at a minute, 30 s and 10 s (0: none).
double next_notice(double seconds) {
    if (seconds > 300) return std::ceil(seconds / 300 - 1) * 300;
    if (seconds > 60) return 60;
    if (seconds > 30) return 30;
    if (seconds > 10) return 10;
    return 0;
}

} // namespace

int64_t GalaxyConfig::fare(const std::string& from, const std::string& to) const {
    const auto it = fares.find({lower(from), lower(to)});
    return it == fares.end() ? 0 : it->second;
}

const InstanceConfig* GalaxyConfig::instance(const std::string& id) const {
    for (const InstanceConfig& i : instances) {
        if (lower(i.id) == lower(id)) {
            return &i;
        }
    }
    return nullptr;
}

const PlanetConfig* GalaxyConfig::find(const std::string& name) const {
    for (const PlanetConfig& p : planets) {
        if (lower(p.name) == lower(name)) {
            return &p;
        }
    }
    return nullptr;
}

GalaxyConfig load_galaxy(const std::filesystem::path& path) {
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    GalaxyConfig galaxy;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name == "planet") {
            PlanetConfig p;
            p.name = s.get("Name").value_or("");
            const auto bake = s.get("Bake");
            const auto hub = s.get("Hub");
            if (p.name.empty() || !bake || !hub) {
                throw std::runtime_error(where + ": a [planet] needs Name, Bake and Hub");
            }
            p.bake = path.parent_path() / *bake;
            p.hub = path.parent_path() / *hub;
            if (const auto band = s.get("MissionBand")) {
                std::istringstream in(*band);
                if (!(in >> p.band_low >> p.band_high) || p.band_low < 1 || p.band_high < p.band_low || p.band_high > 100) {
                    throw std::runtime_error(where + ": " + p.name + "'s MissionBand needs two levels, low to high, 1 to 100");
                }
            }
            galaxy.planets.push_back(std::move(p));
        } else if (s.name == "fare") {
            const std::string from = lower(s.get("From").value_or(""));
            const std::string to = lower(s.get("To").value_or(""));
            const auto credits = int64_t(s.number("Credits", 0));
            if (from.empty() || to.empty() || credits <= 0) {
                throw std::runtime_error(where + ": a [fare] needs From, To and Credits");
            }
            galaxy.fares[{from, to}] = credits;
            galaxy.fares[{to, from}] = credits;
        } else if (s.name == "instance") {
            InstanceConfig i;
            i.id = s.get("Id").value_or("");
            i.name = s.get("Name").value_or("");
            const auto bake = s.get("Bake");
            const auto hub = s.get("Hub");
            if (i.id.empty() || i.name.empty() || !bake || !hub) {
                throw std::runtime_error(where + ": an [instance] needs Id, Name, Bake and Hub");
            }
            if (galaxy.instance(i.id) != nullptr) {
                throw std::runtime_error(where + ": two [instance]s are " + i.id);
            }
            i.bake = path.parent_path() / *bake;
            i.hub = path.parent_path() / *hub;
            i.minutes = std::max(1.0, s.number("Minutes", i.minutes));
            i.max_players = std::max(1, int(s.number("MaxPlayers", i.max_players)));
            if (const auto arrival = s.get("Arrival")) {
                std::istringstream in(*arrival);
                double x = 0, z = 0, y = 0;
                if (!(in >> x >> z >> y)) {
                    throw std::runtime_error(where + ": " + i.id + ": Arrival = x z height (Galaxies)");
                }
                i.arrival = Vec3{-x, y, z};
            }
            // Exit = <planet> x z: the planet's name may have spaces ("Yavin 4").
            std::istringstream in(s.get("Exit").value_or(""));
            std::vector<std::string> words;
            for (std::string w; in >> w;) words.push_back(w);
            double x = 0, z = 0;
            try {
                if (words.size() < 3) throw std::invalid_argument("short");
                x = std::stod(words[words.size() - 2]);
                z = std::stod(words[words.size() - 1]);
            } catch (const std::exception&) {
                throw std::runtime_error(where + ": " + i.id + ": Exit = <planet> x z (Galaxies)");
            }
            for (size_t w = 0; w + 2 < words.size(); ++w) {
                i.exit_planet += (w == 0 ? "" : " ") + words[w];
            }
            i.exit = {-x, -1e9, z};
            galaxy.instances.push_back(std::move(i));
        }
    }
    if (galaxy.planets.empty()) {
        throw std::runtime_error(where + ": no [planet]");
    }
    for (InstanceConfig& i : galaxy.instances) {
        const PlanetConfig* exit = galaxy.find(i.exit_planet);
        if (exit == nullptr) {
            throw std::runtime_error(where + ": " + i.id + "'s Exit is on " + i.exit_planet + ", not a [planet]");
        }
        i.exit_planet = exit->name;  // as characters' locations name it
    }
    return galaxy;
}

std::map<std::string, std::vector<GroundCircle>> load_galaxy_town_areas(const std::filesystem::path& path) {
    const GalaxyConfig galaxy = load_galaxy(path);
    std::map<std::string, std::vector<GroundCircle>> out;
    for (const PlanetConfig& p : galaxy.planets) out[p.stem()] = load_hub_town_areas(p.hub);
    for (const InstanceConfig& i : galaxy.instances) out.try_emplace(i.stem(), load_hub_town_areas(i.hub));
    return out;
}

Galaxy::Galaxy(GameServer& home, uint16_t home_port, GalaxyConfig config, const ServerConfig& base,
               CharacterStore* store, HubNetwork& network, std::function<void(const std::string&)> log)
    : config_(std::move(config)), log_(std::move(log)), base_(base), store_(store), network_(network) {
    // What every instance's server shares with the planets'.
    base_.chat = home.chat_channel();
    base_.groups = home.group_roster();
    base_.battlefield.reset();
    for (size_t i = 0; i < config_.planets.size(); ++i) {
        auto planet = std::make_unique<Planet>();
        planet->config = config_.planets[i];
        if (i == 0) {
            planet->server = &home;
            planet->port = home_port;
        } else {
            HubConfig hub = load_hub(planet->config.hub);
            hub.planet = planet->config.stem();
            hub.bot_skill = BotSkill::preset("hard");
            planet->world = load_world(planet->config.bake);
            ServerConfig server_config = base;
            server_config.planet = planet->config.name;
            server_config.chat = home.chat_channel();  // one chat for every planet
            server_config.groups = home.group_roster();  // and one roster of groups
            server_config.battlefield.reset();
            if (hub.spawn) {
                server_config.spawn = *hub.spawn;
            }
            planet->link = network.open_server(planet->port);
            planet->owned = std::make_unique<GameServer>(*planet->link, *planet->world, server_config, store);
            planet->server = planet->owned.get();
            planet->server->log = [this, name = planet->config.name](const std::string& line) {
                say(name + ": " + line);
            };
            say(std::format("{}: hub {} on port {}, {} town(s)", planet->config.name, hub.name, planet->port,
                            hub.towns.size()));
            planet->hub = std::make_unique<Hub>(*planet->server, planet->port, *planet->world, std::move(hub), network);
            planet->hub->log = planet->server->log;
        }
        planet->server->set_mission_band(planet->config.band_low, planet->config.band_high);
        planets_.push_back(std::move(planet));
    }
    // Every planet's starports, offered at every other planet's that has a route there.
    // A starport with several travel terminals (Mos Eisley's concourse) has one per
    // terminal, all named alike: offered once.
    for (const auto& to : planets_) {
        std::vector<net::Vendor> starports;
        for (const net::Vendor& v : to->server->vendors()) {
            if (v.kind == "starport" &&
                std::none_of(starports.begin(), starports.end(), [&](const net::Vendor& s) { return s.name == v.name; })) {
                starports.push_back(v);
            }
        }
        for (const auto& from : planets_) {
            const int64_t fare = config_.fare(from->config.name, to->config.name);
            if (from == to || fare <= 0 || starports.empty()) {
                continue;
            }
            std::vector<net::Vendor> offered;
            for (const net::Vendor& v : starports) {
                // Out of everyone's reach here (another planet's place): only its name and the fare matter.
                offered.push_back({v.name, "travel_offworld", v.position, 0, std::format("{}|{}", to->config.name, fare)});
            }
            from->server->add_vendors(std::move(offered));
        }
    }
    for (const auto& planet : planets_) {
        Planet* p = planet.get();
        // Each starport's ground, for the rescue beacon's Bind Here (admin report 275).
        p->server->set_starports(load_starport_areas(p->config.bake, p->server->vendors(), [this, p](const std::string& line) {
            say(p->config.name + ": " + line);
        }));
        p->server->on_offworld_travel = [this, p](uint32_t entity, const std::string& destination) {
            travel(*p, entity, destination);
        };
        p->server->on_beacon_travel = [this, p](uint32_t entity, const std::string& planet, const std::string& starport) {
            return beacon_travel(*p->server, entity, planet, starport);
        };
        p->server->on_wrong_planet = [this, p](uint32_t entity, const std::string& location) {
            return redirect(*p, entity, location);
        };
        // Quest steps send players to instances, and their groups come along (E1).
        p->server->on_enter_instance = [this, p](uint32_t entity, const std::string& id) {
            return enter(*p->server, entity, id);
        };
        p->server->on_trip_answer = [this, p](uint32_t entity, uint32_t trip, bool accepted) {
            answer_trip(*p->server, entity, trip, accepted);
        };
        // Structure terminals reach every planet's (docs/HOUSING.md, Part 4).
        p->server->galaxy_servers = [this] {
            std::vector<GameServer*> all;
            for (const auto& q : planets_) all.push_back(q->server);
            return all;
        };
        // Who holds each planet (bug report 127): the galaxy's buffs.
        p->server->galaxy_control = [this] { return control(); };
        // One character at a time per account: those in an instance count too.
        p->server->galaxy_instances = [this] {
            std::vector<GameServer*> all;
            for (const auto& instance : instances_) all.push_back(instance->server.get());
            return all;
        };
    }
}

Galaxy::~Galaxy() {
    for (const auto& planet : planets_) {
        planet->server->on_offworld_travel = nullptr;
        planet->server->on_beacon_travel = nullptr;
        planet->server->on_wrong_planet = nullptr;
        planet->server->galaxy_servers = nullptr;
        planet->server->galaxy_instances = nullptr;
        planet->server->galaxy_control = nullptr;
        planet->server->on_enter_instance = nullptr;
        planet->server->on_trip_answer = nullptr;
    }
    for (const auto& instance : instances_) {
        instance->hub.reset();
    }
    instances_.clear();
    // Hubs before their servers (members are destroyed in reverse, but
    // planets_ holds both in one struct: make the order explicit).
    for (const auto& planet : planets_) {
        planet->hub.reset();
    }
}

std::vector<PlanetHold> Galaxy::control() const {
    std::vector<PlanetHold> out;
    for (const auto& planet : planets_) out.push_back(planet->server->planet_hold());
    return out;
}

void Galaxy::update(double now) {
    for (const auto& planet : planets_) {
        if (planet->owned) {
            planet->owned->update(now);
            planet->hub->update(now);
        }
    }
    for (const auto& instance : instances_) {
        update_instance(*instance, now);
    }
    // Closed once empty a while (its hub before its server).
    std::erase_if(instances_, [&](std::unique_ptr<Instance>& instance) {
        if (instance->server->client_count() > 0 || now - instance->occupied < empty_close_seconds) {
            return false;
        }
        say(std::format("{} (port {}) closed", instance->config->name, instance->port));
        instance->hub.reset();
        return true;
    });
}

GameServer* Galaxy::instance_server(const std::string& id) const {
    for (const auto& instance : instances_) {
        if (lower(instance->config->id) == lower(id)) {
            return instance->server.get();
        }
    }
    return nullptr;
}

bool Galaxy::enter(GameServer& from, uint32_t entity, const std::string& id) {
    const InstanceConfig* config = config_.instance(id);
    const std::string name = from.name_of(entity);
    if (config == nullptr || name.empty()) {
        say(std::format("{}: no instance {} to go to", name, id));
        return false;
    }
    Instance* instance = start(*config);
    if (instance == nullptr || !board(*instance, from, entity)) {
        return false;
    }
    // Their group, those by them here: asked along.
    const MoveState* leader = from.state_of(entity);
    const std::optional<GroupView> group = from.group_roster() ? from.group_roster()->group_of(name) : std::nullopt;
    if (leader != nullptr && group) {
        for (const std::string& member : group->members) {
            const std::optional<uint32_t> other = member == name ? std::nullopt : from.entity_named(member);
            const MoveState* at = other ? from.state_of(*other) : nullptr;
            if (at == nullptr || std::hypot(at->position.x - leader->position.x, at->position.z - leader->position.z) >
                                     trip_offer_reach) {
                continue;
            }
            from.offer_trip(*other, instance->trip, name, config->name, trip_offer_seconds);
        }
    }
    return true;
}

Galaxy::Instance* Galaxy::start(const InstanceConfig& config) {
    auto instance = std::make_unique<Instance>();
    instance->config = &config;
    instance->trip = next_trip_++;
    try {
        HubConfig hub = load_hub(config.hub);
        hub.planet = config.stem();
        hub.quests.set_instance(config.id);  // its quests' steps aboard it are done here
        hub.bot_skill = BotSkill::preset("hard");
        std::shared_ptr<const World>& world = instance_worlds_[config.stem()];
        if (!world) {
            // On a planet's own ground (the Nightsister Stronghold's on
            // Dathomir): that planet's world, not a second copy of it.
            const auto same = [](const std::filesystem::path& a, const std::filesystem::path& b) {
                std::error_code ea, eb;
                const auto ca = std::filesystem::weakly_canonical(a, ea);
                const auto cb = std::filesystem::weakly_canonical(b, eb);
                return !ea && !eb ? ca == cb : a.lexically_normal() == b.lexically_normal();
            };
            for (const auto& planet : planets_) {
                if (planet->world && same(planet->config.bake, config.bake)) {
                    world = planet->world;
                    break;
                }
            }
            if (!world) world = load_world(config.bake);
        }
        instance->world = world;
        instance->arrival = config.arrival ? *config.arrival
                                           : Vec3{hub.spawn ? hub.spawn->x : 0, -1e9, hub.spawn ? hub.spawn->z : 0};
        ServerConfig server_config = base_;
        server_config.planet = config.name;
        server_config.spawn = instance->arrival.y < -1e8 && hub.spawn ? *hub.spawn : instance->arrival;
        server_config.instance = ServerConfig::Instance{config.id, config.exit_planet, config.exit};
        instance->link = network_.open_server(instance->port);
        instance->server = std::make_unique<GameServer>(*instance->link, *world, server_config, store_);
        Instance* raw = instance.get();
        instance->server->log = [this, name = config.name, port = instance->port](const std::string& line) {
            say(std::format("{} ({}): {}", name, port, line));
        };
        instance->server->on_leave_instance = [this, raw](uint32_t entity) { leave(*raw, entity); };
        // A rescue beacon used aboard: out to its starport, as through its exit.
        instance->server->on_beacon_travel = [this, raw](uint32_t entity, const std::string& planet,
                                                         const std::string& starport) {
            return beacon_travel(*raw->server, entity, planet, starport);
        };
        instance->server->galaxy_control = [this] { return control(); };  // (its players keep their planet buffs)
        // Somebody not sent in (straight to its port): out to its exit.
        instance->server->on_wrong_planet = [this, raw](uint32_t entity, const std::string&) {
            leave(*raw, entity);
            return true;
        };
        instance->hub = std::make_unique<Hub>(*instance->server, instance->port, *world, std::move(hub), network_);
        instance->hub->log = instance->server->log;
    } catch (const std::exception& error) {
        say(std::format("{} can't start: {}", config.name, error.what()));
        return nullptr;
    }
    say(std::format("{} started on port {}, {} minutes", config.name, instance->port, config.minutes));
    instances_.push_back(std::move(instance));
    return instances_.back().get();
}

bool Galaxy::board(Instance& instance, GameServer& from, uint32_t entity) {
    const std::string name = from.name_of(entity);
    if (instance.over || int(instance.boarded.size()) >= instance.config->max_players) {
        from.notify(entity, std::format("The {} is full", instance.config->name));
        return false;
    }
    instance.boarded.insert(name);
    instance.server->expect_arrival(name, instance.arrival);
    from.transfer(entity, net::Transfer{0, instance.port, 0, "", instance.config->stem()});
    say(std::format("{} goes to the {} (port {})", name, instance.config->name, instance.port));
    return true;
}

void Galaxy::leave(Instance& instance, uint32_t entity) {
    Planet* to = find(instance.config->exit_planet);
    const std::string name = instance.server->name_of(entity);
    if (to == nullptr || name.empty()) {
        return;
    }
    to->server->expect_arrival(name, instance.config->exit);
    instance.server->transfer(entity, net::Transfer{0, to->port, 0, "", to->config.stem()});
    say(std::format("{} leaves the {} for {}", name, instance.config->name, to->config.name));
}

void Galaxy::answer_trip(GameServer& from, uint32_t entity, uint32_t trip, bool accepted) {
    if (!accepted) {
        return;
    }
    for (const auto& instance : instances_) {
        if (instance->trip == trip && !instance->over) {
            board(*instance, from, entity);
            return;
        }
    }
    from.notify(entity, "That trip has gone");
}

void Galaxy::update_instance(Instance& instance, double now) {
    instance.server->update(now);
    instance.hub->update(now);
    const double total = instance.config->minutes * 60;
    if (instance.started < 0) {
        instance.started = instance.occupied = now;
        instance.ends = now + total;
        instance.notice = next_notice(total);
    }
    if (instance.server->client_count() > 0) {
        instance.occupied = now;
    }
    if (instance.over) {
        return;
    }
    const double left = instance.ends - now;
    const auto tell_all = [&](const std::string& text) {
        for (const uint32_t entity : instance.server->entities()) {
            instance.server->notify(entity, text);
        }
    };
    if (instance.notice > 0 && left <= instance.notice) {
        const int seconds = int(std::lround(instance.notice));
        tell_all(seconds >= 120 ? std::format("{} minutes left", seconds / 60)
                 : seconds == 60 ? std::string("1 minute left")
                                 : std::format("{} seconds left", seconds));
        instance.notice = next_notice(instance.notice);
    }
    if (left <= 0) {
        instance.over = true;
        tell_all("Time is up");
        for (const uint32_t entity : instance.server->entities()) {
            leave(instance, entity);
        }
    }
}

Galaxy::Planet* Galaxy::find(const std::string& name) const {
    const std::string wanted = lower(name);
    for (const auto& planet : planets_) {
        if (lower(planet->config.name) == wanted) {
            return planet.get();
        }
    }
    return nullptr;
}

GameServer* Galaxy::server(const std::string& planet) const {
    const Planet* p = find(planet);
    return p ? p->server : nullptr;
}

uint16_t Galaxy::port(const std::string& planet) const {
    const Planet* p = find(planet);
    return p ? p->port : 0;
}

const Hub* Galaxy::hub(const std::string& planet) const {
    const Planet* p = find(planet);
    return p ? p->hub.get() : nullptr;
}

void Galaxy::travel(Planet& from, uint32_t entity, const std::string& destination) {
    for (const auto& to : planets_) {
        if (to.get() == &from) {
            continue;
        }
        for (const net::Vendor& v : to->server->vendors()) {
            if (v.kind == "starport" && v.name == destination) {
                const std::string name = from.server->name_of(entity);
                to->server->expect_arrival(name, v.position);
                from.server->transfer(entity, net::Transfer{0, to->port, 0, "", to->config.stem()});
                say(std::format("{} flies from {} to {} ({})", name, from.config.name, to->config.name, destination));
                return;
            }
        }
    }
    say(std::format("no starport named {} to fly to", destination));
}

bool Galaxy::beacon_travel(GameServer& from, uint32_t entity, const std::string& planet, const std::string& starport) {
    Planet* to = find(planet);
    const std::string name = from.name_of(entity);
    if (to == nullptr || to->server == &from || name.empty()) {
        return false;
    }
    const std::optional<Vec3> arrival = to->server->starport_arrival(starport, entity > 0 ? entity - 1 : 0);
    if (!arrival) {
        say(std::format("{}'s rescue beacon: no {} on {}", name, starport, to->config.name));
        return false;
    }
    to->server->expect_arrival(name, *arrival);
    from.transfer(entity, net::Transfer{0, to->port, 0, "", to->config.stem()});
    say(std::format("{}'s rescue beacon takes them to {} ({})", name, starport, to->config.name));
    return true;
}

bool Galaxy::redirect(Planet& from, uint32_t entity, const std::string& location) {
    Planet* to = find(location);
    if (to == nullptr || to == &from) {
        return false;  // not a planet (an old save's town name): they stay
    }
    const std::string name = from.server->name_of(entity);
    if (const MoveState* state = from.server->state_of(entity)) {
        // Where they were saved there; its height is this world's, so let theirs find the ground.
        to->server->expect_arrival(name, {state->position.x, -1e9, state->position.z});
    }
    from.server->transfer(entity, net::Transfer{0, to->port, 0, "", to->config.stem()});
    say(std::format("{} was last on {}: sending them there", name, to->config.name));
    return true;
}

void Galaxy::say(const std::string& text) const {
    if (log_) {
        log_(text);
    }
}

} // namespace swbfo::core
