#pragma once

// Installing the launcher on the machine (docs/DISTRIBUTION.md, Installing):
// per user, no admin. SWBFO-Setup.exe is launcher.exe with its launcher.cfg
// appended (an overlay); run from anywhere, it copies itself into the install
// folder (default %LOCALAPPDATA%\Programs\SWBFO), writes the cfg, adds Desktop
// and Start menu shortcuts and an entry in Windows' installed apps, and starts
// from there. A folder set up the old way (the bootstrap zip, unzipped) moves
// into the install folder instead, or is registered where it is.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace swbfo::launcher {

// The overlay at the end of SWBFO-Setup.exe: <cfg bytes><u32 LE length>"SWBFOCFG"
// (tools/release/publish.py writes it).
struct Overlay {
    std::string cfg;
    uint64_t exe_size = 0;  // the launcher's own bytes, before the overlay
};
std::optional<Overlay> read_overlay(const std::filesystem::path& exe);
std::string overlay_bytes(const std::string& cfg);  // what follows the exe
// Copies `exe` without its overlay (if any) to `dest`. Returns an error, or empty.
std::string copy_launcher(const std::filesystem::path& exe, const std::filesystem::path& dest);

// %LOCALAPPDATA%\Programs\SWBFO.
std::filesystem::path default_install_dir();
// Where to install for a folder the player picked: the folder itself if it's
// empty or already called SWBFO, otherwise a SWBFO folder inside it.
std::filesystem::path install_target(const std::filesystem::path& picked);
// The folder holds (some of) an install: a launcher.cfg or a game folder.
bool holds_install(const std::filesystem::path& dir);
bool same_folder(const std::filesystem::path& a, const std::filesystem::path& b);
// `inner` is `outer` or inside it.
bool folder_within(const std::filesystem::path& inner, const std::filesystem::path& outer);

// The top-level names in `dir` that belong to an install, for moving and
// removing: the known ones and the top level of state/installed.json's
// files. Never launcher.exe (the running one is copied, not moved) and never
// anything else that happens to share the folder.
std::vector<std::string> install_entries(const std::filesystem::path& dir);

using MoveProgress = std::function<void(uint64_t done, uint64_t total, const std::string& name)>;
// Moves `from`'s install entries into `to` (created if needed). On one drive
// each entry is renamed (instant); across drives everything is copied first
// and the originals removed only once all of it is there. Returns an error,
// or empty; on an error nothing has moved.
std::string move_install(const std::filesystem::path& from, const std::filesystem::path& to,
                         const MoveProgress& progress = {});

// Bytes under `dir`.
uint64_t folder_bytes(const std::filesystem::path& dir);
// The install's own bytes (its entries and the launcher), for the installed-apps size.
uint64_t install_bytes(const std::filesystem::path& dir);

// Windows' installed-apps entry (HKCU\...\Uninstall\SWBFO) and the shortcuts.
std::optional<std::filesystem::path> registered_install();
// Throws std::runtime_error.
void register_install(const std::filesystem::path& dir, bool desktop_shortcut, uint64_t bytes);
// Refreshes the entry's version and size, if `dir` is the registered install.
void update_registration(const std::filesystem::path& dir, const std::string& version,
                         std::optional<uint64_t> bytes = std::nullopt);
// Removes the entry and the shortcuts (only shortcuts pointing into `dir`).
void unregister_install(const std::filesystem::path& dir);

// Deletes the install in `dir`: its entries, the launcher and its leftovers,
// then the folder if that leaves it empty. `keep_assets` keeps what extraction
// made (game/imported_assets, state/ without the sign-in) for a reinstall
// there. Returns an error, or empty.
std::string remove_install(const std::filesystem::path& dir, bool keep_assets);

} // namespace swbfo::launcher
