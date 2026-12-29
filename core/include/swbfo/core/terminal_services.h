#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

struct HubConfig;

// Galaxies' service terminals (admin report 350, the owner, 2026-12-29: a
// Mos Espa bazaar terminal and the same terminal in Mos Eisley, which the hub
// called a bank). Each Galaxies terminal template was one service, with its
// own model: terminal_bank.iff a bank, terminal_bazaar.iff the bazaar,
// terminal_mission*.iff a mission terminal of its kind, terminal_newsnet.iff
// the NewsNet. A hub's [service] or [mission_terminal] standing on one of the
// world snapshot's terminals (the bake's .objects.json, what the client draws
// there) must be that terminal's service, so its prompt and hologram match
// what Galaxies' players used it for.

// The service a Galaxies terminal template stands for: `section` the hub
// section ("service" or "mission_terminal"), `kind` its Type ("bank",
// "bazaar", "newsnet"; a mission terminal's "general", "artisan", ...).
// `optional`: a hub needn't serve every one (a starport's space terminals:
// one stands for its travel point). nullopt: not a service terminal (an
// elevator's, an HQ's, a quest's).
struct TerminalService {
    std::string section;
    std::string kind;
    std::vector<std::string> also;  // other kinds that are right on it (a space terminal: starport or travel)
    bool optional = false;
};
std::optional<TerminalService> galaxies_terminal_service(std::string_view template_name);

// A Galaxies terminal in a hub's world and what the hub makes of it.
struct TerminalCheck {
    enum class Verdict {
        ok,        // a hub entry on it is its service
        wrong,     // a hub entry on it is another service (a bank on a bazaar terminal)
        covered,   // none on it, but one of its service near it (a pair of bazaar terminals, one entry; one moved
                   // out of a nook to be reached)
        unserved,  // none: pressing E there does nothing
    };
    std::string template_name;  // object/tangible/terminal/shared_terminal_bazaar.iff
    Vec3 position;              // game space
    bool from_hub = false;      // drawn for a hub's Template (not Galaxies' snapshot)
    TerminalService service;
    Verdict verdict = Verdict::unserved;
    std::string placed_name, placed_kind;  // the hub entry on it (wrong: the one there; ok: the right one)
    std::string town;                      // the hub town it's in (within its radius); empty: out in the country
};

// How near a hub entry of its service must be to a terminal with none on it
// to be its entry (covered): a pair side by side served by one, or one moved
// a few meters out of a nook so players reach it (Theed's Rebel terminal, 5.6 m).
inline constexpr double terminal_moved_reach = 8.0;  // m

// Every service terminal in `bake`'s .objects.json and the hub entry on it
// (within `on` m across, and 2.5 m up or down where the entry has a Height).
// Empty if the bake has no .objects.json.
std::vector<TerminalCheck> check_terminal_services(const HubConfig& hub, const std::filesystem::path& bake,
                                                   double on = 1.0);

// The hub's terminal services (bank, bazaar, newsnet, mission terminals)
// standing on no Galaxies terminal in `bake`'s snapshot (drawn as nothing,
// or as a hologram: the hub's own).
struct PlacedTerminal {
    std::string name, section, kind;
    Vec3 position;  // game space
};
std::vector<PlacedTerminal> terminals_on_nothing(const HubConfig& hub, const std::filesystem::path& bake, double on = 1.0);

const char* verdict_name(TerminalCheck::Verdict verdict);

} // namespace swbfo::core
