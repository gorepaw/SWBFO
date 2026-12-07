// Player cities on a planet (docs/HOUSING.md, Part 6; H8a): a Politician's
// city hall founds one; it must gain its first rank's citizens (characters
// whose declared residence stands within its limits) in time, or its hall is
// packed up; once a week it goes up or down a rank, one at most, as its
// citizens allow. The mayor names it at the hall's terminal.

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
    if (store_ == nullptr || !config_.structures) return {};
    for (const PlacedStructure& s : structures_) {
        if (s.owner == 0 || s.state == StructureState::condemned) continue;
        if (!lives_in(config_.structures->types()[size_t(s.type)].kind)) continue;
        if (!in_city(*city_rules_, city, s.placement.position)) continue;
        // (A citizen of the nearest city, where two meet.)
        if (const City* home = city_at(s.placement.position); home != nullptr && home->id != city.id) continue;
        if (store_->get_extra(s.owner, "residence") == std::to_string(s.id)) names.insert(s.owner_name);
    }
    return {names.begin(), names.end()};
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
        if (changed) save_city(c);
    }
    for (const uint64_t hall : dissolve) pack_up(hall, "its city didn't gain its first citizens in time");
}

void GameServer::dissolve_city(uint64_t hall, const std::string& why) {
    const auto it = std::find_if(cities_.begin(), cities_.end(), [&](const City& c) { return c.hall == hall; });
    if (it == cities_.end()) return;
    const City gone = *it;
    cities_.erase(it);
    if (StructureStore* store = structure_store()) {
        try {
            store->remove_city(gone.id);
        } catch (const std::exception& error) {
            say(std::format("city {} remove error: {}", gone.id, error.what()));
        }
    }
    say(std::format("city {} ({}) is no more: its hall was packed up ({})", gone.id, gone.name, why));
    tell_character(gone.mayor, std::format("{} is no more: its hall was packed up ({}).", gone.name, why));
}

void GameServer::city_detail(net::StructureDetail& d, const PlacedStructure& s, const Client& client) const {
    if (const City* in = city_at(s.placement.position)) d.city = in->name;
    const City* city = city_of_hall(s.id);
    if (city == nullptr) return;
    const CityRules& rules = *city_rules_;
    const int64_t now = unix_now();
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
