#include "swbfo/core/melee_combo.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace swbfo::core {

namespace {

constexpr double frames_per_second = 30.0;
constexpr double eps = 1e-9;  // frame boundaries summed from steps

// The file as a tree of records: Keyword(args) ; or Keyword(args) { ... }.
struct Arg {
    bool is_text = false;
    std::string text;
    double number = 0;
};
struct Node {
    std::string key;
    std::vector<Arg> args;
    std::vector<Node> children;
};

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    std::vector<Node> nodes(bool nested) {
        std::vector<Node> out;
        for (;;) {
            skip();
            if (at_ >= s_.size()) {
                if (nested) fail("missing }");
                return out;
            }
            if (s_[at_] == '}') {
                if (!nested) fail("unexpected }");
                ++at_;
                return out;
            }
            out.push_back(node());
        }
    }

private:
    std::string_view s_;
    size_t at_ = 0;

    [[noreturn]] void fail(const std::string& what) const {
        size_t line = 1;
        for (size_t i = 0; i < at_ && i < s_.size(); ++i) line += s_[i] == '\n';
        throw std::runtime_error("combo line " + std::to_string(line) + ": " + what);
    }

    void skip() {
        while (at_ < s_.size()) {
            if (std::isspace(static_cast<unsigned char>(s_[at_]))) {
                ++at_;
            } else if (s_.substr(at_, 2) == "//") {
                while (at_ < s_.size() && s_[at_] != '\n') ++at_;
            } else {
                break;
            }
        }
    }

    static bool word_char(char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == '+';
    }

    Node node() {
        Node n;
        while (at_ < s_.size() && word_char(s_[at_])) n.key += s_[at_++];
        if (n.key.empty()) fail("expected a keyword");
        skip();
        if (at_ >= s_.size() || s_[at_] != '(') fail("expected ( after " + n.key);
        ++at_;
        for (;;) {
            skip();
            if (at_ >= s_.size()) fail("missing )");
            if (s_[at_] == ')') {
                ++at_;
                break;
            }
            if (s_[at_] == ',') {
                ++at_;
                continue;
            }
            Arg a;
            if (s_[at_] == '"') {
                const size_t end = s_.find('"', at_ + 1);
                if (end == std::string_view::npos) fail("unterminated string");
                a.is_text = true;
                a.text = std::string(s_.substr(at_ + 1, end - at_ - 1));
                at_ = end + 1;
            } else {
                std::string word;
                while (at_ < s_.size() && word_char(s_[at_])) word += s_[at_++];
                if (word.empty()) fail("bad value in " + n.key);
                a.number = word.starts_with("0x") ? double(std::strtoul(word.c_str() + 2, nullptr, 16))
                                                  : std::strtod(word.c_str(), nullptr);
            }
            n.args.push_back(std::move(a));
        }
        skip();
        if (at_ < s_.size() && s_[at_] == ';') {
            ++at_;
        } else if (at_ < s_.size() && s_[at_] == '{') {
            ++at_;
            n.children = nodes(true);
        }
        return n;
    }
};

double number(const Node& n, size_t i, double fallback = 0) {
    if (i >= n.args.size()) return fallback;
    const Arg& a = n.args[i];
    return a.is_text ? std::strtod(a.text.c_str(), nullptr) : a.number;
}

std::string text(const Node& n, size_t i) {
    return i < n.args.size() && n.args[i].is_text ? n.args[i].text : std::string();
}

// A time and its unit (the argument after it): seconds, "Frames", or
// "FromEnd" (seconds before the state's end).
double seconds(const Node& n, size_t i, bool* from_end = nullptr) {
    const double v = number(n, i);
    const std::string unit = text(n, i + 1);
    if (from_end != nullptr) *from_end = unit == "FromEnd";
    return unit == "Frames" ? v / frames_per_second : v;
}

uint16_t posture_bit(std::string_view name) {
    if (name == "Stand") return combo_stand;
    if (name == "Crouch") return combo_crouch;
    if (name == "Prone") return combo_prone;
    if (name == "Sprint") return combo_sprint;
    if (name == "Jump") return combo_jump;
    if (name == "Jet") return combo_jet;
    if (name == "Roll") return combo_roll;
    if (name == "Thrown") return combo_thrown;
    if (name == "Fall") return combo_fall;
    if (name == "Any" || name == "All") return combo_any_posture;
    return 0;
}

