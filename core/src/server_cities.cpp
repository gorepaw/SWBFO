// Player cities on a planet (docs/HOUSING.md, Part 6; H8a): a Politician's
// city hall founds one; it must gain its first rank's citizens (characters
// whose declared residence stands within its limits) in time, or its hall is
// packed up; once a week it goes up or down a rank, one at most, as its
// citizens allow. The mayor names it at the hall's terminal.
//
// H8b: the mayor puts up the civic buildings its rank allows, within its
// limits, one of each (gardens by rank). Each does its town equivalent's job
// as a service point (a bank, a cloning terminal, a clinic, a shuttle stop,
// a vehicle shop, a cantina's Sabacc table) or a stage for gigs. A city that
// no longer supports one (a rank lost) warns its mayor, and a warning's time
// later packs it up, its deed back to them; a city's end packs them all up.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <set>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

bool lives_in(StructureKind kind) { return kind == StructureKind::house || kind == StructureKind::guildhall; }

bool is_civic_building(const StructureType& t) {
    return t.kind == StructureKind::civic && t.function != "city_hall";
}

}  // namespace

// Where a civic building's service point stands, and how far it reaches: in
// a building, the middle of its largest room's floor; else (a bank kiosk, a
// garage, a shuttle pad) the middle of its ground, reaching most of it.
std::pair<Vec3, double> civic_spot(const StructureType& t, const PlacedStructure& s) {
    const StructureType::Room* largest = nullptr;
    double largest_area = 0;
    for (const StructureType::Room& room : t.rooms) {
        double area = 0;
        for (const auto& tri : room.floor) {
            const Vec3 a = tri[1] - tri[0], b = tri[2] - tri[0];
            area += 0.5 * std::abs(a.x * b.z - a.z * b.x);
        }
        if (area > largest_area) largest = &room, largest_area = area;
    }
    if (largest != nullptr) {
        Vec3 sum;
        double weight = 0;
        for (const auto& tri : largest->floor) {
            const Vec3 a = tri[1] - tri[0], b = tri[2] - tri[0];
            const double area = 0.5 * std::abs(a.x * b.z - a.z * b.x);
            sum = sum + (tri[0] + tri[1] + tri[2]) * (area / 3.0);
            weight += area;
        }
        const Vec3 local = sum * (1.0 / weight);
        const double reach = std::clamp(std::sqrt(largest_area) * 0.5, 3.0, 8.0);
        return {place_point(s.placement, local), reach};
    }
    const Vec3 local{(t.min_x + t.max_x) * 0.5, 0, (t.min_z + t.max_z) * 0.5};
    const double reach = std::max(4.0, std::min(t.max_x - t.min_x, t.max_z - t.min_z) * 0.5 + 1.5);
    Vec3 at = place_point(s.placement, local);
    at.y = s.placement.position.y;
    return {at, reach};
}

namespace {

// What a working civic building does, for its terminal.
std::string civic_does(std::string_view function, const std::string& city) {
    if (function == "bank") return city + "'s bank: anyone may bank here.";
    if (function == "cloning") return city + "'s cloning facility: keep your clone here.";
    if (function == "hospital") return city + "'s medical center: patch-ups for anyone.";
    if (function == "shuttleport") return city + "'s shuttleport: on the planet's shuttle network.";
    if (function == "garage") return city + "'s garage: vehicles for sale.";
    if (function == "cantina") return city + "'s cantina: a Sabacc table, and a stage for gigs.";
    if (function == "theater") return city + "'s theater: a stage for gigs.";
    if (function == "garden") return "One of " + city + "'s gardens.";
    if (function == "command_post") return "One of " + city + "'s command posts: its side holds it when the other sides' cities come.";
    if (function == "landing_pad") return "One of " + city + "'s landing pads: anyone may summon a ship on it.";
    return {};
}

// What a civic building is called in the mayor's messages (its type's name,
// without its style's planet: "Bank", "Small Garden").
std::string civic_word(const StructureType& t) {
    if (t.function == "cloning") return "cloning facility";
    if (t.function == "hospital") return "medical center";
    if (t.function == "command_post") return "command post";
    if (t.function == "landing_pad") return "landing pad";
    if (t.function == "city_ship") return "city ship";
    return t.function;  // bank, cantina, garage, garden, shuttleport, theater
}

// Kinds a city keeps several of: gardens, command posts and landing pads
// by rank (docs/CITY_BATTLES.md Part 7); the rest one each (CityRules::civic_limit).
int civic_kind_limit(const CityRules& rules, const StructureType& t, int rank) {
    if (t.function == "garden") return rules.gardens(rank);
    if (t.function == "command_post") return CityRules::command_posts(rank);
    if (t.function == "landing_pad") return CityRules::landing_pads(rank);
    return rules.civic_limit;
}
bool civic_several(const StructureType& t) {
    return t.function == "garden" || t.function == "command_post" || t.function == "landing_pad";
}

// Why a city can't hold command posts ("" if it can): only a faction city,
// never a sanctuary or a city with no side (docs/CITY_BATTLES.md Part 7).
std::string command_post_city_problem(const City& city) {
    if (city.faction == sanctuary_city) return std::format("{} is a sanctuary: it never holds command posts", city.name);
    if (std::find(playable_factions.begin(), playable_factions.end(), city.faction) == playable_factions.end()) {
        return std::format("{} has no side: only a faction city holds command posts", city.name);
    }
    return {};
}

// The Politician level a civic kind takes (0: none past the mayor's): the
// user's 40 for a command post, 60 for a landing pad, as the Architect's; a
// type's own PoliticianLevel first (city ships: 70 to 100 by tier,
// docs/CITY_BATTLES.md Part 8).
int civic_politician_level(const StructureType& t) {
    if (t.politician_level > 0) return t.politician_level;
    if (t.function == "command_post") return 40;
    if (t.function == "landing_pad") return 60;
    return 0;
}

} // namespace

std::vector<GameServer::PlayerCityBattleSite> GameServer::player_city_battle_sites() const {
    std::vector<PlayerCityBattleSite> out;
    if (!city_rules_ || config_.structures == nullptr) return out;
    for (const City& city : cities_) {
        const int side = pvp_side_of(city.faction);
        if (side < 0 || city.deadline != 0) continue;  // (a sanctuary, no side, or not standing yet)
        PlayerCityBattleSite site;
        site.city = city.id;
        site.name = city.name;
        site.side = side;
        site.center = city.center;
        site.radius = city_rules_->radius(city.rank);
        if (city.specialization == "stronghold" && city.rank >= city_rules_->specialization_rank) {
            if (const CitySpecialization* spec = city_rules_->specialization("stronghold")) site.stronghold = spec->value;
        }
        for (const PlacedStructure* s : civic_buildings(city)) {
            if (config_.structures->types()[size_t(s->type)].function != "command_post") continue;
            if (s->state != StructureState::standing || !civic_problem(*s).empty()) continue;  // (building, or over its limit)
            site.posts.emplace_back(s->placement.position, double(s->placement.yaw));
        }
        out.push_back(std::move(site));
    }
    return out;
}

std::vector<net::Recruiter> GameServer::city_war_terminals() const {
    std::vector<net::Recruiter> out;
    if (config_.catalog == nullptr || !city_rules_) return out;
    for (const PlacedStructure& s : structures_) {
        const auto d = decor_.find(s.id);
        if (d == decor_.end()) continue;
        const City* city = nullptr;
        for (const StructureItem& i : d->second.items) {
            const ItemDef* def = i.container == 0 ? config_.catalog->find(i.item.def_id) : nullptr;
            if (def == nullptr || def->decor_terminal != "war") continue;
            if (city == nullptr) city = city_at(s.placement.position);
            if (city == nullptr || city->deadline != 0 || city->rank < city_war_terminal_rank) break;
            net::Recruiter r;
            r.name = city->name + " War Terminal";
            r.position = place_point(s.placement, i.position);
            r.radius = city_war_terminal_reach;
            r.kind = net::Recruiter::both;
            out.push_back(std::move(r));
        }
    }
    return out;
}

GameServer::CityMissionTerminal GameServer::city_mission_terminal(uint64_t structure, uint64_t piece) const {
    CityMissionTerminal out;
    const auto s = std::find_if(structures_.begin(), structures_.end(),
                                [&](const PlacedStructure& p) { return p.id == structure; });
    const auto d = s == structures_.end() ? decor_.end() : decor_.find(structure);
    const StructureItem* found = nullptr;
    const ItemDef* def = nullptr;
    if (d != decor_.end() && config_.catalog != nullptr) {
        for (const StructureItem& i : d->second.items) {
            const ItemDef* idef = i.id == piece && i.container == 0 ? config_.catalog->find(i.item.def_id) : nullptr;
            if (idef != nullptr && !city_mission_terminal_kind(idef->decor_terminal).empty()) found = &i, def = idef;
        }
    }
    if (found == nullptr) {
        out.why = "That isn't here.";
        return out;
    }
    out.position = place_point(s->placement, found->position);
    out.name = def->display_name;
    out.kind = city_mission_terminal_kind(def->decor_terminal);
    const City* city = city_rules_ ? city_at(s->placement.position) : nullptr;
    if (city == nullptr || city->deadline != 0) {
        out.why = std::format("This {} stands in no city.", out.name);
    } else if (city->rank < city_mission_terminal_rank) {
        out.why = std::format("{} must be a {} for its {} to work.", city->name,
                              city_rules_->rank_name(city_mission_terminal_rank), out.name);
    } else {
        double nearest = 1e300;
        bool any = false;
        for (size_t i = 0; i < mission_terminals_.size(); ++i) {
            const net::MissionTerminal& t = mission_terminals_[i];
            const std::string kind = t.kind.empty() ? std::string("general") : t.kind;
            if (kind != out.kind) continue;
            if (const double dd = std::hypot(t.position.x - out.position.x, t.position.z - out.position.z); dd < nearest) {
                nearest = dd, out.mirror = i, any = true;
            }
        }
        if (!any) out.why = std::format("No town on this planet has a {} for it to offer the work of.", out.name);
    }
    return out;
}

