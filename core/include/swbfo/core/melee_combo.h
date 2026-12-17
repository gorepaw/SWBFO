#pragma once

#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace swbfo::core {

// Battlefront II's melee combos as the game plays them (docs/JEDI.md): the
// state machine its saber heroes fight by, read from the .combo files bf2tool
// export-combos writes (game/imported_assets/combos). A state plays a clip,
// deals its Attacks' damage in their frame windows, and leaves by its
// Transitions: one with an If() block whose conditions hold (a button pressed
// in a time window, a posture, thrust, energy), at once if the block has a
// Break(), else when the state ends; one without, when the state ends. Times
// in the file are seconds, or frames ("Frames", 30 a second), or seconds
// before the state's end ("FromEnd").

// Postures, as a mask (ComboCondition::postures, ComboState::posture).
enum ComboPosture : uint16_t {
    combo_stand = 1 << 0,
    combo_crouch = 1 << 1,
    combo_prone = 1 << 2,
    combo_sprint = 1 << 3,
    combo_jump = 1 << 4,
    combo_jet = 1 << 5,
    combo_roll = 1 << 6,
    combo_thrown = 1 << 7,
    combo_fall = 1 << 8,
    combo_any_posture = 0x1ff,
};

enum class ComboButton : uint8_t { none, fire, fire_secondary, crouch, jump, sprint, reload };
enum class ComboEdge : uint8_t { press, down, hold, release };
enum class ComboCompare : uint8_t { none, less, less_equal, greater, greater_equal, equal };

// An If() or Or() block: all of it must hold.
struct ComboCondition {
    double break_after = -1;  // s into the state it may leave early; -1: only when the state ends
    double time_start = 0;    // s: the window a button press counts in
    double time_end = std::numeric_limits<double>::infinity();
    bool time_end_from_end = false;  // time_end is that long before the state's end
    uint16_t postures = 0;           // 0: any
    ComboButton button = ComboButton::none;
    ComboEdge edge = ComboEdge::press;
    ComboCompare thrust_compare = ComboCompare::none;
    double thrust = 0;  // 0..1, how hard the stick is pushed
    bool thrust_angle = false;
    double thrust_angle_min = 0, thrust_angle_max = 0;  // degrees, 0 ahead, clockwise (180 behind)
    ComboCompare energy_compare = ComboCompare::none;
    double energy = 0;
};

struct ComboTransition {
    std::string to;
    int target = -1;  // the state's index, -1 if the file has none of that name
    std::vector<ComboCondition> blocks;  // empty: when the state ends
    double energy_cost = 0;
};

// Damage dealt over a window of the state's clip.
struct ComboAttack {
    double start = 0, end = 0;  // s
    double damage = 0;
    double length = 1.5, width = 0.75;  // m: the blade's reach and sweep
    double push = 0;
    int edge = 0;  // which blade (a double saber has two)
    std::string id;  // hits of one id strike a target once
};

struct ComboState {
    std::string name;
    uint16_t posture = combo_stand;
    std::string clip;      // "stand_attack1a"
    bool split = false;    // played as an _upper and _lower pair: the legs may walk while the arms swing
    std::string sound;     // what it sounds as it begins ("saber_swing"; clients play it)
    double duration = -1;  // s; 0: until a transition; -1: its clip's length
    double blend_in = 0.15, blend_out = 0.15;
    std::vector<ComboAttack> attacks;
    std::vector<ComboTransition> transitions;
    bool deflect = false;  // deflects bolts within deflect_min..deflect_max degrees of ahead
    double deflect_min = 0, deflect_max = 0;
    double deflect_cost = 0;  // energy a bolt turned aside costs
    bool restores_energy = true;
    double energy_restore = 0;  // a second, when EnergyRestoreRate gives one (negative drains)
    double velocity_from_thrust = 0, velocity_from_strafe = 0;  // m/s the stick moves it (AnimatedMove)
    bool animated_move = false;
    double turn_factor = 1;
    bool aligned_to_thrust = false;
};

struct ComboClip {
    int frames = 0;
    std::string full;  // the name it plays as: "human_sabre_stand_attack1a_full"
};

struct ComboDef {
    std::vector<ComboState> states;
    std::map<std::string, ComboClip> clips;
    int idle = 0;  // IDLE's index
    // Its attacks' Damage times this (load_melee_combos sets it: see
    // combo_reference_rate); 1 as parsed.
    double damage_scale = 1;

    int find(std::string_view state) const;  // -1 if missing
    // A state's length in s (its Duration, else its clip's; 0 forever).
    double duration(const ComboState& state) const;
};

// The damage a combo deals a second, in its Damage over 300 (one hit at a
// weapon's full damage, combat_reference_damage), for someone standing and
// pressing Fire every few steps, as bots do: its chain, recoveries and all.
double combo_damage_rate(const ComboDef& def);
// The rate every loaded combo is scaled to (ComboDef::damage_scale): Luke's
// and Vader's own (both 1.867), so a weapon's damage, not which hero's
// combo swings it, sets how hard it hits. A double blade's (Maul's) hits are
// smaller and come no faster: unscaled, a polearm or a double saber would
// deal little more than half a sword's damage a second (docs/JEDI.md, J7).
inline constexpr double combo_reference_rate = 1.867;

// Parses a .combo file. Throws std::runtime_error on a syntax error or a
// file without an IDLE state.
ComboDef parse_combo(std::string_view text);

// What a combo needs of its fighter each step.
struct ComboInput {
    uint8_t pressed = 0;   // buttons pressed this step (bit = ComboButton value)
    uint8_t down = 0;      // buttons held
    uint8_t released = 0;  // buttons let go this step
    uint16_t posture = combo_stand;
    double thrust = 0;        // 0..1
    double thrust_angle = 0;  // degrees, 0 ahead, clockwise
    double energy = 100;
};

constexpr uint8_t combo_bit(ComboButton b) { return uint8_t(1u << uint8_t(b)); }

// Where a fighter is in its combo.
struct ComboRun {
    int state = 0;
    double time = 0;     // s into the state
    uint8_t buffered = 0;  // buttons pressed since the state began (bits), with when
    double pressed_at[8] = {};
};

struct ComboStep {
    std::vector<int> attacks;  // the current state's attacks whose windows began this step
    bool changed = false;      // it entered another state (run.state)
    double energy_cost = 0;    // spent taking a transition
};

// Starts a fighter at IDLE.
ComboRun start_combo(const ComboDef& def);

// Advances `run` by `dt`: the clock, then its state's transitions (one a
// step). A state ending with no transition to take goes back to IDLE.
ComboStep step_combo(const ComboDef& def, ComboRun& run, const ComboInput& input, double dt);

// The combos a melee weapon may name (WeaponDef::combo), by file stem
// ("all_hero_luke_jedi", "cis_hero_darthmaul.human_doublesabre"). Loaded
// once at startup, by the server from its hub folder's ../imported_assets/
// combos and by the client from res://imported_assets/combos: a weapon whose
// combo isn't loaded swings the old way (one hit a WeaponDef::shot_delay).
// Loading again replaces them all; don't while anyone holds a pointer.
size_t load_melee_combos(const std::filesystem::path& dir);  // how many it read
const ComboDef* find_melee_combo(std::string_view name);   // nullptr if not loaded
void add_melee_combo(const std::string& name, ComboDef def);  // one, as tests do
// Loads `dir`'s combos unless some are loaded already (load_hub and
// load_battlefield call it with their file's ../imported_assets/combos).
void ensure_melee_combos(const std::filesystem::path& dir);

} // namespace swbfo::core
