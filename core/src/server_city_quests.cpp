// Player-made city quests (docs/HOUSING.md, H12): the galaxy's board, a City
// Quest Terminal's requests (the city's quests, writing one, taking one,
// handing in), a quest done, and the minute's sweep.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/city_quests.h"
#include "swbfo/core/name_rules.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double terminal_reach = 4.0;  // as a vendor's
constexpr int64_t day_seconds = 86400;
// Mission experience for a city quest done, in u at the doer's level
// (level_unit_xp: a level-appropriate kill), for their first
// city_quests_xp_daily a day: about a twelve-kill mission's bonus.
constexpr int64_t city_quest_xp_units = 3;

bool has_id(const std::vector<uint64_t>& ids, uint64_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

std::string plural(int n, std::string_view one) { return std::format("{} {}{}", n, one, n == 1 ? "" : "s"); }

} // namespace

// --- The board ---

std::vector<CityQuest>& GameServer::city_quest_board() {
    GameServer& home = bazaar_home();
    if (&home != this) return home.city_quest_board();
    if (city_quests_loaded_) return city_quests_;
    city_quests_loaded_ = true;
    if (store_ != nullptr) {
        try {
            city_quests_ = parse_city_quests(store_->get_extra(0, "city_quests"));
        } catch (const std::exception& error) {
            say(std::format("city quests load error: {}", error.what()));
        }
    }
    for (const CityQuest& q : city_quests_) {
        next_city_quest_ = std::max(next_city_quest_, q.id + 1);
        city_quest_defs_.emplace(q.id, city_quest_def(q));
    }
    if (store_ != nullptr) {
        // (Numbers never reused: a journal's old one mustn't name a new quest.)
        const auto saved = uint64_t(std::max<int64_t>(0, std::atoll(store_->get_extra(0, "city_quest_next").c_str())));
        next_city_quest_ = std::max(next_city_quest_, saved);
    }
    return city_quests_;
}

void GameServer::save_city_quest_board() {
    GameServer& home = bazaar_home();
    if (&home != this) return home.save_city_quest_board();
    if (store_ == nullptr) return;
    try {
        store_->set_extra(0, "city_quests", city_quests_text(city_quests_));
        store_->set_extra(0, "city_quest_next", std::to_string(next_city_quest_));
    } catch (const std::exception& error) {
        say(std::format("city quests save error: {}", error.what()));
    }
}

const QuestDef* GameServer::city_quest_lookup(std::string_view id) {
    GameServer& home = bazaar_home();
    if (&home != this) return home.city_quest_lookup(id);
    city_quest_board();
    const auto it = city_quest_defs_.find(city_quest_number(id));
    return it == city_quest_defs_.end() ? nullptr : &it->second;
}

int GameServer::city_quests_xp_paid_today(uint64_t character) const {
    if (store_ == nullptr || character == 0) return 0;
    const std::string saved = store_->get_extra(character, "city_quest_xp");  // "<day>|<count>"
    const size_t bar = saved.find('|');
    if (bar == std::string::npos) return 0;
    if (std::atoll(saved.substr(0, bar).c_str()) != unix_now() / day_seconds) return 0;
    return std::max(0, std::atoi(saved.substr(bar + 1).c_str()));
}

// --- Paying, closing, sweeping ---

