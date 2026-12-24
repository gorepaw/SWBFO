// Sabacc at the casinos' tables (sabacc.h, docs/SABACC.md): a "gambling"
// service named "Sabacc Table". At one, a player saves a side deck of 10
// cards they own, then plays another player waiting there, or the house
// (which plays a copy of their own deck), for a stake; or a practice hand,
// the tutorial's, for nothing. The server runs the match and the house's
// moves; each player sees it through their SabaccSync.
#include <algorithm>
#include <cmath>
#include <format>
#include <map>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr const char* house_name = "The House";

std::vector<std::string> split_ids(const std::string& text) {
    std::vector<std::string> out;
    std::string id;
    for (const char c : text + ",") {
        if (c == ',') {
            while (!id.empty() && id.back() == ' ') id.pop_back();
            if (!id.empty()) out.push_back(id);
            id.clear();
        } else if (c != ' ' || !id.empty()) {
            id += c;
        }
    }
    return out;
}

std::string join_ids(const std::vector<std::string>& ids) {
    std::string out;
    for (const std::string& id : ids) out += (out.empty() ? "" : ",") + id;
    return out;
}

net::SabaccCardState card_state(const SabaccCard& card, int counted, bool from_hand) {
    return {uint8_t(card.type), int8_t(card.value), int8_t(counted), from_hand, card.grade, card.emblems};
}

// A side deck's entry for one particular card (one with emblem slots): "#"
// and its item id. Others are card ids: any copy of that card.
constexpr char deck_item_mark = '#';

std::optional<uint64_t> deck_item_id(const std::string& entry) {
    if (entry.size() < 2 || entry[0] != deck_item_mark) return std::nullopt;
    uint64_t id = 0;
    for (size_t i = 1; i < entry.size(); ++i) {
        if (entry[i] < '0' || entry[i] > '9') return std::nullopt;
        id = id * 10 + uint64_t(entry[i] - '0');
    }
    return id;
}

// The cards a side deck's entries stand for, in order: an "#<item id>" that
// one, a card id a copy of it the deck doesn't name, those without emblem
// slots first (so a plain entry never takes a card that carries emblems). A
// stack covers as many entries as its quantity. Empty where an entry has no
// card to stand for.
std::vector<const ItemInstance*> resolve_deck(const std::vector<std::string>& deck,
                                              const std::vector<ItemInstance>& items, const ItemCatalog& catalog) {
    std::vector<const ItemInstance*> out(deck.size(), nullptr);
    std::map<const ItemInstance*, int> used;
    const auto taken = [&](const ItemInstance* inst) {
        const auto it = used.find(inst);
        return it != used.end() && it->second >= std::max(1, inst->quantity);
    };
    const auto is_card = [&](const ItemInstance& inst) {
        const ItemDef* def = catalog.find(inst.def_id);
        return def != nullptr && def->kind == ItemKind::sabacc_card;
    };
    for (size_t i = 0; i < deck.size(); ++i) {
        const auto id = deck_item_id(deck[i]);
        if (!id) continue;
        for (const ItemInstance& inst : items) {
            if (inst.id == *id && is_card(inst) && !taken(&inst)) {
                out[i] = &inst;
                ++used[&inst];
                break;
            }
        }
    }
    for (size_t i = 0; i < deck.size(); ++i) {
        if (deck_item_id(deck[i])) continue;
        const ItemInstance* best = nullptr;
        for (const ItemInstance& inst : items) {
            if (inst.def_id != deck[i] || !is_card(inst) || taken(&inst)) continue;
            if (best == nullptr || item_sockets(inst) < item_sockets(*best)) best = &inst;
        }
        if (best != nullptr) {
            out[i] = best;
            ++used[best];
        }
    }
    return out;
}

// The emblems on a card (their item ids, slot order): only what's an emblem.
std::vector<std::string> card_emblems(const ItemInstance& inst, const ItemCatalog& catalog) {
    std::vector<std::string> out;
    for (const std::string& id : item_modules(inst)) {
        const ItemDef* def = catalog.find(id);
        if (def != nullptr && def->kind == ItemKind::sabacc_emblem) out.push_back(id);
    }
    return out;
}

