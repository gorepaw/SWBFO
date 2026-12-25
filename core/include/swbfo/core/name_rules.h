#pragma once

#include <string>
#include <string_view>

namespace swbfo::core {

// Character names (the rules on swbfo.com/rules): 2 to 20 characters, letters
// with spaces, hyphens, apostrophes and a few digits, starting with a letter;
// nothing offensive, and nothing that passes for the game's staff.
inline constexpr size_t character_name_min = 2;
inline constexpr size_t character_name_max = 20;

// Why a new character can't take `name` (said to the player), or "" when it can.
// Offensive words are caught through spacing, hyphens, apostrophes, repeated
// letters and digits standing in for letters ("F u-u-c k", "5h1t").
std::string character_name_problem(std::string_view name);

// Whether free text (a player-made quest's title and words: docs/HOUSING.md,
// H12) holds an offensive word, caught as names' are (digits for letters,
// repeated letters, marks inside a word, single letters spaced out).
bool offensive_text(std::string_view text);

} // namespace swbfo::core
