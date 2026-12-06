#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace swbfo::core {

// What an Entertainer performs (docs/PROFESSIONS.md, Entertainer): a
// Dancer's dance and a Musician's song, chosen in the chat (/dance, /song)
// and sent with each performer (net::FieldPerformer::choice). Clients play
// the dance's Galaxies loop (game/rendering/soldier.gd) and the song's part
// for the Musician's instrument (game/rendering/field_effects.gd).

// A dance: its id (what /dance takes) and its name. Each is one of Galaxies'
// dance loops (all_b_dnc_<...>_loop, exported with every species); the names
// are ours, read from the clips'.
struct DanceStyle {
    std::string_view id;
    std::string_view name;
};
inline constexpr std::array<DanceStyle, 7> dance_styles{{
    {"basic", "Basic"},
    {"jazz", "Jazz"},
    {"tatooine", "Tatooine Jazz"},
    {"breakdance", "Breakdance"},
    {"tumble", "Tumble"},
    {"pei_yi", "Pei Yi"},
    {"goofy", "Goofy"},
}};

// A song: its id (the Galaxies samples' prefix: player_music/sample/
// <id>_<part>_main_lp.wav, a part for each family of instruments, all one
// length so a band plays together) and what /song calls it (its place in
// the list: Galaxies named them only by number, and skipped some).
inline constexpr std::array<std::string_view, 13> songs{
    "song01", "song02", "song03", "song04", "song05", "song06", "song07",
    "song08", "song09", "song10", "song12", "song16", "song19",
};

inline constexpr std::string_view default_dance = "basic";
inline constexpr std::string_view default_song = "song01";

// The dance named (its id or its name, any case); nullopt if none is.
inline std::optional<std::string_view> find_dance(std::string_view word) {
    const auto same = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            const char x = a[i] >= 'A' && a[i] <= 'Z' ? char(a[i] - 'A' + 'a') : a[i];
            const char y = b[i] >= 'A' && b[i] <= 'Z' ? char(b[i] - 'A' + 'a') : b[i];
            if (x != y && !((x == ' ' || x == '_') && (y == ' ' || y == '_'))) return false;
        }
        return true;
    };
    for (const DanceStyle& d : dance_styles) {
        if (same(word, d.id) || same(word, d.name)) return d.id;
    }
    return std::nullopt;
}

// The song /song <n> names (1 to songs.size()); nullopt otherwise.
inline std::optional<std::string_view> find_song(std::string_view word) {
    int n = 0;
    if (word.empty() || word.size() > 3) return std::nullopt;
    for (const char c : word) {
        if (c < '0' || c > '9') return std::nullopt;
        n = n * 10 + (c - '0');
    }
    if (n < 1 || n > int(songs.size())) return std::nullopt;
    return songs[size_t(n - 1)];
}

// A song's number in the list (1-based), 0 if it isn't one.
inline int song_number(std::string_view id) {
    for (size_t i = 0; i < songs.size(); ++i) {
        if (songs[i] == id) return int(i) + 1;
    }
    return 0;
}

} // namespace swbfo::core
