#include "bf2/combo.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>
#include <unordered_map>

#include "bf2/odf.h"

namespace swbfo::bf2 {

namespace {

// Every keyword the side files' combos use but six, and their known values'
// neighbours. Recovered by hashing candidates against the records.
constexpr const char* kKeywords[] = {
    "State", "Posture", "Animation", "AimType", "BlendInTime", "BlendOutTime", "BlendTimeIn", "BlendTimeOut",
    "BlendTimeTo", "Duration", "Transition", "If", "Or", "Break", "Button", "ButtonsPressed", "Thrust", "ThrustAngle",
    "Energy", "TimeStart", "TimeEnd", "Attack", "AttackId", "Edge", "DamageTime", "DamageLength", "DamageWidth",
    "Damage", "Push", "Deflect", "DeflectAngle", "DeflectAnimation", "EnergyCost", "EnergyRestoreRate", "Sound",
    "InputLock", "AnimatedMove", "Until", "VelocityX", "VelocityY", "VelocityZ", "VelocityFromThrust",
    "VelocityFromStrafe", "AlignedToThrust", "Gravity", "GravityVelocityTarget", "Loop", "LowResPose", "SyncType",
    "ThrowAnimation", "MustShowOneFrame", "RestartAnimation", "TurnFactor", "ThrustFactor", "StrafeFactor",
    "PlayExplosion",
};

const std::unordered_map<uint32_t, std::string_view>& keyword_table() {
    static const std::unordered_map<uint32_t, std::string_view> table = [] {
        std::unordered_map<uint32_t, std::string_view> t;
        for (const char* word : kKeywords) {
            t.emplace(odf_hash(word), word);
        }
        return t;
    }();
    return table;
}

void name_keywords(std::vector<HudNode>& nodes) {
    for (HudNode& node : nodes) {
        const std::string_view known = combo_keyword(node.hash);
        if (!known.empty()) {
            node.keyword = known;
        } else {
            char hex[9];
            std::snprintf(hex, sizeof hex, "%08x", node.hash);
            node.keyword = hex;
        }
        name_keywords(node.children);
    }
}

// A float that is really a hash (no combo number is this large or this
// small but zero).
bool looks_like_hash(double value) {
    const double a = std::fabs(value);
    return a > 1e7 || (a > 0 && a < 1e-6) || std::isnan(value) || std::isinf(value);
}

std::string number_text(double value) {
    char buf[32];
    if (looks_like_hash(value)) {
        std::snprintf(buf, sizeof buf, "0x%08x", std::bit_cast<uint32_t>(float(value)));
    } else {
        std::snprintf(buf, sizeof buf, "%g", value);
    }
    return buf;
}

void write_nodes(std::ostringstream& out, const std::vector<HudNode>& nodes, int depth) {
    const std::string indent(size_t(depth) * 4, ' ');
    for (const HudNode& node : nodes) {
        out << indent << node.keyword << '(';
        for (size_t i = 0; i < node.values.size(); ++i) {
            if (i > 0) {
                out << ", ";
            }
            const HudValue& v = node.values[i];
            if (v.is_text) {
                out << '"' << v.text << '"';
            } else {
                out << number_text(v.number);
            }
        }
        out << ')';
        if (node.children.empty()) {
            out << ";\n";
        } else {
            out << '\n' << indent << "{\n";
            write_nodes(out, node.children, depth + 1);
            out << indent << "}\n";
        }
    }
}

void collect_clips(const std::vector<HudNode>& nodes, std::set<std::string>& out) {
    static const std::set<std::string_view> clip_keywords = {"Animation", "DeflectAnimation", "ThrowAnimation",
                                                             "BlendTimeTo", "SyncType", "27d0b9e7"};
    for (const HudNode& node : nodes) {
        if (clip_keywords.contains(node.keyword) && !node.values.empty() && node.values[0].is_text &&
            !node.values[0].text.empty()) {
            const std::string& clip = node.values[0].text;
            out.insert(clip);
            // An _upper and _lower pair plays one clip in halves.
            if (clip.ends_with("_upper") || clip.ends_with("_lower")) {
                out.insert(clip.substr(0, clip.size() - 6));
            }
        }
        collect_clips(node.children, out);
    }
}

std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string w; in >> w;) {
        out.push_back(w);
    }
    return out;
}