void GameServer::pay_anywhere(uint64_t character, int64_t credits, std::vector<ItemInstance> items, const std::string& why) {
    if (character == 0 || (credits <= 0 && items.empty())) return;
    for (GameServer* g : all_servers()) {
        for (Client& c : g->clients_) {
            if (c.bot || c.character != character || g->store_ == nullptr) continue;
            c.credits += std::max<int64_t>(0, credits);
            g->save_economy(c);
            for (ItemInstance& item : items) {
                item.id = 0;
                item.owner_id = character;
                try {
                    c.items.push_back(g->store_->grant_item(item));
                } catch (const std::exception& error) {
                    say(std::format("city quest item for {} couldn't be given: {}", c.name, error.what()));
                }
            }
            ++c.inventory_rev;
            c.last_sync_tick = 0;
            if (!why.empty()) g->notify(c.entity, why);
            return;
        }
    }
    // Away: the items into their inventory, the credits and the word at their next login.
    if (store_ == nullptr) return;
    try {
        for (ItemInstance& item : items) {
            item.id = 0;
            item.owner_id = character;
            store_->grant_item(item);
        }
        if (credits > 0) {
            const int64_t owed = std::atoll(store_->get_extra(character, "city_quest_refund").c_str());
            store_->set_extra(character, "city_quest_refund", std::to_string(owed + credits));
        }
    } catch (const std::exception& error) {
        say(std::format("city quest payment to character {} failed: {}", character, error.what()));
    }
    if (!why.empty()) add_city_notice(character, why);
}

void GameServer::close_city_quest(uint64_t number, const std::string& why) {
    GameServer& home = bazaar_home();
    if (&home != this) return home.close_city_quest(number, why);
    std::vector<CityQuest>& board = city_quest_board();
    const auto it = std::find_if(board.begin(), board.end(), [&](const CityQuest& q) { return q.id == number; });
    if (it == board.end()) return;
    const CityQuest q = *it;
    board.erase(it);
    if (auto node = city_quest_defs_.extract(number)) retired_city_quest_defs_.insert(std::move(node));
    save_city_quest_board();
    // What's left of its escrow back to its author.
    const int64_t credits = q.credits * std::max(0, q.times);
    if (credits > 0 || !q.items.empty()) {
        std::string back;
        if (credits > 0) back = std::format("{} credits", credits);
        if (!q.items.empty()) back += (back.empty() ? "" : " and ") + plural(int(q.items.size()), "item");
        pay_anywhere(q.author, credits, q.items, std::format("Your city quest \"{}\" {}: {} back to you.", q.title, why, back));
    } else if (!why.empty()) {
        if (online_anywhere(q.author)) {
            tell_character(q.author, std::format("Your city quest \"{}\" {}.", q.title, why));
        } else {
            add_city_notice(q.author, std::format("Your city quest \"{}\" {}.", q.title, why));
        }
    }
    // Out of the journals of those who had it (those away: at their next login).
    const std::string id = city_quest_id(number);
    for (GameServer* g : all_servers()) {
        for (Client& c : g->clients_) {
            const auto before = c.quests.size();
            std::erase_if(c.quests, [&](const QuestProgress& p) { return p.id == id; });
            if (c.quests.size() == before) continue;
            ++c.quest_rev;
            c.quest_sync_tick = 0;
            g->save_journal(c);
            g->notify(c.entity, std::format("The city quest \"{}\" was taken down.", q.title));
        }
    }
    say(std::format("city quest {} ({}) closed: {}", number, q.title, why));
}

void GameServer::sweep_city_quests(int64_t now) {
    if (&bazaar_home() != this || store_ == nullptr) return;
    if (now - city_quests_swept_ < 60) return;
    city_quests_swept_ = now;
    retired_city_quest_defs_.clear();
    std::vector<std::pair<uint64_t, std::string>> closing;
    for (const CityQuest& q : city_quest_board()) {
        bool city_stands = false;
        for (GameServer* g : all_servers()) {
            city_stands = city_stands || std::any_of(g->cities_.begin(), g->cities_.end(),
                                                     [&](const City& c) { return c.id == q.city; });
        }
        if (!city_stands) {
            closing.emplace_back(q.id, "was taken down: its city is gone");
        } else if (now - q.posted_at >= int64_t(city_quest_days) * day_seconds) {
            closing.emplace_back(q.id, std::format("was taken down after {} days", city_quest_days));
        } else if (q.times <= 0 && q.takers.empty()) {
            closing.emplace_back(q.id, "");  // (done every time: its author was told each)
        }
    }
    for (const auto& [id, why] : closing) close_city_quest(id, why);
}

