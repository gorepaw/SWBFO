// Villager settlements (docs/HOUSING.md, H11). A Politician with enough of
// their own houses close together declares a settlement at one of them: a
// faction city, whose villagers are all its side's, or a sanctuary, whose
// come from any side. It's a city of rank 0 (no hall, no treasury) whose
// "hall" is that house. Its mayor gives houses to villagers: named bots from
// the roster built into the game, who stand inside and count toward its rank
// (a fifth of a citizen in the mayor's weekly wage). A villager's house costs
// a fifth of its upkeep, pays no tax, and its deed is given up: it isn't
// redeeded, moved, given away or lived in. Only the Galactic Senate (the
// game's owner, as a Game Master) evicts a villager, on an appeal its owner
// files (one an account a week): free ("just"), or for the credits it rules.
// A city hall placed within a settlement's limits makes it an Outpost.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <set>

#include "swbfo/core/bot_roster.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/pvp.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

bool lives_in(StructureKind kind) { return kind == StructureKind::house || kind == StructureKind::guildhall; }

// The roster's bots, built once (a thousand of them; the same in every server
// and client: game/items/bot_roster.ini as it was built).
const std::vector<BotProfileEntry>& villager_roster() {
    static const std::vector<BotProfileEntry> roster = build_stock_bot_roster();
    return roster;
}

const BotProfileEntry* roster_bot(std::string_view name) {
    for (const BotProfileEntry& b : villager_roster()) {
        if (b.name == name) return &b;
    }
    return nullptr;
}

// "the Empire"; "a sanctuary" for a sanctuary.
std::string side_words(std::string_view faction) {
    if (faction == sanctuary_city) return "a sanctuary";
    const int side = pvp_side_of(faction);
    return side >= 0 ? std::string(pvp_side_name(side)) : std::string(faction);
}

uint64_t mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

std::string span_words(int64_t seconds) {
    seconds = std::max<int64_t>(0, seconds);
    if (seconds >= 86400) {
        const int64_t days = (seconds + 86399) / 86400;
        return std::format("{} day{}", days, days == 1 ? "" : "s");
    }
    const int64_t hours = std::max<int64_t>(1, (seconds + 3599) / 3600);
    return std::format("{} hour{}", hours, hours == 1 ? "" : "s");
}

// The appeal its owner has open on a house: waiting, or ruled a cost not yet paid.
const SenateAppeal* open_appeal(const std::vector<SenateAppeal>& appeals, uint64_t structure) {
    for (auto it = appeals.rbegin(); it != appeals.rend(); ++it) {
        if (it->structure == structure && !it->closed) return &*it;
    }
    return nullptr;
}

bool same_filer(const SenateAppeal& a, uint64_t account, uint64_t character) {
    return account != 0 ? a.account == account : a.account == 0 && a.character == character;
}

} // namespace

std::string GameServer::settlement_problem(const Client& client, const PlacedStructure& house) const {
    if (!config_.structures || client.character == 0) return "Settlements need a saved character.";
    const StructureType& t = config_.structures->types()[size_t(house.type)];
    if (house.owner != client.character) return "Only its owner declares a settlement at a house.";
    if (!lives_in(t.kind)) return "A settlement is declared at a house.";
    if (house.state != StructureState::standing) return "Not until it stands (and isn't condemned).";
    if (city_of_hall(house.id) != nullptr) return "A settlement is declared here already.";
    const CityRules& rules = *city_rules_;
    // The Politician licence, no city of theirs, clear of towns and of
    // other cities (as a city hall: a settlement grows into a city).
    if (config_.professions != nullptr && !licensed(*config_.professions, client.professions, "politician")) {
        return "Only a Politician declares a settlement (the Politician trainers teach it).";
    }
    if (const std::string other = mayor_elsewhere(client.character, 0); !other.empty()) {
        return std::format("You're the mayor of {} already.", other);
    }
    const Vec3 at = house.placement.position;
    for (const TownArea& town : towns_) {
        if (std::hypot(at.x - town.center.x, at.z - town.center.z) < town.radius + rules.town_distance) {
            return std::format("Too close to {}: a settlement stands {:.0f} m past a town at least.", town.name,
                               rules.town_distance);
        }
    }
    for (const City& c : cities_) {
        if (std::hypot(at.x - c.center.x, at.z - c.center.z) < 2 * rules.max_radius()) {
            return std::format("Too close to {}: cities' limits mustn't meet.", c.name);
        }
    }
    int houses = 0;
    for (const PlacedStructure& s : structures_) {
        if (s.owner != client.character || s.state != StructureState::standing) continue;
        if (!lives_in(config_.structures->types()[size_t(s.type)].kind)) continue;
        const double d = std::hypot(s.placement.position.x - house.placement.position.x,
                                    s.placement.position.z - house.placement.position.z);
        if (d <= rules.settlement_radius) ++houses;
    }
    if (houses < rules.settlement_houses) {
        return std::format("A settlement needs {} of your houses within {:.0f} m of this one; you have {} here.",
                           rules.settlement_houses, rules.settlement_radius, houses);
    }
    return {};
}