bool is_stake(int64_t credits) {
    return std::find(sabacc_stakes.begin(), sabacc_stakes.end(), credits) != sabacc_stakes.end();
}

} // namespace

void GameServer::handle_sabacc_request(Client& client, const net::ServiceRequest& req) {
    // The table in reach: a "gambling" service that's a Sabacc table.
    const auto table_near = [&](const Client& c) -> const net::Vendor* {
        for (const net::Vendor& v : vendors_) {
            if (v.kind != "gambling" || v.name.find("Sabacc") == std::string::npos) continue;
            if (barred_from(c, v)) continue;  // (a city's ban, H8d)
            const Vec3 d = c.state.position - v.position;
            if (std::hypot(d.x, d.z) <= v.radius + 1.5) return &v;
        }
        return nullptr;
    };
    const auto changed = [&](Client& c) {
        ++c.sabacc_rev;
        c.sabacc_sync_tick = 0;
    };
    // Everyone at a table: who's waiting there changed.
    const auto table_changed = [&](const std::string& table) {
        for (Client& c : clients_) {
            if (!table.empty() && c.sabacc_table == table) changed(c);
        }
    };
    const auto tell = [&](Client& c, std::string note) {
        c.sabacc_note = std::move(note);
        changed(c);
    };
    if (!client.sabacc_deck_loaded) {
        client.sabacc_deck_loaded = true;
        client.sabacc_deck = split_ids(store_->get_extra(client.character, "sabacc_deck"));
    }
    // The cards of a player's saved side deck, if they're a full deck they own
    // (else why not).
    const auto deck_of = [&](const Client& c, std::string& why) -> std::optional<std::vector<SabaccCard>> {
        if (c.sabacc_deck.size() != size_t(sabacc_side_deck_size)) {
            why = std::format("A side deck needs {} cards (you have {}).", sabacc_side_deck_size, c.sabacc_deck.size());
            return std::nullopt;
        }
        if (config_.catalog == nullptr) return std::nullopt;
        const std::vector<const ItemInstance*> held = resolve_deck(c.sabacc_deck, c.items, *config_.catalog);
        std::vector<SabaccCard> cards;
        for (const ItemInstance* inst : held) {
            const ItemDef* def = inst ? config_.catalog->find(inst->def_id) : nullptr;
            const auto card = def ? sabacc_card_from_spec(def->sabacc_card) : std::nullopt;
            if (!card) {
                why = "You no longer have every card in your side deck.";
                return std::nullopt;
            }
            cards.push_back(*card);
            cards.back().grade = uint8_t(def->grade.value_or(ItemGrade::flawed));
            cards.back().emblems = card_emblems(*inst, *config_.catalog);
        }
        return cards;
    };
    SabaccGame* game = nullptr;
    for (SabaccGame& g : sabacc_games_) {
        if (g.id == client.sabacc_game) game = &g;
    }
    const int seat = game && game->seats[1] == client.entity ? 1 : 0;
    const auto start = [&](std::array<Client*, 2> players, std::array<std::vector<SabaccCard>, 2> decks,
                           int64_t stake, bool practice) {
        SabaccGame g;
        g.id = next_sabacc_game_++;
        g.table = client.sabacc_table;
        for (size_t i = 0; i < 2; ++i) {
            g.seats[i] = players[i] ? players[i]->entity : 0;
            g.names[i] = players[i] ? players[i]->name : house_name;
        }
        g.stake = stake;
        g.practice = practice;
        // (A practice hand: one set, the player first.)
        g.match.emplace(decks[0], decks[1], std::uniform_int_distribution<uint64_t>()(slot_rng_),
                        practice ? 1 : sabacc_sets_to_win, practice ? 0 : -1);
        g.turn_since = now_;
        g.act_at = now_ + sabacc_house_pace;
        for (Client* p : players) {
            if (p == nullptr) continue;
            if (stake > 0) {
                p->credits -= stake;
                save_economy(*p);
            }
            p->sabacc_seek = 0;
            p->sabacc_game = g.id;
            p->sabacc_note.clear();
            changed(*p);
        }
        say(std::format("{} sat down to Sabacc with {} at {} ({} Cr)", g.names[0], g.names[1], g.table, stake));
        sabacc_games_.push_back(std::move(g));
        table_changed(client.sabacc_table);
    };

    switch (req.action) {
    case net::ServiceRequest::sabacc_open: {
        const net::Vendor* table = table_near(client);
        if (table == nullptr) {
            notify(client.entity, "Stand at a Sabacc table to play.");
            return;
        }
        client.sabacc_table = table->name;
        tell(client, "");
        return;
    }
    case net::ServiceRequest::sabacc_deck: {
        std::vector<std::string> ids = split_ids(req.id);
        if (ids.size() > size_t(sabacc_side_deck_size)) {
            tell(client, std::format("A side deck holds {} cards.", sabacc_side_deck_size));
            return;
        }
        // (Cards by id, or a particular card by "#<item id>": one with emblem slots.)
        const std::vector<const ItemInstance*> held =
            config_.catalog ? resolve_deck(ids, client.items, *config_.catalog) : std::vector<const ItemInstance*>{};
        if (held.size() != ids.size() || std::find(held.begin(), held.end(), nullptr) != held.end()) {
            tell(client, "You can only put cards you own in your side deck.");
            return;
        }
        client.sabacc_deck = std::move(ids);
        store_->set_extra(client.character, "sabacc_deck", join_ids(client.sabacc_deck));
        tell(client, std::format("Side deck saved ({} of {}).", client.sabacc_deck.size(), sabacc_side_deck_size));
        return;
    }
    case net::ServiceRequest::sabacc_house: {
        if (game != nullptr || table_near(client) == nullptr || client.sabacc_table.empty()) return;
        const bool practice = req.amount == 0;
        std::string why;
        auto deck = deck_of(client, why);
        if (practice) {
            // A practice hand: your deck if it's whole, else the house lends its starter.
            std::vector<SabaccCard> mine = deck ? *deck : sabacc_starter_deck();
            for (SabaccCard& card : mine) card.emblems.clear();
            start({&client, nullptr}, {std::move(mine), sabacc_starter_deck()}, 0, true);
            return;
        }
        if (!is_stake(req.amount)) return;
        if (!deck) {
            tell(client, why);
            return;
        }
        if (client.credits < req.amount) {
            tell(client, std::format("You need {} Cr on you to play for that.", req.amount));
            return;
        }
        if (client.sabacc_seek > 0) {
            client.sabacc_seek = 0;
            table_changed(client.sabacc_table);
        }
        // The house plays a deck just like yours (its emblems are yours alone).
        std::vector<SabaccCard> house = *deck;
        for (SabaccCard& card : house) card.emblems.clear();
        start({&client, nullptr}, {*deck, std::move(house)}, req.amount, false);
        return;
    }
    case net::ServiceRequest::sabacc_seek: {
        if (game != nullptr || table_near(client) == nullptr || client.sabacc_table.empty() || !is_stake(req.amount)) {
            return;
        }
        std::string why;
        if (!deck_of(client, why)) {
            tell(client, why);
            return;
        }
        if (client.credits < req.amount) {
            tell(client, std::format("You need {} Cr on you to play for that.", req.amount));
            return;
        }
        client.sabacc_seek = req.amount;
        client.sabacc_note = std::format("Waiting for a player, for {} Cr...", req.amount);
        table_changed(client.sabacc_table);
        return;
    }
    case net::ServiceRequest::sabacc_cancel: {
        if (client.sabacc_seek == 0) return;
        client.sabacc_seek = 0;
        client.sabacc_note.clear();
        table_changed(client.sabacc_table);
        return;
    }
    case net::ServiceRequest::sabacc_join: {
        Client* other = find(uint32_t(req.item_id));
        if (game != nullptr || other == nullptr || other == &client || client.sabacc_table.empty() ||
            other->sabacc_table != client.sabacc_table || other->sabacc_seek <= 0 || other->sabacc_game != 0 ||
            table_near(client) == nullptr || table_near(*other) == nullptr) {
            tell(client, "No one's waiting to play there now.");
            return;
        }
        const int64_t stake = other->sabacc_seek;
        std::string why;
        const auto mine = deck_of(client, why);
        if (!mine) {
            tell(client, why);
            return;
        }
        if (client.credits < stake) {
            tell(client, std::format("You need {} Cr on you to play for that.", stake));
            return;
        }
        std::string their_why;
        const auto theirs = deck_of(*other, their_why);
        if (!theirs || other->credits < stake) {
            other->sabacc_seek = 0;
            tell(*other, theirs ? "You haven't the credits for that stake any more." : their_why);
            table_changed(client.sabacc_table);
            tell(client, std::format("{} can't play now.", other->name));
            return;
        }
        start({other, &client}, {*theirs, *mine}, stake, false);
        return;
    }
    case net::ServiceRequest::sabacc_play:
    case net::ServiceRequest::sabacc_end_turn:
    case net::ServiceRequest::sabacc_stand: {
        if (game == nullptr || game->over_at >= 0 || !game->match) return;
        SabaccMatch& m = *game->match;
        const int turn = m.turn();
        const int set = m.set_number();
        std::string why;
        // (The card played, for its emblems: docs/SABACC.md, Emblems.)
        std::optional<SabaccCard> played;
        if (req.action == net::ServiceRequest::sabacc_play) {
            const size_t index = size_t(std::max<int64_t>(0, req.amount));
            if (index < m.side(seat).hand.size()) played = m.side(seat).hand[index];
            why = m.play(seat, index, int(req.item_id));
        } else if (req.action == net::ServiceRequest::sabacc_stand) {
            why = m.stand(seat);
        } else {
            why = m.end_turn(seat);
        }
        if (!why.empty()) {
            tell(client, why);
            return;
        }
        if (m.turn() != turn || m.set_number() != set || m.phase() != SabaccPhase::turn) {
            game->turn_since = now_;
            game->act_at = now_ + sabacc_house_pace;
        }
        client.sabacc_note.clear();
        if (played && !played->emblems.empty() && !game->practice && game->stake > 0) {
            pay_sabacc_emblems(client, played->emblems);
        }
        for (const uint32_t e : game->seats) {
            if (Client* c = e ? find(e) : nullptr) changed(*c);
        }
        return;
    }
    case net::ServiceRequest::sabacc_forfeit: {
        if (game == nullptr || game->over_at >= 0 || !game->match) return;
        game->match->forfeit(seat);
        return;  // (settled by update_sabacc)
    }
    case net::ServiceRequest::sabacc_leave: {
        if (game != nullptr && game->over_at < 0 && game->match) game->match->forfeit(seat);
        const std::string table = client.sabacc_table;
        client.sabacc_seek = 0;
        client.sabacc_table.clear();
        changed(client);
        table_changed(table);
        return;
    }
    default:
        return;
    }
}

