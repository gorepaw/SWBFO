// Reads a small synthetic side file's melee combo (no game data).

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "bf2/combo.h"
#include "bf2/odf.h"
#include "bf2/ucfb.h"

using namespace swbfo::bf2;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

using Bytes = std::vector<uint8_t>;

template <typename T>
void put(Bytes& out, T value) {
    uint8_t raw[sizeof(T)];
    std::memcpy(raw, &value, sizeof(T));
    out.insert(out.end(), raw, raw + sizeof(T));
}

Bytes chunk(const char* tag, const Bytes& payload) {
    Bytes out(tag, tag + 4);
    put(out, uint32_t(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    while (out.size() % 4 != 0) {
        out.push_back(0);
    }
    return out;
}

Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

Bytes text(const std::string& s) {
    Bytes out(s.begin(), s.end());
    out.push_back(0);
    return out;
}

// A sub-level: its name hash, its inner size, then its chunks.
Bytes sublevel(uint32_t hash, const Bytes& inner) {
    Bytes payload;
    put(payload, hash);
    put(payload, uint32_t(inner.size()));
    payload.insert(payload.end(), inner.begin(), inner.end());
    return chunk("lvl_", payload);
}

Bytes weapon(const std::string& type, const std::string& combo_bank) {
    Bytes prop;
    put(prop, odf_hash("ComboAnimationBank"));
    const Bytes value = text(combo_bank);
    prop.insert(prop.end(), value.begin(), value.end());
    return chunk("wpnc", join({chunk("BASE", text("melee")), chunk("TYPE", text(type)), chunk("PROP", prop)}));
}

// A config record (as in hud_test): floats, or strings stored after the
// values (their block's length, then each NUL-terminated).
struct Value {
    bool is_text;
    float number;
    std::string text;
    uint32_t bits = 0;  // stored as is when number is NAN
};
Bytes record(const char* keyword, const std::vector<Value>& values) {
    Bytes out;
    put(out, odf_hash(keyword));
    put(out, uint8_t(values.size()));
    Bytes strings;
    std::vector<uint32_t> offsets;
    const size_t at = values.size() * 4;
    for (const Value& v : values) {
        if (v.is_text) {
            offsets.push_back(uint32_t(at + strings.size()));
            strings.insert(strings.end(), v.text.begin(), v.text.end());
            strings.push_back(0);
        }
    }
    size_t s = 0;
    for (const Value& v : values) {
        if (v.is_text) {
            put(out, offsets[s++]);
        } else if (v.bits != 0) {
            put(out, v.bits);
        } else {
            put(out, v.number);
        }
    }
    if (!strings.empty()) {
        put(out, uint32_t(strings.size()));
        out.insert(out.end(), strings.begin(), strings.end());
    }
    return chunk("DATA", out);
}
Value num(float f) { return {false, f, ""}; }
Value str(const std::string& s) { return {true, 0, s}; }
Value raw(uint32_t bits) { return {false, 0, "", bits}; }

Bytes combo() {
    Bytes name;
    put(name, uint32_t(0x12345678));
    return chunk(
        "comb",
        join({chunk("NAME", name), record("State", {str("IDLE")}),
              chunk("SCOP", join({record("Transition", {str("ATTACK1")}),
                                  chunk("SCOP", join({record("If", {}),
                                                      chunk("SCOP", join({record("Break", {}),
                                                                          record("Button", {str("Fire"), str("Press")})}))}))})),
              record("State", {str("ATTACK1")}),
              chunk("SCOP", join({record("Animation", {str("stand_attack1a")}),
                                  chunk("SCOP", record("BlendInTime", {num(0.1f)})),
                                  record("AnimatedMove", {raw(0xa2d266e3)}),
                                  record("Attack", {}),
                                  chunk("SCOP", join({record("DamageTime", {num(2), num(7), str("Frames")}),
                                                      record("Damage", {num(400)})}))}))}));
}

void side_file() {
    const Bytes file = chunk(
        "ucfb", join({// A hero's sub-level: its saber and its combo.
                      sublevel(0x1111, join({weapon("x_weap_saber", "human_sabre melee x_hero_test"), combo()})),
                      // The same combo again elsewhere: read once.
                      sublevel(0x2222, join({weapon("y_weap_saber", "human_sabre melee x_hero_test"), combo()})),
                      // Two combos named, one chunk: can't be paired, skipped.
                      sublevel(0x3333, join({weapon("z_weap_saber", "human_sabre melee z_hero_a"),
                                             weapon("z_weap_saber2", "human_sabre melee z_hero_b"), combo()}))}));
    const UcfbNode root = parse_ucfb(file);
    const std::vector<SideCombo> combos = read_side_combos(root);
    CHECK(combos.size() == 1);
    if (combos.empty()) {
        return;
    }
    const SideCombo& c = combos[0];
    CHECK(c.name == "x_hero_test" && c.bank == "human_sabre" && c.weapon == "x_weap_saber");
    CHECK(c.tree.size() == 2);
    CHECK(c.tree.at(0).keyword == "State" && c.tree.at(0).text == "IDLE");
    const HudNode& transition = c.tree.at(0).children.at(0);
    CHECK(transition.keyword == "Transition" && transition.text == "ATTACK1");
    const HudNode& button = transition.children.at(0).children.at(1);
    CHECK(button.keyword == "Button" && button.values.size() == 2 && button.values[1].text == "Press");
    const HudNode& attack = c.tree.at(1).children.at(2);
    CHECK(attack.keyword == "Attack" && attack.children.at(1).keyword == "Damage" &&
          attack.children.at(1).values.at(0).number == 400);

    const std::string expected =
        "State(\"IDLE\")\n"
        "{\n"
        "    Transition(\"ATTACK1\")\n"
        "    {\n"
        "        If()\n"
        "        {\n"
        "            Break();\n"
        "            Button(\"Fire\", \"Press\");\n"
        "        }\n"
        "    }\n"
        "}\n"
        "State(\"ATTACK1\")\n"
        "{\n"
        "    Animation(\"stand_attack1a\")\n"
        "    {\n"
        "        BlendInTime(0.1);\n"
        "    }\n"
        "    AnimatedMove(0xa2d266e3);\n"
        "    Attack()\n"
        "    {\n"
        "        DamageTime(2, 7, \"Frames\");\n"
        "        Damage(400);\n"
        "    }\n"
        "}\n";
    const std::string written = combo_text(c.tree);
    CHECK(written == expected);
    if (written != expected) {
        std::printf("%s", written.c_str());
    }

    const std::set<std::string> clips = combo_clips(c.tree);
    CHECK(clips.size() == 1 && clips.contains("stand_attack1a"));
}

void candidates() {
    const std::set<std::string> clips = {"stand_dashflip"};
    const std::vector<std::string> base = saber_clip_candidates("human_sabre", clips);
    auto has = [](const std::vector<std::string>& v, const std::string& s) {
        return std::find(v.begin(), v.end(), s) != v.end();
    };
    CHECK(has(base, "human_sabre_stand_dashflip_full"));
    CHECK(has(base, "human_sabre_stand_idle_emote_full"));
    CHECK(has(base, "human_sabre_crouch_walkforward"));
    CHECK(!has(base, "human_sabre_sabre_stand_idle_emote_full"));
    const std::vector<std::string> hero = saber_clip_candidates("vader", clips);
    CHECK(has(hero, "vader_sabre_stand_attack1a_full") == false);  // not a combo clip here, nor a posture move
    CHECK(has(hero, "vader_sabre_stand_dashflip_full"));
    CHECK(has(hero, "vader_sabre_stand_idle_emote_full"));
    CHECK(has(hero, "vader_stand_sprint_full"));  // Yoda's sprint has no _sabre
}

} // namespace

int main() {
    side_file();
    candidates();
    if (failures == 0) {
        std::printf("combo_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