void GameServer::set_city_rules(std::shared_ptr<const CityRules> rules) {
    city_rules_ = rules ? std::move(rules) : std::make_shared<CityRules>();
}

void GameServer::load_cities() {
    cities_.clear();
    StructureStore* store = structure_store();
    if (store == nullptr || !config_.structures) return;
    try {
        for (City& city : store->list_cities(config_.planet)) {
            // A city stands with its hall: one without is gone.
            if (find_structure(city.hall) == nullptr) {
                say(std::format("city {} ({}): its hall {} isn't standing; removed", city.id, city.name, city.hall));
                store->remove_city(city.id);
                continue;
            }
            cities_.push_back(std::move(city));
        }
    } catch (const std::exception& error) {
        say(std::format("cities load error: {}", error.what()));
    }
    if (!cities_.empty()) say(std::format("{} city(s) on {}", cities_.size(), config_.planet));
    refresh_city_services();
}

const City* GameServer::civic_city(const PlacedStructure& s) const {
    const City* best = nullptr;
    double nearest = 0;
    const double reach = city_rules_->max_radius();
    for (const City& c : cities_) {
        if (c.hall == s.id) return &c;
        const double d = std::hypot(s.placement.position.x - c.center.x, s.placement.position.z - c.center.z);
        if (d > reach) continue;
        if (best == nullptr || d < nearest) best = &c, nearest = d;
    }
    return best;
}

std::vector<const PlacedStructure*> GameServer::civic_buildings(const City& city) const {
    std::vector<const PlacedStructure*> out;
    if (!config_.structures) return out;
    for (const PlacedStructure& s : structures_) {
        if (s.owner == 0 || !is_civic_building(config_.structures->types()[size_t(s.type)])) continue;
        if (const City* c = civic_city(s); c != nullptr && c->id == city.id) out.push_back(&s);
    }
    std::sort(out.begin(), out.end(), [](const PlacedStructure* a, const PlacedStructure* b) { return a->id < b->id; });
    return out;
}

std::string GameServer::civic_problem(const PlacedStructure& s) const {
    if (!config_.structures || s.owner == 0) return {};
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    if (!is_civic_building(t)) return {};
    const CityRules& rules = *city_rules_;
    const City* city = civic_city(s);
    if (city == nullptr) return "it stands in no city";
    if (city->deadline != 0) return std::format("{} doesn't stand yet", city->name);
    if (s.owner != city->mayor) return std::format("it isn't {}'s mayor's", city->name);
    if (!in_city(rules, *city, s.placement.position)) {
        return std::format("it's outside {}'s limits ({:.0f} m round its hall)", city->name, rules.radius(city->rank));
    }
    if (city->rank < t.city_rank) {
        return std::format("{} must be a {} to keep a {}", city->name, rules.rank_name(t.city_rank), civic_word(t));
    }
    if (t.function == "command_post") {
        if (std::string why = command_post_city_problem(*city); !why.empty()) return why;
    }
    // Over its limit (a rank lost: fewer gardens or command posts): the latest beyond it.
    const bool several = civic_several(t);
    const int limit = civic_kind_limit(rules, t, city->rank);
    int before = 0;
    for (const PlacedStructure* o : civic_buildings(*city)) {
        if (o->id >= s.id) break;
        if (config_.structures->types()[size_t(o->type)].function == t.function) ++before;
    }
    if (before >= limit) {
        return several ? std::format("{} {} keeps {} {}{}", rules.rank_name(city->rank).starts_with('O') ? "an" : "a",
                                     rules.rank_name(city->rank), limit, civic_word(t), limit == 1 ? "" : "s")
                       : std::format("{} has a {} already", city->name, civic_word(t));
    }
    return {};
}

std::string GameServer::civic_placement_problem(const Client& client, const StructureType& t,
                                                const Placement& placement) {
    const CityRules& rules = *city_rules_;
    const City* city = nullptr;
    for (const City& c : cities_) {
        if (c.mayor == client.character && client.character != 0) city = &c;
    }
    if (city == nullptr) return "only a city's mayor puts that up, within its limits";
    if (city->deadline != 0) return std::format("{} must stand first (its first citizens)", city->name);
    if (!in_city(rules, *city, placement.position)) {
        return std::format("put it up within {}'s limits ({:.0f} m round its hall)", city->name, rules.radius(city->rank));
    }
    if (city->rank < t.city_rank) {
        return std::format("{} must be a {} first", city->name, rules.rank_name(t.city_rank));
    }
    if (t.function == "command_post") {
        if (std::string why = command_post_city_problem(*city); !why.empty()) return why;
    }
    if (const int level = civic_politician_level(t);
        level > 0 && config_.professions != nullptr &&
        config_.professions->level_for(profession_xp(client.professions, "politician")) < level) {
        return std::format("a {} takes Politician {}", civic_word(t), level);
    }
    const bool several = civic_several(t);
    const int limit = civic_kind_limit(rules, t, city->rank);
    int has = 0;
    for (const PlacedStructure* o : civic_buildings(*city)) {
        if (config_.structures->types()[size_t(o->type)].function == t.function) ++has;
    }
    if (has >= limit) {
        return several ? std::format("{} {} keeps {} {}{}", rules.rank_name(city->rank).starts_with('O') ? "an" : "a",
                                     rules.rank_name(city->rank), limit, civic_word(t), limit == 1 ? "" : "s")
                       : std::format("{} has a {} already", city->name, civic_word(t));
    }
    return {};
}

void GameServer::civic_placed(Client& client, const PlacedStructure& building) {
    const XpSource xp_from(*this, "civic");
    const City* city = civic_city(building);
    if (city == nullptr || store_ == nullptr || client.character == 0) return;
    const StructureType& t = config_.structures->types()[size_t(building.type)];
    // One award per city and building (gardens counted): kept with the mayor.
    int count = 0;
    for (const PlacedStructure* o : civic_buildings(*city)) {
        if (config_.structures->types()[size_t(o->type)].function == t.function) ++count;
    }
    const bool several = civic_several(t);
    const std::string key = std::format("{}:{}{}", city->id, t.function, several ? std::to_string(count) : "");
    std::string done = store_->get_extra(client.character, "civic_xp");
    if (("," + done + ",").find("," + key + ",") != std::string::npos) return;
    store_->set_extra(client.character, "civic_xp", done.empty() ? key : done + "," + key);
    earn_profession_xp(client, "politician", city_civic_xp);
}

void GameServer::refresh_city_services() {
    std::vector<net::Vendor> services;
    std::vector<std::pair<std::string, Vec3>> venues;
    if (config_.structures) {
        for (const PlacedStructure& s : structures_) {
            if (s.owner == 0 || s.state != StructureState::standing) continue;
            const StructureType& t = config_.structures->types()[size_t(s.type)];
            if (!is_civic_building(t)) continue;
            const CivicService svc = civic_service(t.function);
            const bool venue = civic_venue(t.function);
            if (svc.kind.empty() && !venue) continue;
            if (!civic_problem(s).empty()) continue;
            const City* city = civic_city(s);
            const auto [at, reach] = civic_spot(t, s);
            if (venue) venues.emplace_back(city->name + (t.function == "theater" ? " Theater" : " Cantina"), at);
            if (svc.kind.empty() || services.size() >= net::max_city_services) continue;
            net::Vendor v;
            v.kind = svc.kind;
            v.name = city->name + " " + svc.name;
            v.position = at;
            v.radius = reach;
            // (A shuttle stop's Detail is its town's name, as a town's; a
            // cantina's table, where it is.)
            if (svc.kind == "travel") v.detail = city->name;
            if (svc.kind == "gambling") v.detail = city->name + " Cantina";
            services.push_back(std::move(v));
        }
    }
    civic_venues_ = std::move(venues);
    // H8g: the cities as the map shows them.
    std::vector<net::CityMark> marks;
    for (const City& c : cities_) {
        if (marks.size() >= net::max_city_marks) break;
        marks.push_back({c.name, c.center, float(city_rules_->radius(c.rank)),
                         uint8_t(c.deadline != 0 ? 0 : std::clamp(c.rank, 0, 255)), c.registered, is_settlement(c)});
    }
    if (services == civic_services_ && marks == city_marks_) return;
    city_marks_ = std::move(marks);
    civic_services_ = std::move(services);
    vendors_.resize(town_vendors_);
    vendors_.insert(vendors_.end(), civic_services_.begin(), civic_services_.end());
    ++structures_rev_;  // (sent with the structures)
    for (Client& c : clients_) c.structures_sync_tick = 0;
}