uint16_t postures(const Node& n) {
    uint16_t mask = 0;
    for (const Arg& a : n.args) {
        if (!a.is_text) continue;
        if (a.text.starts_with("!")) {
            mask = uint16_t(mask & ~posture_bit(std::string_view(a.text).substr(1)));
        } else {
            mask = uint16_t(mask | posture_bit(a.text));
        }
    }
    return mask;
}

ComboCompare compare(std::string_view op) {
    if (op == "<") return ComboCompare::less;
    if (op == "<=") return ComboCompare::less_equal;
    if (op == ">") return ComboCompare::greater;
    if (op == ">=") return ComboCompare::greater_equal;
    if (op == "=" || op == "==") return ComboCompare::equal;
    return ComboCompare::none;
}

bool holds(ComboCompare c, double value, double against) {
    switch (c) {
    case ComboCompare::none: return true;
    case ComboCompare::less: return value < against;
    case ComboCompare::less_equal: return value <= against;
    case ComboCompare::greater: return value > against;
    case ComboCompare::greater_equal: return value >= against;
    case ComboCompare::equal: return std::fabs(value - against) < 1e-6;
    }
    return true;
}

ComboButton button(std::string_view name) {
    if (name == "Fire") return ComboButton::fire;
    if (name == "FireSecondary") return ComboButton::fire_secondary;
    if (name == "Crouch") return ComboButton::crouch;
    if (name == "Jump") return ComboButton::jump;
    if (name == "Sprint") return ComboButton::sprint;
    if (name == "Reload") return ComboButton::reload;
    return ComboButton::none;
}

ComboCondition read_block(const Node& block) {
    ComboCondition c;
    for (const Node& n : block.children) {
        if (n.key == "Break") {
            c.break_after = n.args.empty() ? 0.0 : seconds(n, 0);
        } else if (n.key == "TimeStart") {
            c.time_start = seconds(n, 0);
        } else if (n.key == "TimeEnd") {
            c.time_end = seconds(n, 0, &c.time_end_from_end);
        } else if (n.key == "Posture") {
            c.postures = postures(n);
        } else if (n.key == "Button") {
            c.button = button(text(n, 0));
            const std::string edge = text(n, 1);
            c.edge = edge == "Down" ? ComboEdge::down
                     : edge == "Hold" ? ComboEdge::hold
                     : edge == "Release" ? ComboEdge::release
                                         : ComboEdge::press;
        } else if (n.key == "Thrust") {
            c.thrust_compare = compare(text(n, 0));
            c.thrust = number(n, 1);
        } else if (n.key == "ThrustAngle") {
            c.thrust_angle = true;
            c.thrust_angle_min = number(n, 0);
            c.thrust_angle_max = number(n, 1);
        } else if (n.key == "Energy") {
            c.energy_compare = compare(text(n, 0));
            c.energy = number(n, 1);
        }
    }
    return c;
}

ComboState read_state(const Node& node) {
    ComboState st;
    st.name = text(node, 0);
    for (const Node& n : node.children) {
        if (n.key == "Posture") {
            st.posture = postures(n);
        } else if (n.key == "Animation") {
            // An _upper and _lower pair is one clip, its halves blended
            // apart (the first's blends kept).
            std::string clip = text(n, 0);
            const bool half = clip.ends_with("_upper") || clip.ends_with("_lower");
            if (half) {
                clip.resize(clip.size() - 6);
                if (st.split) continue;
                st.split = true;
            }
            st.clip = clip;
            for (const Node& b : n.children) {
                if (b.key == "BlendInTime") st.blend_in = number(b, 0);
                if (b.key == "BlendOutTime") st.blend_out = number(b, 0);
            }
        } else if (n.key == "Sound") {
            st.sound = text(n, 0);
        } else if (n.key == "Duration") {
            st.duration = seconds(n, 0);
        } else if (n.key == "Attack") {
            ComboAttack a;
            for (const Node& f : n.children) {
                if (f.key == "AttackId") a.id = text(f, 0);
                if (f.key == "Edge") a.edge = int(number(f, 0));
                if (f.key == "DamageTime") {
                    const bool frames = text(f, 2) == "Frames";
                    a.start = number(f, 0) / (frames ? frames_per_second : 1.0);
                    a.end = number(f, 1) / (frames ? frames_per_second : 1.0);
                }
                if (f.key == "DamageLength") a.length = number(f, 0);
                if (f.key == "DamageWidth") a.width = number(f, 0);
                if (f.key == "Damage") a.damage = number(f, 0);
                if (f.key == "Push") a.push = number(f, 0);
            }
            st.attacks.push_back(std::move(a));
        } else if (n.key == "Transition") {
            ComboTransition t;
            t.to = text(n, 0);
            for (const Node& b : n.children) {
                if (b.key == "If" || b.key == "Or") t.blocks.push_back(read_block(b));
                if (b.key == "EnergyCost") t.energy_cost = number(b, 0);
            }
            st.transitions.push_back(std::move(t));
        } else if (n.key == "Deflect") {
            st.deflect = true;
            for (const Node& f : n.children) {
                if (f.key == "DeflectAngle") {
                    st.deflect_min = number(f, 0);
                    st.deflect_max = number(f, 1);
                }
                if (f.key == "EnergyCost") st.deflect_cost = number(f, 0);
            }
        } else if (n.key == "EnergyRestoreRate") {
            st.restores_energy = n.args.empty();
            st.energy_restore = number(n, 0);
        } else if (n.key == "AnimatedMove") {
            st.animated_move = true;
            for (const Node& f : n.children) {
                if (f.key == "VelocityFromThrust") st.velocity_from_thrust = number(f, 0);
                if (f.key == "VelocityFromStrafe") st.velocity_from_strafe = number(f, 0);
            }
        } else if (n.key == "TurnFactor") {
            st.turn_factor = number(n, 0, 1.0);
        } else if (n.key == "AlignedToThrust") {
            st.aligned_to_thrust = true;
        }
    }
    return st;
}