std::string GameServer::villager_house_problem(const Client& client, const PlacedStructure& house) const {
    if (!config_.structures || client.character == 0 || store_ == nullptr) return "Villagers need a saved character.";
    const StructureType& t = config_.structures->types()[size_t(house.type)];
    if (house.owner != client.character) return "Only its owner gives a house to a villager.";
    if (!lives_in(t.kind)) return "Villagers live in houses.";
    if (!house.villager.empty()) return house.villager + " lives here already.";
    if (house.state != StructureState::standing) return "Not until it stands (and isn't condemned).";
    const City* city = city_at(house.placement.position);
    if (city == nullptr) return "It isn't within a settlement or city.";
    if (city->mayor != client.character) return std::format("Only {}'s mayor gives houses to its villagers.", city->name);
    if (city->faction.empty()) {
        return std::format("{} was founded with a hall alone: only a declared settlement's city takes villagers.",
                           city->name);
    }
    if (store_->get_extra(client.character, "residence") == std::to_string(house.id)) {
        return "It's your home: declare another your home first.";
    }
    return {};
}

double GameServer::city_fought_seconds(uint32_t entity) const {
    const Client* c = find(entity);
    return c == nullptr ? 0.0 : c->fought_seconds;
}

std::vector<GameServer::CityDefender> GameServer::city_defenders(uint64_t city_id) const {
    std::vector<CityDefender> out;
    const auto city = std::find_if(cities_.begin(), cities_.end(), [&](const City& c) { return c.id == city_id; });
    if (city == cities_.end() || !config_.structures) return out;
    for (const auto& [id, name] : city_villagers(*city)) {
        const auto found = std::find_if(structures_.begin(), structures_.end(),
                                        [&, id = id](const PlacedStructure& p) { return p.id == id; });
        if (found == structures_.end() || found->state != StructureState::standing) continue;
        const PlacedStructure* s = &*found;
        const StructureType& t = config_.structures->types()[size_t(s->type)];
        // Out past its walls, toward the city's middle.
        const Vec3 at = s->placement.position;
        double dx = city->center.x - at.x, dz = city->center.z - at.z;
        double len = std::hypot(dx, dz);
        if (len < 1) dx = 0, dz = 1, len = 1;
        const double out_by = std::hypot(std::max(-t.min_x, t.max_x), std::max(-t.min_z, t.max_z)) + 3;
        out.push_back({name, roster_bot(name), Vec3{at.x + dx / len * out_by, at.y, at.z + dz / len * out_by}});
    }
    return out;
}

std::vector<std::pair<uint64_t, std::string>> GameServer::city_villagers(const City& city) const {
    std::vector<std::pair<uint64_t, std::string>> out;
    if (!config_.structures) return out;
    for (const PlacedStructure& s : structures_) {
        if (s.villager.empty() || s.owner == 0 || s.state == StructureState::condemned) continue;
        if (!lives_in(config_.structures->types()[size_t(s.type)].kind)) continue;
        if (!in_city(*city_rules_, city, s.placement.position)) continue;
        // (A villager of the nearest city, where two meet.)
        if (const City* home = city_at(s.placement.position); home != nullptr && home->id != city.id) continue;
        out.emplace_back(s.id, s.villager);
    }
    return out;
}

