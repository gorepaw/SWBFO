// The Jubilee Wheel's bets and what they pay (roulette.h).
#include "swbfo/core/roulette.h"

#include <algorithm>
#include <charconv>

namespace swbfo::core {

namespace {

constexpr int64_t number_returns = 38;  // 37 to 1, and the stake
constexpr int64_t even_returns = 2;     // 1 to 1
constexpr int64_t third_returns = 3;    // 2 to 1 (a dozen, a column)

// "n17" -> 17; -1 if it isn't a number's spot.
int number_of(std::string_view spot) {
    if (spot.size() < 2 || spot.size() > 3 || spot[0] != 'n') return -1;
    int n = -1;
    const auto [end, error] = std::from_chars(spot.data() + 1, spot.data() + spot.size(), n);
    if (error != std::errc{} || end != spot.data() + spot.size() || n < 0 || n >= roulette_pockets) return -1;
    if (spot.size() == 3 && spot[1] == '0') return -1;  // ("n07": one spelling a spot)
    return n;
}

// For an outside bet: whether `pocket` (1-36) wins it; -1 if `spot` isn't one.
int outside_wins(std::string_view spot, int pocket) {
    if (spot == "blue") return roulette_blue(pocket);
    if (spot == "orange") return !roulette_blue(pocket);
    if (spot == "odd") return pocket % 2 == 1;
    if (spot == "even") return pocket % 2 == 0;
    if (spot == "low") return pocket <= 18;
    if (spot == "high") return pocket >= 19;
    if (spot.size() == 2 && (spot[0] == 'd' || spot[0] == 'c') && spot[1] >= '1' && spot[1] <= '3') {
        const int which = spot[1] - '1';
        return spot[0] == 'd' ? (pocket - 1) / 12 == which : (pocket - 1) % 3 == which;
    }
    return -1;
}

bool is_third(std::string_view spot) { return spot.size() == 2 && (spot[0] == 'd' || spot[0] == 'c'); }

} // namespace

bool roulette_blue(int pocket) {
    // A common wheel's red numbers.
    constexpr std::array<int, 18> blue{1, 3, 5, 7, 9, 12, 14, 16, 18, 19, 21, 23, 25, 27, 30, 32, 34, 36};
    return std::find(blue.begin(), blue.end(), pocket) != blue.end();
}

bool is_roulette_spot(std::string_view spot) { return number_of(spot) >= 0 || outside_wins(spot, 1) >= 0; }

bool is_roulette_stake(int64_t credits) {
    return std::find(roulette_stakes.begin(), roulette_stakes.end(), credits) != roulette_stakes.end();
}

int64_t roulette_return(std::string_view spot, int pocket, int64_t stake) {
    if (pocket < 0 || pocket >= roulette_pockets || stake <= 0) return 0;
    if (const int n = number_of(spot); n >= 0) return n == pocket ? stake * number_returns : 0;
    if (pocket == 0) {
        // The Jubilee: an outside bet comes back with a tenth on top.
        return outside_wins(spot, 1) >= 0 ? stake + stake / 10 : 0;
    }
    const int wins = outside_wins(spot, pocket);
    if (wins <= 0) return 0;
    return stake * (is_third(spot) ? third_returns : even_returns);
}

double roulette_return_to_player(std::string_view spot, int64_t stake) {
    int64_t back = 0;
    for (int pocket = 0; pocket < roulette_pockets; ++pocket) back += roulette_return(spot, pocket, stake);
    return double(back) / double(stake * roulette_pockets);
}

} // namespace swbfo::core
