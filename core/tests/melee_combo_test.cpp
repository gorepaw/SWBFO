// Battlefront II melee combos (core/melee_combo.h): parsing a .combo file as
// bf2tool export-combos writes it, and stepping a fighter through it.

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "swbfo/core/melee_combo.h"

using namespace swbfo::core;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

// A cut-down hero combo: Luke's opening swing chains into a second while
// Fire is pressed in its window, a recovery otherwise; a held guard.
const char* kCombo = R"(// Battlefront II's test combo (bank human_sabre, saber x), exported by bf2tool export-combos.
ClipFrames("stand_attack1a", 13, "human_sabre_stand_attack1a_full");
ClipFrames("stand_attack1a_end", 11, "human_sabre_stand_attack1a_end_full");
ClipFrames("stand_attack1b", 16, "human_sabre_stand_attack1b_full");
ClipFrames("stand_block_idle", 60, "human_sabre_stand_block_idle_full");
27d0b9e7("stand_useforce", "FIRE")
{
    Loop("FinalFrame");
}
State("IDLE")
{
    Duration(0);
    EnergyRestoreRate();
    Transition("DEFLECT")
    {
        If()
        {
            Break();
            Posture("Stand", "Crouch");
            Energy(">=", 2.5);
            Button("FireSecondary", "Press");
        }
    }
    Transition("BACK_ATTACK")
    {
        If()
        {
            Break();
            Button("Fire", "Press");
            Thrust(">", 0.25);
            ThrustAngle(135, 225);
        }
    }
    Transition("ATTACK1")
    {
        If()
        {
            Break();
            Posture("Stand", "Crouch");
            Button("Fire", "Press");
        }
    }
}
State("ATTACK1")
{
    Posture("Stand");
    Sound("saber_swing");
    Animation("stand_attack1a")
    {
        BlendInTime(0.1);
        AimType("None");
    }
    AnimatedMove(0x2b43d2e9)
    {
        VelocityZ(0);
        VelocityFromThrust(9);
        VelocityFromStrafe(5);
    }
    Attack()
    {
        Edge(1);
        DamageTime(2, 7, "Frames");
        DamageLength(1.5);
        DamageWidth(0.95);
        Damage(400);
        Push(3);
    }
    Attack()
    {
        Edge(0);
        DamageTime(13, 17, "Frames");
        Damage(300);
    }
    Transition("ATTACK2")
    {
        If()
        {
            TimeStart(9, "Frames");
            TimeEnd(22, "Frames");
            Posture("Stand");
            Button("Fire", "Press");
        }
    }
    Transition("RECOVER1");
}
State("RECOVER1")
{
    Animation("stand_attack1a_end");
    Transition("IDLE");
}
State("ATTACK2")
{
    Animation("stand_attack1b");
    Duration(12, "Frames");
    Attack()
    {
        AttackId("A2");
        DamageTime(9, 15, "Frames");
        Damage(300);
    }
}
State("BACK_ATTACK")
{
    Animation("stand_attack1b");
}
State("DEFLECT")
{
    Animation("stand_block_idle");
    Duration(0);
    EnergyRestoreRate(-10);
    Deflect()
    {
        DeflectAngle(-110, 110);
        EnergyCost(0);
    }
    Transition("IDLE")
    {
        If()
        {
            Break();
            Energy("<=", 0);
        }
        Or()
        {
            Break(20, "Frames");
            Button("FireSecondary", "Press");
        }
    }
}
)";

constexpr double dt = 1.0 / 30.0;

ComboInput press(ComboButton b) {
    ComboInput in;
    in.pressed = combo_bit(b);
    in.down = combo_bit(b);
    return in;
}

