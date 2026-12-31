// The public galaxy data (docs/BACKEND.md, Public galaxy data): one JSON document read from the
// character database, opened read-only while the server keeps writing: faction balance,
// leaderboards and a profile per character, for the website's galaxy and character pages.
//
// Privacy: no account ids, emails, positions, inventories, credits or exact last-seen times.
// Left out: Game Masters (character extra "gm" = "1"), characters on staff accounts
// (ExportOptions::hidden_accounts) and characters with no account (test runs without sign-in).
// Bots have no saved characters.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>

#include "swbfo/core/items.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/structures.h"

namespace swbfo::pub {

inline constexpr size_t leaderboard_size = 100;
// A status file older than this many seconds is the server not running.
inline constexpr int64_t status_stale_seconds = 180;
// The most profile text a document carries (the Worker refuses a body over 1 MB).
inline constexpr size_t max_profile_bytes = 800 * 1024;

struct ExportOptions {
    std::filesystem::path database;
    const core::ProfessionBook* professions = nullptr;
    // Both given: the houses' Quality Score boards (docs/HOUSING.md, Quality).
    const core::ItemCatalog* catalog = nullptr;
    const core::StructureBook* structures = nullptr;
    std::optional<std::filesystem::path> status_file;  // none given: "status" is {"online":false}
    int64_t now = 0;                                   // unix seconds
    std::set<int64_t> hidden_accounts;                 // staff: their characters are left out
};

// The document. Throws std::runtime_error if the database can't be opened or read.
//   {"generated":<unix>,
//    "status":{...status file...} or {"online":false},
//    "factions":{"characters":{"empire":n,...,"none":n},"active_7d":{...}},
//    "leaderboards":[{"id","title","unit","entries":[{"name","faction","value","detail"?}]}],
//    "characters":[{"name",...profile...}],
//    "profiles_dropped":n}
std::string export_public(const ExportOptions& options);

}  // namespace swbfo::pub