void GameServer::release_city_quest(uint64_t character, std::string_view quest_id) {
    const uint64_t number = city_quest_number(quest_id);
    if (number == 0 || character == 0) return;
    for (CityQuest& q : city_quest_board()) {
        if (q.id != number) continue;
        if (std::erase(q.takers, character) > 0) save_city_quest_board();
        return;
    }
}

void GameServer::tidy_city_quests(Client& client) {
    if (quest_book_ == nullptr) return;
    const auto before = client.quests.size();
    std::erase_if(client.quests, [&](const QuestProgress& p) {
        return city_quest_number(p.id) != 0 && quest_book_->find(p.id) == nullptr;
    });
    if (client.quests.size() != before) {
        ++client.quest_rev;
        client.quest_sync_tick = 0;
        save_journal(client);
    }
}

// --- A quest done ---

void GameServer::finish_city_quest(Client& client, const QuestDef& def, std::vector<std::string>& notes) {
    const uint64_t number = city_quest_number(def.id);
    std::erase_if(client.quests, [&](const QuestProgress& p) { return p.id == def.id; });
    std::vector<CityQuest>& board = city_quest_board();
    const auto it = std::find_if(board.begin(), board.end(), [&](const CityQuest& q) { return q.id == number; });
    if (it == board.end() || has_id(it->finished, client.character)) {
        notes.push_back("City quest complete: " + def.title + " (it was taken down: nothing to pay)");
        return;
    }
    CityQuest& q = *it;
    std::erase(q.takers, client.character);
    q.finished.push_back(client.character);
    q.times = std::max(0, q.times - 1);
    // Its escrow: the credits, and the next item.
    client.credits += q.credits;
    std::string paid = q.credits > 0 ? std::format("+{} Cr", q.credits) : "";
    if (!q.items.empty()) {
        ItemInstance item = q.items.front();
        q.items.erase(q.items.begin());
        item.id = 0;
        item.owner_id = client.character;
        if (store_ != nullptr && client.character != 0) {
            try {
                client.items.push_back(store_->grant_item(item));
                ++client.inventory_rev;
                client.last_sync_tick = 0;
            } catch (const std::exception& error) {
                say(std::format("city quest {} item for {} failed: {}", number, client.name, error.what()));
            }
        }
        const ItemDef* idef = config_.catalog ? config_.catalog->find(item.def_id) : nullptr;
        paid += (paid.empty() ? "" : ", ") + (!item.custom_name.empty() ? item.custom_name
                                              : idef != nullptr         ? idef->display_name
                                                                        : item.def_id);
    }
    // Experience, for the first few a day.
    const int level = combat_level_of(client);
    if (const int today = city_quests_xp_paid_today(client.character); today < city_quests_xp_daily) {
        const XpSource xp_from(*this, "quest");
        const int64_t xp = route_xp(client, level_unit_xp(level) * city_quest_xp_units, false, level);
        if (xp > 0) paid += std::format("{}+{} XP", paid.empty() ? "" : ", ", xp);
        if (store_ != nullptr && client.character != 0) {
            store_->set_extra(client.character, "city_quest_xp", std::format("{}|{}", unix_now() / day_seconds, today + 1));
        }
    }
    save_economy(client);
    // Standing with the city.
    earn_reputation(client, city_reputation_key(q.city), q.city_name, quest_town_reputation(level, true), true);
    paid += std::format("{}+{} {}", paid.empty() ? "" : ", ", quest_town_reputation(level, true), q.city_name);
    notes.push_back("City quest complete: " + q.title + (paid.empty() ? "" : " (" + paid + ")"));
    say(std::format("{} completed city quest {} ({})", client.name, number, q.title));
    // Its author told, and a fifth of a citizen's experience to a Politician.
    const std::string told = std::format("{} finished your city quest \"{}\" ({} left).", client.name, q.title,
                                         q.times > 0 ? plural(q.times, "time") : "none");
    if (online_anywhere(q.author)) {
        tell_character(q.author, told);
    } else {
        add_city_notice(q.author, told);
    }
    {
        const XpSource xp_from(*this, "politician");
        earn_xp_anywhere(q.author, "politician", city_citizen_xp / 5);
    }
    save_city_quest_board();
}

