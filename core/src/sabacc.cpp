// Sabacc's rules and the house's play (sabacc.h).
#include "swbfo/core/sabacc.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>

namespace swbfo::core {

namespace {

using T = SabaccCardType;

constexpr const char* plus_minus = "\xC2\xB1";  // ±

bool rescues(const SabaccCard& c) {
    return c.type == T::minus || c.type == T::flip || c.type == T::tiebreaker || c.type == T::variable;
}

} // namespace

std::optional<SabaccCard> sabacc_card_from_spec(std::string_view spec) {
    if (spec == "flip_2_4") return SabaccCard{T::flip_2_4, 0};
    if (spec == "flip_3_6") return SabaccCard{T::flip_3_6, 0};
    if (spec == "flip_5_7") return SabaccCard{T::flip_5_7, 0};
    if (spec == "double") return SabaccCard{T::double_, 0};
    if (spec == "tiebreaker") return SabaccCard{T::tiebreaker, 1};
    if (spec == "variable") return SabaccCard{T::variable, 0};
    const size_t space = spec.find(' ');
    if (space == std::string_view::npos) return std::nullopt;
    const std::string_view word = spec.substr(0, space);
    const std::string_view number = spec.substr(space + 1);
    int value = 0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);
    if (error != std::errc{} || end != number.data() + number.size() || value < 1 || value > sabacc_side_high) {
        return std::nullopt;
    }
    if (word == "plus") return SabaccCard{T::plus, value};
    if (word == "minus") return SabaccCard{T::minus, value};
    if (word == "flip") return SabaccCard{T::flip, value};
    return std::nullopt;
}

std::string sabacc_card_spec(const SabaccCard& card) {
    switch (card.type) {
    case T::table: return "table " + std::to_string(card.value);
    case T::plus: return "plus " + std::to_string(card.value);
    case T::minus: return "minus " + std::to_string(card.value);
    case T::flip: return "flip " + std::to_string(card.value);
    case T::flip_2_4: return "flip_2_4";
    case T::flip_3_6: return "flip_3_6";
    case T::flip_5_7: return "flip_5_7";
    case T::double_: return "double";
    case T::tiebreaker: return "tiebreaker";
    case T::variable: return "variable";
    }
    return "";
}

std::string sabacc_card_label(const SabaccCard& card) {
    switch (card.type) {
    case T::table: return std::to_string(card.value);
    case T::plus: return "+" + std::to_string(card.value);
    case T::minus: return "-" + std::to_string(card.value);
    case T::flip: return plus_minus + std::to_string(card.value);
    case T::flip_2_4: return "2&4";
    case T::flip_3_6: return "3&6";
    case T::flip_5_7: return "5&7";
    case T::double_: return "D";
    case T::tiebreaker: return std::string(plus_minus) + "1T";
    case T::variable: return std::string("1") + plus_minus + "2";
    }
    return "";
}

int sabacc_card_choices(const SabaccCard& card) {
    if (card.type == T::flip || card.type == T::tiebreaker) return 2;
    if (card.type == T::variable) return 4;
    return 1;
}

int sabacc_card_value(const SabaccCard& card, int choice) {
    switch (card.type) {
    case T::table:
    case T::plus: return card.value;
    case T::minus: return -card.value;
    case T::flip: return choice == 1 ? -card.value : card.value;
    case T::tiebreaker: return choice == 1 ? -1 : 1;
    case T::variable: {
        constexpr int values[] = {1, -1, 2, -2};
        return values[std::clamp(choice, 0, 3)];
    }
    default: return 0;
    }
}

int sabacc_score(int total) { return total == -sabacc_target ? sabacc_target : total; }

int SabaccSide::total() const {
    int sum = 0;
    for (const SabaccPlaced& p : board) sum += p.value;
    return sum;
}

std::vector<SabaccCard> sabacc_starter_deck() {
    std::vector<SabaccCard> deck;
    for (int v = 1; v <= 5; ++v) deck.push_back({T::plus, v});
    for (int v = 1; v <= 5; ++v) deck.push_back({T::minus, v});
    return deck;
}

int64_t sabacc_emblem_payout(int64_t paid_today) {
    if (paid_today < sabacc_emblem_full_day) return sabacc_emblem_pay;
    const double tapered = double(sabacc_emblem_pay * sabacc_emblem_full_day) / double(paid_today);
    return std::clamp<int64_t>(std::llround(tapered), 1, sabacc_emblem_pay);
}

// --- the match ---------------------------------------------------------------

