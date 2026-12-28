// Sabacc (sabacc.h): the cards, the rules, the house's play, and the
// casinos' tables on the server (server_sabacc.cpp).

#include <cstdio>
#include <filesystem>
#include <map>
#include <random>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/sabacc.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using T = SabaccCardType;

namespace {

void test_cards() {
    const auto c = [](std::string_view spec) { return sabacc_card_from_spec(spec); };
    CHECK((c("plus 3") == SabaccCard{T::plus, 3}));
    CHECK((c("minus 7") == SabaccCard{T::minus, 7}));
    CHECK((c("flip 1") == SabaccCard{T::flip, 1}));
    CHECK((c("flip_5_7") == SabaccCard{T::flip_5_7, 0}));
    CHECK((c("tiebreaker") == SabaccCard{T::tiebreaker, 1}));
    for (const char* bad : {"plus 0", "plus 8", "minus", "flip x", "table 5", "double 2", "", "plus 3 "}) {
        CHECK(!c(bad));
    }
    for (const char* spec : {"plus 6", "minus 2", "flip 7", "flip_2_4", "flip_3_6", "flip_5_7", "double", "tiebreaker",
                             "variable"}) {
        CHECK(sabacc_card_spec(*c(spec)) == spec);
    }
    CHECK((sabacc_card_label({T::flip, 4}) == "\xC2\xB1" "4" && sabacc_card_label({T::minus, 2}) == "-2"));
    CHECK((sabacc_card_value({T::flip, 4}, 1) == -4 && sabacc_card_value({T::variable, 0}, 3) == -2));
    CHECK((sabacc_card_choices({T::variable, 0}) == 4 && sabacc_card_choices({T::plus, 2}) == 1));
    CHECK(sabacc_score(-23) == 23 && sabacc_score(-22) == -22 && sabacc_score(21) == 21);
    CHECK(sabacc_starter_deck().size() == size_t(sabacc_side_deck_size));
}

void test_turns() {
    std::vector<SabaccCard> deck;
    for (int i = 0; i < 10; ++i) deck.push_back({T::flip, 1 + i % 7});
    SabaccMatch m(deck, deck, 7, 3, 0);
    CHECK(m.turn() == 0 && m.phase() == SabaccPhase::turn);
    CHECK(m.side(0).hand.size() == 4 && m.side(1).hand.size() == 4);
    CHECK(m.side(0).board.size() == 1 && m.side(1).board.empty());  // dealt on your turn
    CHECK(!m.play(1, 0, 0).empty());           // not their turn
    CHECK(!m.play(0, 0, 2).empty());           // a flip has two ways
    const int before = m.side(0).total();
    const int card = m.side(0).hand[0].value;
    CHECK(m.play(0, 0, 1).empty());            // played as minus
    CHECK(m.side(0).total() == before - card && m.side(0).hand.size() == 3);
    CHECK(!m.play(0, 0, 0).empty());           // one a turn
    CHECK(m.end_turn(0).empty());
    CHECK(m.turn() == 1 && m.side(1).board.size() == 1 && !m.played_this_turn());
    CHECK(m.stand(1).empty());
    CHECK(m.turn() == 0 && m.side(1).standing);
    CHECK(m.side(0).board.size() == 3);        // (dealt, played, dealt) the other stood: you keep drawing
}

void test_gold() {
    // The Double copies the last card; a gold flip turns over its numbers.
    std::vector<SabaccCard> gold{{T::double_, 0}, {T::flip_2_4, 0}, {T::flip_3_6, 0}, {T::flip_5_7, 0}};
    for (uint64_t seed = 1; seed < 40; ++seed) {
        SabaccMatch m(gold, gold, seed, 3, 0);
        const SabaccSide& me = m.side(0);
        const int last = me.board.back().value;
        for (size_t i = 0; i < me.hand.size(); ++i) {
            if (me.hand[i].type != T::double_) continue;
            CHECK(m.play(0, i, 0).empty());
            CHECK(me.board.back().value == last && me.total() == 2 * last);
            break;
        }
        SabaccMatch f(gold, gold, seed, 3, 0);
        const SabaccSide& side = f.side(0);
        const int dealt = side.board.back().value;
        for (size_t i = 0; i < side.hand.size(); ++i) {
            if (side.hand[i].type != T::flip_3_6) continue;
            CHECK(f.play(0, i, 0).empty());
            CHECK(side.board.size() == 2 && side.board.back().value == 0);
            CHECK(side.board[0].value == (dealt == 3 || dealt == 6 ? -dealt : dealt));
            break;
        }
    }
    // The Tiebreaker marks its player; the Variable plays four ways.
    std::vector<SabaccCard> odd(10, {T::tiebreaker, 1});
    SabaccMatch t(odd, odd, 3, 3, 0);
    const int start = t.side(0).total();
    CHECK(t.play(0, 0, 1).empty() && t.side(0).tiebreaker && t.side(0).total() == start - 1);
    std::vector<SabaccCard> var(10, {T::variable, 0});
    SabaccMatch v(var, var, 3, 3, 0);
    const int at = v.side(0).total();
    CHECK(v.play(0, 0, 2).empty() && v.side(0).total() == at + 2);
}

// Random legal play: every set ends the way it says, and every match ends.
void test_rules_hold() {
    std::mt19937_64 dice(99);
    std::vector<SabaccCard> all;
    for (int v = 1; v <= 7; ++v) {
        all.push_back({T::plus, v});
        all.push_back({T::minus, v});
        all.push_back({T::flip, v});
    }
    for (T g : {T::flip_2_4, T::flip_3_6, T::flip_5_7, T::double_, T::tiebreaker, T::variable}) {
        all.push_back({g, g == T::tiebreaker ? 1 : 0});
    }
    int matches_ended = 0, bad = 0;
    for (int game = 0; game < 1500; ++game) {
        std::vector<SabaccCard> d0, d1;
        for (int i = 0; i < 10; ++i) {
            d0.push_back(all[dice() % all.size()]);
            d1.push_back(all[dice() % all.size()]);
        }
        SabaccMatch m(d0, d1, dice());
        for (int step = 0; step < 2000 && m.phase() != SabaccPhase::match_over; ++step) {
            if (m.phase() == SabaccPhase::set_over) {
                m.next_set();
                continue;
            }
            const int p = m.turn();
            const SabaccSide& me = m.side(p);
            if (me.board.size() > 9 || me.hand.size() > 4) ++bad;
            if (!m.played_this_turn() && !me.hand.empty() && dice() % 3 == 0) {
                const size_t i = dice() % me.hand.size();
                (void)m.play(p, i, int(dice() % uint64_t(sabacc_card_choices(me.hand[i]))));
            }
            const int total = me.total();
            const SabaccSide copy0 = m.side(0), copy1 = m.side(1);
            const bool stand = total >= 18 || dice() % 4 == 0;
            const std::string why = stand ? m.stand(p) : m.end_turn(p);
            if (!why.empty()) ++bad;
            if (m.phase() == SabaccPhase::turn) continue;
            // The set just ended: check how.
            const SabaccSide& mine = p == 0 ? copy0 : copy1;
            const SabaccSide& theirs = p == 0 ? copy1 : copy0;
            switch (m.set_end()) {
            case SabaccSetEnd::bust:
                if (!(total > sabacc_target && m.set_winner() == 1 - p)) ++bad;
                break;
            case SabaccSetEnd::nine_cards:
                if (!(mine.board.size() == 9 && total <= sabacc_target && m.set_winner() == p)) ++bad;
                break;
            case SabaccSetEnd::scores: {
                const int a = sabacc_score(total), b = sabacc_score(theirs.total());
                if (a == b || m.set_winner() != (a > b ? p : 1 - p)) ++bad;
                break;
            }
            case SabaccSetEnd::push:
                if (sabacc_score(total) != sabacc_score(theirs.total()) || mine.tiebreaker != theirs.tiebreaker) ++bad;
                break;
            case SabaccSetEnd::tiebreaker:
                if (sabacc_score(total) != sabacc_score(theirs.total()) || mine.tiebreaker == theirs.tiebreaker) ++bad;
                break;
            default:
                ++bad;
            }
        }
        if (m.phase() == SabaccPhase::match_over) {
            ++matches_ended;
            const int w = m.winner();
            if (w >= 0 && m.side(w).sets != 3 && m.set_number() < sabacc_most_sets) ++bad;
        }
    }
    CHECK(bad == 0);
    CHECK(matches_ended == 1500);
}

// A match played out by two strategies: the winner (-1: drawn).
template <typename A, typename B>
int play_out(const std::vector<SabaccCard>& d0, const std::vector<SabaccCard>& d1, uint64_t seed, A a, B b) {
    SabaccMatch m(d0, d1, seed);
    for (int step = 0; step < 3000 && m.phase() != SabaccPhase::match_over; ++step) {
        if (m.phase() == SabaccPhase::set_over) {
            m.next_set();
            continue;
        }
        const int p = m.turn();
        const SabaccMove move = p == 0 ? a(m, p) : b(m, p);
        if (move.kind == SabaccMove::play) {
            if (!m.play(p, move.hand_index, move.choice).empty()) (void)m.end_turn(p);
        } else if (move.kind == SabaccMove::stand) {
            (void)m.stand(p);
        } else {
            (void)m.end_turn(p);
        }
    }
    return m.winner();
}

void test_house() {
    const auto ai = [](const SabaccMatch& m, int p) { return sabacc_ai_move(m, p); };
    // A plain player: stands on 18 or more, never plays a card.
    const auto plain = [](const SabaccMatch& m, int p) {
        return SabaccMove{m.side(p).total() >= 18 ? SabaccMove::stand : SabaccMove::end_turn, 0, 0};
    };
    const std::vector<SabaccCard> starter = sabacc_starter_deck();
    std::vector<SabaccCard> strong;
    for (int v = 1; v <= 5; ++v) strong.push_back({T::flip, v + 1});
    for (T g : {T::flip_2_4, T::flip_3_6, T::double_, T::tiebreaker, T::variable}) {
        strong.push_back({g, g == T::tiebreaker ? 1 : 0});
    }
    // The house against itself, the same deck each side: even.
    const std::vector<SabaccCard>* decks[] = {&starter, &strong};
    for (const std::vector<SabaccCard>* deck : decks) {
        int wins = 0, games = 0;
        for (uint64_t s = 1; s <= 3000; ++s) {
            const int w = play_out(*deck, *deck, s, ai, ai);
            if (w >= 0) {
                wins += w == 0;
                ++games;
            }
        }
        const double share = double(wins) / games;
        std::printf("house vs house: %.3f of %d\n", share, games);
        CHECK(share > 0.46 && share < 0.54);
    }
    // ...and well ahead of a plain player with the same cards.
    int wins = 0;
    for (uint64_t s = 1; s <= 2000; ++s) wins += play_out(starter, starter, s, ai, plain) == 0;
    std::printf("house vs plain: %.3f\n", wins / 2000.0);
    CHECK(wins > 1300);
}

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

void test_tables() {
    using R = net::ServiceRequest;
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_sabacc_test.sqlite";
    std::filesystem::remove(db_path);
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    // The cards are items: the catalog has them all, Flawed, sold by a few
    // quartermasters each (none sells them all), never by gear vendors; and
    // each has a Silvered, Gilded and Prismatic copy that no one sells.
    int cards = 0;
    std::map<ItemGrade, int> finer;
    std::map<std::string, int> sold_by;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::sabacc_card) continue;
        CHECK(sabacc_card_from_spec(def.sabacc_card).has_value());
        CHECK(!gear_vendor_sells(def));
        CHECK(def.grade.has_value());
        if (def.grade != ItemGrade::flawed) {
            ++finer[*def.grade];
            CHECK(def.offers.empty());
            continue;
        }
        ++cards;
        CHECK(!def.offers.empty() && def.offers.size() <= 3);
        for (const ItemDef::Offer& o : def.offers) ++sold_by[o.town];
    }
    CHECK(cards == 27);
    CHECK(finer[ItemGrade::standard] == 27 && finer[ItemGrade::fine] == 27 && finer[ItemGrade::exceptional] == 27);
    {
        const ItemDef* prismatic = catalog.find("sabacc_double_prismatic");
        CHECK(prismatic != nullptr && prismatic->display_name == "Prismatic Sabacc Card: Double" &&
              prismatic->sabacc_card == "double" && prismatic->grade == ItemGrade::exceptional);
        CHECK(catalog.find("sabacc_plus_3_silvered") && catalog.find("sabacc_plus_3_gilded"));
    }
    for (const auto& [town, count] : sold_by) CHECK(count <= 4);
    CHECK(find_offer(*catalog.find("sabacc_double"), "group:jabba") != nullptr);
    CHECK(find_offer(*catalog.find("sabacc_double"), "theed") == nullptr);

    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const char* starter[] = {"sabacc_plus_1", "sabacc_plus_2", "sabacc_plus_3", "sabacc_plus_4", "sabacc_plus_5",
                             "sabacc_minus_1", "sabacc_minus_2", "sabacc_minus_3", "sabacc_minus_4", "sabacc_minus_5"};
    std::string deck;
    for (const char* id : starter) deck += std::string(deck.empty() ? "" : ",") + id;
    // Mark plays the same cards' Prismatic copies: they shine, and play the same.
    std::string prismatic_deck;
    for (const char* id : starter) prismatic_deck += std::string(prismatic_deck.empty() ? "" : ",") + id + "_prismatic";
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, a_ep{2, 1}, b_ep{3, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink a_link{links, a_ep};
        net::LoopbackLink b_link{links, b_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_vendors({{"Sabacc Table", "gambling", {0, 0, 0}, 6, "Test Gaming"}});
        double now = 0;
        std::vector<GameClient*> playing;
        double next_move = 0;
        // Each player stands on 17 or more, else draws (a move every 0.3 s).
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                for (GameClient* c : playing) c->update(now);
                if (now < next_move) continue;
                next_move = now + 0.3;
                for (GameClient* c : playing) {
                    const net::SabaccSync& s = c->sabacc();
                    if (s.game == 0 || s.phase != uint8_t(SabaccPhase::turn) || s.turn != s.you) continue;
                    int total = 0;
                    for (const net::SabaccCardState& card : s.boards[s.you]) total += card.counted;
                    c->service(total >= 17 ? R::sabacc_stand : R::sabacc_end_turn, "", 0, 0);
                }
            }
        };
        const auto until = [&](auto done, double most) {
            for (double t = 0; t < most && !done(); t += 0.5) run(0.5);
            return done();
        };
        uint64_t a_char = 0, b_char = 0;
        {
            // Make the characters, then give them cards and credits.
            GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Sharper"});
            GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Mark"});
            playing = {&a, &b};
            run(0.5);
            a_char = a.character_id();
            b_char = b.character_id();
            a.disconnect();
            b.disconnect();
            run(0.3);
            playing.clear();
        }
        CHECK(a_char != 0 && b_char != 0);
        for (const uint64_t ch : {a_char, b_char}) {
            for (const char* id : starter) store.grant_item({0, ch, id, ItemGrade::standard, "", "{}", 1});
            if (ch == b_char) {
                for (const char* id : starter) {
                    store.grant_item({0, ch, std::string(id) + "_prismatic", ItemGrade::standard, "", "{}", 1});
                }
            }
            store.update_economy(ch, 1000, 0, 0, 0);
        }
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Sharper"});
        GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Mark"});
        playing = {&a, &b};
        run(0.5);
        CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
        CHECK(a.player_status().credits == 1000);

        // Sit down; a stake without a deck is refused; save the deck.
        a.service(R::sabacc_open, "", 0, 0);
        b.service(R::sabacc_open, "", 0, 0);
        run(0.3);
        CHECK(a.sabacc().table == "Sabacc Table" && a.sabacc().deck.empty());
        a.service(R::sabacc_house, "", 20, 0);
        run(0.3);
        CHECK(a.sabacc().game == 0 && a.sabacc().note.find("side deck") != std::string::npos);
        a.service(R::sabacc_deck, "sabacc_plus_1,sabacc_plus_1", 0, 0);  // one owned, not two
        run(0.3);
        CHECK(a.sabacc().deck.empty());
        a.service(R::sabacc_deck, deck, 0, 0);
        b.service(R::sabacc_deck, prismatic_deck, 0, 0);
        run(0.3);
        CHECK(a.sabacc().deck.size() == 10 && store.get_extra(a_char, "sabacc_deck") == deck);

        // A practice hand against the house: one set, for nothing.
        a.service(R::sabacc_house, "", 0, 0);
        run(0.3);
        CHECK(a.sabacc().game != 0 && a.sabacc().practice && a.sabacc().house && a.sabacc().sets_to_win == 1);
        CHECK(a.sabacc().hand.size() == 4 && a.sabacc().opponent == "The House");
        CHECK(until([&] { return a.sabacc().game == 0; }, 120));
        CHECK(a.player_status().credits == 1000);
        CHECK(a.sabacc().note.find("practice") != std::string::npos);

        // For a stake against the house: lost, won with the house's twentieth, or drawn.
        a.service(R::sabacc_house, "", 20, 0);
        run(0.3);
        CHECK(a.sabacc().game != 0 && a.player_status().credits == 980);
        CHECK(until([&] { return a.sabacc().game == 0; }, 600));
        const int64_t after_house = a.player_status().credits;
        CHECK(after_house == 980 || after_house == 1021 || after_house == 1000);
        CHECK(store.find_by_name("Sharper").value_or(CharacterRecord{}).credits == after_house);

        // Player against player: one waits, the other joins; the winner takes both stakes.
        const int64_t a0 = a.player_status().credits, b0 = b.player_status().credits;
        a.service(R::sabacc_seek, "", 40, 0);
        run(0.3);
        CHECK(b.sabacc().seekers.size() == 1 && b.sabacc().seekers[0].name == "Sharper" && b.sabacc().seekers[0].stake == 40);
        CHECK(a.sabacc().seekers.empty() && a.sabacc().seeking == 40);  // (your own wait isn't in the list)
        b.service(R::sabacc_join, "", 0, b.sabacc().seekers.empty() ? 0 : b.sabacc().seekers[0].entity);
        run(0.3);
        CHECK(a.sabacc().game != 0 && a.sabacc().game == b.sabacc().game && !a.sabacc().house);
        CHECK(a.sabacc().opponent == "Mark" && b.sabacc().opponent == "Sharper");
        CHECK(a.player_status().credits == a0 - 40 && b.player_status().credits == b0 - 40);
        CHECK(a.sabacc().hand.size() == 4 && b.sabacc().hand.size() == 4);
        for (const net::SabaccCardState& card : a.sabacc().hand) CHECK(card.grade == 0 && card.from_hand);
        for (const net::SabaccCardState& card : b.sabacc().hand) CHECK(card.grade == 3 && card.from_hand);
        CHECK(until([&] { return a.sabacc().game == 0 && b.sabacc().game == 0; }, 900));
        CHECK(a.player_status().credits + b.player_status().credits == a0 + b0);  // nothing made or lost

        // Getting up mid-match forfeits it.
        const int64_t a1 = a.player_status().credits, b1 = b.player_status().credits;
        b.service(R::sabacc_seek, "", 20, 0);
        run(0.3);
        a.service(R::sabacc_join, "", 0, a.sabacc().seekers.empty() ? 0 : a.sabacc().seekers[0].entity);
        run(0.3);
        CHECK(a.sabacc().game != 0);
        b.service(R::sabacc_leave, "", 0, 0);
        run(0.5);
        CHECK(a.sabacc().winner == int8_t(a.sabacc().you) && a.sabacc().payout == 40);
        CHECK(a.player_status().credits == a1 + 20 && b.player_status().credits == b1 - 20);
        CHECK(until([&] { return a.sabacc().game == 0; }, 30));
        a.disconnect();
        b.disconnect();
        run(0.3);
    }
    std::filesystem::remove(db_path);
}