std::vector<net::VillagerEntry> GameServer::villager_entries() const {
    std::vector<net::VillagerEntry> out;
    if (!config_.structures) return out;
    for (const PlacedStructure& s : structures_) {
        if (s.villager.empty() || s.state != StructureState::standing) continue;
        if (city_bot_homes_.contains(s.villager)) continue;  // (out fighting for its city, Part 7)
        if (out.size() >= net::max_villagers_synced) break;
        const StructureType& t = config_.structures->types()[size_t(s.type)];
        // In the middle of its largest room (where a civic building's
        // service point would stand), facing its door's way.
        const auto [at, reach] = civic_spot(t, s);
        (void)reach;
        auto worn = villager_worn_.find(s.villager);
        if (worn == villager_worn_.end()) {
            std::string models;
            if (const BotProfileEntry* bot = roster_bot(s.villager)) {
                const BotLoadouts built = build_bot_loadouts(*bot, config_.catalog);
                if (!built.worn.empty()) models = built.worn[0];
            }
            worn = villager_worn_.emplace(s.villager, std::move(models)).first;
        }
        out.push_back({s.id, s.villager, at, float(s.placement.yaw + std::numbers::pi), worn->second});
    }
    return out;
}

void GameServer::evict_villager(PlacedStructure& house, const std::string& why) {
    if (house.villager.empty()) return;
    const std::string was = house.villager;
    // (Its upkeep at a villager's rate up to now; its own from here.)
    accrue(house, unix_now());
    house.villager.clear();
    save_structure(house);
    ++structures_rev_;
    for (Client& c : clients_) c.structures_sync_tick = 0;
    say(std::format("structure {}: villager {} evicted ({})", house.id, was, why));
}

void GameServer::settlement_detail(net::StructureDetail& d, const PlacedStructure& s, const Client& client) const {
    if (!config_.structures || s.owner == 0) return;
    d.villager = s.villager;
    if (const BotProfileEntry* bot = s.villager.empty() ? nullptr : roster_bot(s.villager)) {
        d.villager_faction = bot->faction;
    }
    if (s.owner != client.character || client.character == 0) return;
    if (s.villager.empty()) {
        d.may_settle = settlement_problem(client, s).empty();
        d.may_house_villager = villager_house_problem(client, s).empty();
    }
    // Its owner's appeal, if they've one open; and when they may appeal again.
    const std::vector<SenateAppeal> appeals = senate_appeals();
    d.appeal_wait = uint32_t(std::clamp<int64_t>(appeal_wait(client, appeals), 0, UINT32_MAX));
    if (const SenateAppeal* a = open_appeal(appeals, s.id)) {
        const int64_t ago = unix_now() - a->filed_at;
        if (a->ruling < 0) {
            d.appeal = std::format("Appeal #{} (to evict {}), filed {} ago, waits for the Galactic Senate.", a->id,
                                   a->villager, span_words(ago));
        } else {
            d.appeal = std::format("The Galactic Senate ruled on appeal #{}: evicting {} costs {} credits.", a->id,
                                   a->villager, a->ruling);
            d.appeal_cost = a->ruling;
        }
    }
}

int64_t GameServer::appeal_wait(const Client& client, const std::vector<SenateAppeal>& appeals) const {
    int64_t latest = 0;
    for (const SenateAppeal& a : appeals) {
        if (same_filer(a, client.account, client.character)) latest = std::max(latest, a.filed_at);
    }
    if (latest == 0) return 0;
    return std::max<int64_t>(0, latest + city_rules_->appeal_seconds - unix_now());
}

std::vector<SenateAppeal> GameServer::senate_appeals() const {
    if (store_ == nullptr) return {};
    try {
        return parse_senate_appeals(store_->get_extra(0, "senate_appeals"));
    } catch (const std::exception& error) {
        const_cast<GameServer*>(this)->say(std::format("senate appeals read error: {}", error.what()));
        return {};
    }
}

void GameServer::save_senate_appeals(const std::vector<SenateAppeal>& appeals) {
    if (store_ == nullptr) return;
    std::vector<SenateAppeal> kept = appeals;
    // The newest kept: closed ones go first, then the oldest.
    while (kept.size() > max_senate_appeals) {
        const auto closed = std::find_if(kept.begin(), kept.end(), [](const SenateAppeal& a) { return a.closed; });
        kept.erase(closed != kept.end() ? closed : kept.begin());
    }
    try {
        store_->set_extra(0, "senate_appeals", senate_appeals_text(kept));
    } catch (const std::exception& error) {
        say(std::format("senate appeals save error: {}", error.what()));
    }
}

