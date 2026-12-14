#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace swbfo::core {

// Match telemetry (Stage 11): what a finished battle looked like, kept so
// faction, map and mode balance can be read off many of them. Hubs record
// one per battle (CharacterStore::record_match); `swbfo_server --telemetry`
// prints the summary.

struct MatchParticipant {
    std::string name;
    int team = -1;    // 0 or 1: the match's sides (MatchTelemetry::teams); 2: natives
    bool bot = false;
    uint16_t kills = 0, deaths = 0, captures = 0;
    std::string primary_weapon;                    // the loadout's
    std::map<std::string, uint16_t> weapon_kills;  // kills by weapon ("vehicle:<its class>": from one)
};

// A space battle's side, watched for what summoned ships do to it
// (docs/SHIPS.md, Monitoring the bottleneck): its ships aloft and how they
// got there, its pads, the enemy systems it destroyed and its players' deaths
// aloft. A pilot is "aloft" at a flyer's controls (landed in a hangar too).
struct SpaceSideTelemetry {
    uint16_t peak_aloft = 0;          // its pilots at once, at most
    double average_aloft = 0;         // ...on average (sampled each second)
    double average_bots_aloft = 0;    // ...of them bots
    double share_aloft = 0;           // of its soldiers alive, the share flying (on average)
    std::map<std::string, uint16_t> summons;  // ships summoned, by role (ship_roles)
    uint16_t loaner_launches = 0;     // a hangar's loaners flown out
    uint16_t pads_refused = 0;        // summons refused: the pad taken, or too small
    uint16_t pad_launches = 0;        // summoned ships flown off their pads...
    double pad_seconds = 0;           // ...after this long on them, summed
    // Enemy ship systems it destroyed (its kills: a soldier in a starfighter
    // or a transport's seat, on foot, or anything else: a turret, a link).
    uint16_t systems_from_ships = 0, systems_on_foot = 0, systems_other = 0;
    double first_system = -1;         // seconds into the match it destroyed its first (-1: none)
    uint16_t player_deaths_aloft = 0; // its players' (not bots') deaths flying...
    double player_seconds_aloft = 0;  // ...and their seconds flying
    // Orbital Assault: its bots sent back to spawn from its own capital ship's
    // hangar, no pad free for them there (GameClient::redeploy). Not stored.
    uint16_t pilots_redeployed = 0;
    // ... and from the enemy's, a boarder done there, as a death. Not stored.
    uint16_t boarders_redeployed = 0;

    friend bool operator==(const SpaceSideTelemetry&, const SpaceSideTelemetry&) = default;
};

struct MatchTelemetry {
    int64_t id = 0;        // the store's; 0 before it's recorded
    int64_t ended_at = 0;  // Unix seconds
    std::string battlefield;  // its battle id (kamino_cw@1flag)
    std::string map;          // its name (Kamino)
    std::string mode;         // core::game_mode_id
    std::string era;          // "gcw" or "cw"
    bool space = false;
    std::array<std::string, 2> teams;  // the sides' names (Rebellion, Empire...)
    int winner = -1;                   // 0 or 1; -1: a draw
    std::array<double, 2> tickets{};   // reinforcements left
    std::array<double, 2> scores{};    // space points, flag captures or Deathmatch kills
    double duration = 0;               // seconds live
    uint16_t captures = 0;             // posts taken or neutralized, flags captured
    std::vector<MatchParticipant> participants;
    // A space battle's sides, watched (docs/SHIPS.md); recorded since the
    // ships overhaul (false: a battle from before, or on the ground).
    bool space_monitored = false;
    std::array<SpaceSideTelemetry, 2> space_sides{};

    int player_count() const;
    int bot_count() const;
};

// The era of a match between these sides: Clone Wars if either is the
// Republic's or the Separatists', else the Galactic Civil War.
std::string era_of(const std::array<std::string, 2>& teams);

// "name=3;other=1" and back (weapon kills, as stored).
std::string encode_weapon_kills(const std::map<std::string, uint16_t>& kills);
std::map<std::string, uint16_t> decode_weapon_kills(const std::string& text);

// Win/loss counts for something (a faction, a map...).
struct WinStats {
    std::string key;
    int matches = 0, wins = 0, losses = 0, draws = 0;
    double win_rate() const { return matches > 0 ? double(wins) / matches : 0.0; }
};

struct MapStats {
    std::string map;  // its battlefield's name
    std::string mode;
    std::string era;
    int matches = 0;
    std::array<std::string, 2> teams;  // as fought: the first [team] and the second
    std::array<int, 2> wins{};
    int draws = 0;
    double average_duration = 0;       // seconds
    std::array<double, 2> average_tickets{};
};

struct WeaponStats {
    std::string weapon;
    int kills = 0;
    int carried = 0;  // participants whose primary it was
};

// A faction's space battles, from those watched (docs/SHIPS.md): averages per
// battle, totals where said.
struct SpaceFactionStats {
    std::string faction;
    int matches = 0;
    double peak_aloft = 0, average_aloft = 0, average_bots_aloft = 0, share_aloft = 0;
    std::map<std::string, int> summons;  // totals, by role
    double loaner_launches = 0, pads_refused = 0;
    double pad_wait = 0;                 // seconds on a pad before flying off, over every launch
    int systems_from_ships = 0, systems_on_foot = 0, systems_other = 0;  // totals
    double first_system = -1;            // seconds, over the battles it destroyed one in (-1: none)
    double player_deaths_per_minute_aloft = 0;
    double player_minutes_aloft = 0;     // total
};

struct TelemetryReport {
    int matches = 0;
    int player_slots = 0, bot_slots = 0;
    double average_duration = 0;
    std::vector<WinStats> factions;   // by faction name
    std::vector<WinStats> modes;      // by mode id, wins counted for the first side
    std::vector<MapStats> maps;       // by map, mode and era
    std::vector<WeaponStats> weapons; // by kills, most first
    double player_kd = 0;             // players' (not bots') kills per death
    double bot_kd = 0;
    std::vector<SpaceFactionStats> space;  // by faction, of the space battles watched
};

TelemetryReport summarize_telemetry(std::span<const MatchTelemetry> matches);
// The report as text, for the server's console (its space section too).
std::string format_telemetry_report(const TelemetryReport& report);
// Just its space section ("" with no space battles watched).
std::string format_space_report(const TelemetryReport& report);

} // namespace swbfo::core