void GameServer::pay_sabacc_emblems(Client& client, const std::vector<std::string>& emblems) {
    if (config_.catalog == nullptr || client.character == 0) return;
    // Today's pay so far (the "emblem_day" extra: "<UTC day>:<FP paid>"):
    // the first sabacc_emblem_full_day in full, then less (sabacc_emblem_payout).
    const int64_t day = wall_now() / 86400;
    int64_t paid = 0;
    if (store_ != nullptr) {
        const std::string kept = store_->get_extra(client.character, "emblem_day");
        if (const size_t colon = kept.find(':'); colon != std::string::npos) {
            try {
                if (std::stoll(kept.substr(0, colon)) == day) paid = std::max<int64_t>(0, std::stoll(kept.substr(colon + 1)));
            } catch (const std::exception&) {
                paid = 0;
            }
        }
    }
    int64_t fp = 0;
    std::vector<std::pair<std::string, int64_t>> standing;  // (reputation name, amount), in the card's order
    std::vector<std::string> shows;                         // the flourishes' looks (their emblem ids)
    bool voiced = false;
    std::vector<std::string> promoted;
    for (const std::string& id : emblems) {
        const ItemDef* def = config_.catalog->find(id);
        if (def == nullptr || def->kind != ItemKind::sabacc_emblem || def->emblem_reputation.empty()) continue;
        const int64_t amount = sabacc_emblem_payout(paid);
        paid += amount;
        fp += amount;
        const std::string& key = def->emblem_reputation;
        const RepTier before = reputation_tier(client.reputation[key]);
        client.reputation[key] = clamp_reputation(client.reputation[key] + amount);
        // (A side's standing takes half off its enemy's, as any does.)
        if (const std::string enemy = opposing_faction(key); !enemy.empty()) {
            client.reputation[enemy] = clamp_reputation(client.reputation[enemy] - amount / 2);
        }
        const std::string& name = def->emblem_reputation_name.empty() ? key : def->emblem_reputation_name;
        const auto same = std::find_if(standing.begin(), standing.end(), [&](const auto& s) { return s.first == name; });
        if (same == standing.end()) standing.emplace_back(name, amount);
        else same->second += amount;
        if (const RepTier after = reputation_tier(client.reputation[key]); after != before) {
            promoted.push_back(std::format("you are now {} with {}", reputation_tier_name(after), name));
        }
        // Its show at the table: every flourish, but one voice to a card.
        if (def->emblem_flourish && (!def->emblem_voice || !voiced)) {
            if (std::find(shows.begin(), shows.end(), id) == shows.end()) shows.push_back(id);
            voiced = voiced || def->emblem_voice;
        }
    }
    if (fp <= 0) return;
    client.faction_points += fp;
    save_economy(client);
    if (store_ != nullptr) {
        try {
            store_->save_reputation(client.character, client.reputation);
            store_->set_extra(client.character, "emblem_day", std::format("{}:{}", day, paid));
        } catch (const std::exception& error) {
            say(std::format("emblem pay save error for {}: {}", client.name, error.what()));
        }
    }
    ++client.inventory_rev;  // (FP and standing ride with the inventory)
    client.last_sync_tick = 0;
    std::string line = std::format("Emblems: {:+} FP", fp);
    for (const auto& [name, amount] : standing) line += std::format(", {:+} {}", amount, name);
    for (const std::string& p : promoted) line += "; " + p;
    notify(client.entity, line);
    // For everyone in sight: the flourishes over the table (FieldAction
    // "emblems:<id>,<id>", each drawn from action_looks.ini by its id).
    if (!shows.empty()) {
        Vec3 at = client.state.position;
        double nearest = -1;
        for (const net::Vendor& v : vendors_) {
            if (v.kind != "gambling" || v.name != client.sabacc_table) continue;
            const double d = std::hypot(v.position.x - client.state.position.x, v.position.z - client.state.position.z);
            if (nearest < 0 || d < nearest) {
                nearest = d;
                at = v.position;
            }
        }
        std::string list;
        for (const std::string& id : shows) list += (list.empty() ? "" : ",") + id;
        show_action(client, std::string(sabacc_emblem_action) + list, 0, at);
    }
}