// --- The terminal ---

void GameServer::handle_city_quest_request(Client& client, const net::CityQuestRequest& request) {
    using R = net::CityQuestRequest;
    if (client.city_quest_reply && client.city_quest_reply->serial == request.serial && request.serial != 0 &&
        request.action != R::open) {
        link_.send(client.endpoint, net::encode(*client.city_quest_reply));  // (our reply was lost)
        return;
    }
    net::CityQuestSync reply;
    reply.serial = request.serial;
    reply.structure = request.structure;
    reply.piece = request.piece;
    const City* city = nullptr;
    Vec3 terminal_at;
    const auto item_name = [&](const std::string& def_id) {
        const ItemDef* def = config_.catalog ? config_.catalog->find(def_id) : nullptr;
        return def ? def->display_name : def_id;
    };
    const auto is_citizen = [&](const City& c) {
        if (client.character == 0) return false;
        if (c.mayor == client.character) return true;
        const auto list = city_citizen_list(c);
        return std::any_of(list.begin(), list.end(), [&](const auto& p) { return p.first == client.character; });
    };
    const auto answer = [&](bool ok, const std::string& message) {
        reply.ok = ok;
        reply.message = message;
        if (city != nullptr) {
            std::vector<CityQuest>& board = city_quest_board();
            reply.city = city->name;
            const auto rep = client.reputation.find(city_reputation_key(city->id));
            reply.standing = int32_t(rep == client.reputation.end() ? 0 : std::clamp<int64_t>(rep->second, -2000000000, 2000000000));
            reply.citizen = is_citizen(*city);
            const int mine = int(std::count_if(board.begin(), board.end(), [&](const CityQuest& q) { return q.author == client.character; }));
            const int here = int(std::count_if(board.begin(), board.end(), [&](const CityQuest& q) { return q.city == city->id; }));
            reply.mine_posted = uint8_t(std::min(mine, 255));
            reply.mine_limit = uint8_t(city_quests_per_author);
            reply.city_posted = uint8_t(std::min(here, 255));
            reply.city_limit = uint8_t(std::min(255, city_quests_per_rank * std::max(1, city->rank)));
            reply.xp_left = uint8_t(std::max(0, city_quests_xp_daily - city_quests_xp_paid_today(client.character)));
            for (auto q = board.rbegin(); q != board.rend(); ++q) {  // (the newest first)
                if (q->city != city->id || reply.quests.size() >= net::max_city_quest_list) continue;
                net::CityQuestSync::Entry e;
                e.id = q->id;
                e.title = q->title;
                e.text = q->text;
                e.author = q->author_name;
                e.credits = q->credits;
                e.items = q->items;
                e.times = uint8_t(std::clamp(q->times, 0, 255));
                e.open = uint8_t(std::clamp(city_quest_open(*q), 0, 255));
                e.tier = uint8_t(q->tier);
                e.expires = q->posted_at + int64_t(city_quest_days) * day_seconds;
                e.mine = q->author == client.character;
                e.taken = has_id(q->takers, client.character);
                e.done = has_id(q->finished, client.character);
                for (const CityQuestStep& s : q->steps) {
                    net::CityQuestStepWire w;
                    w.kind = uint8_t(s.kind);
                    w.target = s.target;
                    w.label = s.label;
                    w.count = uint16_t(std::clamp(s.count, 1, 65535));
                    w.has_where = s.where.has_value();
                    if (s.where) w.where = *s.where;
                    w.radius = float(s.radius);
                    e.steps.push_back(std::move(w));
                }
                reply.quests.push_back(std::move(e));
            }
            if (reply.citizen) {
                reply.creatures = city_quest_creatures_;
                for (const auto& [house, name] : city_villagers(*city)) {
                    const PlacedStructure* s = find_structure(house);
                    if (s == nullptr || !config_.structures) continue;
                    net::CityQuestSync::Choice v;
                    v.id = name;
                    v.name = name;
                    v.where = civic_spot(config_.structures->types()[size_t(s->type)], *s).first;
                    reply.villagers.push_back(std::move(v));
                }
            }
        }
        client.city_quest_reply = reply;
        link_.send(client.endpoint, net::encode(reply));
    };
    if (!config_.structures || store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        return answer(false, "City quests need a saved character.");
    }
    if (client.life != Life::alive) return answer(false, "Not while you're down.");
    // The terminal: a City Quest Terminal in a structure here, in reach, in a city.
    const auto sit = std::find_if(structures_.begin(), structures_.end(),
                                  [&](const PlacedStructure& s) { return s.id == request.structure; });
    if (sit == structures_.end()) return answer(false, "That structure isn't here.");
    const PlacedStructure& s = *sit;
    const auto dit = decor_.find(s.id);
    const StructureItem* piece = nullptr;
    if (dit != decor_.end()) {
        for (const StructureItem& i : dit->second.items) {
            const ItemDef* def = i.id == request.piece ? config_.catalog->find(i.item.def_id) : nullptr;
            if (def != nullptr && def->decor_terminal == "city_quests") piece = &i;
        }
    }
    if (piece == nullptr) return answer(false, "That isn't here.");
    terminal_at = place_point(s.placement, piece->position);
    const Vec3 d = client.state.position - terminal_at;
    if (std::hypot(d.x, d.z) > terminal_reach || std::abs(d.y) > 3) return answer(false, "Stand by it to use it.");
    if (std::find(s.bans.begin(), s.bans.end(), client.name) != s.bans.end()) return answer(false, "You're banned from here.");
    city = city_at(s.placement.position);
    if (city == nullptr) return answer(false, "This terminal stands in no city: it has no quests.");
    if (city_banning(terminal_at, client.character, client.name) != nullptr) {
        return answer(false, std::format("{} has banned you from its services.", city->name));
    }
    if (quest_book_ == nullptr) return answer(false, "There are no quests on this planet.");
    std::vector<CityQuest>& board = city_quest_board();
    const auto quest_here = [&](uint64_t id) -> CityQuest* {
        for (CityQuest& q : board) {
            if (q.id == id && q.city == city->id) return &q;
        }
        return nullptr;
    };

    switch (request.action) {
    case R::open: return answer(true, "");

    case R::post: {
        if (!is_citizen(*city)) return answer(false, std::format("Only {}'s citizens write its quests.", city->name));
        const int mine = int(std::count_if(board.begin(), board.end(), [&](const CityQuest& q) { return q.author == client.character; }));
        if (mine >= city_quests_per_author) {
            return answer(false, std::format("You have {} quests up, the most anyone may.", mine));
        }
        const int here = int(std::count_if(board.begin(), board.end(), [&](const CityQuest& q) { return q.city == city->id; }));
        const int city_limit = city_quests_per_rank * std::max(1, city->rank);
        if (here >= city_limit) return answer(false, std::format("{} has {} quests up, as many as its rank allows.", city->name, here));
        CityQuest q;
        q.city = city->id;
        q.planet = quest_book_->planet();  // (as its steps are checked: QuestBook::here)
        q.city_name = city->name;
        q.author = client.character;
        q.author_name = client.name;
        q.terminal = terminal_at;
        q.title = clean_appeal_text(request.title, city_quest_title_max + 1);
        q.text = clean_appeal_text(request.text, city_quest_text_max + 1);
        q.credits = request.credits;
        q.times = request.times;
        q.tier = request.tier;
        for (const net::CityQuestStepWire& w : request.steps) {
            if (w.kind >= city_quest_step_kinds) return answer(false, "That isn't a quest step.");
            CityQuestStep st;
            st.kind = CityQuestStepKind(w.kind);
            st.count = w.count;
            switch (st.kind) {
            case CityQuestStepKind::bring:
            case CityQuestStepKind::craft: {
                const ItemDef* def = config_.catalog->find(w.target);
                // (Brought to its author: a trade.)
                if (def == nullptr || item_no_trade(*def)) return answer(false, "Choose an item players can trade.");
                st.target = def->id;
                st.label = def->display_name;
                break;
            }
            case CityQuestStepKind::kill: {
                const auto c = std::find_if(city_quest_creatures_.begin(), city_quest_creatures_.end(),
                                            [&](const net::CityQuestSync::Choice& x) { return x.id == w.target; });
                if (c == city_quest_creatures_.end()) return answer(false, "Choose a creature that lives on this planet.");
                st.target = c->id;
                st.label = c->name;
                if (w.has_where) {
                    st.where = Vec3{w.where.x, 0, w.where.z};
                    st.radius = city_quest_kill_area;
                }
                break;
            }
            case CityQuestStepKind::go_to:
                if (w.has_where && std::isfinite(w.where.x) && std::isfinite(w.where.z)) st.where = Vec3{w.where.x, 0, w.where.z};
                st.radius = std::isfinite(w.radius) ? double(w.radius) : 0;
                st.label = clean_appeal_text(w.label, 40);
                if (offensive_text(st.label)) return answer(false, "That isn't allowed: quests can't be offensive.");
                break;
            case CityQuestStepKind::visit: {
                bool found = false;
                for (const auto& [house, name] : city_villagers(*city)) {
                    const PlacedStructure* home = find_structure(house);
                    if (name != w.target || home == nullptr) continue;
                    st.target = name;
                    st.label = name;
                    st.where = civic_spot(config_.structures->types()[size_t(home->type)], *home).first;
                    found = true;
                    break;
                }
                if (!found) return answer(false, std::format("Choose one of {}'s villagers.", city->name));
                break;
            }
            }
            q.steps.push_back(std::move(st));
        }
        // The items escrowed: theirs, not worn.
        std::vector<ItemInstance> escrow;
        for (const uint64_t id : request.items) {
            const auto it = std::find_if(client.items.begin(), client.items.end(), [&](const ItemInstance& i) { return i.id == id; });
            if (it == client.items.end()) return answer(false, "You don't have that item.");
            if (std::count(request.items.begin(), request.items.end(), id) > 1) return answer(false, "Each item goes in once.");
            if (item_equipped_in_loadouts(client.char_loadouts, id)) {
                return answer(false, std::format("Take {} out of your loadouts first.", item_name(it->def_id)));
            }
            const ItemDef* def = config_.catalog->find(it->def_id);
            if (def == nullptr || item_no_trade(*def) || it->def_id == rescue_beacon_item) {
                return answer(false, std::format("{} can't be a reward.", item_name(it->def_id)));
            }
            escrow.push_back(*it);
        }
        q.items = escrow;
        if (std::string why = city_quest_problem(q); !why.empty()) return answer(false, why);
        if (q.credits == 0 && q.items.empty()) return answer(false, "A quest pays something: credits, an item, or both.");
        const int64_t cost = q.credits * q.times;
        if (client.credits < cost) return answer(false, std::format("Its reward is {} credits in all: you have {}.", cost, client.credits));
        // Escrowed: the credits, and the items out of the inventory.
        for (const ItemInstance& item : escrow) {
            if (!store_->remove_item(item.id)) return answer(false, "That item couldn't be put in.");
            std::erase_if(client.items, [&](const ItemInstance& i) { return i.id == item.id; });
        }
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        client.credits -= cost;
        save_economy(client);
        GameServer& home = bazaar_home();
        q.id = home.next_city_quest_++;
        q.posted_at = unix_now();
        board.push_back(q);
        home.city_quest_defs_.emplace(q.id, city_quest_def(q));
        save_city_quest_board();
        say(std::format("{} posted city quest {} ({}) in {}", client.name, q.id, q.title, city->name));
        return answer(true, std::format("\"{}\" is up in {} for {} days.", q.title, city->name, city_quest_days));
    }

    case R::withdraw: {
        CityQuest* q = quest_here(request.quest);
        if (q == nullptr) return answer(false, "That quest isn't up here.");
        // (A Game Master takes down any: docs/GM.md.)
        if (q->author != client.character && !client.gm) return answer(false, "Only its author takes a quest down.");
        const std::string title = q->title;
        close_city_quest(q->id, "was taken down");
        return answer(true, std::format("\"{}\" is taken down.", title));
    }

    case R::accept: {
        CityQuest* q = quest_here(request.quest);
        if (q == nullptr) return answer(false, "That quest isn't up here.");
        if (q->author == client.character) return answer(false, "That's your own quest.");
        if (has_id(q->finished, client.character)) return answer(false, "You've done that quest: each does it once.");
        if (has_id(q->takers, client.character)) return answer(false, "You have that quest.");
        if (city_quest_open(*q) <= 0) return answer(false, "Others have taken every time it's paid: look again later.");
        const auto rep = client.reputation.find(city_reputation_key(city->id));
        const RepTier tier = reputation_tier(rep == client.reputation.end() ? 0 : rep->second);
        if (int(tier) < q->tier) {
            return answer(false, std::format("It asks for {} standing with {}: you're {}.", reputation_tier_name(RepTier(q->tier)),
                                             city->name, reputation_tier_name(tier)));
        }
        if (std::any_of(client.quests.begin(), client.quests.end(),
                        [](const QuestProgress& p) { return !p.done && city_quest_number(p.id) != 0; })) {
            return answer(false, "You have a city quest already: one at a time.");
        }
        const QuestDef* def = city_quest_lookup(city_quest_id(q->id));
        if (def == nullptr) return answer(false, "That quest isn't up here.");
        if (!quest_book_->can_accept(*def, client.quests, &client.reputation)) return answer(false, "Your journal is full.");
        q->takers.push_back(client.character);
        save_city_quest_board();
        const std::string title = q->title;
        apply_quests(client, quest_book_->accept(client.quests, *def));
        return answer(true, std::format("You've taken \"{}\".", title));
    }

    case R::hand_in: {
        // Each of this city's quests that waits on its items here: handed to its author.
        const auto held = [&](const std::string& item) { return held_count(client, item); };
        int handed = 0;
        std::vector<std::string> ids;
        for (const QuestProgress& p : client.quests) {
            if (!p.done && city_quest_number(p.id) != 0) ids.push_back(p.id);
        }
        for (const std::string& id : ids) {
            const uint64_t number = city_quest_number(id);
            const CityQuest* q = quest_here(number);
            if (q == nullptr) continue;
            const uint64_t author = q->author;
            const std::string title = q->title;
            QuestEffects effects = quest_book_->on_talk(client.quests, city_quest_terminal_name(number), held);
            std::vector<ItemInstance> moved;
            for (const auto& [item, count] : effects.take) {
                std::vector<ItemInstance> taken = take_items(client, item, count);
                effects.notes.push_back({id, count > 1 ? std::format("Handed over {} x{}", item_name(item), count)
                                                       : "Handed over " + item_name(item)});
                moved.insert(moved.end(), taken.begin(), taken.end());
                ++handed;
            }
            effects.take.clear();
            if (!moved.empty()) {
                pay_anywhere(author, 0, std::move(moved),
                             std::format("{} brought what your city quest \"{}\" asked for: it's in your inventory.",
                                         client.name, title));
            }
            apply_quests(client, std::move(effects));
        }
        return answer(handed > 0, handed > 0 ? "Handed over." : "None of your city quests here waits on what you carry.");
    }
    }
    return answer(false, "");
}

} // namespace swbfo::core