void GameServer::check_city_warnings(City& city, int64_t now, bool pack, const std::vector<uint64_t>& before,
                                     std::vector<std::pair<uint64_t, std::string>>& pack_list) {
    const CityRules& rules = *city_rules_;
    std::vector<std::pair<const PlacedStructure*, std::string>> unsupported;
    for (const PlacedStructure* s : civic_buildings(city)) {
        if (std::string why = civic_problem(*s); !why.empty()) unsupported.emplace_back(s, std::move(why));
    }
    if (unsupported.empty()) {
        if (city.warned_at != 0) {
            city.warned_at = 0;
            save_city(city);
            tell_character(city.mayor, std::format("{} supports all its civic buildings again.", city.name));
        }
        return;
    }
    // A warning's time past: those unsupported before (and still) go; any
    // newly unsupported are warned of afresh.
    if (city.warned_at != 0 && pack && now - city.warned_at >= rules.warning_seconds) {
        std::vector<std::pair<const PlacedStructure*, std::string>> fresh;
        for (auto& [s, why] : unsupported) {
            if (std::find(before.begin(), before.end(), s->id) != before.end()) {
                pack_list.emplace_back(s->id, why);
            } else {
                fresh.emplace_back(s, std::move(why));
            }
        }
        unsupported = std::move(fresh);
        city.warned_at = 0;
        save_city(city);
        if (unsupported.empty()) return;
    }
    if (city.warned_at != 0) return;
    city.warned_at = now;
    save_city(city);
    std::string list;
    for (const auto& [s, why] : unsupported) {
        if (!list.empty()) list += "; ";
        list += std::format("its {} ({})", civic_word(config_.structures->types()[size_t(s->type)]), why);
    }
    const double days = double(rules.warning_seconds) / 86400;
    say(std::format("city {} ({}) warned: {}", city.id, city.name, list));
    tell_character(city.mayor, std::format("{} no longer supports {}. In {:.0f} day{} they're packed up, their "
                                           "deeds back to you, unless it supports them again.",
                                           city.name, list, days, days == 1 ? "" : "s"));
}

City* GameServer::city_of_hall(uint64_t hall) {
    for (City& c : cities_) {
        if (c.hall == hall) return &c;
    }
    return nullptr;
}

const City* GameServer::city_of_hall(uint64_t hall) const {
    for (const City& c : cities_) {
        if (c.hall == hall) return &c;
    }
    return nullptr;
}

const City* GameServer::city_at(Vec3 at) const {
    const City* best = nullptr;
    double nearest = 0;
    for (const City& c : cities_) {
        if (!in_city(*city_rules_, c, at)) continue;
        const double d = std::hypot(at.x - c.center.x, at.z - c.center.z);
        if (best == nullptr || d < nearest) best = &c, nearest = d;
    }
    return best;
}

std::vector<std::string> GameServer::city_citizens(const City& city) const {
    std::set<std::string> names;
    for (const auto& [id, name] : city_citizen_list(city)) names.insert(name);
    return {names.begin(), names.end()};
}

std::vector<std::pair<uint64_t, std::string>> GameServer::city_citizen_list(const City& city) const {
    std::vector<std::pair<uint64_t, std::string>> out;
    if (store_ == nullptr || !config_.structures) return out;
    for (const PlacedStructure& s : structures_) {
        if (s.owner == 0 || s.state == StructureState::condemned) continue;
        if (!lives_in(config_.structures->types()[size_t(s.type)].kind)) continue;
        if (!in_city(*city_rules_, city, s.placement.position)) continue;
        // (A citizen of the nearest city, where two meet.)
        if (const City* home = city_at(s.placement.position); home != nullptr && home->id != city.id) continue;
        if (store_->get_extra(s.owner, "residence") != std::to_string(s.id)) continue;
        if (std::none_of(out.begin(), out.end(), [&](const auto& c) { return c.first == s.owner; })) {
            out.emplace_back(s.owner, s.owner_name);
        }
    }
    return out;
}