void GameServer::update_sabacc() {
    const auto changed = [&](Client& c) {
        ++c.sabacc_rev;
        c.sabacc_sync_tick = 0;
    };
    const auto at_table = [&](const Client& c, const std::string& table) {
        for (const net::Vendor& v : vendors_) {
            if (v.kind != "gambling" || v.name != table) continue;
            const Vec3 d = c.state.position - v.position;
            if (std::hypot(d.x, d.z) <= v.radius + 1.5) return true;
        }
        return false;
    };
    // Players who walked off while waiting stop waiting.
    if (tick_ % 15 == 0) {
        for (Client& c : clients_) {
            if (c.sabacc_seek > 0 && (c.life != Life::alive || !at_table(c, c.sabacc_table))) {
                c.sabacc_seek = 0;
                c.sabacc_note.clear();
                for (Client& other : clients_) {
                    if (other.sabacc_table == c.sabacc_table) changed(other);
                }
            }
        }
    }
    for (SabaccGame& g : sabacc_games_) {
        if (!g.match) continue;
        SabaccMatch& m = *g.match;
        // Gone, dead or away from the table: the match is forfeited.
        if (g.over_at < 0) {
            for (int seat = 0; seat < 2; ++seat) {
                const uint32_t e = g.seats[size_t(seat)];
                if (e == 0 || m.phase() == SabaccPhase::match_over) continue;
                const Client* c = find(e);
                if (c == nullptr || c->life != Life::alive || c->sabacc_game != g.id || !at_table(*c, g.table)) {
                    m.forfeit(seat);
                }
            }
        }
        bool moved = false;
        if (m.phase() == SabaccPhase::set_over) {
            if (g.next_set_at < 0) g.next_set_at = now_ + sabacc_set_pause;
            if (now_ >= g.next_set_at) {
                m.next_set();
                g.next_set_at = -1;
                g.turn_since = now_;
                g.act_at = now_ + sabacc_house_pace;
                moved = true;
            }
        } else if (m.phase() == SabaccPhase::turn) {
            const int p = m.turn();
            const bool house = g.seats[size_t(p)] == 0;
            const bool slow = !house && g.seats[size_t(1 - p)] != 0 && now_ - g.turn_since > sabacc_turn_time;
            if ((house || slow) && now_ >= g.act_at) {
                const int turn = m.turn(), set = m.set_number();
                const SabaccMove move = sabacc_ai_move(m, p);
                std::string why = move.kind == SabaccMove::play     ? m.play(p, move.hand_index, move.choice)
                                  : move.kind == SabaccMove::stand ? m.stand(p)
                                                                   : m.end_turn(p);
                if (!why.empty()) (void)m.end_turn(p);
                g.act_at = now_ + sabacc_house_pace;
                if (m.turn() != turn || m.set_number() != set) g.turn_since = now_;
                moved = true;
            }
        }
        if (m.phase() == SabaccPhase::match_over && g.over_at < 0) {
            // The match is over: the stakes paid out.
            g.over_at = now_;
            const int w = m.winner();
            for (int seat = 0; seat < 2; ++seat) {
                const uint32_t e = g.seats[size_t(seat)];
                Client* c = e ? find(e) : nullptr;
                if (c == nullptr) continue;
                const bool house = g.seats[size_t(1 - seat)] == 0;
                int64_t pay = 0;
                if (!g.practice) {
                    if (w == seat) pay = 2 * g.stake + (house ? sabacc_house_bonus(g.stake) : 0);
                    else if (w < 0) pay = g.stake;
                }
                g.paid[size_t(seat)] = pay;
                if (pay > 0) {
                    c->credits += pay;
                    save_economy(*c);
                }
                const std::string& them = g.names[size_t(1 - seat)];
                if (g.practice) {
                    c->sabacc_note = w == seat ? "You won the practice hand." : "The house took the practice hand.";
                } else if (w == seat) {
                    c->sabacc_note = m.set_end() == SabaccSetEnd::forfeit
                                         ? std::format("{} left the table: you win {} Cr.", them, pay)
                                         : std::format("You beat {}: you win {} Cr.", them, pay);
                } else if (w < 0) {
                    c->sabacc_note = std::format("A drawn match: your {} Cr back.", pay);
                } else {
                    c->sabacc_note = std::format("{} wins the match.", them);
                }
                quest_event(*c, "sabacc");
            }
            say(std::format("Sabacc at {}: {} vs {}, {}", g.table, g.names[0], g.names[1],
                            w < 0 ? std::string("drawn") : g.names[size_t(w)] + " won"));
            moved = true;
        }
        if (moved) {
            for (const uint32_t e : g.seats) {
                if (Client* c = e ? find(e) : nullptr) changed(*c);
            }
        }
    }
    // Ended matches stay up a while, then the players are back at the table.
    std::erase_if(sabacc_games_, [&](const SabaccGame& g) {
        if (g.over_at < 0 || now_ - g.over_at < sabacc_end_pause) return false;
        for (const uint32_t e : g.seats) {
            if (Client* c = e ? find(e) : nullptr; c != nullptr && c->sabacc_game == g.id) {
                c->sabacc_game = 0;
                changed(*c);
            }
        }
        return true;
    });
    // (A turn's clock shown to the players: refreshed each second in a timed match.)
    if (tick_ % uint32_t(std::max(1.0, config_.tick_rate)) == 0) {
        for (const SabaccGame& g : sabacc_games_) {
            if (g.over_at >= 0 || g.seats[0] == 0 || g.seats[1] == 0) continue;
            for (const uint32_t e : g.seats) {
                if (Client* c = find(e)) changed(*c);
            }
        }
    }
}