void parses() {
    const ComboDef def = parse_combo(kCombo);
    CHECK(def.states.size() == 6);
    CHECK(def.idle == 0 && def.states[0].name == "IDLE");
    const ComboState& a1 = def.states[size_t(def.find("ATTACK1"))];
    CHECK(a1.clip == "stand_attack1a" && std::fabs(a1.blend_in - 0.1) < 1e-9 && a1.sound == "saber_swing");
    CHECK(a1.attacks.size() == 2);
    CHECK(std::fabs(a1.attacks[0].start - 2 / 30.0) < 1e-9 && std::fabs(a1.attacks[0].end - 7 / 30.0) < 1e-9);
    CHECK(a1.attacks[0].damage == 400 && a1.attacks[0].edge == 1 && std::fabs(a1.attacks[0].width - 0.95) < 1e-9);
    CHECK(a1.attacks[1].damage == 300 && a1.attacks[1].length == 1.5);
    CHECK(a1.animated_move && a1.velocity_from_thrust == 9 && a1.velocity_from_strafe == 5);
    CHECK(a1.transitions.size() == 2 && a1.transitions[1].blocks.empty());
    CHECK(a1.transitions[0].target == def.find("ATTACK2"));
    const ComboCondition& chain = a1.transitions[0].blocks[0];
    CHECK(chain.break_after < 0 && std::fabs(chain.time_start - 0.3) < 1e-9 && chain.button == ComboButton::fire);
    CHECK(std::fabs(def.duration(a1) - 13 / 30.0) < 1e-9);
    CHECK(def.clips.at("stand_attack1b").full == "human_sabre_stand_attack1b_full");
    const ComboState& a2 = def.states[size_t(def.find("ATTACK2"))];
    CHECK(std::fabs(def.duration(a2) - 0.4) < 1e-9 && a2.attacks[0].id == "A2");
    const ComboState& deflect = def.states[size_t(def.find("DEFLECT"))];
    CHECK(deflect.deflect && deflect.deflect_min == -110 && deflect.deflect_max == 110);
    CHECK(!deflect.restores_energy && deflect.energy_restore == -10);
    CHECK(def.duration(deflect) == 0);
    const ComboCondition& idle_back = def.states[0].transitions[1].blocks[0];
    CHECK(idle_back.thrust_angle && idle_back.thrust_angle_min == 135 && idle_back.thrust_compare == ComboCompare::greater);
    CHECK(def.states[0].transitions[0].blocks[0].postures == (combo_stand | combo_crouch));

    bool threw = false;
    try {
        parse_combo("State(\"ATTACK1\");");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);  // no IDLE
    threw = false;
    try {
        parse_combo("State(\"IDLE\") { Duration(0);");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);  // unclosed
}

