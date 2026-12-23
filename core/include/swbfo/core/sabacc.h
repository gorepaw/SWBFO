#pragma once
// Sabacc, as the casinos' tables play it (a "gambling" service named "Sabacc
// Table"): Knights of the Old Republic II's Pazaak, played to the old
// stories' 23 (docs/SABACC.md).
//
// Each player has a side deck of 10 cards (inventory items, Kind =
// sabacc_card) and draws a hand of 4 from it at the start of a match; the
// table deck is green cards 1-12, four of each, shuffled each set. On your
// turn a table card is dealt to your board; you may play one card from your
// hand, then end your turn or stand. Over 23 when your turn ends, you bust
// and lose the set. When both have stood, the higher total wins it; exactly
// -23 counts as a perfect 23 (other negative totals are just low). Nine
// cards on your board without busting wins the set outright. A tie is
// pushed, unless one player played the Tiebreaker. First to win 3 sets
// wins the match.
//
// SabaccMatch is the rules, deterministic for a seed; sabacc_ai_move is the
// house's (and a missing player's) play. The server runs both
// (server_sabacc.cpp).

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace swbfo::core {

enum class SabaccCardType : uint8_t {
    table,       // a green table-deck card, 1-12
    plus,        // +1 .. +7 (blue)
    minus,       // -1 .. -7 (red)
    flip,        // ±1 .. ±7: + or - as it's played
    flip_2_4,    // gold: turns over the sign of every 2 and 4 on your board
    flip_3_6,    // gold: ... every 3 and 6
    flip_5_7,    // gold: ... every 5 and 7
    double_,     // gold: the last card on your board again, sign and all
    tiebreaker,  // gold: ±1, and a tied set goes to whoever played it
    variable,    // gold: +1, -1, +2 or -2 as it's played
};

struct SabaccCard {
    SabaccCardType type = SabaccCardType::table;
    int value = 0;  // table 1-12; plus/minus/flip 1-7; tiebreaker 1; others 0
    // A side card's item's grade (ItemGrade: 0 Flawed ... 3 Exceptional, its
    // sabacc_finishes): only how it looks at the table.
    uint8_t grade = 0;
    // The emblems fitted to its item (their item ids, docs/SABACC.md,
    // Emblems): what playing it pays, and its show. The rules ignore them.
    std::vector<std::string> emblems;

    friend bool operator==(const SabaccCard&, const SabaccCard&) = default;
};

inline constexpr int sabacc_target = 23;
inline constexpr int sabacc_board_size = 9;
inline constexpr int sabacc_hand_size = 4;
inline constexpr int sabacc_side_deck_size = 10;
inline constexpr int sabacc_table_high = 12;     // the table deck's highest card
inline constexpr int sabacc_table_copies = 4;    // of each
inline constexpr int sabacc_side_high = 7;       // the side cards' highest
inline constexpr int sabacc_sets_to_win = 3;
inline constexpr int sabacc_most_sets = 12;      // then the match ends on sets won (pushes can repeat)

// A side card from its item's spec (an ItemDef's Card: "plus 3", "minus 7",
// "flip 2", "flip_2_4", "flip_3_6", "flip_5_7", "double", "tiebreaker",
// "variable"); nothing if it isn't one.
std::optional<SabaccCard> sabacc_card_from_spec(std::string_view spec);
std::string sabacc_card_spec(const SabaccCard& card);
// How it's written on the card: "7" (table), "+3", "-3", "±3", "2&4",
// "3&6", "5&7", "D", "±1T", "1±2".
std::string sabacc_card_label(const SabaccCard& card);
// The ways it can be played: 2 for a flip or the Tiebreaker (0 +, 1 -), 4
// for the Variable (+1, -1, +2, -2), else 1.
int sabacc_card_choices(const SabaccCard& card);
// What a played card adds as chosen (0 for the gold flips and the Double,
// whose effect depends on the board).
int sabacc_card_value(const SabaccCard& card, int choice);

// A total's worth: exactly -23 counts as 23.
int sabacc_score(int total);

struct SabaccPlaced {
    SabaccCard card;
    int value = 0;           // what it counts for now (signed; the gold flips turn some over)
    bool from_hand = false;
};

struct SabaccSide {
    std::vector<SabaccPlaced> board;
    std::vector<SabaccCard> hand;  // what's left of the 4 drawn
    bool standing = false;
    bool tiebreaker = false;  // played the Tiebreaker this set
    int sets = 0;
    int total() const;
};

enum class SabaccPhase : uint8_t { turn, set_over, match_over };

// How the last set ended, for showing it.
enum class SabaccSetEnd : uint8_t { none, scores, bust, nine_cards, tiebreaker, push, forfeit };

class SabaccMatch {
public:
    // Each player's side deck (up to sabacc_side_deck_size cards; a hand of
    // sabacc_hand_size is drawn from it). `first` starts the first set (-1:
    // chosen at random). `sets_to_win`: 1 for a practice hand.
    SabaccMatch(const std::vector<SabaccCard>& deck0, const std::vector<SabaccCard>& deck1, uint64_t seed,
                int sets_to_win = sabacc_sets_to_win, int first = -1);

    const SabaccSide& side(int player) const { return sides_[size_t(player & 1)]; }
    SabaccPhase phase() const { return phase_; }
    int turn() const { return turn_; }                // whose turn it is
    bool played_this_turn() const { return played_; }
    int set_number() const { return set_number_; }    // 1, 2, ...
    int sets_to_win() const { return sets_to_win_; }
    int set_winner() const { return set_winner_; }    // the last set's (-1: pushed)
    SabaccSetEnd set_end() const { return set_end_; }
    int winner() const { return winner_; }            // the match's, once over (-1: drawn)
    int table_left() const { return int(deck_.size() - next_card_); }
    // The table card the next turn draws (0: the table is reshuffled first).
    int next_table_card() const { return next_card_ < deck_.size() ? deck_[next_card_] : 0; }

    // A player's moves; each returns "" if it's allowed, else why not.
    std::string play(int player, size_t hand_index, int choice);
    std::string end_turn(int player);
    std::string stand(int player);
    void forfeit(int player);
    // After a set: deal the next one.
    void next_set();

private:
    void begin_turn(int player);
    void finish_turn(int player, bool stand);
    void end_set(int winner, SabaccSetEnd how);
    void shuffle_table();

    std::array<SabaccSide, 2> sides_;
    std::vector<int> deck_;
    size_t next_card_ = 0;
    std::mt19937_64 rng_;
    SabaccPhase phase_ = SabaccPhase::turn;
    int turn_ = 0;
    bool played_ = false;
    int set_number_ = 1;
    int sets_to_win_ = sabacc_sets_to_win;
    int set_starter_ = 0;
    int set_winner_ = -1;
    SabaccSetEnd set_end_ = SabaccSetEnd::none;
    int winner_ = -1;
};

// The house's play (and a player's, timed out): on `player`'s turn, a card
// to play (if any is worth it this turn), else whether to end the turn or
// stand.
struct SabaccMove {
    enum Kind : uint8_t { play, end_turn, stand } kind = end_turn;
    size_t hand_index = 0;
    int choice = 0;
};
SabaccMove sabacc_ai_move(const SabaccMatch& match, int player);

// --- at the tables (server_sabacc.cpp) ---------------------------------------
//
// A match is for a stake, from each player. Against another player the winner
// takes both. Against the house (when no one else is there) the house plays a
// copy of your own side deck, so better cards don't make it a money farm, and
// pays a twentieth over on a win: between equal hands that's 102.5% back on
// average, like the Lugjack's (slots.h), at a match's pace. A drawn match
// gives the stakes back. A practice hand (the tutorial) is one set, for
// nothing.
inline constexpr std::array<int64_t, 4> sabacc_stakes{20, 40, 100, 200};
inline constexpr int64_t sabacc_house_bonus(int64_t stake) { return stake / 20; }
inline constexpr double sabacc_turn_time = 45.0;   // s a player has for a turn against a player (then the house plays it)
inline constexpr double sabacc_house_pace = 1.0;   // s between the house's moves
inline constexpr double sabacc_set_pause = 2.5;    // s a set's end shows before the next is dealt
inline constexpr double sabacc_end_pause = 6.0;    // s a match's end shows before the table's free

// The side deck the tutorial lends, and the quest gives (docs/SABACC.md):
// +1 .. +5 and -1 .. -5.
std::vector<SabaccCard> sabacc_starter_deck();

// Emblems (docs/SABACC.md, Emblems): each emblem on a card you play in a
// staked match pays this many Faction Points, and as much standing with its
// reputation. In full (sabacc_emblem_pay) for the first
// sabacc_emblem_full_day a day; then sabacc_emblem_pay x full_day /
// `paid_today` (what emblems paid today so far), rounded, never below 1:
// 5 at 1,000, 2 at 2,500, 1 from about 3,300.
inline constexpr int64_t sabacc_emblem_pay = 10;
inline constexpr int64_t sabacc_emblem_full_day = 500;
int64_t sabacc_emblem_payout(int64_t paid_today);
// The FieldAction a played card's flourishes show at the table, for everyone
// in sight: this and their emblem ids, comma-separated (each drawn from
// game/professions/action_looks.ini by its id; one voice to a card).
inline constexpr std::string_view sabacc_emblem_action = "emblems:";

} // namespace swbfo::core
