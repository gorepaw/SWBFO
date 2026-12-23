#pragma once
// The Lugjack: the slot machines in towns' casinos and cantinas (a
// "gambling" service named "Slot Machine"; Galaxies called its slot machine
// the Standard Lugjack). Three reels and one payline. The server spins
// (ServiceRequest::slot_spin) and the client only shows what came up
// (InventorySync::slot_spin).
//
// The odds favour the player, a little: slot_return_to_player() is about
// 102.5% of what's bet, and most of that comes back in rare big wins, so a
// session's luck swamps the edge. (After 1,000 spins a player is ahead
// only about 55% of the time.) core/tests/slots_test.cpp holds it there.

#include <array>
#include <cstdint>
#include <span>

namespace swbfo::core {

// A reel's symbols (game/ui/slot_machine_screen.gd draws them with
// Battlefront II's HUD art). The four emblems pair up by war: the
// Galactic Civil War's (Rebel, Imperial) and the Clone Wars' (Republic,
// Separatist).
enum class SlotSymbol : uint8_t { detonator, rebel, imperial, republic, separatist, saber, holocron };
inline constexpr int slot_symbol_count = 7;

// Each reel's stops: how many of each symbol, in SlotSymbol order (64 in all).
inline constexpr std::array<int, slot_symbol_count> slot_reel_weights{24, 8, 8, 8, 8, 5, 3};
inline constexpr int slot_reel_stops = 64;

// The bets a machine takes, in credits.
inline constexpr std::array<int64_t, 4> slot_bets{10, 25, 50, 100};
// The least time between one player's spins, in seconds (the reels' show).
inline constexpr double slot_spin_interval = 2.0;
// Each pull also earns this much standing with the town whose machine it
// is (GameServer::town_at, as a quest's giver's town): a trickle, quietly.
inline constexpr int64_t slot_pull_reputation = 1;

using SlotReels = std::array<SlotSymbol, 3>;

// The symbol at a reel's stop (0 .. slot_reel_stops - 1; others wrap).
SlotSymbol slot_symbol_at(int stop);

// What a line pays, as a multiple of the bet returned (0: lost; 1: the bet
// back). The best one line pays; they don't add up.
int slot_payout(const SlotReels& reels);

// A row of the pay table, best first (as the machine shows it).
struct SlotPayRow {
    const char* name;
    int multiplier;
    // What the row shows: three symbols, -1 for "any".
    std::array<int8_t, 3> shows;
};
std::span<const SlotPayRow> slot_pay_table();

// The share of what's bet that comes back, on average, worked out exactly
// from every line the reels can show.
double slot_return_to_player();

// The chance a spin pays anything (the bet back included).
double slot_hit_rate();

bool is_slot_bet(int64_t credits);

} // namespace swbfo::core
