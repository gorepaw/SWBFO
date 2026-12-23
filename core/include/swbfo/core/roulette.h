#pragma once
// The Jubilee Wheel: the roulette wheels in towns' casinos (a "gambling"
// service named "Roulette Wheel"; Galaxies called its roulette the Jubilee
// Wheel). A single-zero wheel of 37 pockets, one bet a spin. The server
// spins (ServiceRequest::roulette_spin, the bet's spot in `id`) and the
// client only shows where the ball fell (InventorySync::roulette_spin).
//
// Like the Lugjack (slots.h) the odds lean a little the player's way, but
// never by enough to farm:
//   - a number pays 37 to 1 (38 back): 38/37, about 102.7%, with the wild
//     swings of a 1-in-37 shot;
//   - the outside bets pay as usual (a colour, odd/even, low/high 1 to 1;
//     a dozen or column 2 to 1), and when the ball falls on the zero (the
//     Jubilee) they come back with a tenth on top: 37.1/37, about 100.3%.
// The edge is about the same fraction of a spin's swing for every bet (the
// slots' or less), so a player is ahead after 1,000 spins only 52-56% of
// the time whatever they back. One bet a spin keeps it so: with several, a
// player could cover every pocket and take the edge without risk.
// core/tests/roulette_test.cpp holds all of this.

#include <array>
#include <cstdint>
#include <string_view>

namespace swbfo::core {

inline constexpr int roulette_pockets = 37;  // 0 .. 36

// The pockets round the wheel, clockwise from the zero (the single-zero
// wheel's order, as Galaxies' wheel shows it).
inline constexpr std::array<int, roulette_pockets> roulette_wheel{
    0, 32, 15, 19, 4, 21, 2, 25, 17, 34, 6, 27, 13, 36, 11, 30, 8, 23, 10,
    5, 24, 16, 33, 1, 20, 14, 31, 9, 22, 18, 29, 7, 28, 12, 35, 3, 26};

// The stakes a wheel takes, in credits (tenths of each are whole credits).
inline constexpr std::array<int64_t, 4> roulette_stakes{10, 20, 50, 100};
// The least time between one player's spins, in seconds (the wheel's show).
inline constexpr double roulette_spin_interval = 6.0;
// Each spin also earns this much standing with the town whose wheel it is
// (as a Lugjack's pull: slot_pull_reputation).
inline constexpr int64_t roulette_spin_reputation = 1;

// A number's colour: blue (where a common wheel has red) or orange (black).
// The zero is neither.
bool roulette_blue(int pocket);

// A bet's spot: "n0" .. "n36" (a number), "blue", "orange", "odd", "even",
// "low" (1-18), "high" (19-36), "d1" .. "d3" (dozens), "c1" .. "c3"
// (columns: c1 holds 1, 4, 7 ... 34).
bool is_roulette_spot(std::string_view spot);
bool is_roulette_stake(int64_t credits);

// What `stake` on `spot` returns when the ball falls in `pocket` (0: lost).
int64_t roulette_return(std::string_view spot, int pocket, int64_t stake);

// The share of what's bet on `spot` that comes back on average, exactly
// (each pocket as likely), for a stake of `stake`.
double roulette_return_to_player(std::string_view spot, int64_t stake = 10);

} // namespace swbfo::core