// An angle in [0, 360).
double wrap(double degrees) {
    double a = std::fmod(degrees, 360.0);
    return a < 0 ? a + 360.0 : a;
}

bool in_angle(double angle, double lo, double hi) {
    const double span = hi - lo;
    if (span >= 360.0) return true;
    return wrap(angle - lo) <= span;
}

} // namespace

int ComboDef::find(std::string_view state) const {
    for (size_t i = 0; i < states.size(); ++i) {
        if (states[i].name == state) return int(i);
    }
    return -1;
}

double ComboDef::duration(const ComboState& state) const {
    if (state.duration >= 0) return state.duration;
    const auto it = clips.find(state.clip);
    return it == clips.end() ? 0.0 : it->second.frames / frames_per_second;
}

ComboDef parse_combo(std::string_view text_in) {
    ComboDef def;
    for (const Node& n : Reader(text_in).nodes(false)) {
        if (n.key == "ClipFrames") {
            def.clips[text(n, 0)] = {int(number(n, 1)), text(n, 2)};
        } else if (n.key == "State") {
            def.states.push_back(read_state(n));
        }
    }
    def.idle = def.find("IDLE");
    if (def.idle < 0) {
        throw std::runtime_error("combo: no IDLE state");
    }
    for (ComboState& st : def.states) {
        for (ComboTransition& t : st.transitions) {
            t.target = def.find(t.to);
        }
    }
    return def;
}

namespace {
std::map<std::string, ComboDef, std::less<>>& combo_registry() {
    static std::map<std::string, ComboDef, std::less<>> registry;
    return registry;
}
} // namespace

size_t load_melee_combos(const std::filesystem::path& dir) {
    std::map<std::string, ComboDef, std::less<>> loaded;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.path().extension() != ".combo") continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        try {
            ComboDef def = parse_combo(text.str());
            const double rate = combo_damage_rate(def);
            def.damage_scale = rate > 0 ? combo_reference_rate / rate : 1.0;
            loaded.emplace(entry.path().stem().string(), std::move(def));
        } catch (const std::exception&) {
            // A bad file: its weapons swing the old way.
        }
    }
    const size_t count = loaded.size();
    combo_registry() = std::move(loaded);
    return count;
}

const ComboDef* find_melee_combo(std::string_view name) {
    if (name.empty()) return nullptr;
    const auto& registry = combo_registry();
    const auto it = registry.find(name);
    return it == registry.end() ? nullptr : &it->second;
}

void ensure_melee_combos(const std::filesystem::path& dir) {
    if (combo_registry().empty()) {
        load_melee_combos(dir);
    }
}

