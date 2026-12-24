#pragma once

// The placement editor's file side (docs/HUB_EDITOR.md): a hub's placed
// things (its people, service points, terminals, workbenches, quartermasters,
// recruiters, lairs and camps) traced to the .ini section each came from, and
// that section's keys rewritten in place, every other line, comment and line
// ending kept as it was.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

// What a placed thing is: which of the hub's lists it's in. Each is one
// .ini section with a Position (Galaxies x z), maybe a Height and a Yaw.
enum class HubPlaceKind : uint8_t {
    person,            // [npc]: HubConfig::people (an entity of its own)
    vendor,            // [vendor] and [service]: HubConfig::vendors
    mission_terminal,  // HubConfig::mission_terminals
    workbench,         // HubConfig::workbenches
    quartermaster,     // HubConfig::quartermasters
    recruiter,         // HubConfig::recruiters
    lair,              // WorldSpawns::lairs (a spawns file's)
    camp,              // WorldSpawns::camps
};
inline constexpr uint8_t hub_place_kinds = 8;
// Its section's name as the files write it ("npc", "mission_terminal"...;
// a vendor's "vendor", though a [service] is one too).
std::string_view hub_place_kind_name(HubPlaceKind kind);
// Whether the game reads a Yaw for it (people only: the rest are points).
bool hub_place_has_yaw(HubPlaceKind kind);

// Where one came from: the `index`th of its kind's list, written in `file`
// as the `section`th section (Ini's numbering: 0 is the text before any
// header, so the first [section] is 1).
struct HubSource {
    HubPlaceKind kind = HubPlaceKind::person;
    uint32_t index = 0;
    std::filesystem::path file;
    size_t section = 0;
};

// The headers in an .ini text, as Ini::parse counts them (a trimmed line
// that starts with '[' and ends with ']'): the line (from 1) of each, the
// first [section]'s first.
std::vector<int> ini_header_lines(std::string_view text);

// A key of a section set to `value`, or taken out (no value).
struct IniKeyEdit {
    std::string key;
    std::optional<std::string> value;
};
// `text` with section `section`'s keys edited: a key there (its last line,
// case ignored) gets the new value after its own "Key = " as written;
// one that isn't goes in after the section's Position line (else its last
// key line); a removed one's lines go. Its other lines, every other section
// and the file's line endings (CRLF or LF) are kept. Throws
// std::runtime_error if there's no such section.
std::string edit_ini_section(std::string_view text, size_t section, std::span<const IniKeyEdit> edits);

// A game-space point as the files write it: Galaxies x z (x negated), two
// decimals ("-115.54 -5259.57").
std::string galaxies_point_text(Vec3 game);
// A game yaw as a file's Yaw (degrees, Galaxies': facing +Z at 0, toward +X;
// in [0, 360), one decimal, "0" for none): HubPerson's own turned back.
std::string galaxies_yaw_text(double game_yaw);
// A height as a Height line's value (two decimals).
std::string height_text(double y);

// The git checkout a file's in (the folder holding .git), if any: hub files
// are edited only in a developer's checkout, where they become a diff.
std::optional<std::filesystem::path> checkout_root(const std::filesystem::path& file);

// Reads and writes a file whole, bytes as they are. write_file_text writes
// beside it and renames over it, so a failure leaves the old file. Both
// throw std::runtime_error.
std::string read_file_text(const std::filesystem::path& path);
void write_file_text(const std::filesystem::path& path, std::string_view text);

} // namespace swbfo::core