void GameServer::call_off_war_zone_sabacc() {
    if (!city_battle_) return;
    const auto changed = [&](Client& c) {
        ++c.sabacc_rev;
        c.sabacc_sync_tick = 0;
    };
    const auto in_zone = [&](uint32_t e) {
        const Client* c = e != 0 ? find(e) : nullptr;
        return c != nullptr && war_zone(c->state.position);
    };
    std::erase_if(sabacc_games_, [&](const SabaccGame& g) {
        if (!in_zone(g.seats[0]) && !in_zone(g.seats[1])) return false;
        const bool settled = g.over_at >= 0;  // (paid out already, only still shown)
        for (const uint32_t e : g.seats) {
            Client* c = e != 0 ? find(e) : nullptr;
            if (c == nullptr || c->sabacc_game != g.id) continue;
            if (!settled) {
                if (!g.practice && g.stake > 0) {
                    c->credits += g.stake;
                    save_economy(*c);
                    c->sabacc_note = std::format("The city is under attack: the match is called off, your {} Cr back.", g.stake);
                } else {
                    c->sabacc_note = "The city is under attack: the hand is called off.";
                }
            }
            c->sabacc_game = 0;
            changed(*c);
        }
        if (!settled) say(std::format("Sabacc at {}: {} vs {}, called off for a city battle", g.table, g.names[0], g.names[1]));
        return true;
    });
    // Up from the table, and no longer waiting at it.
    for (Client& c : clients_) {
        if (c.sabacc_table.empty() || !war_zone(c.state.position)) continue;
        const std::string table = c.sabacc_table;
        c.sabacc_seek = 0;
        c.sabacc_table.clear();
        changed(c);
        for (Client& other : clients_) {
            if (other.sabacc_table == table) changed(other);
        }
    }
}

