// The Lugjack's reels and pay table (slots.h).
#include "swbfo/core/slots.h"

#include <algorithm>

namespace swbfo::core {

namespace {

using S = SlotSymbol;

// The pay table (slots.h): what each line pays, times the bet.
constexpr int pays_holocrons = 500;
constexpr int pays_sabers = 100;
constexpr int pays_emblems = 15;      // three of one emblem
constexpr int pays_two_holocrons = 10;
constexpr int pays_detonators = 7;
constexpr int pays_two_sabers = 5;
constexpr int pays_one_war = 4;       // three emblems of one war, mixed
constexpr int pays_one_saber = 1;     // the bet back

constexpr int8_t any = -1;
constexpr int8_t sym(S s) { return int8_t(s); }

constexpr std::array<SlotPayRow, 8> pay_table{{
    {"Three Holocrons", pays_holocrons, {sym(S::holocron), sym(S::holocron), sym(S::holocron)}},
    {"Three Lightsabers", pays_sabers, {sym(S::saber), sym(S::saber), sym(S::saber)}},
    {"Three of one emblem", pays_emblems, {sym(S::imperial), sym(S::imperial), sym(S::imperial)}},
    {"Any two Holocrons", pays_two_holocrons, {sym(S::holocron), sym(S::holocron), any}},
    {"Three Thermal Detonators", pays_detonators, {sym(S::detonator), sym(S::detonator), sym(S::detonator)}},
    {"Any two Lightsabers", pays_two_sabers, {sym(S::saber), sym(S::saber), any}},
    {"Three emblems of one war", pays_one_war, {sym(S::rebel), sym(S::imperial), sym(S::rebel)}},
    {"Any Lightsaber", pays_one_saber, {sym(S::saber), any, any}},
}};

bool is_emblem(S s) { return s == S::rebel || s == S::imperial || s == S::republic || s == S::separatist; }

// 0: the Galactic Civil War's; 1: the Clone Wars'.
int war_of(S s) { return s == S::rebel || s == S::imperial ? 0 : 1; }

} // namespace

SlotSymbol slot_symbol_at(int stop) {
    stop %= slot_reel_stops;
    if (stop < 0) stop += slot_reel_stops;
    for (int i = 0; i < slot_symbol_count; ++i) {
        if (stop < slot_reel_weights[size_t(i)]) return SlotSymbol(i);
        stop -= slot_reel_weights[size_t(i)];
    }
    return SlotSymbol::detonator;  // (unreachable: the weights add up to slot_reel_stops)
}

int slot_payout(const SlotReels& reels) {
    const S a = reels[0], b = reels[1], c = reels[2];
    if (a == b && b == c) {
        switch (a) {
        case S::holocron: return pays_holocrons;
        case S::saber: return pays_sabers;
        case S::detonator: return pays_detonators;
        default: return pays_emblems;
        }
    }
    const auto count = [&](S s) { return int(std::count(reels.begin(), reels.end(), s)); };
    int best = 0;
    if (count(S::holocron) == 2) best = std::max(best, pays_two_holocrons);
    if (count(S::saber) == 2) best = std::max(best, pays_two_sabers);
    if (is_emblem(a) && is_emblem(b) && is_emblem(c) && war_of(a) == war_of(b) && war_of(b) == war_of(c)) {
        best = std::max(best, pays_one_war);
    }
    if (count(S::saber) == 1) best = std::max(best, pays_one_saber);
    return best;
}

std::span<const SlotPayRow> slot_pay_table() { return pay_table; }

namespace {

// Each line's odds and pay, summed: {return, hit rate}.
std::pair<double, double> every_line() {
    double paid = 0, hits = 0;
    const double all = double(slot_reel_stops) * slot_reel_stops * slot_reel_stops;
    for (int i = 0; i < slot_symbol_count; ++i) {
        for (int j = 0; j < slot_symbol_count; ++j) {
            for (int k = 0; k < slot_symbol_count; ++k) {
                const double odds = double(slot_reel_weights[size_t(i)]) * slot_reel_weights[size_t(j)] *
                                    slot_reel_weights[size_t(k)] / all;
                const int pays = slot_payout({SlotSymbol(i), SlotSymbol(j), SlotSymbol(k)});
                paid += odds * pays;
                if (pays > 0) hits += odds;
            }
        }
    }
    return {paid, hits};
}

} // namespace

double slot_return_to_player() { return every_line().first; }

double slot_hit_rate() { return every_line().second; }

bool is_slot_bet(int64_t credits) {
    return std::find(slot_bets.begin(), slot_bets.end(), credits) != slot_bets.end();
}

} // namespace swbfo::core