double combo_damage_rate(const ComboDef& def) {
    constexpr double dt = 1.0 / 30, seconds = 30;
    const uint8_t fire = combo_bit(ComboButton::fire);
    ComboRun run = start_combo(def);
    double damage = 0;
    for (int i = 0; i < int(seconds / dt); ++i) {
        ComboInput in;
        in.pressed = i % 4 == 0 ? fire : 0;
        in.down = i % 4 < 2 ? fire : 0;
        in.released = i % 4 == 2 ? fire : 0;
        if (run.state >= 0 && run.state < int(def.states.size()) && def.states[size_t(run.state)].deflect) {
            in.pressed |= combo_bit(ComboButton::fire_secondary);  // not blocking (simulate_weapons)
        }
        const int from = run.state;
        const ComboStep step = step_combo(def, run, in, dt);
        for (const int a : step.attacks) {
            if (from >= 0 && from < int(def.states.size()) && a < int(def.states[size_t(from)].attacks.size())) {
                damage += def.states[size_t(from)].attacks[size_t(a)].damage;
            }
        }
    }
    return damage / 300.0 / seconds;
}

void add_melee_combo(const std::string& name, ComboDef def) {
    combo_registry().insert_or_assign(name, std::move(def));
}

ComboRun start_combo(const ComboDef& def) {
    ComboRun run;
    run.state = def.idle;
    return run;
}

ComboStep step_combo(const ComboDef& def, ComboRun& run, const ComboInput& input, double dt) {
    ComboStep step;
    if (run.state < 0 || run.state >= int(def.states.size())) {
        run = start_combo(def);
    }
    const ComboState& st = def.states[size_t(run.state)];
    const double t0 = run.time;
    run.time += dt;
    for (int b = 0; b < 8; ++b) {
        if (input.pressed & (1u << b)) {
            run.buffered = uint8_t(run.buffered | (1u << b));
            run.pressed_at[b] = run.time;
        }
    }
    for (size_t i = 0; i < st.attacks.size(); ++i) {
        const double start = st.attacks[i].start;
        if ((start > t0 + eps && start <= run.time + eps) || (t0 == 0 && start <= eps)) {
            step.attacks.push_back(int(i));
        }
    }
    const double length = def.duration(st);
    const bool ended = length > 0 && run.time >= length - eps;

    const auto block_holds = [&](const ComboCondition& c) {
        if (c.postures != 0 && (c.postures & input.posture) == 0) return false;
        if (!holds(c.thrust_compare, input.thrust, c.thrust)) return false;
        if (c.thrust_angle && !in_angle(input.thrust_angle, c.thrust_angle_min, c.thrust_angle_max)) return false;
        if (!holds(c.energy_compare, input.energy, c.energy)) return false;
        // A block that breaks out with no window of its own takes presses
        // from when it may break (a guard isn't dropped by the press that
        // came too soon, nor a new swing begun by one from the last).
        const double start = c.break_after >= 0 && c.time_start == 0 ? c.break_after : c.time_start;
        const double end = c.time_end_from_end ? length - c.time_end : c.time_end;
        if (c.button == ComboButton::none) {
            return run.time >= start && run.time <= end + dt;
        }
        const uint8_t bit = combo_bit(c.button);
        const int b = int(c.button);
        switch (c.edge) {
        case ComboEdge::press:
            return (run.buffered & bit) != 0 && run.pressed_at[b] >= start && run.pressed_at[b] <= end + dt;
        case ComboEdge::down:
        case ComboEdge::hold:
            return (input.down & bit) != 0 && run.time >= start && run.time <= end + dt;
        case ComboEdge::release:
            return (input.released & bit) != 0 && run.time >= start && run.time <= end + dt;
        }
        return false;
    };

    const auto enter = [&](int target, double carry) {
        // Presses not spent carry over, as long ago as they were.
        for (double& at : run.pressed_at) at -= run.time;
        run.state = target < 0 ? def.idle : target;
        run.time = std::max(0.0, carry);
        step.changed = true;
    };

    for (const ComboTransition& t : st.transitions) {
        if (t.blocks.empty()) {
            if (ended) {
                step.energy_cost += t.energy_cost;
                enter(t.target, run.time - length);
                return step;
            }
            continue;
        }
        for (const ComboCondition& c : t.blocks) {
            const bool now = c.break_after >= 0 ? run.time >= c.break_after : ended;
            if (now && block_holds(c)) {
                if (c.button != ComboButton::none && c.edge == ComboEdge::press) {
                    run.buffered = uint8_t(run.buffered & ~combo_bit(c.button));  // spent
                }
                step.energy_cost += t.energy_cost;
                enter(t.target, c.break_after >= 0 ? 0.0 : run.time - length);
                return step;
            }
        }
    }
    if (ended) {
        enter(def.idle, 0.0);
    }
    return step;
}

} // namespace swbfo::core