void side_combos(const UcfbNode& node, std::vector<SideCombo>& out, std::set<std::string>& seen) {
    for (const UcfbNode& child : node.children) {
        if (child.tag == "lvl_") {
            side_combos(child, out, seen);
        }
    }
    std::vector<const UcfbNode*> combs;
    for (const UcfbNode& child : node.children) {
        if (child.tag == "comb") {
            combs.push_back(&child);
        }
    }
    if (combs.empty()) {
        return;
    }
    // The combos the sub-level's sabers name, in the order first named.
    std::vector<SideCombo> named;
    for (const OdfClass& cls : read_odf_classes(node)) {
        if (cls.kind != "wpnc") {
            continue;
        }
        for (const auto& [hash, value] : cls.properties) {
            if (hash != odf_hash("ComboAnimationBank")) {
                continue;
            }
            const std::vector<std::string> w = words(value);
            if (w.size() < 3) {
                continue;
            }
            bool have = false;
            for (const SideCombo& c : named) {
                have = have || c.name == w[2];
            }
            if (!have) {
                named.push_back({.name = w[2], .bank = w[0], .overlay = {}, .weapon = cls.type, .tree = {}});
            }
        }
    }
    if (named.size() != combs.size()) {
        return;
    }
    std::string overlay;
    for (const UcfbNode& child : node.children) {
        const std::string bank = child.tag == "zaa_" ? child.name() : std::string();
        if (overlay.empty() && !bank.empty() && !bank.ends_with("lz") && bank != named[0].bank) {
            overlay = bank;
        }
    }
    for (size_t i = 0; i < combs.size(); ++i) {
        named[i].overlay = overlay;
        if (seen.insert(named[i].name + "|" + named[i].bank).second) {
            named[i].tree = read_combo(*combs[i]);
            out.push_back(std::move(named[i]));
        }
    }
}

} // namespace

std::string_view combo_keyword(uint32_t hash) {
    const auto& table = keyword_table();
    const auto it = table.find(hash);
    return it == table.end() ? std::string_view{} : it->second;
}

std::vector<HudNode> read_combo(const UcfbNode& comb) {
    std::vector<HudNode> tree = read_config_tree(comb);
    name_keywords(tree);
    return tree;
}

std::string combo_text(const std::vector<HudNode>& tree) {
    std::ostringstream out;
    write_nodes(out, tree, 0);
    return out.str();
}

std::vector<SideCombo> read_side_combos(const UcfbNode& root) {
    std::vector<SideCombo> out;
    std::set<std::string> seen;
    side_combos(root, out, seen);
    return out;
}

std::set<std::string> combo_clips(const std::vector<HudNode>& tree) {
    std::set<std::string> out;
    collect_clips(tree, out);
    return out;
}

std::string combo_file_name(const SideCombo& combo) {
    return combo.bank == "human_sabre" ? combo.name + ".combo" : combo.name + "." + combo.bank + ".combo";
}

std::vector<std::string> saber_clip_candidates(std::string_view bank, const std::set<std::string>& clips) {
    static const char* postures[] = {"stand", "crouch", "sprint", "jump", "jet", "roll", "fall", "land", "thrown"};
    static const char* moves[] = {
        "idle_emote", "idle_checkweapon", "idle_lookaround", "idle", "runforward", "runbackward", "runleft",
        "runright", "walkforward", "walkbackward", "walkleft", "walkright", "turnleft", "turnright", "hitfront",
        "hitback", "hitleft", "hitright", "death_forward", "death_backward", "death_left", "death_right",
        "diveforward", "fall", "jump", "landsoft", "landhard", "getupfront", "getupback", "choke", "useforce",
        "throw", "catch", "block_idle", "block_front1", "block_front2", "block_left1", "block_left2", "block_right1",
        "block_right2", "dashattack", "sprint", "attack_backwards", "jumpattack_fall", "jumpattack_land",
        "jumpattack_end", "thrown_flail", "thrown_flyingfront", "thrown_flyingback", "thrown_landfront",
        "thrown_landback", "thrown_tumbleback", "thrown_tumblefront"};
    std::set<std::string> names(clips.begin(), clips.end());
    for (const char* p : postures) {
        names.insert(p);
        for (const char* m : moves) {
            names.insert(std::string(p) + "_" + m);
        }
    }
    for (const char* m : moves) {
        names.insert(m);
    }
    std::vector<std::string> prefixes;
    if (bank.starts_with("human_")) {
        prefixes.emplace_back(bank);
    } else {
        prefixes.push_back(std::string(bank) + "_sabre");
        prefixes.emplace_back(bank);
    }
    std::vector<std::string> out;
    for (const std::string& prefix : prefixes) {
        for (const std::string& n : names) {
            for (const char* suffix : {"_full", "_upper", "_lower", ""}) {
                out.push_back(prefix + "_" + n + suffix);
            }
        }
    }
    return out;
}

} // namespace swbfo::bf2