SabaccMatch::SabaccMatch(const std::vector<SabaccCard>& deck0, const std::vector<SabaccCard>& deck1, uint64_t seed,
                         int sets_to_win, int first)
    : rng_(seed), sets_to_win_(std::max(1, sets_to_win)) {
    const std::vector<SabaccCard>* decks[2] = {&deck0, &deck1};
    for (int p = 0; p < 2; ++p) {
        std::vector<SabaccCard> cards = *decks[p];
        if (cards.size() > size_t(sabacc_side_deck_size)) cards.resize(sabacc_side_deck_size);
        std::shuffle(cards.begin(), cards.end(), rng_);
        if (cards.size() > size_t(sabacc_hand_size)) cards.resize(sabacc_hand_size);
        sides_[size_t(p)].hand = std::move(cards);
    }
    set_starter_ = first == 0 || first == 1 ? first : int(rng_() % 2);
    shuffle_table();
    begin_turn(set_starter_);
}

void SabaccMatch::shuffle_table() {
    deck_.clear();
    for (int v = 1; v <= sabacc_table_high; ++v) {
        for (int i = 0; i < sabacc_table_copies; ++i) deck_.push_back(v);
    }
    std::shuffle(deck_.begin(), deck_.end(), rng_);
    next_card_ = 0;
}

void SabaccMatch::begin_turn(int player) {
    turn_ = player;
    played_ = false;
    SabaccSide& side = sides_[size_t(player)];
    if (side.standing) return;
    if (next_card_ >= deck_.size()) shuffle_table();  // (can't run out: 18 dealt a set at most)
    const int value = deck_[next_card_++];
    side.board.push_back({{T::table, value}, value, false});
}

std::string SabaccMatch::play(int player, size_t hand_index, int choice) {
    if (phase_ != SabaccPhase::turn || player != turn_) return "It isn't your turn.";
    SabaccSide& side = sides_[size_t(player)];
    if (side.standing) return "You've stood.";
    if (played_) return "One card from your hand a turn.";
    if (hand_index >= side.hand.size()) return "That card isn't in your hand.";
    if (side.board.size() >= size_t(sabacc_board_size)) return "Your board is full.";
    const SabaccCard card = side.hand[hand_index];
    if (choice < 0 || choice >= sabacc_card_choices(card)) return "Choose how to play that card.";
    side.hand.erase(side.hand.begin() + std::ptrdiff_t(hand_index));
    switch (card.type) {
    case T::double_:
        side.board.push_back({card, side.board.empty() ? 0 : side.board.back().value, true});
        break;
    case T::flip_2_4:
    case T::flip_3_6:
    case T::flip_5_7: {
        const int a = card.type == T::flip_2_4 ? 2 : card.type == T::flip_3_6 ? 3 : 5;
        const int b = card.type == T::flip_2_4 ? 4 : card.type == T::flip_3_6 ? 6 : 7;
        for (SabaccPlaced& placed : side.board) {
            if (std::abs(placed.value) == a || std::abs(placed.value) == b) placed.value = -placed.value;
        }
        side.board.push_back({card, 0, true});
        break;
    }
    default:
        if (card.type == T::tiebreaker) side.tiebreaker = true;
        side.board.push_back({card, sabacc_card_value(card, choice), true});
        break;
    }
    played_ = true;
    return "";
}

std::string SabaccMatch::end_turn(int player) {
    if (phase_ != SabaccPhase::turn || player != turn_) return "It isn't your turn.";
    if (sides_[size_t(player)].standing) return "You've stood.";
    finish_turn(player, false);
    return "";
}

std::string SabaccMatch::stand(int player) {
    if (phase_ != SabaccPhase::turn || player != turn_) return "It isn't your turn.";
    if (sides_[size_t(player)].standing) return "You've stood.";
    finish_turn(player, true);
    return "";
}

void SabaccMatch::finish_turn(int player, bool stand) {
    SabaccSide& side = sides_[size_t(player)];
    const int total = side.total();
    if (total > sabacc_target) {
        end_set(1 - player, SabaccSetEnd::bust);
        return;
    }
    if (side.board.size() >= size_t(sabacc_board_size)) {
        end_set(player, SabaccSetEnd::nine_cards);
        return;
    }
    if (stand || sabacc_score(total) == sabacc_target) side.standing = true;
    const SabaccSide& other = sides_[size_t(1 - player)];
    if (side.standing && other.standing) {
        const int mine = sabacc_score(total);
        const int theirs = sabacc_score(other.total());
        if (mine != theirs) {
            end_set(mine > theirs ? player : 1 - player, SabaccSetEnd::scores);
        } else if (side.tiebreaker != other.tiebreaker) {
            end_set(side.tiebreaker ? player : 1 - player, SabaccSetEnd::tiebreaker);
        } else {
            end_set(-1, SabaccSetEnd::push);
        }
        return;
    }
    begin_turn(other.standing ? player : 1 - player);
}