std::string GameServer::settlement_request(Client& client, PlacedStructure& house, const net::StructureRequest& request,
                                           std::string& message) {
    using A = net::StructureRequest;
    const CityRules& rules = *city_rules_;
    const int64_t now = unix_now();
    const StructureType& t = config_.structures->types()[size_t(house.type)];
    const std::string sign = house.name.empty() ? t.name : house.name;
    switch (request.action) {
    case A::settlement_declare: {
        std::string faction = request.text == sanctuary_city ? std::string(sanctuary_city) : normalize_faction(request.text);
        if (faction != sanctuary_city && pvp_side_of(faction) < 0) {
            return "Choose a faction city (the Rebellion, the Empire, the Republic or the Separatists) or a sanctuary.";
        }
        if (std::string why = settlement_problem(client, house); !why.empty()) return why;
        City city;
        city.planet = config_.planet;
        city.name = client.name + "'s Settlement";
        city.hall = house.id;
        city.center = house.placement.position;
        city.mayor = client.character;
        city.mayor_name = client.name;
        city.rank = 0;
        city.deadline = 0;
        city.founded_at = city.ranked_at = now;
        city.faction = faction;
        if (StructureStore* store = structure_store()) {
            try {
                city = store->create_city(city);
            } catch (const std::exception& error) {
                say(std::format("settlement save error: {}", error.what()));
                city.id = next_city_id_++;
            }
        } else {
            city.id = next_city_id_++;
        }
        cities_.push_back(city);
        refresh_city_services();  // (on the map)
        say(std::format("{} declared settlement {} ({}, {}) at structure {}", client.name, city.id, city.name, faction,
                        house.id));
        if (first_time(client.character, "settlement_declared")) {
            const XpSource xp_from(*this, "civic");
            earn_profession_xp(client, "politician", settlement_declared_xp);
        }
        message = std::format("{} is declared, {}{}. Give your other houses here to villagers at their terminals; "
                              "a city hall within {:.0f} m of this house makes it an Outpost once it has {} citizens "
                              "(its villagers count). Name it here.",
                              city.name, faction == sanctuary_city ? "" : "a faction city of ", side_words(faction),
                              rules.settlement_radius, rules.citizens_for(1));
        return {};
    }
    case A::villager_house: {
        if (std::string why = villager_house_problem(client, house); !why.empty()) return why;
        const City* city = city_at(house.placement.position);
        // Who moves in: a bot of its side (a sanctuary's, any side) without a
        // home on any planet, chosen by the house (the same every time).
        std::set<std::string> housed;
        for (GameServer* g : all_servers()) {
            for (const PlacedStructure& s : g->structures_) {
                if (!s.villager.empty()) housed.insert(s.villager);
            }
        }
        std::vector<const BotProfileEntry*> pool;
        for (const BotProfileEntry& b : villager_roster()) {
            if ((city->faction == sanctuary_city || b.faction == city->faction) && !housed.contains(b.name)) {
                pool.push_back(&b);
            }
        }
        if (pool.empty()) return std::format("Every villager {} could send has a home already.", side_words(city->faction));
        const BotProfileEntry& bot = *pool[size_t(mix(house.id) % pool.size())];
        accrue(house, now);  // (its upkeep at its own rate up to now)
        house.villager = bot.name;
        say(std::format("{} gave structure {} to villager {} ({}) in {}", client.name, house.id, bot.name, bot.faction,
                        city->name));
        if (first_time(client.character, std::format("villager:{}", house.id))) {
            const XpSource xp_from(*this, "civic");
            earn_profession_xp(client, "politician",
                               int64_t(std::llround(double(city_citizen_xp) * rules.villager_citizen)));
        }
        message = std::format("{}, of {}, moves into {}. Its upkeep is {:.0f}% now, and its deed is given up: only "
                              "the Galactic Senate evicts a villager.",
                              bot.name, side_words(bot.faction), sign, rules.villager_upkeep * 100);
        return {};
    }
    case A::senate_appeal: {
        if (house.owner != client.character) return "Only its owner appeals to the Senate.";
        if (house.villager.empty()) return "Nobody lives here to evict.";
        std::vector<SenateAppeal> appeals = senate_appeals();
        if (const SenateAppeal* open = open_appeal(appeals, house.id)) {
            return open->ruling < 0 ? std::format("Your appeal #{} is before the Senate already.", open->id)
                                    : std::format("The Senate has ruled on appeal #{}: pay its {} credits here to evict.",
                                                  open->id, open->ruling);
        }
        if (const int64_t wait = appeal_wait(client, appeals); wait > 0) {
            return std::format("Your account appealed to the Senate lately: again in {}.", span_words(wait));
        }
        const std::string reason = clean_appeal_text(request.text, max_appeal_reason);
        const std::string argument = clean_appeal_text(request.note, max_appeal_argument);
        if (reason.empty() || argument.empty()) return "The Senate hears an appeal with a reason and an argument.";
        SenateAppeal a;
        for (const SenateAppeal& o : appeals) a.id = std::max(a.id, o.id);
        ++a.id;
        a.filed_at = now;
        a.account = client.account;
        a.character = client.character;
        a.name = client.name;
        a.planet = config_.planet;
        a.structure = house.id;
        a.villager = house.villager;
        if (const City* c = city_at(house.placement.position)) a.place = c->name;
        a.reason = reason;
        a.argument = argument;
        appeals.push_back(a);
        save_senate_appeals(appeals);
        say(std::format("Senate appeal #{} filed by {} (structure {}, villager {}): {}", a.id, a.name, a.structure,
                        a.villager, a.reason));
        // The Senate sits wherever a Game Master is.
        for (GameServer* g : all_servers()) {
            for (const Client& c : g->clients_) {
                if (c.gm) g->notify(c.entity, std::format("A new appeal before the Galactic Senate (#{}, {}): /appeals", a.id, a.name));
            }
        }
        message = std::format("Your appeal (#{}) is before the Galactic Senate. You'll hear its ruling here, or at your "
                              "next login.",
                              a.id);
        return {};
    }
    case A::appeal_pay: {
        if (house.owner != client.character) return "Only its owner pays the Senate's ruling.";
        std::vector<SenateAppeal> appeals = senate_appeals();
        const SenateAppeal* open = open_appeal(appeals, house.id);
        if (open == nullptr || open->ruling <= 0) return "There's no ruling to pay on this house.";
        const int64_t cost = open->ruling;
        if (request.amount != cost) return std::format("The ruling is {} credits.", cost);
        if (client.credits < cost) return std::format("The ruling is {} credits; you have {}.", cost, client.credits);
        client.credits -= cost;
        if (store_ != nullptr) {
            store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                                   int(client.loadout));
        }
        client.last_sync_tick = 0;
        const std::string villager = house.villager;
        for (SenateAppeal& a : appeals) {
            if (a.id == open->id) a.closed = true;
        }
        save_senate_appeals(appeals);
        evict_villager(house, std::format("the Senate's ruling paid, {} Cr", cost));
        message = std::format("{} credits paid: {} moves out, and {} is yours to live in or redeed again.", cost,
                              villager, sign);
        return {};
    }
    default:
        return "The terminal doesn't do that.";
    }
}