void steps() {
    const ComboDef def = parse_combo(kCombo);
    const int idle = def.find("IDLE"), a1 = def.find("ATTACK1"), a2 = def.find("ATTACK2"),
              rec = def.find("RECOVER1"), back = def.find("BACK_ATTACK"), deflect = def.find("DEFLECT");

    // Idle stays idle.
    ComboRun run = start_combo(def);
    for (int i = 0; i < 60; ++i) step_combo(def, run, {}, dt);
    CHECK(run.state == idle);

    // Fire: the first swing, its first hit two frames in, its second at 13.
    ComboStep s = step_combo(def, run, press(ComboButton::fire), dt);
    CHECK(s.changed && run.state == a1 && run.time == 0);
    int hits = 0, second_at = -1;
    for (int f = 0; f < 13 && run.state == a1; ++f) {
        s = step_combo(def, run, {}, dt);
        hits += int(s.attacks.size());
        for (int i : s.attacks) {
            if (i == 1) second_at = f;
        }
    }
    CHECK(hits == 2);
    CHECK(second_at == 12);  // its window opens on frame 13, the step from 12/30 to 13/30 s
    // Not pressed again: it recovers, then idles.
    CHECK(run.state == rec);
    for (int f = 0; f < 12; ++f) step_combo(def, run, {}, dt);
    CHECK(run.state == idle);

    // Pressed again within frames 9-22: the second swing, once the first ends.
    run = start_combo(def);
    step_combo(def, run, press(ComboButton::fire), dt);
    for (int f = 0; f < 10; ++f) step_combo(def, run, {}, dt);
    step_combo(def, run, press(ComboButton::fire), dt);
    CHECK(run.state == a1);  // no Break: it waits for the swing's end
    for (int f = 0; f < 3 && run.state == a1; ++f) step_combo(def, run, {}, dt);
    CHECK(run.state == a2);
    // ATTACK2 has no transitions: after its 12 frames, back to idle.
    for (int f = 0; f < 13; ++f) step_combo(def, run, {}, dt);
    CHECK(run.state == idle);

    // Pressed too early (frame 3): it doesn't chain, and the press isn't kept.
    run = start_combo(def);
    step_combo(def, run, press(ComboButton::fire), dt);
    for (int f = 0; f < 2; ++f) step_combo(def, run, {}, dt);
    step_combo(def, run, press(ComboButton::fire), dt);
    for (int f = 0; f < 12 && run.state == a1; ++f) step_combo(def, run, {}, dt);
    CHECK(run.state == rec);

    // Fire while pushing backward: the back attack.
    run = start_combo(def);
    ComboInput backward = press(ComboButton::fire);
    backward.thrust = 1;
    backward.thrust_angle = 180;
    step_combo(def, run, backward, dt);
    CHECK(run.state == back);
    // Pushing forward isn't backward.
    run = start_combo(def);
    ComboInput forward = backward;
    forward.thrust_angle = 10;
    step_combo(def, run, forward, dt);
    CHECK(run.state == a1);

    // The guard: from idle with energy, up until pressed again (20 frames
    // on) or out of energy.
    run = start_combo(def);
    ComboInput guard = press(ComboButton::fire_secondary);
    step_combo(def, run, guard, dt);
    CHECK(run.state == deflect);
    step_combo(def, run, guard, dt);  // pressed too soon: still up
    CHECK(run.state == deflect);
    for (int f = 0; f < 20; ++f) step_combo(def, run, {}, dt);
    step_combo(def, run, guard, dt);
    CHECK(run.state == idle);
    run = start_combo(def);
    step_combo(def, run, guard, dt);
    ComboInput spent;
    spent.energy = 0;
    step_combo(def, run, spent, dt);
    CHECK(run.state == idle);
    // Not enough energy to raise it.
    run = start_combo(def);
    guard.energy = 1;
    step_combo(def, run, guard, dt);
    CHECK(run.state == idle);
}

// The exported combos (game/imported_assets/combos, when exported): each
// parses, every transition names a state, every state's clip has a length.
void exported() {
    const std::filesystem::path dir = "game/imported_assets/combos";
    if (!std::filesystem::exists(dir)) {
        std::printf("melee_combo_test: no exported combos, skipped\n");
        return;
    }
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".combo") continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        ++files;
        try {
            const ComboDef def = parse_combo(text.str());
            const int a1 = def.find("ATTACK1");
            CHECK(a1 >= 0 && !def.states[size_t(a1)].attacks.empty());
            for (const ComboState& st : def.states) {
                for (const ComboTransition& t : st.transitions) {
                    if (t.target < 0) {
                        std::printf("FAIL %s: %s -> %s, no such state\n", entry.path().filename().string().c_str(),
                                    st.name.c_str(), t.to.c_str());
                        ++failures;
                    }
                }
                if (!st.clip.empty() && st.duration < 0 && def.duration(st) <= 0) {
                    std::printf("FAIL %s: %s plays %s, of no known length\n", entry.path().filename().string().c_str(),
                                st.name.c_str(), st.clip.c_str());
                    ++failures;
                }
            }
        } catch (const std::exception& e) {
            std::printf("FAIL %s: %s\n", entry.path().filename().string().c_str(), e.what());
            ++failures;
        }
    }
    CHECK(files >= 11);
}

} // namespace

int main() {
    parses();
    steps();
    exported();
    if (failures == 0) {
        std::printf("melee_combo_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