void SabaccMatch::end_set(int winner, SabaccSetEnd how) {
    set_winner_ = winner;
    set_end_ = how;
    if (winner >= 0) ++sides_[size_t(winner)].sets;
    set_starter_ = winner >= 0 ? 1 - winner : 1 - set_starter_;  // the loser starts the next
    if (winner >= 0 && sides_[size_t(winner)].sets >= sets_to_win_) {
        phase_ = SabaccPhase::match_over;
        winner_ = winner;
    } else if (set_number_ >= sabacc_most_sets) {
        phase_ = SabaccPhase::match_over;
        const int a = sides_[0].sets, b = sides_[1].sets;
        winner_ = a == b ? -1 : (a > b ? 0 : 1);
    } else {
        phase_ = SabaccPhase::set_over;
    }
}

void SabaccMatch::next_set() {
    if (phase_ != SabaccPhase::set_over) return;
    ++set_number_;
    for (SabaccSide& side : sides_) {
        side.board.clear();
        side.standing = false;
        side.tiebreaker = false;
    }
    set_end_ = SabaccSetEnd::none;
    set_winner_ = -1;
    phase_ = SabaccPhase::turn;
    shuffle_table();
    begin_turn(set_starter_);
}

void SabaccMatch::forfeit(int player) {
    if (phase_ == SabaccPhase::match_over) return;
    phase_ = SabaccPhase::match_over;
    winner_ = 1 - (player & 1);
    set_end_ = SabaccSetEnd::forfeit;
}

// --- the house's play --------------------------------------------------------

namespace {

// What standing on `score` is worth while the other player still plays.
double stand_worth(int score) {
    switch (score) {
    case 23: return 800;
    case 22: return 620;
    case 21: return 470;
    case 20: return 330;
    case 19: return 180;
    case 18: return 60;
    default: return -150 - (17 - score) * 20.0;
    }
}

// What `player`'s position is worth with this board (as their turn ends),
// and whether to stand on it or draw again.
double position_worth(const SabaccMatch& m, int player, bool& stand) {
    const SabaccSide& me = m.side(player);
    const SabaccSide& them = m.side(1 - player);
    stand = false;
    const int total = me.total();
    if (total > sabacc_target) return -1000;
    if (me.board.size() >= size_t(sabacc_board_size)) return 1000;  // nine cards: the set's won
    const int score = sabacc_score(total);
    const bool rescue = std::any_of(me.hand.begin(), me.hand.end(), rescues);
    // The next table card: how many of 1-12 bust, land a win (or a good
    // stand), or leave it low.
    int bust = 0, good = 0;
    for (int c = 1; c <= sabacc_table_high; ++c) {
        const int next = total + c;
        if (next > sabacc_target) {
            ++bust;
        } else if (them.standing ? sabacc_score(next) > sabacc_score(them.total()) : sabacc_score(next) >= 20) {
            ++good;
        }
    }
    const double bust_cost = rescue ? 280.0 : 700.0;
    double again = 0;
    double held = 0;
    if (them.standing) {
        const int theirs = sabacc_score(them.total());
        if (score > theirs) {
            held = 900;
        } else if (score == theirs) {
            held = me.tiebreaker && !them.tiebreaker ? 900 : (them.tiebreaker && !me.tiebreaker ? -500 : 150);
        } else {
            held = -500;
        }
        again = (900.0 * good - bust_cost * bust) / sabacc_table_high;
    } else {
        held = stand_worth(score);
        again = (420.0 * good + 120.0 * (sabacc_table_high - good - bust) - bust_cost * bust) / sabacc_table_high;
    }
    stand = held >= again;
    return std::max(held, again);
}

// What a hand card is worth keeping (the hand lasts the match).
double keep_worth(const SabaccCard& c) {
    switch (c.type) {
    case T::plus:
    case T::minus: return 60 + 4.0 * c.value;
    case T::flip: return 90 + 4.0 * c.value;
    case T::tiebreaker: return 100;
    case T::variable: return 110;
    default: return 120;  // the gold flips, the Double
    }
}

} // namespace

SabaccMove sabacc_ai_move(const SabaccMatch& match, int player) {
    bool stand_now = false;
    const double as_is = position_worth(match, player, stand_now);
    SabaccMove best{stand_now ? SabaccMove::stand : SabaccMove::end_turn, 0, 0};
    if (match.played_this_turn()) return best;
    double best_worth = as_is;
    const SabaccSide& me = match.side(player);
    for (size_t i = 0; i < me.hand.size(); ++i) {
        for (int choice = 0; choice < sabacc_card_choices(me.hand[i]); ++choice) {
            SabaccMatch trial = match;
            if (!trial.play(player, i, choice).empty()) continue;
            bool stand = false;
            const double worth = position_worth(trial, player, stand) - keep_worth(me.hand[i]);
            if (worth > best_worth + 1e-9) {
                best_worth = worth;
                best = {SabaccMove::play, i, choice};
            }
        }
    }
    return best;
}

} // namespace swbfo::core