void GameServer::senate_command(Client& client, const ChatCommand& command) {
    const auto tell = [&](const std::string& line) { chat_->notice(client.name, line); };
    const bool judging = command.kind == ChatCommand::Kind::judge;
    if (!client.gm) {
        tell(std::format("No command or emote /{}. /help lists the commands.", judging ? "judge" : "appeals"));
        return;
    }
    std::vector<SenateAppeal> appeals = senate_appeals();
    std::string rest = command.text;
    rest.erase(0, rest.find_first_not_of(' '));
    std::string first = rest.substr(0, rest.find(' '));
    std::string second = first.size() < rest.size() ? rest.substr(first.size()) : std::string();
    second.erase(0, second.find_first_not_of(' '));
    second = second.substr(0, second.find(' '));
    if (!first.empty() && first[0] == '#') first.erase(0, 1);
    uint64_t id = 0;
    try {
        if (!first.empty()) id = std::stoull(first);
    } catch (const std::exception&) {
        id = 0;
    }
    SenateAppeal* found = nullptr;
    for (SenateAppeal& a : appeals) {
        if (a.id == id) found = &a;
    }
    const int64_t now = unix_now();
    if (!judging) {
        if (id != 0) {
            // One appeal in full: its reason and argument, a line at a time.
            if (found == nullptr) return tell(std::format("No appeal #{}.", id));
            tell(std::format("Appeal #{}, {} ago: {} ({}, {}{}) asks to evict {}.", found->id,
                             span_words(now - found->filed_at), found->name, found->planet,
                             found->place.empty() ? std::string("structure ") : found->place + ", structure ",
                             found->structure, found->villager));
            tell("Reason: " + found->reason);
            const std::string& text = found->argument;
            const size_t width = chat_max_length - 12;
            for (size_t at = 0; at < text.size();) {
                size_t end = std::min(text.size(), at + width);
                if (end < text.size()) {
                    const size_t space = text.rfind(' ', end);
                    if (space != std::string::npos && space > at) end = space;
                }
                tell((at == 0 ? "Argument: " : "  ") + text.substr(at, end - at));
                at = end;
                while (at < text.size() && text[at] == ' ') ++at;
            }
            tell(found->closed       ? "Closed: the villager is gone."
                 : found->ruling < 0 ? std::format("Waiting. /judge {} just (evicted, free) or /judge {} <credits>.",
                                                   found->id, found->id)
                                     : std::format("Ruled by {}: {} credits, not yet paid.", found->judge, found->ruling));
            return;
        }
        int open = 0;
        for (const SenateAppeal& a : appeals) {
            if (a.closed) continue;
            ++open;
            tell(std::format("#{} {} ({}{}): evict {}, filed {} ago; {}", a.id, a.name, a.planet,
                             a.place.empty() ? "" : ", " + a.place, a.villager, span_words(now - a.filed_at),
                             a.ruling < 0 ? std::string("waiting") : std::format("ruled {} Cr", a.ruling)));
        }
        tell(open == 0 ? "No appeals before the Galactic Senate." : "/appeals <id> reads one; /judge <id> just|<credits> rules.");
        return;
    }
    // /judge <id> just|<credits>
    if (found == nullptr) return tell(id == 0 ? "/judge <id> just|<credits>." : std::format("No appeal #{}.", id));
    if (found->closed) return tell(std::format("Appeal #{} is closed.", found->id));
    int64_t cost = -1;
    if (second == "just" || second == "free") {
        cost = 0;
    } else {
        try {
            size_t used = 0;
            cost = std::stoll(second, &used);
            if (used != second.size()) cost = -1;
        } catch (const std::exception&) {
            cost = -1;
        }
    }
    if (cost < 0) return tell(std::format("/judge {} just (evicted, free) or /judge {} <credits>.", found->id, found->id));
    found->ruling = cost;
    found->ruled_at = now;
    found->judge = client.name;
    // Just: evicted now, wherever the house stands.
    std::string outcome;
    if (cost == 0) {
        found->closed = true;
        bool done = false;
        for (GameServer* g : all_servers()) {
            if (PlacedStructure* house = g->find_structure(found->structure)) {
                g->evict_villager(*house, std::format("the Senate's ruling on appeal #{}: just", found->id));
                done = true;
            }
        }
        outcome = std::format("The Galactic Senate found your appeal (#{}) just: {} has moved out, free.", found->id,
                              found->villager);
        if (!done) outcome += " (The house no longer stands.)";
    } else {
        outcome = std::format("The Galactic Senate ruled on your appeal (#{}): evicting {} costs {} credits. Pay it at "
                              "the house's terminal.",
                              found->id, found->villager, cost);
    }
    const SenateAppeal ruled = *found;
    save_senate_appeals(appeals);
    say(std::format("{} ruled Senate appeal #{}: {}", client.name, ruled.id,
                    cost == 0 ? std::string("just") : std::format("{} Cr", cost)));
    if (online_anywhere(ruled.character)) {
        tell_character(ruled.character, outcome);
    } else {
        add_city_notice(ruled.character, outcome);
    }
    tell(std::format("Appeal #{} ruled: {}.", ruled.id, cost == 0 ? "just, evicted" : std::format("{} credits", cost)));
}

} // namespace swbfo::core