void GameServer::send_sabacc_sync(Client& client) {
    net::SabaccSync sync;
    sync.revision = client.sabacc_rev;
    sync.table = client.sabacc_table;
    sync.deck = client.sabacc_deck;
    sync.note = client.sabacc_note;
    sync.seeking = client.sabacc_seek;
    if (!client.sabacc_table.empty()) {
        for (const Client& c : clients_) {
            if (&c != &client && c.sabacc_table == client.sabacc_table && c.sabacc_seek > 0 && c.sabacc_game == 0) {
                sync.seekers.push_back({c.entity, c.name, c.sabacc_seek});
            }
        }
    }
    for (const SabaccGame& g : sabacc_games_) {
        if (g.id != client.sabacc_game || !g.match) continue;
        const SabaccMatch& m = *g.match;
        const int you = g.seats[1] == client.entity ? 1 : 0;
        sync.game = g.id;
        sync.house = g.seats[size_t(1 - you)] == 0;
        sync.practice = g.practice;
        sync.stake = g.stake;
        sync.opponent = g.names[size_t(1 - you)];
        sync.you = uint8_t(you);
        sync.turn = uint8_t(m.turn());
        sync.phase = uint8_t(m.phase());
        sync.set_number = uint8_t(m.set_number());
        sync.sets_to_win = uint8_t(m.sets_to_win());
        sync.set_end = uint8_t(m.set_end());
        sync.set_winner = int8_t(m.set_winner());
        sync.winner = int8_t(m.winner());
        sync.played = m.played_this_turn();
        for (size_t p = 0; p < 2; ++p) {
            const SabaccSide& side = m.side(int(p));
            for (const SabaccPlaced& placed : side.board) {
                sync.boards[p].push_back(card_state(placed.card, placed.value, placed.from_hand));
            }
            sync.standing[p] = side.standing;
            sync.tiebreaker[p] = side.tiebreaker;
            sync.sets[p] = uint8_t(side.sets);
        }
        for (const SabaccCard& card : m.side(you).hand) sync.hand.push_back(card_state(card, 0, true));
        sync.their_hand = uint8_t(m.side(1 - you).hand.size());
        if (!sync.house && m.phase() == SabaccPhase::turn && g.over_at < 0) {
            sync.turn_left = float(std::max(0.0, sabacc_turn_time - (now_ - g.turn_since)));
        }
        sync.payout = g.paid[size_t(you)];
        // A Card Sharp's gloves (docs/TAILORING.md): against the house, the
        // next card off the table shows.
        if (sync.house && m.phase() == SabaccPhase::turn && g.over_at < 0 && wears_garb(client, "card_sharp")) {
            sync.next_draw = uint8_t(m.next_table_card());
        }
    }
    link_.send(client.endpoint, net::encode(net::Message{std::move(sync)}));
    client.sabacc_sync_tick = tick_;
}

} // namespace swbfo::core
