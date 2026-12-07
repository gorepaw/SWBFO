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
    return {};
}

// What a civic building is called in the mayor's messages (its type's name,
// without its style's planet: "Bank", "Small Garden").
std::string civic_word(const StructureType& t) {
    if (t.function == "cloning") return "cloning facility";
    if (t.function == "hospital") return "medical center";
    return t.function;  // bank, cantina, garage, garden, shuttleport, theater
}

} // namespace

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
    // Over its limit (a rank lost: fewer gardens): the latest beyond it.
    const bool garden = t.function == "garden";
    const int limit = garden ? rules.gardens(city->rank) : rules.civic_limit;
    int before = 0;
    for (const PlacedStructure* o : civic_buildings(*city)) {
        if (o->id >= s.id) break;
        if (config_.structures->types()[size_t(o->type)].function == t.function) ++before;
    }
    if (before >= limit) {
        return garden ? std::format("a {} keeps {} garden{}", rules.rank_name(city->rank), limit, limit == 1 ? "" : "s")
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
    const bool garden = t.function == "garden";
    const int limit = garden ? rules.gardens(city->rank) : rules.civic_limit;
    int has = 0;
    for (const PlacedStructure* o : civic_buildings(*city)) {
        if (config_.structures->types()[size_t(o->type)].function == t.function) ++has;
    }
    if (has >= limit) {
        return garden ? std::format("a {} keeps {} garden{}", rules.rank_name(city->rank), limit, limit == 1 ? "" : "s")
                      : std::format("{} has a {} already", city->name, civic_word(t));
    }
    return {};
}

void GameServer::civic_placed(Client& client, const PlacedStructure& building) {
    const City* city = civic_city(building);
    if (city == nullptr || store_ == nullptr || client.character == 0) return;
    const StructureType& t = config_.structures->types()[size_t(building.type)];
    // One award per city and building (gardens counted): kept with the mayor.
    int count = 0;
    for (const PlacedStructure* o : civic_buildings(*city)) {
        if (config_.structures->types()[size_t(o->type)].function == t.function) ++count;
    }
    const std::string key = std::format("{}:{}{}", city->id, t.function, t.function == "garden" ? std::to_string(count) : "");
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
    if (services == civic_services_) return;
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

double GameServer::civic_upkeep_bonus(const City& city) const {
    if (config_.professions == nullptr || city.mayor == 0) return 0;
    for (GameServer* g : const_cast<GameServer*>(this)->all_servers()) {
        for (const Client& c : g->clients_) {
            if (c.character == city.mayor) {
                return perk_bonus(*config_.professions, c.professions, "politician", "civic_upkeep");
            }
        }
    }
    // Away: their perks as saved.
    if (store_ == nullptr) return 0;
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
    return perk_bonus(*config_.professions, std::span<const std::string>(perks), "civic_upkeep");
}

bool GameServer::accrue(PlacedStructure& s, int64_t now) {
    const double rate = maintenance_rate(s);
    if (!config_.structures || s.owner == 0 || s.type < 0) return accrue_upkeep(s, rate, now);
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    City* paying = nullptr;  // a civic building's city: its treasury pays
    City* taxing = nullptr;  // a home's city, with a property tax
    if (t.kind == StructureKind::civic) {
        if (const City* c = civic_city(s)) paying = city_by_id(c->id);
    } else if (const City* in = city_at(s.placement.position); in != nullptr && in->property_tax > 0) {
        taxing = city_by_id(in->id);
    }
    bool treasury_changed = false;
    if (paying != nullptr && s.state != StructureState::building && now > s.accrued_at && rate > 0) {
        const double due = rate * double(now - s.accrued_at) / 3600.0;
        const double take = std::min(std::max(0.0, due - s.pool), paying->treasury);
        if (take > 0) {
            s.pool += take;
            paying->treasury -= take;
            city_upkeep_spent_[paying->id] += take;
            treasury_changed = true;
        }
    }
    const double before = s.pool;
    bool changed = accrue_upkeep(s, rate, now);
    if (taxing != nullptr && before > s.pool) {
        const double share = (before - s.pool) * taxing->property_tax / (100.0 + taxing->property_tax);
        taxing->treasury = std::min(max_city_treasury, taxing->treasury + share);
        treasury_changed = true;
    }
    // A civic building run down is repaired from the treasury when it can be.
    if (paying != nullptr && s.condition < 1 && paying->treasury >= 1 && s.state != StructureState::building) {
        const double spend = std::min(repair_cost(rate, s.condition), paying->treasury);
        if (spend > 0) {
            pay_upkeep(s, rate, spend);
            paying->treasury -= spend;
            city_upkeep_spent_[paying->id] += spend;
            treasury_changed = changed = true;
        }
    }
    if (treasury_changed) save_city(paying != nullptr ? *paying : *taxing);
    return changed;
}

void GameServer::award_upkeep_xp() {
    for (auto& [id, spent] : city_upkeep_spent_) {
        const City* city = city_by_id(id);
        if (city == nullptr || spent < city_upkeep_xp_credits) continue;
        const int64_t xp = int64_t(spent / city_upkeep_xp_credits);
        spent -= double(xp) * city_upkeep_xp_credits;
        earn_xp_anywhere(city->mayor, "politician", xp);
    }
    std::erase_if(city_upkeep_spent_, [&](const auto& e) { return city_by_id(e.first) == nullptr; });
}

void GameServer::collect_income_tax(City& city) {
    if (city.income_tax <= 0 || store_ == nullptr) return;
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
                    }
                }
            } catch (const std::exception& error) {
                say(std::format("income tax error for {}: {}", name, error.what()));
            }
        }
        collected += double(paid);
    }
    city.treasury = std::min(max_city_treasury, city.treasury + collected);
    if (collected > 0) say(std::format("city {} ({}) collected {:.0f} Cr income tax", city.id, city.name, collected));
}