// Emblems (docs/SABACC.md, Emblems): the payout's taper, the catalog's
// emblems and who sells them, and a staked match where a played card's
// emblems pay (and a practice hand, the house's copy and another day's
// count don't).
void test_emblems() {
    using R = net::ServiceRequest;
    // 10 each for the day's first 500, then 10 x 500 / paid, never below 1.
    CHECK(sabacc_emblem_payout(0) == 10 && sabacc_emblem_payout(499) == 10 && sabacc_emblem_payout(500) == 10);
    CHECK(sabacc_emblem_payout(1000) == 5 && sabacc_emblem_payout(2500) == 2);
    CHECK(sabacc_emblem_payout(3400) == 1 && sabacc_emblem_payout(1000000) == 1);
    {
        int64_t paid = 0, plays = 0;
        while (paid < 5000) paid += sabacc_emblem_payout(paid), ++plays;
        std::printf("emblem plays to 5,000 in a day: %lld\n", (long long)plays);
        CHECK(plays > 1000);  // (past 500 it's a trickle)
    }

    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    // One emblem per reputation with a quartermaster: 44 towns, 5 guilds, 4
    // war factions at Friendly; 13 more at Exalted, 7 of them voices.
    int towns = 0, groups = 0, factions = 0, flourishes = 0, voices = 0;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::sabacc_emblem) continue;
        CHECK(!def.emblem_reputation.empty() && !def.emblem_reputation_name.empty());
        CHECK(!gear_vendor_sells(def));
        // Not gear (admin report 291: "emblems are miscategorized as chest gear"): no
        // worn slot, fits none of the gear's or the override's slots, and it still
        // fits a Sabacc card's emblem slot.
        CHECK(def.slot == "emblem" && !is_worn_slot(def.slot));
        for (const std::string_view slot : worn_slots) {
            CHECK(!item_fits_slot(def, slot, false) && !item_fits_slot(def, slot, true));
        }
        CHECK(!item_fits_slot(def, full_body_slot, true) && !item_fits_slot(def, "primary", false));
        CHECK(emblem_fit_problem(catalog, def, *catalog.find("sabacc_plus_1"), 2, {}, 0).empty());
        const bool exalted = def.emblem_flourish;
        flourishes += exalted;
        voices += def.emblem_voice;
        CHECK(!def.emblem_voice || def.emblem_flourish);
        const RepTier rank = exalted ? RepTier::exalted : RepTier::friendly;
        if (def.emblem_reputation.starts_with("town:") || def.emblem_reputation.starts_with("group:")) {
            // Its own reputation's quartermaster sells it, for credits.
            // (A town's quartermaster's key is its stem; a guild's, its group key.)
            const std::string key = def.emblem_reputation.starts_with("town:") ? def.emblem_reputation.substr(5)
                                                                                : def.emblem_reputation;
            CHECK(def.offers.size() == 1 && def.offers[0].town == key && def.offers[0].rank == rank &&
                  def.offers[0].cost > 0);
            if (!exalted) (def.emblem_reputation.starts_with("town:") ? towns : groups)++;
        } else {
            // A war faction's, its quartermaster's ware, for credits (Faction
            // Points until 2026-12-28): 20,000, or 150,000 at Exalted.
            CHECK(def.faction == def.emblem_reputation && def.quartermaster_ware && def.cost_faction_points == 0 &&
                  def.cost_credits == (exalted ? 150000 : 20000) && def.required_rank == rank && def.offers.empty());
            if (!exalted) ++factions;
        }
    }
    CHECK(towns == 44 && groups == 5 && factions == 4);
    CHECK(flourishes == 13 && voices == 7);
    CHECK(item_takes_emblems(*catalog.find("sabacc_plus_1")) && item_takes_emblems(*catalog.find("sabacc_plus_1_gilded")));
    CHECK(!item_takes_emblems(*catalog.find("emblem_mos_eisley")));
    CHECK(!item_takes_sockets(*catalog.find("sabacc_plus_1")));  // (a card's slots aren't gear's sockets)

    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_sabacc_emblem_test.sqlite";
    std::filesystem::remove(db_path);
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, a_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink a_link{links, a_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        int64_t wall = 20000 * int64_t(86400) + 3600;  // (day 20000, an hour in)
        config.wall_clock = [&] { return wall; };
        GameServer server(srv_link, world, config, &store);
        server.set_vendors({{"Sabacc Table", "gambling", {0, 0, 0}, 6, "Test Gaming"}});
        double now = 0;
        GameClient* playing = nullptr;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                if (playing) playing->update(now);
            }
        };
        uint64_t ch = 0;
        {
            GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Emblazoned"});
            playing = &a;
            run(0.5);
            ch = a.character_id();
            a.disconnect();
            run(0.3);
            playing = nullptr;
        }
        CHECK(ch != 0);
        // Ten cards, each with two emblem slots holding Mos Eisley's emblem
        // and the Imperial Crest (a voice), and a plain +1 besides.
        const char* cards[] = {"sabacc_plus_1", "sabacc_plus_2", "sabacc_plus_3", "sabacc_plus_4", "sabacc_plus_5",
                               "sabacc_minus_1", "sabacc_minus_2", "sabacc_minus_3", "sabacc_minus_4", "sabacc_minus_5"};
        std::string deck;
        for (const char* id : cards) {
            const ItemInstance got = store.grant_item(
                {0, ch, id, ItemGrade::standard, "", R"({"sockets":"2","mods":"emblem_mos_eisley,emblem_imperial_crest"})", 1});
            deck += std::string(deck.empty() ? "" : ",") + "#" + std::to_string(got.id);
        }
        store.grant_item({0, ch, "sabacc_plus_1", ItemGrade::standard, "", "{}", 1});
        store.update_economy(ch, 1000, 0, 0, 0);
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Emblazoned"});
        playing = &a;
        run(0.5);
        CHECK(a.status() == GameClient::Status::connected);
        a.service(R::sabacc_open, "", 0, 0);
        a.service(R::sabacc_deck, deck, 0, 0);
        run(0.3);
        CHECK(a.sabacc().deck.size() == 10 && a.sabacc().deck[0].starts_with("#"));
        // A card named twice, or one not yours, isn't taken.
        a.service(R::sabacc_deck, a.sabacc().deck[0] + "," + a.sabacc().deck[0], 0, 0);
        a.service(R::sabacc_deck, "#999999", 0, 0);
        run(0.3);
        CHECK(a.sabacc().deck.size() == 10);
        const auto play_first = [&] {
            for (double t = 0; t < 10; t += 0.1) {
                const net::SabaccSync& s = a.sabacc();
                if (s.game != 0 && s.phase == uint8_t(SabaccPhase::turn) && s.turn == s.you && !s.hand.empty()) break;
                run(0.1);
            }
            a.service(R::sabacc_play, "", 0, 0);
            run(0.3);
        };
        const auto standing = [&](const std::string& key) {
            const auto it = a.reputation().find(key);
            return it == a.reputation().end() ? int64_t(0) : it->second;
        };

        // A practice hand pays nothing.
        a.service(R::sabacc_house, "", 0, 0);
        run(0.3);
        CHECK(a.sabacc().practice);
        for (const net::SabaccCardState& c : a.sabacc().hand) CHECK(c.emblems.empty());
        play_first();
        CHECK(a.player_status().faction_points == 0 && standing("town:mos_eisley") == 0);
        a.service(R::sabacc_forfeit, "", 0, 0);
        for (double t = 0; t < 20 && a.sabacc().game != 0; t += 0.5) run(0.5);

        // For a stake: the hand shows its emblems; playing one pays 10 FP and
        // 10 standing an emblem (the Empire's takes half off the Rebellion's),
        // and shows its flourish (the voice) to everyone in sight.
        a.service(R::sabacc_house, "", 20, 0);
        run(0.3);
        CHECK(a.sabacc().game != 0 && !a.sabacc().practice && a.sabacc().hand.size() == 4);
        for (const net::SabaccCardState& c : a.sabacc().hand) {
            CHECK(c.emblems.size() == 2 && c.emblems[0] == "emblem_mos_eisley" && c.emblems[1] == "emblem_imperial_crest");
        }
        play_first();
        CHECK(a.player_status().faction_points == 20);
        CHECK(standing("town:mos_eisley") == 10 && standing("empire") == 10 && standing("rebellion") == -5);
        CHECK(store.get_extra(ch, "emblem_day") == "20000:20");
        {
            bool shown = false;
            for (const net::FieldAction& fa : a.field().actions) {
                shown = shown || fa.action == std::string(sabacc_emblem_action) + "emblem_imperial_crest";
            }
            CHECK(shown);
            // The card on the board carries them too (the other player sees them).
            const auto& board = a.sabacc().boards[a.sabacc().you];
            CHECK(!board.empty() && board.back().from_hand && board.back().emblems.size() == 2);
        }
        // The house plays a copy of the deck, without its emblems.
        bool house_played = false;
        for (double t = 0; t < 300 && a.sabacc().game != 0; t += 0.5) {
            const net::SabaccSync& s = a.sabacc();
            if (s.phase == uint8_t(SabaccPhase::turn) && s.turn == s.you) a.service(R::sabacc_stand, "", 0, 0);
            run(0.5);
            for (const net::SabaccCardState& c : a.sabacc().boards[1 - a.sabacc().you]) {
                CHECK(c.emblems.empty());
                house_played = house_played || c.from_hand;
            }
        }
        CHECK(a.sabacc().game == 0);
        std::printf("the house played a hand card: %s\n", house_played ? "yes" : "no");

        // Past the day's first 500: 1,000 paid already, so 5 an emblem.
        store.set_extra(ch, "emblem_day", "20000:1000");
        a.service(R::sabacc_house, "", 20, 0);
        run(0.3);
        play_first();
        CHECK(a.player_status().faction_points == 30 && standing("town:mos_eisley") == 15);
        CHECK(store.get_extra(ch, "emblem_day") == "20000:1010");
        a.service(R::sabacc_forfeit, "", 0, 0);
        for (double t = 0; t < 20 && a.sabacc().game != 0; t += 0.5) run(0.5);
        // The next day starts in full again.
        wall += 86400;
        a.service(R::sabacc_house, "", 20, 0);
        run(0.3);
        play_first();
        CHECK(a.player_status().faction_points == 50 && store.get_extra(ch, "emblem_day") == "20001:20");
        a.disconnect();
        run(0.3);
    }
    std::filesystem::remove(db_path);
}

} // namespace

int main() {
    test_cards();
    test_turns();
    test_gold();
    test_rules_hold();
    test_house();
    test_tables();
    test_emblems();
    return swbfo::test::finish("sabacc_test");
}