City* GameServer::city_by_id(uint64_t id) {
    for (City& c : cities_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

std::vector<std::string> GameServer::mayor_perks(const City& city) const {
    if (city.mayor == 0) return {};
    for (GameServer* g : const_cast<GameServer*>(this)->all_servers()) {
        for (const Client& c : g->clients_) {
            if (c.character != city.mayor) continue;
            const ProfessionProgress* p = find_progress(c.professions, "politician");
            return p == nullptr ? std::vector<std::string>{} : p->perks;
        }
    }
    // Away: their perks as saved.
    if (store_ == nullptr) return {};
    std::vector<std::string> perks;
    std::string item;
    for (const char ch : store_->get_extra(city.mayor, "perks:politician") + ",") {
        if (ch == ',') {
            if (!item.empty()) perks.push_back(std::move(item));
            item.clear();
        } else {
            item += ch;
        }
    }
    return perks;
}

double GameServer::civic_upkeep_bonus(const City& city) const {
    if (config_.professions == nullptr || city.mayor == 0) return 0;
    const std::vector<std::string> perks = mayor_perks(city);
    return perk_bonus(*config_.professions, std::span<const std::string>(perks), "civic_upkeep");
}

const CitySpecialization* GameServer::specialization_at(Vec3 at, std::string_view id) const {
    if (cities_.empty() || !city_rules_) return nullptr;
    const City* city = city_at(at);
    if (city == nullptr || city->specialization != id || city->deadline != 0 ||
        city->rank < city_rules_->specialization_rank) {
        return nullptr;
    }
    return city_rules_->specialization(id);
}

void GameServer::check_city_specialization(City& c) {
    if (c.specialization.empty()) return;
    const CityRules& rules = *city_rules_;
    const CitySpecialization* spec = rules.specialization(c.specialization);
    std::string why;
    if (spec == nullptr) {
        why = "it's no longer offered";
    } else if (c.rank < rules.specialization_rank) {
        why = std::format("it must be a {} for one", rules.rank_name(rules.specialization_rank));
    } else {
        const std::vector<std::string> perks = mayor_perks(c);
        if (std::find(perks.begin(), perks.end(), spec->perk) == perks.end()) {
            why = std::format("its mayor no longer knows {}", spec->name);
        }
    }
    if (why.empty()) return;
    const std::string name = spec != nullptr ? spec->name : c.specialization;
    c.specialization.clear();
    save_city(c);
    say(std::format("city {} ({}) lost its specialization {} ({})", c.id, c.name, name, why));
    tell_character(c.mayor, std::format("{} is no longer a {}: {}.", c.name, name, why));
}

bool GameServer::accrue(PlacedStructure& s, int64_t now) {
    const double rate = maintenance_rate(s);
    if (!config_.structures || s.owner == 0 || s.type < 0) return accrue_upkeep(s, rate, now);
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    City* paying = nullptr;  // a civic building's city: its treasury pays
    City* taxing = nullptr;  // a home's city, with a property tax
    if (t.kind == StructureKind::civic) {
        if (const City* c = civic_city(s)) paying = city_by_id(c->id);
    } else if (const City* in = city_at(s.placement.position);
               in != nullptr && in->property_tax > 0 && s.villager.empty()) {  // (H11: a villager's pays none)
        taxing = city_by_id(in->id);
    }
    bool treasury_changed = false;
    if (paying != nullptr && s.state != StructureState::building && now > s.accrued_at && rate > 0) {
        const double due = rate * double(now - s.accrued_at) / 3600.0;
        const double take = std::min(std::max(0.0, due - s.pool), paying->treasury);
        if (take > 0) {
            s.pool += take;
            paying->treasury -= take;
            add_to_ledger(paying->ledger, now, "upkeep", s.name.empty() ? t.name : s.name, -take);
            treasury_changed = true;
        }
    }
    const double before = s.pool;
    bool changed = accrue_upkeep(s, rate, now);
    if (taxing != nullptr && before > s.pool) {
        const double share = (before - s.pool) * taxing->property_tax / (100.0 + taxing->property_tax);
        taxing->treasury = std::min(max_city_treasury, taxing->treasury + share);
        add_to_ledger(taxing->ledger, now, "property_tax", s.owner_name, share);
        treasury_changed = true;
    }
    // A civic building run down is repaired from the treasury when it can be.
    if (paying != nullptr && s.condition < 1 && paying->treasury >= 1 && s.state != StructureState::building) {
        const double spend = std::min(repair_cost(rate, s.condition), paying->treasury);
        if (spend > 0) {
            pay_upkeep(s, rate, spend);
            paying->treasury -= spend;
            add_to_ledger(paying->ledger, now, "repairs", s.name.empty() ? t.name : s.name, -spend);
            treasury_changed = changed = true;
        }
    }
    if (treasury_changed) save_city(paying != nullptr ? *paying : *taxing);
    return changed;
}

void GameServer::pay_civic_week(const City& city, int64_t now) {
    // Its citizens seen in the week (joined in it: "seen", or on now).
    const auto online = [&](uint64_t id) {
        for (GameServer* g : all_servers()) {
            for (const Client& c : g->clients_) {
                if (c.character == id) return true;
            }
        }
        return false;
    };
    const CityRules& rules = *city_rules_;
    double active = 0;
    for (const auto& [id, name] : city_citizen_list(city)) {
        const int64_t seen = store_ != nullptr ? std::atoll(store_->get_extra(id, "seen").c_str()) : 0;
        if (now - seen < city_active_seconds || online(id)) active += 1;
    }
    // H11: each villager a fifth of a citizen (their houses' upkeep is a
    // fifth); a settlement's threshold its houses to declare, its rank factor
    // settlement_wage.
    active += double(city_villagers(city).size()) * rules.villager_citizen;
    const bool settlement = is_settlement(city);
    const int threshold = settlement ? rules.settlement_houses : rules.citizens_for(city.rank);
    const double share = std::min(1.0, active / double(std::max(1, threshold)));
    const double factor = settlement ? rules.settlement_wage : 0.25 * double(city.rank);
    const auto xp = int64_t(std::llround(double(city_weekly_xp) * factor * share));
    const XpSource xp_from(*this, "civic");
    if (xp > 0) earn_xp_anywhere(city.mayor, "politician", xp);
}

void GameServer::collect_income_tax(City& city) {
    if (city.income_tax <= 0 || store_ == nullptr) return;
    const int64_t now = unix_now();
    double collected = 0;
    for (const auto& [id, name] : city_citizen_list(city)) {
        const auto pay = [&](int64_t credits) { return std::min<int64_t>(city.income_tax, std::max<int64_t>(0, credits)); };
        int64_t paid = 0;
        bool online = false;
        for (GameServer* g : all_servers()) {
            for (Client& c : g->clients_) {
                if (c.character != id) continue;
                online = true;
                paid = pay(c.credits);
                c.credits -= paid;
                store_->update_economy(c.character, c.credits, c.faction_points, c.experience, int(c.loadout));
                c.last_sync_tick = 0;
                g->notify(c.entity, std::format("{} Cr income tax to {}", paid, city.name));
            }
        }
        if (!online) {
            try {
                if (const auto record = store_->find(id)) {
                    paid = pay(record->credits);
                    if (paid > 0) {
                        store_->update_economy(id, record->credits - paid, record->faction_points, record->experience,
                                               record->active_loadout);
                        // (Told at their next login.)
                        add_city_notice(id, std::format("You paid {} Cr income tax to {} while you were away.", paid,
                                                        city.name));
                    }
                }
            } catch (const std::exception& error) {
                say(std::format("income tax error for {}: {}", name, error.what()));
            }
        }
        collected += double(paid);
        add_to_ledger(city.ledger, now, "income_tax", name, double(paid));
    }
    city.treasury = std::min(max_city_treasury, city.treasury + collected);
    if (collected > 0) say(std::format("city {} ({}) collected {:.0f} Cr income tax", city.id, city.name, collected));
}

int64_t GameServer::sales_tax_on(Vec3 at, int64_t price, const Client* buyer) const {
    const City* city = city_at(at);
    if (city == nullptr || city->sales_tax <= 0 || price <= 0) return 0;
    if (buyer != nullptr && city_perk_met(*buyer, *city, city->perk_sales)) return 0;  // (H12)
    return int64_t(std::ceil(double(price) * city->sales_tax / 100.0));
}

bool GameServer::city_perk_met(const Client& client, const City& city, uint8_t perk) const {
    if (perk == 0) return false;
    const auto rep = client.reputation.find(city_reputation_key(city.id));
    return int(reputation_tier(rep == client.reputation.end() ? 0 : rep->second)) >= int(perk);
}

void GameServer::city_income(Vec3 at, int64_t credits, std::string_view kind, std::string_view who) {
    const City* in = city_at(at);
    if (in == nullptr || credits <= 0) return;
    City* city = city_by_id(in->id);
    city->treasury = std::min(max_city_treasury, city->treasury + double(credits));
    add_to_ledger(city->ledger, unix_now(), kind, who, double(credits));
    save_city(*city);
}

void GameServer::add_city_notice(uint64_t character, const std::string& text) {
    if (store_ == nullptr || character == 0) return;
    try {
        std::string notices = store_->get_extra(character, "city_notices");
        notices += text + '\n';
        // The newest few.
        size_t lines = size_t(std::count(notices.begin(), notices.end(), '\n'));
        while (lines > max_city_notices) {
            notices.erase(0, notices.find('\n') + 1);
            --lines;
        }
        store_->set_extra(character, "city_notices", notices);
    } catch (const std::exception& error) {
        say(std::format("city notice error: {}", error.what()));
    }
}

void GameServer::tell_citizens(const City& city, const std::string& text) {
    for (const auto& [id, name] : city_citizen_list(city)) {
        if (online_anywhere(id)) {
            tell_character(id, text);
        } else {
            add_city_notice(id, text);
        }
    }
}

bool GameServer::online_anywhere(uint64_t character) {
    for (GameServer* g : all_servers()) {
        for (const Client& c : g->clients_) {
            if (c.character == character && character != 0) return true;
        }
    }
    return false;
}

int64_t GameServer::city_weekly_upkeep(const City& city) const {
    double hourly = 0;
    if (const PlacedStructure* hall = [&]() -> const PlacedStructure* {
            for (const PlacedStructure& s : structures_) {
                if (s.id == city.hall) return &s;
            }
            return nullptr;
        }()) {
        hourly += maintenance_rate(*hall);
    }
    for (const PlacedStructure* b : civic_buildings(city)) hourly += maintenance_rate(*b);
    return int64_t(std::llround(hourly * 7 * 24));
}

std::string GameServer::city_treasury_request(Client& client, const PlacedStructure& hall,
                                              const net::StructureRequest& request, std::string& message) {
    using A = net::StructureRequest;
    City* city = city_of_hall(hall.id);
    if (city == nullptr) return "It isn't a city hall.";
    const CityRules& rules = *city_rules_;
    if (request.action == A::city_deposit) {
        // Anyone's credits into it.
        const int64_t room = int64_t(max_city_treasury - city->treasury);
        const int64_t amount = std::min({request.amount, client.credits, room});
        if (amount <= 0) return client.credits <= 0 ? "You have no credits." : room <= 0 ? "Its treasury is full." : "Deposit how much?";
        client.credits -= amount;
        if (store_ != nullptr) {
            store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                                   int(client.loadout));
        }
        client.last_sync_tick = 0;
        city->treasury += double(amount);
        add_to_ledger(city->ledger, unix_now(), "deposit", client.name, double(amount));
        save_city(*city);
        say(std::format("{} deposited {} Cr into {}'s treasury", client.name, amount, city->name));
        message = std::format("{} credits into {}'s treasury.", amount, city->name);
        return {};
    }
    if (city->mayor != client.character) return "Only its mayor does that.";
    if (request.action == A::city_perk) {
        // H12: a perk for those whose standing with the city meets a tier.
        const std::string& perk = request.text;
        uint8_t* slot = perk == "sales"    ? &city->perk_sales
                        : perk == "travel" ? &city->perk_travel
                        : perk == "build"  ? &city->perk_build
                                           : nullptr;
        if (slot == nullptr) return "No such perk.";
        if (request.amount != 0 && (request.amount < int(RepTier::friendly) || request.amount > int(RepTier::exalted))) {
            return "A perk asks for Friendly, Honored, Revered or Exalted standing, or none.";
        }
        const uint8_t tier = uint8_t(request.amount);
        if (*slot == tier) return "It's set so already.";
        *slot = tier;
        save_city(*city);
        const std::string what = perk == "sales"    ? std::string("pay no sales tax at its vendors")
                                 : perk == "travel" ? std::string("pay no travel fee at its shuttleport")
                                                    : std::string("build within its limits while it's zoned");
        say(std::format("city {} ({}): perk {} set to {} by {}", city->id, city->name, perk, int(tier), client.name));
        message = tier == 0 ? std::format("Nobody's standing lets them {} now.", what)
                            : std::format("Those {} or better with {} {}.", reputation_tier_name(RepTier(tier)), city->name, what);
        if (tier != 0) {
            tell_citizens(*city, std::format("{}'s mayor has set a perk: those {} or better with the city {}.", city->name,
                                             reputation_tier_name(RepTier(tier)), what));
        }
        return {};
    }
    if (request.action == A::city_register) {
        if (city->deadline != 0) return std::format("{} must stand first.", city->name);
        city->registered = request.amount != 0;
        save_city(*city);
        refresh_city_services();  // (H8g: named on the map, or not)
        message = city->registered
                      ? std::format("{} is registered: it'll show on the planetary map; {} Cr a week more upkeep.",
                                    city->name, rules.registered_upkeep)
                      : std::format("{} is no longer registered.", city->name);
        return {};
    }
    // A tax.
    const std::string tax = request.text;
    const int most = rules.max_tax(tax);
    if (most < 0) return "No such tax.";
    if (request.amount < 0 || request.amount > most) {
        return std::format("Its {} {} is 0 to {}{}.", tax, tax == "travel" ? "fee" : "tax", most,
                           tax == "property" || tax == "sales" ? "%" : " credits");
    }
    const int value = int(request.amount);
    if (tax == "property") {
        // (What its homes owe under the old rate first.)
        const int64_t now = unix_now();
        for (PlacedStructure& s : structures_) {
            if (s.owner == 0 || config_.structures->types()[size_t(s.type)].kind == StructureKind::civic) continue;
            if (const City* in = city_at(s.placement.position); in != nullptr && in->id == city->id && accrue(s, now)) {
                save_structure(s);
            }
        }
        city = city_of_hall(hall.id);
        city->property_tax = value;
    } else if (tax == "income") {
        city->income_tax = value;
    } else if (tax == "sales") {
        city->sales_tax = value;
    } else {
        city->travel_fee = value;
    }
    save_city(*city);
    say(std::format("city {} ({}): {} {} set to {} by {}", city->id, city->name, tax, tax == "travel" ? "fee" : "tax",
                    value, client.name));
    message = tax == "income"   ? std::format("Income tax: {} credits a week from each citizen.", value)
              : tax == "travel" ? std::format("Travel fee: {} credits on each ticket from its shuttleport.", value)
                                : std::format("{} tax: {}%.", tax == "property" ? "Property" : "Sales", value);
    // Its citizens hear of it (those away at their next login).
    const std::string what = tax == "income"   ? (value == 0 ? std::string("no income tax")
                                                              : std::format("an income tax of {} credits a week", value))
                             : tax == "travel" ? (value == 0 ? std::string("no travel fee")
                                                              : std::format("a travel fee of {} credits a ticket", value))
                             : value == 0      ? std::format("no {} tax", tax)
                                               : std::format("a {} tax of {}%", tax, value);
    tell_citizens(*city, std::format("{}'s mayor has set {} for the city.", city->name, what));
    return {};
}

void GameServer::tell_character(uint64_t character, const std::string& text) {
    for (GameServer* g : all_servers()) {
        for (const Client& c : g->clients_) {
            if (c.character == character && character != 0) {
                g->notify(c.entity, text);
                return;
            }
        }
    }
}

void GameServer::earn_xp_anywhere(uint64_t character, const std::string& profession, int64_t xp) {
    if (character == 0 || xp <= 0) return;
    for (GameServer* g : all_servers()) {
        for (Client& c : g->clients_) {
            if (c.character == character) {
                const GameServer::XpSource xp_from(*g, xp_source_);  // (its ledger)
                g->earn_profession_xp(c, profession, xp);
                return;
            }
        }
    }
    // Away: into the store, as it would have been (their xp perks).
    const ProfessionBook* book = config_.professions;
    if (store_ == nullptr || book == nullptr) return;
    try {
        // (Their perks too, kept apart: the Politician licence is one, bug report 192.)
        std::vector<ProfessionProgress> progress = stored_professions(character);
        if (!licensed(*book, progress, profession)) return;
        const double more = 1.0 + std::max(0.0, perk_bonus(*book, progress, profession, "xp"));
        const auto got = int64_t(std::llround(double(xp) * more));
        add_profession_xp(progress, profession, got);
        store_->save_professions(character, progress);
        ledger_xp(character, profession, got);
    } catch (const std::exception& error) {
        say(std::format("experience save error for character {}: {}", character, error.what()));
    }
}

std::string GameServer::city_founding_problem(const Client& client, const Placement& placement) {
    const CityRules& rules = *city_rules_;
    if (config_.professions != nullptr && !licensed(*config_.professions, client.professions, "politician")) {
        return "Only a Politician founds a city (the Politician trainers teach it)";
    }
    const Vec3 at = placement.position;
    // H11: a settlement's mayor puts its hall up within its limits (it
    // becomes an Outpost), once it has an Outpost's citizens, villagers counted.
    const City* settlement = nullptr;
    for (GameServer* g : all_servers()) {
        for (const City& c : g->cities_) {
            if (c.mayor != client.character) continue;
            if (g == this && is_settlement(c)) {
                if (!in_city(rules, c, at)) {
                    return std::format("{}'s hall goes within its limits ({:.0f} m round the house it was declared at)",
                                       c.name, rules.radius(0));
                }
                const int citizens = int(city_citizens(c).size() + city_villagers(c).size());
                if (citizens < rules.citizens_for(1)) {
                    return std::format("{} needs {} citizens (its villagers count) before a hall makes it an {}; it has {}",
                                       c.name, rules.citizens_for(1), rules.rank_name(1), citizens);
                }
                settlement = &c;
                continue;
            }
            return std::format("you're the mayor of {} already", c.name);
        }
    }
    for (const TownArea& town : towns_) {
        if (std::hypot(at.x - town.center.x, at.z - town.center.z) < town.radius + rules.town_distance) {
            return std::format("too close to {}: a city hall stands {:.0f} m past a town at least", town.name,
                               rules.town_distance);
        }
    }
    // Cities' limits never meet, even at their fullest.
    for (const City& c : cities_) {
        if (&c == settlement) continue;
        if (std::hypot(at.x - c.center.x, at.z - c.center.z) < 2 * rules.max_radius()) {
            return std::format("too close to {}: cities' limits mustn't meet", c.name);
        }
    }
    return {};
}

void GameServer::save_city(const City& city) {
    StructureStore* store = structure_store();
    if (store == nullptr) return;
    try {
        store->save_city(city);
    } catch (const std::exception& error) {
        say(std::format("city {} save error: {}", city.id, error.what()));
    }
}

void GameServer::found_city(Client& client, const PlacedStructure& hall) {
    const CityRules& rules = *city_rules_;
    const int64_t now = unix_now();
    const bool campaigner = config_.professions != nullptr &&
                            perk_bonus(*config_.professions, client.professions, "politician", "campaigner") > 0;
    const double hours = campaigner ? rules.campaigner_hours : rules.founding_hours;
    // H11: a settlement's hall: the settlement becomes a city (standing at
    // once: it has its citizens), kept with its name, faction and villagers.
    for (City& c : cities_) {
        if (c.mayor != client.character || !is_settlement(c) || !in_city(rules, c, hall.placement.position)) continue;
        c.hall = hall.id;
        c.center = hall.placement.position;
        c.rank = 1;
        c.deadline = now + int64_t(std::llround(hours * 3600));
        c.ranked_at = now;
        save_city(c);
        say(std::format("{} put up settlement {} ({})'s hall: structure {}", client.name, c.id, c.name, hall.id));
        notify(client.entity, std::format("{}'s hall is going up: its limits are {:.0f} m round it now.", c.name,
                                          rules.radius(1)));
        update_cities(now, false);  // (its citizens are there: it stands)
        refresh_city_services();
        return;
    }
    City city;
    city.planet = config_.planet;
    city.name = client.name + "'s City";
    city.hall = hall.id;
    city.center = hall.placement.position;
    city.mayor = client.character;
    city.mayor_name = client.name;
    city.rank = 1;
    city.founded_at = city.ranked_at = now;
    city.deadline = now + int64_t(std::llround(hours * 3600));
    if (StructureStore* store = structure_store()) {
        try {
            city = store->create_city(city);
        } catch (const std::exception& error) {
            say(std::format("city save error: {}", error.what()));
            city.id = next_city_id_++;
        }
    } else {
        city.id = next_city_id_++;
    }
    cities_.push_back(city);
    refresh_city_services();  // (H8g: on the map)
    say(std::format("{} founded city {} ({}) at {:.1f} {:.1f}", client.name, city.id, city.name, city.center.x,
                    city.center.z));
    const int need = rules.citizens_for(1);
    notify(client.entity, std::format("{} is founded. Within {:.0f} hours it needs {} citizen{}: characters who "
                                      "declare a house within {:.0f} m of its hall their residence. Name it at "
                                      "the hall's terminal.",
                                      city.name, hours, need, need == 1 ? "" : "s", rules.radius(1)));
}

void GameServer::update_cities(int64_t now, bool pack) {
    const CityRules& rules = *city_rules_;
    std::vector<uint64_t> dissolve;
    std::vector<std::pair<uint64_t, std::string>> pack_list;  // civic buildings: id, why
    for (City& c : cities_) {
        // (H11: its villagers count toward its rank.)
        const int citizens = int(city_citizens(c).size() + city_villagers(c).size());
        if (is_settlement(c)) {
            // A settlement doesn't rank (a hall makes it an Outpost); its
            // mayor's week is paid all the same.
            bool week = false;
            while (now - c.ranked_at >= rules.update_seconds) {
                c.ranked_at += rules.update_seconds;
                week = true;
            }
            if (week) {
                pay_civic_week(c, now);
                save_city(c);
            }
            continue;
        }
        if (c.deadline != 0) {
            if (citizens >= rules.citizens_for(1)) {
                c.deadline = 0;
                c.rank = 1;
                c.ranked_at = now;
                c.term_ends = now + rules.term_seconds;  // (its first mayor's term, H8d)
                save_city(c);
                say(std::format("city {} ({}) gained its first {} citizens", c.id, c.name, citizens));
                tell_character(c.mayor, std::format("{} has its first {} citizens: it stands, an {}.", c.name,
                                                    citizens, rules.rank_name(1)));
                const XpSource xp_from(*this, "civic");
                earn_xp_anywhere(c.mayor, "politician", city_founded_xp);
            } else if (pack && now >= c.deadline) {
                dissolve.push_back(c.hall);
            }
            continue;
        }
        // What it didn't support before this week's rank (a warning's time
        // past, what it still doesn't after is packed up; a rank regained in
        // time keeps them; a loss now warns of more).
        std::vector<uint64_t> before;
        for (const PlacedStructure* s : civic_buildings(c)) {
            if (!civic_problem(*s).empty()) before.push_back(s->id);
        }
        // A rank a week, at most, as its citizens allow (weeks missed while
        // the server was down are each one update).
        bool changed = false;
        while (now - c.ranked_at >= rules.update_seconds) {
            c.ranked_at += rules.update_seconds;
            changed = true;
            const int next = next_city_rank(rules, c.rank, citizens);
            if (next == c.rank) continue;
            const bool up = next > c.rank;
            c.rank = next;
            say(std::format("city {} ({}) {} to {} ({} citizens)", c.id, c.name, up ? "grew" : "fell", rules.rank_name(next),
                            citizens));
            tell_character(c.mayor, std::format("{} is {} {} now: {} citizens, its limits {:.0f} m round its hall.",
                                                c.name, up ? "grown to" : "down to", rules.rank_name(next), citizens,
                                                rules.radius(next)));
            const XpSource xp_from(*this, "civic");
            if (up) earn_xp_anywhere(c.mayor, "politician", city_rank_xp * next);
        }
        if (changed) {
            collect_income_tax(c);  // (H8c: the week's; once, however many weeks the server missed)
            pay_civic_week(c, now);  // (its mayor's week in office: likewise once)
            save_city(c);
        }
        check_city_warnings(c, now, pack, before, pack_list);
        if (pack) hold_city_election(c, now);
        if (pack) check_city_specialization(c);  // (H8f: its rank, its mayor's perk)
    }
    // Civic buildings whose city is gone (its hall went while the server was down).
    if (pack && config_.structures) {
        for (const PlacedStructure& s : structures_) {
            if (s.owner == 0 || !is_civic_building(config_.structures->types()[size_t(s.type)])) continue;
            if (civic_city(s) == nullptr) pack_list.emplace_back(s.id, "its city is no more");
        }
    }
    for (const uint64_t hall : dissolve) pack_up(hall, "its city didn't gain its first citizens in time");
    for (const auto& [id, why] : pack_list) pack_up(id, why);
    refresh_city_services();
}

void GameServer::dissolve_city(uint64_t hall, const std::string& why) {
    const auto it = std::find_if(cities_.begin(), cities_.end(), [&](const City& c) { return c.hall == hall; });
    if (it == cities_.end()) return;
    const City gone = *it;
    // Its civic buildings go with it, their deeds back to its mayor.
    std::vector<uint64_t> civic;
    for (const PlacedStructure* s : civic_buildings(gone)) civic.push_back(s->id);
    cities_.erase(std::find_if(cities_.begin(), cities_.end(), [&](const City& c) { return c.hall == hall; }));
    if (StructureStore* store = structure_store()) {
        try {
            store->remove_city(gone.id);
        } catch (const std::exception& error) {
            say(std::format("city {} remove error: {}", gone.id, error.what()));
        }
    }
    // (H11: a settlement's "hall" is the house it was declared at.)
    const char* hall_word = is_settlement(gone) ? "the house it was declared at" : "its hall";
    say(std::format("city {} ({}) is no more: {} was packed up ({})", gone.id, gone.name, hall_word, why));
    tell_character(gone.mayor, std::format("{} is no more: {} was packed up ({}).", gone.name, hall_word, why));
    for (const uint64_t id : civic) pack_up(id, std::format("its city, {}, is no more", gone.name));
    refresh_city_services();
}

void GameServer::city_detail(net::StructureDetail& d, const PlacedStructure& s, const Client& client) const {
    const CityRules& rules = *city_rules_;
    const int64_t now = unix_now();
    if (const City* in = city_at(s.placement.position)) d.city = in->name;
    // A civic building's: what it does, or why not.
    if (config_.structures && s.owner != 0 && is_civic_building(config_.structures->types()[size_t(s.type)])) {
        const City* home = civic_city(s);
        const std::string why = civic_problem(s);
        if (!why.empty()) {
            d.civic_note = "Not working: " + why + ".";
            if (home != nullptr && home->warned_at != 0) {
                const int64_t left = std::max<int64_t>(0, home->warned_at + rules.warning_seconds - now);
                d.civic_note += std::format(" Packed up in {} unless the city supports it again.",
                                            left >= 86400 ? std::format("{} day{}", left / 86400, left / 86400 == 1 ? "" : "s")
                                                          : std::format("{} hour{}", left / 3600, left / 3600 == 1 ? "" : "s"));
            }
        } else if (home != nullptr) {
            d.civic_note = civic_does(config_.structures->types()[size_t(s.type)].function, home->name);
        }
    }
    const City* city = city_of_hall(s.id);
    if (city == nullptr) return;
    d.city = city->name;
    d.is_city_hall = true;
    net::StructureDetail::CityHall& h = d.city_hall;
    h.id = city->id;
    h.name = city->name;
    h.mayor = city->mayor_name;
    h.is_mayor = city->mayor != 0 && city->mayor == client.character;
    const bool founding = city->deadline != 0;
    const bool settlement = is_settlement(*city);
    h.rank = uint8_t(founding ? 0 : city->rank);
    h.rank_name = founding ? std::string("Founding") : rules.rank_name(city->rank);
    std::vector<std::string> citizens = city_citizens(*city);
    // H11: a settlement, its faction (or sanctuary) and its villagers, who
    // count as citizens toward its rank.
    h.settlement = settlement;
    h.faction = city->faction;
    for (const auto& [id, name] : city_villagers(*city)) {
        if (h.villagers.size() < net::max_city_citizen_names) h.villagers.push_back(name);
    }
    std::sort(h.villagers.begin(), h.villagers.end());
    h.citizens = uint16_t(std::min<size_t>(citizens.size() + city_villagers(*city).size(), 65535));
    h.next_citizens = uint16_t(founding || settlement          ? rules.citizens_for(1)
                               : city->rank < rules.max_rank() ? rules.citizens_for(city->rank + 1)
                                                               : 0);
    h.radius = float(rules.radius(city->rank));
    if (founding) h.deadline_in = uint32_t(std::clamp<int64_t>(city->deadline - now, 0, UINT32_MAX));
    else h.update_in = uint32_t(std::clamp<int64_t>(city->ranked_at + rules.update_seconds - now, 0, UINT32_MAX));
    if (citizens.size() > net::max_city_citizen_names) citizens.resize(net::max_city_citizen_names);
    h.citizen_names = std::move(citizens);
    for (const PlacedStructure* b : civic_buildings(*city)) {
        if (h.civic.size() >= net::max_city_civic) break;
        const StructureType& t = config_.structures->types()[size_t(b->type)];
        h.civic.push_back({b->name.empty() ? t.name : b->name, civic_problem(*b)});
    }
    if (city->warned_at != 0) {
        h.warning_in = uint32_t(std::clamp<int64_t>(city->warned_at + rules.warning_seconds - now, 0, UINT32_MAX));
    }
    h.treasury = int64_t(std::floor(city->treasury));
    h.income_tax = uint16_t(std::clamp(city->income_tax, 0, 65535));
    h.property_tax = uint8_t(std::clamp(city->property_tax, 0, 255));
    h.sales_tax = uint8_t(std::clamp(city->sales_tax, 0, 255));
    h.travel_fee = uint16_t(std::clamp(city->travel_fee, 0, 65535));
    h.registered = city->registered;
    h.weekly_upkeep = city_weekly_upkeep(*city);
    // H8d: its election, the asker's part in it, its militia and bans.
    std::vector<uint64_t> voters;
    for (const auto& [id, name] : city_citizen_list(*city)) voters.push_back(id);
    const auto has = [](const std::vector<CityPerson>& list, uint64_t id) {
        return std::any_of(list.begin(), list.end(), [&](const CityPerson& p) { return p.id == id; });
    };
    const std::vector<CityTally> tally = count_city_votes(*city, voters);
    for (const CityTally& t : tally) {
        if (h.ballot.size() >= net::max_city_candidates) break;
        h.ballot.push_back({t.name, uint16_t(std::min(t.votes, 65535))});
    }
    if (city->term_ends != 0) h.term_in = uint32_t(std::clamp<int64_t>(city->term_ends - now, 0, UINT32_MAX));
    for (const CityVote& v : city->votes) {
        if (v.voter != client.character) continue;
        for (const CityTally& t : tally) {
            if (t.id == v.candidate) h.my_vote = t.name;
        }
    }
    h.is_citizen = client.character != 0 &&
                   std::find(voters.begin(), voters.end(), client.character) != voters.end();
    h.standing = has(city->candidates, client.character);
    h.may_stand = h.is_citizen && !h.standing && !founding && !settlement && city->mayor != client.character &&
                  (config_.professions == nullptr || licensed(*config_.professions, client.professions, "politician")) &&
                  mayor_elsewhere(client.character, city->id).empty();
    h.is_militia = h.is_citizen && has(city->militia, client.character);
    for (const CityPerson& p : city->militia) {
        if (h.militia.size() < net::max_city_people) h.militia.push_back(p.name);
    }
    for (const CityPerson& p : city->bans) {
        if (h.bans.size() < net::max_city_people) h.bans.push_back(p.name);
    }
    // H8e: its zoning, its permits, and whether the asker may build here.
    h.zoned = city->zoned;
    h.may_build = !city->zoned || city->mayor == client.character || h.is_citizen || has(city->permits, client.character) ||
                  city_perk_met(client, *city, city->perk_build);
    for (const CityPerson& p : city->permits) {
        if (h.permits.size() < net::max_city_people) h.permits.push_back(p.name);
    }
    // H12: its mayor's perks, and the asker's standing with it.
    h.perk_sales = city->perk_sales;
    h.perk_travel = city->perk_travel;
    h.perk_build = city->perk_build;
    {
        const auto rep = client.reputation.find(city_reputation_key(city->id));
        h.my_standing = uint8_t(reputation_tier(rep == client.reputation.end() ? 0 : rep->second));
    }
    // H8f: its specialization, and those its mayor knows the perks for.
    h.specialization = city->specialization;
    if (city->specialized_at != 0) {
        h.specialize_in = uint32_t(
            std::clamp<int64_t>(city->specialized_at + rules.specialization_cooldown - now, 0, UINT32_MAX));
    }
    h.specialization_rank = uint8_t(std::clamp(rules.specialization_rank, 0, 255));
    const std::vector<std::string> perks = mayor_perks(*city);
    for (const CitySpecialization& s : rules.specializations) {
        if (h.specializations.size() >= net::max_city_specializations) break;
        h.specializations.push_back({s.id, s.name, s.effect, s.upkeep,
                                     std::find(perks.begin(), perks.end(), s.perk) != perks.end()});
    }
    // After H9: its ledger, for its mayor and militia.
    if (h.is_mayor || h.is_militia) {
        const int64_t today = now / 86400;
        const size_t from = city->ledger.size() - std::min(city->ledger.size(), net::max_city_ledger_lines);
        for (size_t k = from; k < city->ledger.size(); ++k) {
            const CityLedgerLine& l = city->ledger[k];
            const int64_t credits = int64_t(l.amount < 0 ? -std::floor(-l.amount + 1e-6) : std::floor(l.amount + 1e-6));
            if (credits == 0) continue;
            h.ledger.push_back({uint16_t(std::clamp<int64_t>(today - l.day, 0, 65535)), l.kind, l.who, credits});
        }
    }
}

namespace {

bool same_name(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// "Entering Dune Sea Haven, an Outpost" (H8g).
std::string entering_words(const std::string& city, const std::string& rank) {
    const bool vowel = !rank.empty() && std::string_view("AEIOUaeiou").find(rank[0]) != std::string_view::npos;
    return std::format("Entering {}, {} {}", city, vowel ? "an" : "a", rank);
}

std::string in_words(int64_t seconds) {
    seconds = std::max<int64_t>(0, seconds);
    if (seconds >= 86400) return std::format("{} day{}", seconds / 86400, seconds / 86400 == 1 ? "" : "s");
    if (seconds >= 3600) return std::format("{} hour{}", seconds / 3600, seconds / 3600 == 1 ? "" : "s");
    return std::format("{} minute{}", std::max<int64_t>(1, seconds / 60), seconds / 60 == 1 ? "" : "s");
}

} // namespace

std::string GameServer::mayor_elsewhere(uint64_t character, uint64_t except) const {
    if (character == 0) return {};
    for (GameServer* g : const_cast<GameServer*>(this)->all_servers()) {
        for (const City& c : g->cities_) {
            if (c.mayor == character && c.id != except) return c.name;
        }
    }
    return {};
}

bool GameServer::barred_from(const Client& client, const net::Vendor& v) const {
    if (cities_.empty() || client.character == 0 || vendors_.empty()) return false;
    // (A city's service points follow the towns' in vendors_.)
    if (&v < vendors_.data() + town_vendors_ || &v >= vendors_.data() + vendors_.size()) return false;
    return city_banning(v.position, client.character) != nullptr;
}

const City* GameServer::city_banning(Vec3 at, uint64_t character, std::string_view name) const {
    if (cities_.empty() || (character == 0 && name.empty())) return nullptr;
    const City* city = city_at(at);
    if (city == nullptr) return nullptr;
    for (const CityPerson& p : city->bans) {
        if (character != 0 ? p.id == character : same_name(p.name, name)) return city;
    }
    return nullptr;
}

bool GameServer::may_build_in(const City& city, uint64_t character) const {
    if (!city.zoned || (character != 0 && city.mayor == character)) return true;
    if (character == 0) return false;
    if (std::any_of(city.permits.begin(), city.permits.end(), [&](const CityPerson& p) { return p.id == character; })) {
        return true;
    }
    const auto citizens = city_citizen_list(city);
    return std::any_of(citizens.begin(), citizens.end(), [&](const auto& c) { return c.first == character; });
}

std::string GameServer::zoning_problem(const Client& client, Vec3 at) const {
    if (cities_.empty()) return {};
    if (const City* c = city_banning(at, client.character)) {
        return std::format("{}'s militia has banned you: you can't build within its limits", c->name);
    }
    for (const City& c : cities_) {
        if (!c.zoned || !in_city(*city_rules_, c, at) || may_build_in(c, client.character) ||
            city_perk_met(client, c, c.perk_build)) {
            continue;
        }
        return std::format("{} is zoned: only its citizens, and those on its permit list, build within its limits "
                           "(ask at its city hall)",
                           c.name);
    }
    return {};
}

void GameServer::change_mayor(City& city, uint64_t character, const std::string& name) {
    const uint64_t was = city.mayor;
    // Its hall and civic buildings are the mayor's (H8b): theirs now.
    std::vector<uint64_t> ids{city.hall};
    for (const PlacedStructure* b : civic_buildings(city)) {
        if (b->owner == was) ids.push_back(b->id);
    }
    city.mayor = character;
    city.mayor_name = name;
    std::erase_if(city.militia, [&](const CityPerson& p) { return p.id == character; });
    for (PlacedStructure& s : structures_) {
        if (std::find(ids.begin(), ids.end(), s.id) == ids.end()) continue;
        s.owner = character;
        s.owner_name = name;
        std::erase(s.admins, name);
        std::erase(s.entry, name);
        save_structure(s);
    }
    structures_changed();
}

void GameServer::hold_city_election(City& c, int64_t now) {
    const CityRules& rules = *city_rules_;
    if (c.deadline != 0 || is_settlement(c)) return;
    if (c.term_ends == 0) {
        // Standing: its first term begins.
        c.term_ends = now + rules.term_seconds;
        save_city(c);
        return;
    }
    if (now < c.term_ends) return;
    while (c.term_ends <= now) c.term_ends += std::max<int64_t>(3600, rules.term_seconds);
    std::vector<uint64_t> voters;
    for (const auto& [id, name] : city_citizen_list(c)) voters.push_back(id);
    // Candidates who are no longer citizens, or are mayors elsewhere now, are out.
    std::erase_if(c.candidates, [&](const CityPerson& p) {
        return std::find(voters.begin(), voters.end(), p.id) == voters.end() || !mayor_elsewhere(p.id, c.id).empty();
    });
    const std::vector<CityTally> tally = count_city_votes(c, voters);
    const uint64_t winner = city_election_winner(c, tally);
    int cast = 0, won = 0;
    std::string name;
    for (const CityTally& t : tally) {
        cast += t.votes;
        if (t.id == winner) won = t.votes, name = t.name;
    }
    const uint64_t was = c.mayor;
    const std::string was_name = c.mayor_name;
    if (winner != 0 && winner != was) {
        change_mayor(c, winner, name);
        say(std::format("city {} ({}) elected {} mayor ({} of {} votes), after {}", c.id, c.name, name, won, cast, was_name));
        tell_character(was, std::format("{} has elected {} its mayor ({} of {} votes). Its hall and civic buildings are "
                                        "theirs now.",
                                        c.name, name, won, cast));
        tell_character(winner, std::format("You're the mayor of {} now ({} of {} votes): its hall and civic buildings are "
                                           "yours.",
                                           c.name, won, cast));
    } else {
        say(std::format("city {} ({}) kept {} as mayor ({} of {} votes)", c.id, c.name, was_name, won, cast));
        if (cast > 0) tell_character(was, std::format("{} has re-elected you its mayor ({} of {} votes).", c.name, won, cast));
    }
    const XpSource xp_from(*this, "civic");
    if (winner != 0 && won > 0) earn_xp_anywhere(winner, "politician", city_elected_xp);
    // A new race.
    c.candidates.clear();
    c.votes.clear();
    save_city(c);
}

std::string GameServer::city_politics_request(Client& client, const PlacedStructure& hall,
                                              const net::StructureRequest& request, std::string& message) {
    using A = net::StructureRequest;
    const CityRules& rules = *city_rules_;
    City* city = city_of_hall(hall.id);
    if (city == nullptr) return "It isn't a city hall.";
    const auto citizens = city_citizen_list(*city);
    const auto citizen_named = [&](const std::string& who) -> const std::pair<uint64_t, std::string>* {
        for (const auto& c : citizens) {
            if (same_name(c.second, who)) return &c;
        }
        return nullptr;
    };
    const auto find = [](std::vector<CityPerson>& list, auto&& match) {
        return std::find_if(list.begin(), list.end(), match);
    };
    const bool citizen = std::any_of(citizens.begin(), citizens.end(), [&](const auto& c) { return c.first == client.character; });
    const bool mayor = city->mayor == client.character;
    const bool militia = citizen && std::any_of(city->militia.begin(), city->militia.end(),
                                                [&](const CityPerson& p) { return p.id == client.character; });
    std::string who = request.text;
    who.erase(0, who.find_first_not_of(' '));
    who.erase(who.find_last_not_of(' ') + 1);
    const int64_t now = unix_now();
    switch (request.action) {
    case A::city_stand: {
        const auto mine = find(city->candidates, [&](const CityPerson& p) { return p.id == client.character; });
        if (request.amount == 0) {
            if (mine == city->candidates.end()) return "You aren't standing.";
            city->candidates.erase(mine);
            std::erase_if(city->votes, [&](const CityVote& v) { return v.candidate == client.character; });
            message = std::format("You no longer stand for mayor of {}.", city->name);
            break;
        }
        if (mayor) return "Its mayor stands always.";
        if (city->deadline != 0) return std::format("{} must stand first.", city->name);
        if (!citizen) return std::format("Only {}'s citizens stand for mayor.", city->name);
        if (config_.professions != nullptr && !licensed(*config_.professions, client.professions, "politician")) {
            return "Only a Politician stands for mayor (the Politician trainers teach it).";
        }
        if (std::string other = mayor_elsewhere(client.character, city->id); !other.empty()) {
            return std::format("You're the mayor of {} already.", other);
        }
        if (mine != city->candidates.end()) return "You stand already.";
        if (int(city->candidates.size()) >= rules.max_candidates) {
            return std::format("{} has {} candidates already.", city->name, city->candidates.size());
        }
        city->candidates.push_back({client.character, client.name});
        say(std::format("{} stands for mayor of city {} ({})", client.name, city->id, city->name));
        message = std::format("You stand for mayor of {}: the votes are counted in {}.", city->name,
                              in_words(city->term_ends - now));
        break;
    }
    case A::city_vote: {
        if (!citizen) return std::format("Only {}'s citizens vote.", city->name);
        if (city->deadline != 0) return std::format("{} must stand first.", city->name);
        uint64_t choice = 0;
        std::string chosen;
        if (same_name(city->mayor_name, who)) choice = city->mayor, chosen = city->mayor_name;
        for (const CityPerson& p : city->candidates) {
            if (same_name(p.name, who)) choice = p.id, chosen = p.name;
        }
        if (choice == 0) return std::format("{} isn't standing.", who.empty() ? std::string("Nobody") : who);
        const auto it = std::find_if(city->votes.begin(), city->votes.end(),
                                     [&](const CityVote& v) { return v.voter == client.character; });
        if (it != city->votes.end() && it->candidate == choice) return std::format("Your vote is for {} already.", chosen);
        if (it != city->votes.end()) it->candidate = choice;
        else city->votes.push_back({client.character, choice});
        message = std::format("Your vote is for {}; counted in {}.", chosen, in_words(city->term_ends - now));
        break;
    }
    case A::city_militia_add:
    case A::city_militia_remove: {
        if (!mayor) return "Only its mayor names its militia.";
        if (request.action == A::city_militia_remove) {
            const auto it = find(city->militia, [&](const CityPerson& p) { return same_name(p.name, who); });
            if (it == city->militia.end()) return std::format("{} isn't in its militia.", who);
            const CityPerson gone = *it;
            city->militia.erase(it);
            tell_character(gone.id, std::format("You're no longer in {}'s militia.", city->name));
            message = std::format("{} is no longer in its militia.", gone.name);
            break;
        }
        const auto* c = citizen_named(who);
        if (c == nullptr) return std::format("{} isn't a citizen of {}.", who, city->name);
        if (c->first == city->mayor) return "Its mayor leads it already.";
        if (find(city->militia, [&](const CityPerson& p) { return p.id == c->first; }) != city->militia.end()) {
            return std::format("{} is in its militia already.", c->second);
        }
        if (int(city->militia.size()) >= rules.max_militia) return std::format("Its militia is {} strong already.", city->militia.size());
        city->militia.push_back({c->first, c->second});
        tell_character(c->first, std::format("{}'s mayor has named you to its militia: you may ban visitors from its "
                                             "services at its hall.",
                                             city->name));
        message = std::format("{} is in its militia now.", c->second);
        break;
    }
    case A::city_ban_add:
    case A::city_ban_remove: {
        if (!mayor && !militia) return "Only its mayor and militia ban people.";
        if (request.action == A::city_ban_remove) {
            const auto it = find(city->bans, [&](const CityPerson& p) { return same_name(p.name, who); });
            if (it == city->bans.end()) return std::format("{} isn't banned.", who);
            const CityPerson gone = *it;
            city->bans.erase(it);
            ++structures_rev_;  // (its houses open to them again)
            tell_character(gone.id, std::format("You may use {}'s services, vendors and houses again.", city->name));
            message = std::format("{} may use its services, vendors and houses again.", gone.name);
            break;
        }
        if (store_ == nullptr) return "Nobody can be banned here.";
        const auto character = who.empty() ? std::nullopt : store_->find_by_name(who);
        if (!character) return std::format("Nobody is called \"{}\".", who);
        if (character->id == city->mayor || citizen_named(character->name) != nullptr) {
            return std::format("{} is a citizen of {}: citizens aren't banned.", character->name, city->name);
        }
        if (find(city->bans, [&](const CityPerson& p) { return p.id == character->id; }) != city->bans.end()) {
            return std::format("{} is banned already.", character->name);
        }
        if (int(city->bans.size()) >= rules.max_bans) return std::format("{} bans {} people already.", city->name, city->bans.size());
        city->bans.push_back({character->id, character->name});
        ++structures_rev_;  // (its houses lock to them)
        say(std::format("{} banned {} from city {} ({})", client.name, character->name, city->id, city->name));
        tell_character(character->id, std::format("{}'s militia has banned you from its services, vendors and houses, "
                                                  "and from building within its limits.",
                                                  city->name));
        message = std::format("{} is banned from {}'s services, vendors and houses.", character->name, city->name);
        break;
    }
    case A::city_zoning: {
        if (!mayor) return "Only its mayor zones the city.";
        const bool zoned = request.amount != 0;
        if (city->zoned == zoned) return zoned ? "It's zoned already." : "It isn't zoned.";
        city->zoned = zoned;
        say(std::format("{} {} city {} ({})", client.name, zoned ? "zoned" : "unzoned", city->id, city->name));
        message = zoned ? std::format("{} is zoned: only its citizens, and those on its permit list, build within its "
                                      "limits now.",
                                      city->name)
                        : std::format("{} isn't zoned: anyone may build within its limits.", city->name);
        break;
    }
    case A::city_permit_add:
    case A::city_permit_remove: {
        if (!mayor && !militia) return "Only its mayor and militia give permits.";
        if (request.action == A::city_permit_remove) {
            const auto it = find(city->permits, [&](const CityPerson& p) { return same_name(p.name, who); });
            if (it == city->permits.end()) return std::format("{} has no permit.", who);
            const CityPerson gone = *it;
            city->permits.erase(it);
            tell_character(gone.id, std::format("Your permit to build in {} is withdrawn.", city->name));
            message = std::format("{}'s permit is withdrawn.", gone.name);
            break;
        }
        if (store_ == nullptr) return "Nobody can be given a permit here.";
        const auto character = who.empty() ? std::nullopt : store_->find_by_name(who);
        if (!character) return std::format("Nobody is called \"{}\".", who);
        if (character->id == city->mayor || citizen_named(character->name) != nullptr) {
            return std::format("{} is a citizen of {}: citizens build without one.", character->name, city->name);
        }
        if (find(city->permits, [&](const CityPerson& p) { return p.id == character->id; }) != city->permits.end()) {
            return std::format("{} has a permit already.", character->name);
        }
        if (int(city->permits.size()) >= rules.max_permits) {
            return std::format("{} has given {} permits already.", city->name, city->permits.size());
        }
        city->permits.push_back({character->id, character->name});
        say(std::format("{} gave {} a permit for city {} ({})", client.name, character->name, city->id, city->name));
        tell_character(character->id, std::format("You may build within {}'s limits now: its {} has given you a permit.",
                                                  city->name, mayor ? "mayor" : "militia"));
        message = std::format("{} may build within {}'s limits.", character->name, city->name);
        break;
    }
    case A::city_specialize: {
        if (!mayor) return "Only its mayor chooses its specialization.";
        if (who.empty()) {
            if (city->specialization.empty()) return "It has no specialization.";
            const CitySpecialization* was = rules.specialization(city->specialization);
            city->specialization.clear();
            message = std::format("{} is no longer a {}.", city->name, was != nullptr ? was->name : "specialized city");
            break;
        }
        const CitySpecialization* spec = rules.specialization(who);
        if (spec == nullptr) return "No such specialization.";
        if (spec->id == "stronghold" && pvp_side_of(city->faction) < 0) {
            return std::format("Only a faction city is fought over: {} can't be a Stronghold.", city->name);
        }
        if (city->deadline != 0 || city->rank < rules.specialization_rank) {
            return std::format("{} must be a {} to take a specialization.", city->name,
                               rules.rank_name(rules.specialization_rank));
        }
        if (city->specialization == spec->id) return std::format("{} is a {} already.", city->name, spec->name);
        const std::vector<std::string> perks = mayor_perks(*city);
        if (std::find(perks.begin(), perks.end(), spec->perk) == perks.end()) {
            return std::format("Learn the Politician's {} first (the Politician trainers teach it).", spec->name);
        }
        if (city->specialized_at != 0 && now < city->specialized_at + rules.specialization_cooldown) {
            return std::format("Its specialization can change again in {}.",
                               in_words(city->specialized_at + rules.specialization_cooldown - now));
        }
        city->specialization = spec->id;
        city->specialized_at = now;
        say(std::format("{} made city {} ({}) a {}", client.name, city->id, city->name, spec->name));
        message = std::format("{} is a {} now. Within its limits: {} Its upkeep is {} credits a week more.",
                              city->name, spec->name, spec->effect, spec->upkeep);
        break;
    }
    default:
        return "No such thing.";
    }
    save_city(*city);
    return {};
}

std::string GameServer::city_rename(const Client& client, const PlacedStructure& hall, const std::string& text,
                                    std::string& message) {
    City* city = city_of_hall(hall.id);
    if (city == nullptr) return "It isn't a city hall.";
    if (city->mayor != client.character) return "Only its mayor names the city.";
    std::string name = text;
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    if (std::string why = city_name_problem(name); !why.empty()) return why;
    for (const City& c : cities_) {
        if (c.id != city->id && same_city_name(c.name, name)) {
            return std::format("A city on {} is called {} already.", config_.planet.empty() ? "this planet" : config_.planet,
                               c.name);
        }
    }
    for (const TownArea& town : towns_) {
        if (same_city_name(town.name, name)) return std::format("{} is a town's name.", town.name);
    }
    const std::string was = city->name;
    city->name = name;
    save_city(*city);
    refresh_city_services();  // (its service points and map mark take the new name)
    say(std::format("city {} renamed by {}: {} -> {}", city->id, client.name, was, name));
    message = std::format("The city is {} now.", name);
    return {};
}

void GameServer::update_city_crossings() {
    for (Client& c : clients_) {
        if (c.character == 0 || c.life != Life::alive) continue;
        const City* city = cities_.empty() ? nullptr : city_at(c.state.position);
        const uint64_t id = city != nullptr ? city->id : 0;
        if (!c.city_looked) {
            // (Where they came in: nothing to tell.)
            c.city_looked = true;
            c.city_here = id;
            c.city_here_name = city != nullptr ? city->name : std::string();
            continue;
        }
        if (id == c.city_here) continue;
        if (c.city_here != 0) notify(c.entity, std::format("Leaving {}", c.city_here_name));
        if (city != nullptr) {
            notify(c.entity, city->deadline != 0 ? std::format("Entering {} (being founded)", city->name)
                                                 : entering_words(city->name, city_rules_->rank_name(city->rank)));
        }
        c.city_here = id;
        c.city_here_name = city != nullptr ? city->name : std::string();
    }
}

} // namespace swbfo::core