int64_t GameServer::sales_tax_on(Vec3 at, int64_t price) const {
    const City* city = city_at(at);
    if (city == nullptr || city->sales_tax <= 0 || price <= 0) return 0;
    return int64_t(std::ceil(double(price) * city->sales_tax / 100.0));
}

void GameServer::city_income(Vec3 at, int64_t credits) {
    const City* in = city_at(at);
    if (in == nullptr || credits <= 0) return;
    City* city = city_by_id(in->id);
    city->treasury = std::min(max_city_treasury, city->treasury + double(credits));
    save_city(*city);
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
        save_city(*city);
        say(std::format("{} deposited {} Cr into {}'s treasury", client.name, amount, city->name));
        message = std::format("{} credits into {}'s treasury.", amount, city->name);
        return {};
    }
    if (city->mayor != client.character) return "Only its mayor does that.";
    if (request.action == A::city_register) {
        if (city->deadline != 0) return std::format("{} must stand first.", city->name);
        city->registered = request.amount != 0;
        save_city(*city);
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
                g->earn_profession_xp(c, profession, xp);
                return;
            }
        }
    }
    // Away: into the store, as it would have been (the pace, their xp perks).
    const ProfessionBook* book = config_.professions;
    if (store_ == nullptr || book == nullptr) return;
    try {
        std::vector<ProfessionProgress> progress = store_->list_professions(character);
        if (!licensed(*book, progress, profession)) return;
        const double more = 1.0 + std::max(0.0, perk_bonus(*book, progress, profession, "xp"));
        add_profession_xp(progress, profession, int64_t(std::llround(double(xp) * book->xp_pace() * more)));
        store_->save_professions(character, progress);
    } catch (const std::exception& error) {
        say(std::format("experience save error for character {}: {}", character, error.what()));
    }
}

std::string GameServer::city_founding_problem(const Client& client, const Placement& placement) {
    const CityRules& rules = *city_rules_;
    if (config_.professions != nullptr && !licensed(*config_.professions, client.professions, "politician")) {
        return "Only a Politician founds a city (the Merchant trainers teach it)";
    }
    for (GameServer* g : all_servers()) {
        for (const City& c : g->cities_) {
            if (c.mayor == client.character) {
                return std::format("you're the mayor of {} already", c.name);
            }
        }
    }
    const Vec3 at = placement.position;
    for (const TownArea& town : towns_) {
        if (std::hypot(at.x - town.center.x, at.z - town.center.z) < town.radius + rules.town_distance) {
            return std::format("too close to {}: a city hall stands {:.0f} m past a town at least", town.name,
                               rules.town_distance);
        }
    }
    // Cities' limits never meet, even at their fullest.
    for (const City& c : cities_) {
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
        const int citizens = int(city_citizens(c).size());
        if (c.deadline != 0) {
            if (citizens >= rules.citizens_for(1)) {
                c.deadline = 0;
                c.rank = 1;
                c.ranked_at = now;
                save_city(c);
                say(std::format("city {} ({}) gained its first {} citizens", c.id, c.name, citizens));
                tell_character(c.mayor, std::format("{} has its first {} citizens: it stands, an {}.", c.name,
                                                    citizens, rules.rank_name(1)));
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
            if (up) earn_xp_anywhere(c.mayor, "politician", city_rank_xp * next);
        }
        if (changed) {
            collect_income_tax(c);  // (H8c: the week's; once, however many weeks the server missed)
            save_city(c);
        }
        check_city_warnings(c, now, pack, before, pack_list);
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
    say(std::format("city {} ({}) is no more: its hall was packed up ({})", gone.id, gone.name, why));
    tell_character(gone.mayor, std::format("{} is no more: its hall was packed up ({}).", gone.name, why));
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
    h.rank = uint8_t(founding ? 0 : city->rank);
    h.rank_name = founding ? std::string("Founding") : rules.rank_name(city->rank);
    std::vector<std::string> citizens = city_citizens(*city);
    h.citizens = uint16_t(std::min<size_t>(citizens.size(), 65535));
    h.next_citizens = uint16_t(founding                        ? rules.citizens_for(1)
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
    say(std::format("city {} renamed by {}: {} -> {}", city->id, client.name, was, name));
    message = std::format("The city is {} now.", name);
    return {};
}

} // namespace swbfo::core
