// bf2tool: inspect Battlefront II munged files (.lvl).

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <tuple>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "bf2/animation.h"
#include "bf2/combo.h"
#include "bf2/effect.h"
#include "bf2/hash.h"
#include "bf2/hud.h"
#include "bf2/level.h"
#include "bf2/model_export.h"
#include "bf2/odf.h"
#include "bf2/sound.h"
#include "bf2/ucfb.h"
#include "retarget/retarget.h"
#include "swg/body_clips.h"
#include "swg/character_export.h"
#include "swg/gltf.h"
#include "swg/image.h"
#include "swg/keyframe_animation.h"
#include "swg/tre_library.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"

namespace {

using namespace swbfo;
using namespace swbfo::bf2;

// A walker's footfall sound (the AT-ST's com_weap_layered_at_step): its key's
// name is hashed and wasn't found, so it's known by its hash.
constexpr uint32_t WALKER_STEP_SOUND = 0x97157af6;

constexpr const char* usage = R"(usage:
  bf2tool tree <file.lvl> [--depth <n>]
  bf2tool list <file.lvl> <tag>
  bf2tool check <dir>
  bf2tool skeleton <file.lvl> <bank>
  bf2tool anims <file.lvl> <bank> [name...]
  bf2tool combos <side.lvl> [combo]
  bf2tool saber-clips <_lvl_pc dir> <side> <bank>
  bf2tool export-combos <_lvl_pc dir> <out dir>
  bf2tool odf <file.lvl> [class]
  bf2tool export-loadout <_lvl_pc dir> <side> <soldier class> -o <loadout.ini> [--items <dir>]
  bf2tool export-weapon <_lvl_pc dir> <side> <weapon class> -o <imported_assets dir>
  bf2tool export-vehicle <_lvl_pc dir> <side> <vehicle class> -o <out dir> [--map <map>]...
  bf2tool export-map <_lvl_pc dir> <map> -o <out dir> [--mode conquest] [--sky <planet>] [--skip <layer>]...
                     [--skip-sublevel <name>]...
                     [--death <region>]... [--landing <region>]... [--open <object>]... [--team <post>=<n>]...
                     [--disable <barrier>]... [--drop-boundary <path>]... [--set <object>.<property>=<value>]...
                     [--layer <layer>] [--flag <object>=<0|1|2>]... [--flag-capture <region>=<1|2>]...
                     [--regen <object>=<health a second>]... [--kill-plays <object>=<animation group>]...
                     [--kill-stops <object>=<animation group>]... [--kill-removes <object>=<death region>]...
                     [--start-plays <animation group>]... [--timed-death <region>=<first>,<on>,<off>]...
                     [--fly-height <min>,<max>] [--extents <half>] [--score-limit <points>]
                     [--shield <ctrl>=<targets>]... [--link <src>=<targets>]...
                     [--turret-mainframe <obj>=<turrets>]... [--kill-turrets <obj>=<turrets>]...
                     [--system <obj>=<team>:<kind>:<points>:<label>]... [--drawn-walls <model>]...
  bf2tool export-hud <_lvl_pc dir> -o <out dir>
  bf2tool export-loadscreens <_lvl_pc dir> -o <out dir>
  bf2tool export-shell <_lvl_pc dir> -o <out dir>
  bf2tool export-effects <_lvl_pc dir> -o <out dir> [--map <map>]...
  bf2tool export-audio <_lvl_pc dir> -o <out dir>
  bf2tool export-character <_lvl_pc dir> <side> <model_or_class> -o <out dir> [--name <out_name>]
                           [--swg <dir of .tre> [--clips-from <ini>]] [--saber-banks]
)";

std::vector<uint8_t> read_file(const std::filesystem::path& path);

// BIN_ payload of the chunk with `tag` and NAME `bank`.
std::span<const uint8_t> bank_payload(const UcfbNode& root, std::string_view tag, const std::string& bank) {
    const UcfbNode* chunk = find_named_chunk(root, tag, bank);
    const UcfbNode* bin = chunk ? chunk->child("BIN_") : nullptr;
    if (!bin) {
        throw std::runtime_error("no " + std::string(tag) + " chunk named " + bank);
    }
    return bin->data;
}

int cmd_skeleton(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::vector<uint8_t> bytes = read_file(args[0]);
    const AnimationSkeleton skeleton = parse_animation_skeleton(bank_payload(parse_ucfb(bytes), "zaf_", args[1]));
    std::vector<Quat> world_rotation;
    std::vector<Vec3> world_position;
    for (const AnimationJoint& joint : skeleton.joints) {
        const int parent = joint.parent_hash == 0 ? -1 : skeleton.find(joint.parent_hash);
        const Quat parent_rotation = parent < 0 ? Quat{} : world_rotation[size_t(parent)];
        const Vec3 parent_position = parent < 0 ? Vec3{} : world_position[size_t(parent)];
        world_rotation.push_back(parent_rotation * joint.rotation);
        world_position.push_back(parent_position + rotate(parent_rotation, joint.translation));
        const Vec3 p = world_position.back();
        std::cout << std::format("{:18} parent {:18} rest world position ({:7.3f}, {:7.3f}, {:7.3f})\n",
                                 bone_label(joint.hash), joint.parent_hash ? bone_label(joint.parent_hash) : "-",
                                 p.x, p.y, p.z);
    }
    return 0;
}

int cmd_anims(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::vector<uint8_t> bytes = read_file(args[0]);
    const std::vector<Animation> animations = parse_animation_bank(bank_payload(parse_ucfb(bytes), "zaa_", args[1]));
    std::map<uint32_t, std::string> names;
    for (size_t i = 2; i < args.size(); ++i) {
        names[name_hash(args[i])] = args[i];
    }
    for (const Animation& animation : animations) {
        const auto name = names.find(animation.name_hash);
        std::cout << std::format("{:08x} {:>4} frames {:>3} bones  {}\n", animation.name_hash, animation.frame_count,
                                 animation.tracks.size(), name == names.end() ? "" : name->second);
    }
    return 0;
}

std::string option(const std::vector<std::string>& args, const std::string& flag) {
    const auto it = std::find(args.begin(), args.end(), flag);
    return it != args.end() && it + 1 != args.end() ? *(it + 1) : std::string();
}

std::vector<uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + ": cannot open");
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
}

// The combos of every side file (all, imp, rep, cis, jed), each once by name
// and bank: the first side to have one wins. `sides` gets the side file each
// came from (an index into `keep`).
std::vector<SideCombo> all_side_combos(const std::filesystem::path& lvl_pc,
                                       std::vector<std::vector<uint8_t>>& keep, std::vector<size_t>* sides = nullptr) {
    std::vector<SideCombo> out;
    std::set<std::string> seen;
    for (const char* side : {"all", "imp", "rep", "cis", "jed"}) {
        const std::filesystem::path path = lvl_pc / "side" / (std::string(side) + ".lvl");
        if (!std::filesystem::exists(path)) {
            continue;
        }
        keep.push_back(read_file(path));
        for (SideCombo& combo : read_side_combos(parse_ucfb(keep.back()))) {
            if (seen.insert(combo.name + "|" + combo.bank).second) {
                out.push_back(std::move(combo));
                if (sides != nullptr) {
                    sides->push_back(keep.size() - 1);
                }
            }
        }
    }
    return out;
}

// combos: a side file's combos in .combo syntax, each headed by its name,
// bank and the saber naming it; or one, by name.
int cmd_combos(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::vector<uint8_t> bytes = read_file(args[0]);
    for (const SideCombo& combo : read_side_combos(parse_ucfb(bytes))) {
        if (args.size() > 1 && combo.name != args[1]) {
            continue;
        }
        std::cout << std::format("// combo {} (bank {}, saber {})\n", combo.name, combo.bank, combo.weapon)
                  << combo_text(combo.tree) << "\n";
    }
    return 0;
}

// saber-clips: a saber bank's clips by name, found by hashing what every
// side file's combos play and the soldier postures (saber_clip_candidates).
int cmd_saber_clips(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << usage;
        return 2;
    }
    std::vector<std::vector<uint8_t>> keep;
    std::set<std::string> clips;
    for (const SideCombo& combo : all_side_combos(args[0], keep)) {
        const std::set<std::string> c = combo_clips(combo.tree);
        clips.insert(c.begin(), c.end());
    }
    std::map<uint32_t, std::string> names;
    for (const std::string& name : saber_clip_candidates(args[2], clips)) {
        names.emplace(name_hash(name), name);
    }
    const std::vector<uint8_t> bytes = read_file(std::filesystem::path(args[0]) / "side" / (args[1] + ".lvl"));
    const std::vector<Animation> animations = parse_animation_bank(bank_payload(parse_ucfb(bytes), "zaa_", args[2]));
    size_t known = 0;
    for (const Animation& animation : animations) {
        const auto name = names.find(animation.name_hash);
        known += name != names.end();
        std::cout << std::format("{:08x} {:>4} frames {:>3} bones  {}\n", animation.name_hash, animation.frame_count,
                                 animation.tracks.size(), name == names.end() ? "?" : name->second);
    }
    std::cerr << std::format("{} of {} clips named\n", known, animations.size());
    return 0;
}

// export-combos: every side file's combos as <out dir>/<name>.combo (or
// <name>.<bank>.combo: bf2::combo_file_name), for the game's melee (core
// reads them: docs/JEDI.md). Each first lists the clips it plays as
// ClipFrames("stand_attack1a", 13, "human_sabre_stand_attack1a_full"): the
// clip, its length in frames (30 a second) and the full name it plays as,
// the hero's own (its overlay bank's) where it has one, else the base bank's,
// else human_sabre's.
int cmd_export_combos(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path out_dir = args[1];
    std::filesystem::create_directories(out_dir);
    std::vector<std::vector<uint8_t>> keep;
    std::vector<size_t> sides;
    const std::vector<SideCombo> combos = all_side_combos(args[0], keep, &sides);
    // A bank's clips: name hash -> frames.
    std::map<std::string, std::map<uint32_t, uint32_t>> banks;
    const auto bank_frames = [&](size_t side, const std::string& bank) -> const std::map<uint32_t, uint32_t>& {
        auto [it, added] = banks.try_emplace(bank);
        if (added) {
            const UcfbNode root = parse_ucfb(keep[side]);
            if (const UcfbNode* zaa = find_named_chunk(root, "zaa_", bank); zaa != nullptr && zaa->child("BIN_")) {
                for (const Animation& a : parse_animation_bank(zaa->child("BIN_")->data)) {
                    it->second[a.name_hash] = a.frame_count;
                }
            }
        }
        return it->second;
    };
    size_t written = 0;
    for (size_t c = 0; c < combos.size(); ++c) {
        const SideCombo& combo = combos[c];
        std::ofstream out(out_dir / combo_file_name(combo), std::ios::binary);
        out << std::format("// Battlefront II's {} combo (bank {}{}, saber {}), exported by bf2tool export-combos.\n",
                           combo.name, combo.bank, combo.overlay.empty() ? "" : ", over it " + combo.overlay,
                           combo.weapon);
        size_t missing = 0;
        for (const std::string& clip : combo_clips(combo.tree)) {
            if (clip.ends_with("_upper") || clip.ends_with("_lower")) {
                continue;  // a half: the whole is listed (combo_clips)
            }
            std::vector<std::pair<std::string, std::string>> prefixes;  // (bank, name prefix)
            if (!combo.overlay.empty()) {
                prefixes.push_back({combo.overlay, combo.overlay + "_sabre_"});
                prefixes.push_back({combo.overlay, combo.overlay + "_"});
            }
            prefixes.push_back({combo.bank, combo.bank + "_"});
            // A bank not human_sabre falls back to it (human_doublesabre has
            // no throw, catch or back attack: ASSUMPTION, as Battlefront's
            // banks fall back to the human ones).
            if (combo.bank != "human_sabre") {
                prefixes.push_back({"human_sabre", "human_sabre_"});
            }
            bool found = false;
            for (const auto& [bank, prefix] : prefixes) {
                const auto& frames = bank_frames(sides[c], bank);
                for (const char* suffix : {"_full", "", "_upper", "_lower"}) {
                    const std::string full = prefix + clip + suffix;
                    if (const auto it = frames.find(name_hash(full)); it != frames.end()) {
                        out << std::format("ClipFrames(\"{}\", {}, \"{}\");\n", clip, it->second, full);
                        found = true;
                        break;
                    }
                }
                if (found) {
                    break;
                }
            }
            if (!found) {
                ++missing;
                std::cerr << std::format("{}: no clip {}\n", combo_file_name(combo), clip);
            }
        }
        out << combo_text(combo.tree);
        if (missing > 0) {
            std::cerr << std::format("{}: {} clips not in its banks\n", combo_file_name(combo), missing);
        }
        ++written;
    }
    std::cerr << std::format("{} combos\n", written);
    return written > 0 ? 0 : 1;
}

int cmd_tree(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::string depth_option = option(args, "--depth");
    const int max_depth = depth_option.empty() ? 3 : std::stoi(depth_option);
    const std::vector<uint8_t> bytes = read_file(args[0]);
    visit_ucfb(parse_ucfb(bytes), [&](const UcfbNode& node, int depth) {
        if (depth > max_depth) {
            return;
        }
        std::string line = std::format("{}{} {}", std::string(size_t(depth) * 2, ' '), node.tag, node.data.size());
        if (node.tag == "lvl_") {
            line += std::format(" hash={:08x}", node.name_hash);
        }
        if (const std::string name = node.name(); !name.empty()) {
            line += "  \"" + name + "\"";
        }
        std::cout << line << "\n";
    });
    return 0;
}

int cmd_list(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::vector<uint8_t> bytes = read_file(args[0]);
    size_t count = 0;
    visit_ucfb(parse_ucfb(bytes), [&](const UcfbNode& node, int) {
        if (node.tag == args[1]) {
            std::cout << std::format("{:>10}  {}\n", node.data.size(), node.name());
            ++count;
        }
    });
    std::cerr << count << " '" << args[1] << "' chunks\n";
    return 0;
}

// Lists a file's ODF classes, or prints one class's properties.
int cmd_odf(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::vector<uint8_t> bytes = read_file(args[0]);
    const std::vector<OdfClass> classes = read_odf_classes(parse_ucfb(bytes));
    for (const OdfClass& odf : classes) {
        if (args.size() < 2) {
            std::cout << std::format("{}  {:<40} base {:<32} {} properties\n", odf.kind, odf.type, odf.base,
                                     odf.properties.size());
            continue;
        }
        if (odf.type != args[1]) {
            continue;
        }
        std::cout << std::format("{} {} (base {})\n", odf.kind, odf.type, odf.base);
        for (const auto& [hash, value] : odf.properties) {
            const std::string_view name = odf_property_name(hash);
            std::cout << std::format("  {:<28} = {}\n", name.empty() ? std::format("{:08x}", hash) : std::string(name),
                                     value);
        }
    }
    return 0;
}

// A weapon a soldier carries, in its class's order: WeaponAmmo and
// WeaponChannel follow the WeaponName they belong to.
struct CarriedWeapon {
    std::string name;
    std::string ammo;
    int channel = 0;  // 0: primary, 1: secondary (grenades, mines, ...)
};

// A weapon's ordnance: its first OrdnanceName (a mortar's second is for a
// charged shot).
OdfClass ordnance_of(const OdfClass& weapon, const OdfLibrary& library) {
    for (const auto& [hash, value] : weapon.properties) {
        if (hash == odf_hash("OrdnanceName")) {
            return library.resolve(value);
        }
    }
    return library.resolve("");
}

// What a weapon fires, if the game supports it: "bolt" (a cannon firing
// bolts or bullets), "missile" (a launcher) or "grenade" (thrown or lobbed).
std::string projectile_of(const OdfClass& weapon, const OdfClass& ordnance) {
    // A vehicle's guns derive from plain "weapon" (com_weap_veh_laser) or "launcher".
    const bool gun = weapon.base == "cannon" || weapon.base == "weapon" || weapon.base == "launcher";
    if (gun && (ordnance.base == "bolt" || ordnance.base == "bullet")) {
        return "bolt";
    }
    // The snowspeeder's rear gun (towcableweapon): its harpoon flies as a
    // bolt; the seat's TowCable line (written with it) makes it a tow cable.
    if (weapon.base == "towcableweapon" && ordnance.base == "towcable") {
        return "bolt";
    }
    // ASSUMPTION: a beam (the hover tank's turret laser) as a bolt, written
    // faster than its ordnance says (write_weapon); a guided rocket (the
    // AT-ST's, steered by its gunner in Battlefront) as a plain missile.
    if (gun && (ordnance.base == "beam" || ordnance.base == "fatray")) {
        return "beam";  // the Geonosian turret's fat ray too
    }
    // An emitter (flamethrowers, the incinerator, the arc caster): a cone
    // that hits what's in it at once.
    if (ordnance.base == "emitterordnance") {
        return "cone";
    }
    // ASSUMPTION: a cannon's shell (Kashyyyk's recoilless) as a lobbed
    // grenade that bursts where it lands.
    if (gun && ordnance.base == "shell") {
        return "shell";
    }
    // A wrist rocket is a "cannon" firing missiles.
    if ((weapon.base == "launcher" || weapon.base == "weapon" || weapon.base == "cannon") && ordnance.base == "missile") {
        return "missile";
    }
    // A remote rocket (the award launcher's, steered by its firer), not a
    // remote droid (piloted: an item's, the game's own).
    if (weapon.base == "remote" && ordnance.base != "droid") {
        return "missile";
    }
    if (weapon.base == "grenade" && (ordnance.base == "sticky" || ordnance.base == "shell" || ordnance.base == "grenade")) {
        return "grenade";
    }
    return "";
}

// First whitespace-delimited token (strips trailing " defer" flags on sound names).
std::string first_token(std::string_view text) {
    const size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) {
        return {};
    }
    const size_t end = text.find_first_of(" \t\r\n", start);
    return std::string(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
}

// Writes one weapon section: the weapon, its ordnance and its explosion.
void write_weapon(std::ostream& out, const char* section, const CarriedWeapon& carried, const OdfLibrary& library,
                  const std::string& projectile) {
    const OdfClass weapon = library.resolve(carried.name);
    const OdfClass ordnance = ordnance_of(weapon, library);
    const bool beam = projectile == "beam";
    const bool shell = projectile == "shell";
    out << "\n[" << section << "]\nName = " << carried.name
        << "\nProjectile = " << (beam ? "bolt" : shell ? "grenade" : projectile) << "\n";
    if (!carried.ammo.empty()) {
        out << "WeaponAmmo = " << carried.ammo << "\n";
    }
    for (const char* key : {"ShotDelay", "RoundsPerClip", "ReloadTime", "HeatPerShot", "HeatRecoverRate",
                            "HeatThreshold", "YawSpread", "PitchSpread", "SpreadPerShot", "SpreadRecoverRate",
                            "SpreadLimit", "ShotsPerSalvo", "ShotElevate", "MaxRange", "ZoomMin", "ZoomMax",
                            "ZoomFirstPerson", "MuzzleFlash", "FlashColor",
                            "FlashLength", "FlashLightColor", "FlashLightRadius", "FlashLightDuration",
                            "SalvoCount", "SalvoDelay", "MaxPressedTime", "TriggerSingle", "LockOnRange", "LockTime",
                            "LockOnAngle", "LockOffAngle", "TargetLockMaxDistance", "TargetLockMaxDistanceLose",
                            "AutoAimSize", "AITargetPerson"}) {
        if (const auto value = weapon.get(key)) {
            // A charged weapon lists its pellets for a tap and for a full
            // charge (the bowcaster's 7, then 1): ours charges up to the most.
            if (std::string_view(key) == "ShotsPerSalvo" && std::atof(weapon.get("MaxPressedTime").value_or("0").c_str()) > 0) {
                int most = 0;
                for (const auto& [hash, v] : weapon.properties) {
                    if (hash == odf_hash("ShotsPerSalvo")) most = std::max(most, std::atoi(v.c_str()));
                }
                out << key << " = " << std::max(most, 1) << "\n";
                continue;
            }
            out << key << " = " << *value << "\n";
        }
    }
    std::string fire_sound = first_token(weapon.get("FireSound").value_or(""));
    if (fire_sound.empty()) {
        fire_sound = first_token(weapon.get("FireLoopSound").value_or(""));
    }
    // A chaingun's (com_weap_veh_chaingun's, com_weap_veh_fly_chaingun's and
    // their children: the tri-fighter's cannon, the Hailfire's, the troop
    // transport's turret, the AT-TE's rear gun, the space maps' chaingun
    // turrets; the Z-6's) is its BarrelSound (its WarmUpSound spins it up).
    // Without it they fired with a rifle's sound (bug report 217).
    if (fire_sound.empty()) {
        fire_sound = first_token(weapon.get("BarrelSound").value_or(""));
    }
    if (!fire_sound.empty()) {
        out << "FireSound = " << fire_sound << "\n";
    }
    for (const char* key : {"FireEmptySound", "ReloadSound", "OverheatSound", "OverheatStopSound"}) {
        if (const auto value = weapon.get(key)) {
            const std::string tok = first_token(*value);
            if (!tok.empty()) {
                out << key << " = " << tok << "\n";
            }
        }
    }
    std::string change_sound = first_token(weapon.get("WeaponChangeSound").value_or(""));
    if (change_sound.empty()) {
        change_sound = first_token(weapon.get("ChangeModeSound").value_or(""));
    }
    if (!change_sound.empty()) {
        out << "WeaponChangeSound = " << change_sound << "\n";
    }
    out << "; ordnance: " << ordnance.type << " (" << ordnance.base << ")\n";
    for (const char* key : {"MaxDamage", "PersonScale", "VehicleScale", "ShieldScale", "BuildingScale", "Velocity",
                            "Acceleration", "MinSpeed",
                            "TurnRate", "Gravity", "Rebound", "LifeSpan",
                            "DamageTransitionDelay", "DamageTransitionPeriod", "DamageFinalDamage",
                            "LaserTexture", "LaserGlowColor", "LaserLength", "LaserWidth", "GlowLength", "BlurLength",
                            "LightColor", "LightRadius", "GeometryName", "TrailEffect"}) {
        if (const auto value = ordnance.get(key)) {
            out << key << " = " << *value << "\n";
        }
    }
    if (projectile == "cone") {
        // An emitter (a flamethrower, the incinerator, the arc caster): each
        // shot hits up to MaxTargets within ConeAngle degrees and ConeLength
        // m, at Damage each (MaxDamage fully charged).
        for (const char* key : {"ConeLength", "ConeAngle", "MaxTargets", "Damage"}) {
            if (const auto value = ordnance.get(key)) {
                out << key << " = " << *value << "\n";
            }
        }
    }
    if (beam) {
        // Near instant (later lines win). A true beam (Battlefront's "beam"
        // ordnance: the vehicles' and turrets' beams) reaches its ordnance's
        // Range (500 m for com_weap_veh_beam_ord; its weapon's MaxRange, 150,
        // is only how far its AI shoots) in a tenth of a second, and is
        // drawn from its gun to what it hit for its ordnance's LifeSpan
        // (BeamTime: 0.75 s); its Gravity is nothing to it. A fat ray (the
        // Geonosian turret's) goes to its weapon's range as a bolt.
        const bool true_beam = ordnance.base == "beam";
        const auto range_text = true_beam ? ordnance.get("Range") : std::nullopt;
        const double range =
            std::max(50.0, std::atof(range_text.value_or(weapon.get("MaxRange").value_or("150")).c_str()));
        const double speed = true_beam ? std::max(1500.0, range / 0.1) : 1500.0;
        out << std::format("Velocity = {:g}\nGravity = 0\nLifeSpan = {:.4f}\n", speed, range / speed);
        if (true_beam) {
            out << "BeamTime = " << std::max(0.05, std::atof(ordnance.get("LifeSpan").value_or("0.5").c_str())) << "\n";
        }
    }
    for (const char* key : {"OrdnanceSound", "CollisionOtherSound"}) {
        if (const auto value = ordnance.get(key)) {
            const std::string tok = first_token(*value);
            if (!tok.empty()) {
                out << key << " = " << tok << "\n";
            }
        }
    }
    std::string impact_effect;
    for (const char* key : {"ImpactEffectSoft", "ImpactEffectTerrain", "ImpactEffectRigid", "ImpactEffectStatic",
                            "ImpactEffect"}) {
        if (const auto value = ordnance.get(key); value && !value->empty()) {
            impact_effect = *value;
            break;
        }
    }
    if (!impact_effect.empty()) {
        out << "ImpactEffect = " << impact_effect << "\n";
    }
    // On a vehicle (bug reports 357, 358): its burst on the hull
    // (ImpactEffectRigid) and on a ship's shield (ImpactEffectShield), and
    // the sound it strikes with (CollisionSound: a starfighter's lasers'
    // com_veh_laser_imp_exp).
    for (const char* key : {"ImpactEffectRigid", "ImpactEffectShield"}) {
        if (const auto value = ordnance.get(key); value && !value->empty()) {
            out << key << " = " << lowercase(first_token(*value)) << "\n";
        }
    }
    if (const auto value = ordnance.get("CollisionSound"); value && !first_token(*value).empty()) {
        out << "ImpactSound = " << lowercase(first_token(*value)) << "\n";
    }
    if (projectile == "grenade") {
        // Its bounce (Friction; Rebound is above) and when its timer (LifeSpan)
        // starts. A "sticky" grenade (the thermal detonator) says nothing of
        // StartTimerOnContact. ASSUMPTION: its timer starts when it lands
        // (0.6 s from the throw would go off in the air).
        if (const auto friction = ordnance.get("Friction")) {
            out << "Friction = " << *friction << "\n";
        }
        const std::string contact =
            ordnance.get("StartTimerOnContact").value_or(lowercase(ordnance.base) == "sticky" ? "1" : "0");
        out << "StartTimerOnContact = " << contact << "\n";
        out << "ExplosionImpact = " << (ordnance.get("ExplosionImpact") ? 1 : 0) << "\n";
    }
    if (shell) {
        out << "StartTimerOnContact = 1\nExplosionImpact = 1\n";  // it bursts where it lands
    }
    std::string explosion_name = ordnance.get("ExplosionName").value_or("");
    for (const char* key : {"ExplosionImpact", "ExplosionExpire"}) {
        if (explosion_name.empty()) {
            explosion_name = ordnance.get(key).value_or("");
        }
    }
    if (explosion_name.empty()) {
        return;
    }
    const OdfClass explosion = library.resolve(explosion_name);
    out << "; explosion: " << explosion.type << "\n";
    if (const auto damage = explosion.get("Damage").value_or(ordnance.get("Damage").value_or("")); !damage.empty()) {
        out << "ExplosionDamage = " << damage << "\n";
    }
    for (const auto& [key, ours] : {std::pair{"DamageRadiusInner", "ExplosionRadiusInner"},
                                    std::pair{"DamageRadiusOuter", "ExplosionRadiusOuter"},
                                    std::pair{"PersonScale", "ExplosionPersonScale"},
                                    std::pair{"VehicleScale", "ExplosionVehicleScale"},
                                    std::pair{"BuildingScale", "ExplosionBuildingScale"},
                                    std::pair{"Push", "ExplosionPush"},
                                    std::pair{"PushRadiusInner", "ExplosionPushRadiusInner"},
                                    std::pair{"PushRadiusOuter", "ExplosionPushRadiusOuter"},
                                    std::pair{"Effect", "ExplosionEffect"}}) {
        if (const auto value = explosion.get(key)) {
            out << ours << " = " << *value << "\n";
        }
    }
    if (const auto sound = explosion.get("SoundProperty")) {
        const std::string tok = first_token(*sound);
        if (!tok.empty()) {
            out << "ExplosionSound = " << tok << "\n";
        }
    }
    // How it shakes the view of whoever's near (bug report 358): Shake,
    // ShakeLength (s), ShakeRadius (m).
    const double shake = std::atof(explosion.get("Shake").value_or("0").c_str());
    const double shake_radius = std::atof(explosion.get("ShakeRadius").value_or("0").c_str());
    if (shake > 0 && shake_radius > 0) {
        out << std::format("ExplosionShake = {:g} {:g} {:g}\n", shake,
                           std::atof(explosion.get("ShakeLength").value_or("1").c_str()), shake_radius);
    }
}

// Writes a Battlefront soldier's kit as a test loadout (core::load_loadout):
// each weapon the game supports as an item file (core::load_weapon), and a
// loadout naming them: its first two primary weapons as the primary and the
// sidearm, and its first grenade as the secondary. Battlefront's per-class
// health and speed aren't kept: there are no classes in this game.
int cmd_export_loadout(const std::vector<std::string>& args) {
    if (args.size() < 5 || args[3] != "-o") {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path dir = args[0];
    const std::filesystem::path out_path = args[4];
    std::filesystem::path items = out_path.parent_path().parent_path() / "items";
    for (size_t i = 5; i + 1 < args.size(); i += 2) {
        if (args[i] == "--items") {
            items = args[i + 1];
        }
    }
    std::vector<std::vector<uint8_t>> files;  // the parsed trees view these bytes
    OdfLibrary library;
    for (const std::filesystem::path& path : {dir / "side" / (args[1] + ".lvl"), dir / "ingame.lvl"}) {
        files.push_back(read_file(path));
        library.add(parse_ucfb(files.back()));
    }
    const OdfClass soldier = library.resolve(args[2]);
    if (soldier.base != "soldier") {
        throw std::runtime_error(args[2] + " is not a soldier class");
    }

    // The kit in order: WeaponAmmo and WeaponChannel follow their WeaponName.
    // No award weapons: they're unlocks.
    std::vector<CarriedWeapon> carried;
    for (const auto& [hash, value] : soldier.properties) {
        if (hash == odf_hash("WeaponName")) {
            carried.push_back({value});
        } else if (!carried.empty() && hash == odf_hash("WeaponAmmo")) {
            carried.back().ammo = value;
        } else if (!carried.empty() && hash == odf_hash("WeaponChannel")) {
            carried.back().channel = std::atoi(value.c_str());
        }
    }
    std::filesystem::create_directories(items);
    std::vector<std::string> held;  // primary, sidearm
    std::string secondary;
    for (const CarriedWeapon& weapon : carried) {
        if (weapon.name.find("award") != std::string::npos) {
            continue;
        }
        const OdfClass def = library.resolve(weapon.name);
        const OdfClass ordnance = ordnance_of(def, library);
        const std::string projectile = projectile_of(def, ordnance);
        const bool as_held = weapon.channel == 0 && held.size() < 2 && !projectile.empty();
        const bool as_secondary = weapon.channel == 1 && secondary.empty() && projectile == "grenade";
        if (!as_held && !as_secondary) {
            std::cerr << std::format("  skipped {} ({}, ordnance {})\n", weapon.name, def.base, ordnance.base);
            continue;
        }
        const std::filesystem::path item = items / (weapon.name + ".ini");
        std::ofstream file(item, std::ios::binary);
        file << "; " << weapon.name << " from Battlefront II (" << args[1]
             << ".lvl, ingame.lvl), written by bf2tool export-loadout.\n"
                "; Game data from your own install: don't commit or share it.\n";
        write_weapon(file, "weapon", weapon, library, projectile);
        if (!file) {
            throw std::runtime_error("cannot write " + item.string());
        }
        if (as_held) {
            held.push_back(weapon.name);
        } else {
            secondary = weapon.name;
        }
        std::cerr << std::format("  {} {} ({}, {})\n", as_held ? (held.size() == 1 ? "primary" : "sidearm") : "secondary",
                                 weapon.name, projectile, ordnance.type);
    }
    if (held.empty()) {
        throw std::runtime_error(args[2] + " carries no weapon the game supports");
    }

    std::filesystem::create_directories(out_path.parent_path());
    std::ofstream out(out_path, std::ios::binary);
    out << "; A test loadout: " << args[2] << "'s kit from Battlefront II, written by bf2tool export-loadout.\n"
        << "; Its weapons are item files in " << items.generic_string() << ".\n\n[loadout]\nName = " << args[2] << "\n"
        << "Items = " << std::filesystem::relative(items, out_path.parent_path()).generic_string() << " ../../items\n"
        << "Primary = " << held[0] << "\n";
    if (held.size() > 1) {
        out << "Sidearm = " << held[1] << "\n";
    }
    if (!secondary.empty()) {
        out << "Secondary = " << secondary << "\n";
    }
    if (!out) {
        throw std::runtime_error("cannot write " + out_path.string());
    }
    std::cerr << "wrote " << out_path.string() << "\n";
    return 0;
}

// Writes one of Battlefront's weapons for the item catalog (docs/WEAPONS.md,
// Battlefront II's weapons): its definition as an item file
// (core::load_weapon), as export-loadout writes it, into
// <out>/items/<class>.ini; and the models it shows into <out>/weapons/bf2/,
// each <model>.gltf with its textures there: the one held (GeometryName, its
// muzzle hp_fire as hp_muzzle), and, where what it fires or puts down has a
// model of its own (a grenade's, a mine's, a turret's, a droid's), that one.
// Its WeaponAmmo is the first soldier's in the side that carries it.
// A lightsaber's own lines (docs/JEDI.md, J3), after its [weapon]: its
// blades (Saber = <hardpoint> <length> <width> <texture> <r g b>: one per
// FirePointName, with the LightSaber* lines after it; the export renames
// hp_fire hp_muzzle), the combo its ComboAnimationBank names (the file
// export-combos writes: <combo>, or <combo>.<bank> off human_sabre), and its
// sounds (its class's or its base's: the hum is OnSound). Each blade's
// texture goes beside the models.
void write_saber(std::ostream& file, const std::string& name, const OdfLibrary& library, const AssetLibrary& assets,
                 const std::filesystem::path& model_dir) {
    const OdfClass* own = library.find(name);
    if (own == nullptr) return;
    struct Blade {
        std::string hardpoint;
        std::string length = "1.0", width = "0.08", texture, color = "255 255 255";
    };
    std::vector<Blade> blades;
    std::string combo;
    for (const auto& [hash, value] : own->properties) {
        if (hash == odf_hash("FirePointName")) {
            blades.push_back({lowercase(first_token(value))});
            if (blades.back().hardpoint == "hp_fire") blades.back().hardpoint = "hp_muzzle";
        } else if (hash == odf_hash("ComboAnimationBank")) {
            std::istringstream words(lowercase(value));
            std::string bank, set, combo_name;
            words >> bank >> set >> combo_name;
            if (!combo_name.empty()) combo = bank == "human_sabre" ? combo_name : combo_name + "." + bank;
        } else if (!blades.empty()) {
            Blade& b = blades.back();
            if (hash == odf_hash("LightSaberLength")) b.length = value;
            else if (hash == odf_hash("LightSaberWidth")) b.width = value;
            else if (hash == odf_hash("LightSaberTexture")) b.texture = lowercase(first_token(value));
            else if (hash == odf_hash("LightSaberTrailColor")) {
                std::istringstream rgb(value);
                int r = 255, g = 255, bl = 255;
                rgb >> r >> g >> bl;
                b.color = std::format("{} {} {}", r, g, bl);
            }
        }
    }
    std::erase_if(blades, [](const Blade& b) { return b.texture.empty(); });
    if (blades.empty()) return;
    for (const Blade& b : blades) {
        file << std::format("Saber = {} {} {} {} {}\n", b.hardpoint, b.length, b.width, b.texture, b.color);
        if (assets.texture(b.texture) != nullptr) {
            std::filesystem::create_directories(model_dir);
            export_texture(assets, b.texture, model_dir / (b.texture + ".png"));
        }
    }
    if (!combo.empty()) file << "Combo = " << combo << "\n";
    const OdfClass resolved = library.resolve(name);
    for (const char* key : {"OnSound", "TurnOnSound", "TurnOffSound", "HitSound", "DeflectSound"}) {
        if (const auto v = resolved.get(key)) file << "Saber" << key << " = " << lowercase(first_token(*v)) << "\n";
    }
}

int cmd_export_weapon(const std::vector<std::string>& args) {
    const std::filesystem::path out_root = option(args, "-o");
    if (args.size() < 5 || out_root.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path dir = args[0];
    const std::string name = lowercase(args[2]);
    AssetLibrary assets;
    for (const std::filesystem::path& path : {dir / "side" / (args[1] + ".lvl"), dir / "ingame.lvl"}) {
        assets.add(read_file(path));
    }
    const OdfLibrary& library = assets.classes();
    if (library.find(name) == nullptr) {
        throw std::runtime_error(name + " is not a class in side/" + args[1] + ".lvl");
    }
    const OdfClass weapon = library.resolve(name);
    const OdfClass ordnance = ordnance_of(weapon, library);

    CarriedWeapon carried{name};
    for (const OdfClass& cls : library.all()) {
        bool carries = false;
        for (const auto& [hash, value] : cls.properties) {
            if (hash == odf_hash("WeaponName")) {
                carries = lowercase(value) == name;
            } else if (carries && hash == odf_hash("WeaponAmmo")) {
                carried.ammo = value;
                break;
            }
        }
        if (!carried.ammo.empty()) break;
    }

    // Its models: held, and what it fires or puts down (an entity class's,
    // a mine's or a droid's, or an ordnance's own).
    const std::filesystem::path model_dir = out_root / "weapons" / "bf2";
    std::set<std::string> textures;
    const auto export_one = [&](const std::string& model) -> std::string {
        if (model.empty() || assets.model(model) == nullptr) return {};
        std::filesystem::create_directories(model_dir);
        // (A double-bladed saber's blades: hp_fire1 and hp_fire2.)
        export_model(assets, model, model_dir, model_dir, textures, {},
                     {{"hp_fire", "hp_muzzle"}, {"hp_fire1", "hp_fire1"}, {"hp_fire2", "hp_fire2"}});
        return "weapons/bf2/" + lowercase(model) + ".gltf";
    };
    const std::string held = export_one(lowercase(weapon.get("GeometryName").value_or("")));
    const std::string fired = export_one(lowercase(ordnance.get("GeometryName").value_or("")));

    std::string projectile = projectile_of(weapon, ordnance);
    std::filesystem::create_directories(out_root / "items");
    const std::filesystem::path item = out_root / "items" / (name + ".ini");
    std::ofstream file(item, std::ios::binary);
    file << "; " << name << " from Battlefront II (" << args[1]
         << ".lvl, ingame.lvl), written by bf2tool export-weapon.\n"
            "; Game data from your own install: don't commit or share it.\n";
    if (!projectile.empty()) {
        write_weapon(file, "weapon", carried, library, projectile);
        if (projectile == "missile" && weapon.base == "remote") {
            file << "Guided = 1\n";  // remote rockets: steered by their firer's aim
        }
    } else {
        // What the game doesn't fire as such (a mine, a droid, a dispenser,
        // a cutter): only its name and models, for an item to draw.
        file << "\n[weapon]\nName = " << name << "\nProjectile = none\n";
    }
    if (!held.empty()) file << "Model = " << held << "\n";
    if (!fired.empty()) file << "OrdnanceModel = " << fired << "\n";
    write_saber(file, name, library, assets, model_dir);
    if (!file) {
        throw std::runtime_error("cannot write " + item.string());
    }
    std::cerr << std::format("{} ({} / {}: {}) model {} ordnance model {}\n", name, weapon.base, ordnance.base,
                             projectile.empty() ? "none" : projectile, held.empty() ? "-" : held,
                             fired.empty() ? "-" : fired);
    return 0;
}

// Writes a Battlefront vehicle (a "hover" or a "walker") for the game
// (core::load_vehicle_class): its handling, health and camera from its
// class, its pilot's weapons (those its first section, BODY, lists; the
// ones the game supports) as weapon sections like an item file's, and its
// model as glTF with its textures, into <out dir>/<class>.ini, .gltf.
// A vehicle's guns' fire points (bug report 265), as Battlefront II fires
// them: each seat's weapons (the pilot's, then each later FlyerSection's or
// WalkerSection's, as the [seat]s count them) by WeaponSection (what comes
// before the first is the first's: the X-wing names its gun and first aimer
// ahead of it), each with its aimers (AimerNodeName; NextAimer starts the
// next) and their barrels (BarrelNodeName; NextBarrel starts the next). A
// shot leaves the next aimer in turn, from its next barrel's FirePointName
// (else the barrel's node), else the aimer's FirePointName, else the aimer's
// node. An aimer that only carries another (with neither a FirePointName nor
// barrels while another of its weapon's has one: the AT-ST chin gun's cube5
// over its mouth pivot, the hover tanks' lgun_x over lgun_y, the spider
// droid's turret_y_1) is left out. Flattened into the cycle the client draws
// by: shot k from aimer k % aimers, at its barrel (k / aimers) % barrels.
struct WeaponFirePoints {
    std::string name;  // its WeaponName
    std::vector<std::string> points;  // lowercase hardpoint names, in firing order
};
std::vector<std::vector<WeaponFirePoints>> vehicle_fire_points(const OdfClass& vehicle) {
    struct Barrel {
        std::string node, fire;
    };
    struct Aimer {
        std::string node, fire;
        std::vector<Barrel> barrels;
    };
    struct Group {
        int section = 1;
        std::string name;
        std::vector<Aimer> aimers;
    };
    std::vector<std::vector<Group>> seats(1);
    int sections = 0;
    int current = 1;
    const auto group = [&]() -> Group& {
        for (Group& g : seats.back()) {
            if (g.section == current) return g;
        }
        seats.back().push_back({current, {}, {}});
        return seats.back().back();
    };
    const auto aimer = [&]() -> Aimer& {
        Group& g = group();
        if (g.aimers.empty()) g.aimers.emplace_back();
        return g.aimers.back();
    };
    for (const auto& [hash, value] : vehicle.properties) {
        const std::string word = lowercase(first_token(value));
        if (hash == odf_hash("FlyerSection") || hash == odf_hash("WalkerSection")) {
            if (++sections >= 2) seats.emplace_back();
            current = 1;
        } else if (hash == odf_hash("WeaponSection")) {
            current = std::max(1, std::atoi(value.c_str()));
        } else if (hash == odf_hash("WeaponName")) {
            Group* g = &group();
            if (!g->name.empty() && g->name != value) {
                // (A second gun in one section: its own.)
                for (const Group& other : seats.back()) current = std::max(current, other.section + 1);
                g = &group();
            }
            g->name = value;
        } else if (hash == odf_hash("AimerNodeName")) {
            Group& g = group();
            if (g.aimers.empty() || !g.aimers.back().node.empty()) g.aimers.emplace_back();
            g.aimers.back().node = word;
        } else if (hash == odf_hash("NextAimer")) {
            group().aimers.emplace_back();
        } else if (hash == odf_hash("BarrelNodeName")) {
            Aimer& a = aimer();
            if (a.barrels.empty() || !a.barrels.back().node.empty()) a.barrels.emplace_back();
            a.barrels.back().node = word;
        } else if (hash == odf_hash("NextBarrel")) {
            aimer().barrels.emplace_back();
        } else if (hash == odf_hash("FirePointName")) {
            Aimer& a = aimer();
            (a.barrels.empty() ? a.fire : a.barrels.back().fire) = word;
        }
    }
    std::vector<std::vector<WeaponFirePoints>> out;
    for (const std::vector<Group>& seat : seats) {
        std::vector<WeaponFirePoints>& into = out.emplace_back();
        for (const Group& g : seat) {
            std::vector<std::pair<bool, std::vector<std::string>>> aimers;  // (given its own, its points)
            for (const Aimer& a : g.aimers) {
                std::vector<std::string> points;
                for (const Barrel& b : a.barrels) {
                    if (!b.fire.empty() || !b.node.empty()) points.push_back(!b.fire.empty() ? b.fire : b.node);
                }
                const bool given = !points.empty() || !a.fire.empty();
                if (points.empty() && (!a.fire.empty() || !a.node.empty())) {
                    points.push_back(!a.fire.empty() ? a.fire : a.node);
                }
                if (!points.empty()) aimers.push_back({given, std::move(points)});
            }
            if (std::any_of(aimers.begin(), aimers.end(), [](const auto& a) { return a.first; })) {
                std::erase_if(aimers, [](const auto& a) { return !a.first; });
            }
            size_t longest = 0;
            for (const auto& a : aimers) longest = std::max(longest, a.second.size());
            WeaponFirePoints weapon{g.name, {}};
            for (size_t k = 0; k < aimers.size() * longest; ++k) {
                const std::vector<std::string>& points = aimers[k % aimers.size()].second;
                weapon.points.push_back(points[(k / aimers.size()) % points.size()]);
            }
            into.push_back(std::move(weapon));
        }
    }
    return out;
}

// A [weapon]'s FirePoints line (core load_vehicle_class), for the gun
// `weapon` of seat `seat` (0: the pilot's), if its file names any.
void write_fire_points(std::ostream& out, const std::vector<std::vector<WeaponFirePoints>>& seats, size_t seat,
                       const std::string& weapon) {
    if (seat >= seats.size()) return;
    for (const WeaponFirePoints& w : seats[seat]) {
        if (w.name != weapon || w.points.empty()) continue;
        out << "FirePoints =";
        for (const std::string& p : w.points) out << " " << p;
        out << "\n";
        return;
    }
}

int cmd_export_vehicle(const std::vector<std::string>& args) {
    if (args.size() < 5 || args[3] != "-o") {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path dir = args[0];
    const std::filesystem::path out_dir = args[4];
    AssetLibrary library;
    const std::filesystem::path explicit_lvl = dir / (args[1] + ".lvl");
    const std::filesystem::path side_lvl = std::filesystem::exists(explicit_lvl) ? explicit_lvl : dir / "side" / (args[1] + ".lvl");
    for (const std::filesystem::path& path : {side_lvl, dir / "ingame.lvl"}) {
        library.add(read_file(path));
    }
    // --map <map>: a map that places it, whose own level holds what the side
    // file leaves out (Tatooine's barge turret's tat_skiff01 is only in
    // tat2.lvl). After the side's: what they hold comes from them.
    for (size_t i = 5; i + 1 < args.size(); ++i) {
        if (args[i] == "--map") {
            const std::string map = lowercase(args[i + 1]);
            const std::filesystem::path lvl = dir / map.substr(0, 3) / (map + ".lvl");
            if (std::filesystem::exists(lvl)) {
                library.add(read_file(lvl));
            } else {
                std::cerr << "  no " << lvl.string() << "\n";
            }
        }
    }
    const std::string name = lowercase(args[2]);
    if (library.classes().find(name) == nullptr) {
        throw std::runtime_error(args[2] + " isn't in " + args[1] + ".lvl");
    }
    const OdfClass vehicle = library.classes().resolve(name);
    // A map's turret (side/tur.lvl's armedbuildings) is a vehicle that
    // stays put: its operator's section (TURRET1) has its limits and guns.
    // A command walker (the AT-AT, the AT-TE: Battlefront's mobile command
    // posts) is a walker here; commandflyers are flyers/transports.
    const std::string base = lowercase(vehicle.base);
    const std::string kind =
        base == "armedbuilding" ? "turret" : base == "commandwalker" ? "walker" : base == "commandflyer" ? "flyer" : base;
    if (kind != "hover" && kind != "walker" && kind != "turret" && kind != "flyer") {
        throw std::runtime_error(args[2] + " is a " + vehicle.base + ", not a hover or walker vehicle, flyer, or turret");
    }
    std::filesystem::create_directories(out_dir);
    std::ofstream out(out_dir / (name + ".ini"), std::ios::binary);
    out << "; " << name << " from Battlefront II (" << args[1] << ".lvl, ingame.lvl), written by bf2tool "
        << "export-vehicle.\n; Game data from your own install: don't commit or share it.\n\n[vehicle]\nName = "
        << name << "\nKind = " << kind << "\n";
    // Most classes name themselves only in Battlefront's localization (not
    // read): a name from the class's, for those without a Label.
    if (!vehicle.get("Label")) {
        static const std::map<std::string, std::string> known{
            {"combatspeeder", "Combat Speeder"}, {"bos_combatspeeder", "Combat Speeder"},
            {"fightertank", "Hover Tank"},        {"speederbike", "Speeder Bike"},
            {"barcspeeder", "BARC Speeder"},      {"aat", "AAT"},
            {"stap", "STAP"},                     {"atat", "AT-AT"},
            {"atte", "AT-TE"},                    {"oneman_atst", "AT-RT"},
            {"spider", "Spider Walker"},          {"tauntaun", "Tauntaun"},
            {"recoilless_kas", "Recoilless Cannon"}, {"recoilless_lg", "Recoilless Cannon"},
            {"tat_barge", "Barge Turret"},        {"beam", "Beam Turret"},
            {"xwing_sc", "X-Wing"},               {"ywing_sc", "Y-Wing"},
            {"awing", "A-Wing"},                  {"gunship_sc", "Transport"},
            {"tiefighter_sc", "TIE Fighter"},     {"tiebomber_sc", "TIE Bomber"},
            {"tieinterceptor", "TIE Interceptor"}, {"trooptrans", "Imperial Shuttle"},
            {"anakinstarfighter_sc", "Jedi Starfighter"}, {"arc170fighter_sc", "ARC-170"},
            {"vwing", "V-Wing"},                  {"droidfighter_sc", "Droid Starfighter"},
            {"tridroidfighter", "Tri-Fighter"},   {"greviousfighter", "Belbullab-22"},
            {"droidgunship", "Droid Gunship"}};
        const std::string tail = name.substr(std::min(name.size(), name.find('_', name.find('_') + 1) + 1));
        const auto it = known.find(tail);
        std::string label = it != known.end() ? it->second : tail;
        if (it == known.end() && !label.empty()) label[0] = char(std::toupper(static_cast<unsigned char>(label[0])));
        out << "Label = " << label << "\n";
    }
    const std::string geometry = vehicle.get("GeometryName").value_or(name);
    // A map turret's yaw node faces where the turret does: Battlefront turns
    // it to the aim, so its rest turn isn't seen (AssetLibrary::unturn_bone).
    // A vehicle's gunner turret keeps its own: a tail gun rests facing back.
    if (kind == "turret") {
        for (const auto& [hash, value] : vehicle.properties) {
            if (hash == odf_hash("TurretNodeName") && !value.empty()) library.unturn_bone(geometry, value);
        }
    }
    // The driver's seat's values: those before any Flyer- or WalkerSection
    // or in its BODY one, not in a gunner's (the jungle AT-ST's TURRET1 has
    // its own limits and eye; the Y-wing has no BODY section, only its tail
    // gun's TURRET1, whose 4.0 turn and pitch rates made the ship itself turn
    // five times as fast as Battlefront's 0.75 and 1.0). The rest are the
    // whole vehicle's wherever they stand (the jungle AT-ST's MaxHealth comes
    // after its TURRET1).
    const auto body_value = [&](std::string_view key) -> std::optional<std::string> {
        static constexpr std::array<std::string_view, 10> seat_keys{
            "TrackCenter", "TrackOffset", "EyePointOffset", "PitchLimits", "YawLimits",
            "TurnRate",    "PitchRate",   "TiltValue",      "TurnFilter",  "PitchFilter"};
        if (std::find(seat_keys.begin(), seat_keys.end(), key) == seat_keys.end()) {
            return vehicle.get(key);
        }
        std::optional<std::string> found;
        bool body = true;
        for (const auto& [hash, value] : vehicle.properties) {
            if (hash == odf_hash("FlyerSection") || hash == odf_hash("WalkerSection")) {
                body = lowercase(first_token(value)) == "body";
            } else if (body && hash == odf_hash(key)) {
                found = value;
            }
        }
        return found;
    };
    for (const char* key : {"Label", "VehicleType", "MaxHealth", "MaxSpeed", "MaxStrafeSpeed", "MaxTurnSpeed",
                            "Acceleration", "Deceleration", "Traction", "ForwardSpeed", "ReverseSpeed",
                            "StrafeSpeed", "BoostSpeed", "BoostAcceleration", "EnergyAutoRestore",
                            "EnergyBoostDrain", "TurnRate", "TurnFilter", "PitchRate", "SetAltitude", "LiftSpring",
                            "LiftDamp", "GravityScale", "SpinRate", "BankAngle", "TrackCenter", "TrackOffset",
                            "EyePointOffset", "TiltValue", "PitchLimits", "YawLimits", "LegPairCount",
                            "MapTexture", "HealthTexture", "ExplosionName", "EngineSound", "WakeEffect",
                            "ContrailEffect", "MinSpeed", "TakeoffSpeed", "TakeoffTime", "TakeoffHeight",
                            "LandingSpeed", "LandingTime", "LandedHeight"}) {
        if (const auto value = body_value(key)) {
            const std::string text(*value);
            out << key << " = " << (std::string_view(key) == "EngineSound" ? first_token(text) : text) << "\n";
        }
    }
    if (!vehicle.get("ExplosionName")) {
        if (const auto destruct = vehicle.get("ExplosionDestruct")) {
            out << "ExplosionName = " << *destruct << "\n";
        }
    }
    // Mobile spawn offsets on commandflyer transports (`SpawnPointLocation`).
    for (const auto& [hash, value] : vehicle.properties) {
        if (hash == odf_hash("SpawnPointLocation")) {
            double sx = 0, sy = 0, sz = 0;
            if (std::istringstream(value) >> sx >> sy >> sz) {
                out << std::format("SpawnPoint = {:.3f} {:.3f} {:.3f}\n", sx, sy, sz);
            }
        }
    }
    // Its rider's pose, a soldier clip (export-species retargets them): its
    // Pilot9Pose (nine still poses; the game holds the first) or its
    // PilotAnimation, as "human_<name>". ASSUMPTION: the speeder bike's own
    // (speederbike_9pose) comes out leaning back with its arms up, so it
    // rides as the BARC speeder's rider does.
    {
        std::string pose;
        for (const auto& [hash, value] : vehicle.properties) {
            if ((hash == odf_hash("Pilot9Pose") || hash == odf_hash("PilotAnimation")) && pose.empty() &&
                !value.empty()) {
                pose = lowercase(first_token(value));
            }
        }
        if (pose == "speederbike_9pose") pose = "barc_9pose";
        if (!pose.empty()) out << "RiderPose = human_" << pose << "\n";
        // Where it goes: its PilotPosition hardpoint (the pose lifts the
        // rider from there to the seat). The game keeps only a pose's lift
        // of the hips (tools/retarget, soldier.gd's _hold_dummyroot), so a
        // pose that also carries the hips along the vehicle has that added
        // here: the STAP's stap_ride puts them 1.045 m back of its hardpoint
        // (frame 0's root, measured), which sets the feet on its footpegs
        // and the hands on its rear handles. Without it the rider stood a
        // metre forward, inside the column.
        if (const auto at = vehicle.get("PilotPosition"); at && !pose.empty()) {
            const double carried_z = pose == "stap_ride" ? -1.045 : 0.0;
            const Skeleton skeleton = library.read_skeleton_of(geometry);
            for (const ModelBone& b : skeleton.bones) {
                if (lowercase(b.name) == lowercase(first_token(*at))) {
                    const auto p = skeleton.model_transform(b.name).position;
                    out << std::format("RiderSeat = {:.3f} {:.3f} {:.3f}\n", p[0], p[1], p[2] + carried_z);
                }
            }
        }
    }
    // A walker's footfalls: the sound and the effect (StompEffect) as each
    // foot lands.
    {
        bool step = false, stomp = false;
        for (const auto& [hash, value] : vehicle.properties) {
            if (hash == WALKER_STEP_SOUND && !step && !value.empty()) {
                out << "StepSound = " << lowercase(first_token(value)) << "\n";
                step = true;
            } else if (hash == odf_hash("StompEffect") && !stomp && !value.empty()) {
                out << "StompEffect = " << lowercase(first_token(value)) << "\n";
                stomp = true;
            }
        }
    }
    // A starfighter's engines' glow (ThrustEffect, one per engine): the
    // effect, where (ThrustAttachOffset in its ThrustAttachPoint node, in the
    // model's space), and how big from its least throttle to its most
    // (ThrustEffectMinScale, MaxScale): the game swells it as it speeds up
    // and boosts.
    {
        struct Thrust {
            std::string effect, node;
            std::array<float, 3> offset{};
            double min = 1, max = 1;
        };
        std::vector<Thrust> thrusts;
        for (const auto& [hash, value] : vehicle.properties) {
            if (hash == odf_hash("ThrustEffect") && !value.empty()) {
                thrusts.push_back({lowercase(first_token(value))});
            } else if (thrusts.empty()) {
                continue;
            } else if (hash == odf_hash("ThrustAttachPoint")) {
                thrusts.back().node = first_token(value);
            } else if (hash == odf_hash("ThrustAttachOffset")) {
                auto& o = thrusts.back().offset;
                std::istringstream(value) >> o[0] >> o[1] >> o[2];
            } else if (hash == odf_hash("ThrustEffectMinScale")) {
                std::istringstream(value) >> thrusts.back().min;
            } else if (hash == odf_hash("ThrustEffectMaxScale")) {
                std::istringstream(value) >> thrusts.back().max;
            }
        }
        if (!thrusts.empty()) {
            Skeleton skeleton;
            if (const UcfbNode* skel = library.skeleton(geometry)) {
                skeleton = read_skeleton(*skel);
            }
            for (const Thrust& t : thrusts) {
                // (A node the skeleton hasn't: the offset alone.)
                const auto p = skeleton.model_transform(t.node).apply(t.offset);
                out << std::format("Thrust = {} {:.3f} {:.3f} {:.3f} {:g} {:g}\n", t.effect, p[0], p[1], p[2], t.min,
                                   t.max);
            }
        }
    }
    // A starfighter's contrails (ContrailEffect, each with its
    // ContrailAttachPoint node and ContrailAttachOffset, in the model's
    // space), thin and thick ones at each wingtip, growing from
    // ContrailEffectMinScale to MaxScale as it speeds up from
    // ContrailEffectMinSpeed (of its boosted speed) to boosting: written as
    // Contrail = <effect> x y z <min speed> <min scale> <max scale> (bug
    // report 218: only the first effect was kept, drawn at the tail).
    {
        struct Contrail {
            std::string effect, node;
            std::array<float, 3> offset{};
            double min_speed = 0, min = 1, max = 1;
        };
        std::vector<Contrail> contrails;
        for (const auto& [hash, value] : vehicle.properties) {
            if (hash == odf_hash("ContrailEffect") && !value.empty()) {
                contrails.push_back({lowercase(first_token(value))});
            } else if (contrails.empty()) {
                continue;
            } else if (hash == odf_hash("ContrailAttachPoint")) {
                contrails.back().node = first_token(value);
            } else if (hash == odf_hash("ContrailAttachOffset")) {
                auto& o = contrails.back().offset;
                std::istringstream(value) >> o[0] >> o[1] >> o[2];
            } else if (hash == odf_hash("ContrailEffectMinSpeed")) {
                std::istringstream(value) >> contrails.back().min_speed;
            } else if (hash == odf_hash("ContrailEffectMinScale")) {
                std::istringstream(value) >> contrails.back().min;
            } else if (hash == odf_hash("ContrailEffectMaxScale")) {
                std::istringstream(value) >> contrails.back().max;
            }
        }
        if (!contrails.empty()) {
            Skeleton skeleton;
            if (const UcfbNode* skel = library.skeleton(geometry)) {
                skeleton = read_skeleton(*skel);
            }
            for (const Contrail& c : contrails) {
                const auto p = skeleton.model_transform(c.node).apply(c.offset);
                out << std::format("Contrail = {} {:.3f} {:.3f} {:.3f} {:g} {:g} {:g}\n", c.effect, p[0], p[1], p[2],
                                   c.min_speed, c.min, c.max);
            }
        }
    }
    // Its boost sounds (BoostSound: a sound, the speed it plays at, of its
    // boosted speed, and whether going up past it, 1, or down, 0): the
    // engine's shifts, the highest up going into a boost and down coming
    // out of it (bug report 218).
    for (const auto& [hash, value] : vehicle.properties) {
        if (hash != odf_hash("BoostSound")) {
            continue;
        }
        std::istringstream fields(value);
        std::string sound;
        double at = 0;
        int up = 0;
        if (fields >> sound >> at >> up) {
            out << std::format("BoostSound = {} {:g} {}\n", lowercase(sound), at, up != 0 ? 1 : 0);
        }
    }
    // Its explosion when destroyed: damage and reach, for whoever's near.
    const auto explosion_name = vehicle.get("ExplosionName").has_value() ? vehicle.get("ExplosionName")
                                                                         : vehicle.get("ExplosionDestruct");
    if (explosion_name) {
        const OdfClass explosion = library.classes().resolve(*explosion_name);
        for (const auto& [key, ours] : {std::pair{"Damage", "ExplosionDamage"},
                                        std::pair{"DamageRadiusInner", "ExplosionRadiusInner"},
                                        std::pair{"DamageRadiusOuter", "ExplosionRadiusOuter"},
                                        std::pair{"Effect", "ExplosionEffect"}}) {
            if (const auto value = explosion.get(key)) {
                out << ours << " = " << *value << "\n";
            }
        }
        if (const auto sound = explosion.get("SoundProperty"); sound && !sound->empty()) {
            out << "ExplosionSound = " << lowercase(first_token(*sound)) << "\n";
        }
        // How it shakes the view of whoever's near (bug report 358): Shake,
        // ShakeLength (s), ShakeRadius (m; an X-wing's 1, 1, 35).
        const double shake = std::atof(explosion.get("Shake").value_or("0").c_str());
        const double shake_radius = std::atof(explosion.get("ShakeRadius").value_or("0").c_str());
        if (shake > 0 && shake_radius > 0) {
            out << std::format("ExplosionShake = {:g} {:g} {:g}\n", shake,
                               std::atof(explosion.get("ShakeLength").value_or("1").c_str()), shake_radius);
        }
    }
    // Its end, for drawing: the sound it dies with (DeathSound), where its
    // explosion goes off (ExplosionOffset: an AT-ST's head), a walker's last
    // explosion as its fall ends (FinalExplosion's effect and sound at
    // FinalExplosionOffset, in its model's space as it lies), and what's
    // left standing (DestroyedGeometryName: a turret's wreck).
    // (DeathAnimationExplosion isn't written: none of the shipped walkers'
    // names an explosion class their levels hold.)
    std::set<std::string> textures_written;
    if (const auto sound = vehicle.get("DeathSound"); sound && !sound->empty()) {
        out << "DeathSound = " << lowercase(first_token(*sound)) << "\n";
    }
    if (const auto offset = vehicle.get("ExplosionOffset")) {
        out << "ExplosionOffset = " << *offset << "\n";
    }
    if (const auto final_name = vehicle.get("FinalExplosion");
        final_name && library.classes().find(lowercase(*final_name)) != nullptr) {
        const OdfClass final_explosion = library.classes().resolve(lowercase(*final_name));
        if (const auto effect = final_explosion.get("Effect"); effect && !effect->empty()) {
            out << "FinalExplosionEffect = " << lowercase(*effect) << "\n";
        }
        if (const auto sound = final_explosion.get("SoundProperty"); sound && !sound->empty()) {
            out << "FinalExplosionSound = " << lowercase(first_token(*sound)) << "\n";
        }
        out << "FinalExplosionOffset = " << vehicle.get("FinalExplosionOffset").value_or("0 0 0") << "\n";
    }
    if (const auto destroyed = vehicle.get("DestroyedGeometryName")) {
        const std::string wreck = lowercase(*destroyed);
        if (!wreck.empty() && wreck != lowercase(geometry) && library.model(wreck) != nullptr) {
            try {
                export_model(library, wreck, out_dir, out_dir / "textures", textures_written);
                out << "DestroyedModel = " << wreck << ".gltf\n";
            } catch (const std::exception& error) {
                std::cerr << "  wreck " << wreck << ": " << error.what() << "\n";
            }
        }
    }
    // The pieces it flies apart into ([chunk]s, after the weapons): each
    // ChunkSection's model (ChunkGeometryName, written next to its own), how
    // fast it's thrown (ChunkSpeed; ChunkUpFactor) and spun (ChunkOmega,
    // radians a second about its x, y, z), the smoke it trails flying
    // (ChunkTrailEffect), the burst as it lands (ChunkTerrainEffect), and
    // the smoke that rises from it where it lies (ChunkSmokeEffect at its
    // ChunkSmokeNodeName hardpoint, in the chunk's space).
    struct Chunk {
        std::string model, omega, trail, terrain, smoke, smoke_node;
        std::optional<std::string> speed, up;
    };
    std::vector<Chunk> chunks;
    for (const auto& [hash, value] : vehicle.properties) {
        if (hash == odf_hash("ChunkSection")) {
            chunks.push_back({});
            continue;
        }
        const bool chunk_key = hash == odf_hash("ChunkGeometryName") || hash == odf_hash("ChunkOmega") ||
                               hash == odf_hash("ChunkSpeed") || hash == odf_hash("ChunkUpFactor") ||
                               hash == odf_hash("ChunkTrailEffect") || hash == odf_hash("ChunkTerrainEffect") ||
                               hash == odf_hash("ChunkSmokeEffect") || hash == odf_hash("ChunkSmokeNodeName");
        if (!chunk_key) continue;
        if (chunks.empty()) chunks.push_back({});
        Chunk& c = chunks.back();
        if (hash == odf_hash("ChunkGeometryName")) c.model = lowercase(first_token(value));
        else if (hash == odf_hash("ChunkOmega")) c.omega = value;
        else if (hash == odf_hash("ChunkSpeed")) c.speed = value;
        else if (hash == odf_hash("ChunkUpFactor")) c.up = value;
        else if (hash == odf_hash("ChunkTrailEffect")) c.trail = lowercase(first_token(value));
        else if (hash == odf_hash("ChunkTerrainEffect")) c.terrain = lowercase(first_token(value));
        else if (hash == odf_hash("ChunkSmokeEffect")) c.smoke = lowercase(first_token(value));
        else c.smoke_node = first_token(value);
    }
    std::string chunk_sections;
    int chunks_written = 0;
    for (const Chunk& c : chunks) {
        if (c.model.empty() || library.model(c.model) == nullptr) {
            if (!c.model.empty()) std::cerr << "  no chunk model " << c.model << "\n";
            continue;
        }
        try {
            export_model(library, c.model, out_dir, out_dir / "textures", textures_written);
        } catch (const std::exception& error) {
            std::cerr << "  chunk " << c.model << ": " << error.what() << "\n";
            continue;
        }
        chunk_sections += "\n[chunk]\nModel = " + c.model + ".gltf\n";
        if (c.speed) chunk_sections += "Speed = " + *c.speed + "\n";
        if (c.up) chunk_sections += "UpFactor = " + *c.up + "\n";
        if (!c.omega.empty()) chunk_sections += "Omega = " + c.omega + "\n";
        if (!c.trail.empty()) chunk_sections += "Trail = " + c.trail + "\n";
        if (!c.terrain.empty()) chunk_sections += "TerrainEffect = " + c.terrain + "\n";
        if (!c.smoke.empty()) {
            chunk_sections += "Smoke = " + c.smoke + "\n";
            if (!c.smoke_node.empty()) {
                // (A hardpoint the chunk hasn't: its origin.)
                const Skeleton skeleton = library.read_skeleton_of(c.model);
                std::string bone = c.smoke_node;
                for (const ModelBone& b : skeleton.bones) {
                    if (lowercase(b.name) == lowercase(c.smoke_node)) bone = b.name;
                }
                const auto p = skeleton.model_transform(bone).position;
                chunk_sections += std::format("SmokeAt = {:.3f} {:.3f} {:.3f}\n", p[0], p[1], p[2]);
            }
        }
        ++chunks_written;
    }
    // Its explosion's own debris (bug report 358): NumChunks of its
    // ChunkGeometryName (Battlefront's shared com_mediumchunk1, not a piece
    // of the vehicle), thrown at ChunkSpeed (its least and most), spun at
    // ChunkOmega and trailing ChunkTrailEffect, as [debris]: a Galaxies
    // ship built on this class keeps them (they're no part of its model).
    if (explosion_name) {
        const OdfClass explosion = library.classes().resolve(*explosion_name);
        const int count = std::atoi(explosion.get("NumChunks").value_or("0").c_str());
        const std::string model = lowercase(first_token(explosion.get("ChunkGeometryName").value_or("")));
        if (count > 0 && !model.empty() && library.model(model) != nullptr) {
            try {
                export_model(library, model, out_dir, out_dir / "textures", textures_written);
                chunk_sections += std::format("\n[debris]\nModel = {}.gltf\nCount = {}\n", model, count);
                if (const auto speed = explosion.get("ChunkSpeed")) chunk_sections += "Speed = " + *speed + "\n";
                if (const auto omega = explosion.get("ChunkOmega")) chunk_sections += "Omega = " + *omega + "\n";
                if (const auto trail = explosion.get("ChunkTrailEffect"); trail && !trail->empty()) {
                    chunk_sections += "Trail = " + lowercase(first_token(*trail)) + "\n";
                }
            } catch (const std::exception& error) {
                std::cerr << "  debris " << model << ": " << error.what() << "\n";
            }
        } else if (count > 0 && !model.empty()) {
            std::cerr << "  no debris model " << model << "\n";
        }
    }
    // A walker's clips (its AnimationName bank): its legs hang from its
    // skeleton, so it's written posed by them. Clip names are hashed; those
    // found by hashing likely words are named, the rest by their hash. A
    // flyer's bank holds its "takeoff" alone (its wings, gear and hatches:
    // the game's vehicles.gd plays it as it lifts off, back as it lands).
    std::vector<ModelClip> clips;
    if (const auto bank_name = vehicle.get("AnimationName")) {
        const UcfbNode* bank = library.animation_bank(*bank_name);
        const UcfbNode* bin = bank ? bank->child("BIN_") : nullptr;
        if (bin != nullptr) {
            std::map<uint32_t, std::string> names;
            for (const char* word : {"idle", "turnl", "turnr", "death01", "walkforward", "walkbackward", "walk",
                                     "walkback", "forward", "backward", "runforward", "runbackward", "stand",
                                     "crouch", "fire", "strafeleft", "straferight", "stepleft", "stepright",
                                     "takeoff"}) {
                names[name_hash(word)] = word;
            }
            // The AT-ST's steps, whose names weren't found, by what they do
            // (their root's motion and where their feet start and end): a
            // stride, then the other (each ending where the other starts),
            // a start from standing into each, and a stop from each's first pose.
            for (const auto& [hash, role] : {std::pair{0x52054ecbu, "walk_a"}, std::pair{0x92cfb678u, "walk_b"},
                                            std::pair{0x8cf982bbu, "walkstart_a"},
                                            std::pair{0x7ac23eb6u, "walkstart_b"},
                                            std::pair{0x722b8a22u, "walkstop_a"},
                                            std::pair{0xaeb58c68u, "walkstop_b"}}) {
                names.try_emplace(hash, role);
            }
            double stride_speed = 0;
            for (Animation& clip : parse_animation_bank(bin->data)) {
                const auto known = names.find(clip.name_hash);
                std::string clip_name = known != names.end() ? known->second : std::format("{:08x}", clip.name_hash);
                // Its steps in place: the game moves the walker, so the bone
                // that carries it forward (the one that drifts furthest
                // across the ground) loses that drift, spread evenly over the
                // clip. (Its death keeps its fall.)
                AnimationTrack* carrier = nullptr;
                double drift = 0;
                for (AnimationTrack& track : clip.tracks) {
                    if (track.translations.size() < 2) continue;
                    const Vec3 d = track.translations.back() - track.translations.front();
                    const double ground = std::hypot(d.x, d.z);
                    if (ground > drift) {
                        drift = ground;
                        carrier = &track;
                    }
                }
                if (carrier != nullptr && drift > 0.05 && clip_name.starts_with("walk")) {
                    const Vec3 d = carrier->translations.back() - carrier->translations.front();
                    const float last = float(carrier->translations.size() - 1);
                    for (size_t f = 0; f < carrier->translations.size(); ++f) {
                        carrier->translations[f].x -= d.x * float(f) / last;
                        carrier->translations[f].z -= d.z * float(f) / last;
                    }
                    if (clip_name == "walk_a" && clip.frame_count > 1) {
                        stride_speed = drift / ((clip.frame_count - 1) / animation_fps);
                    }
                }
                std::cerr << std::format("  clip {} ({} frames, {:.2f} m over the ground)\n", clip_name,
                                         clip.frame_count, drift);
                // A walker on more than one pair of legs (the AT-AT) has a
                // clip of each step for each pair, after the named one, as
                // long as it: Battlefront plays them together, so they're
                // played as one (each bone moved by whichever clip moves it).
                const bool unnamed = known == names.end();
                if (unnamed && !clips.empty() && clips.back().animation.frame_count == clip.frame_count &&
                    !std::all_of(clips.back().name.begin(), clips.back().name.end(),
                                 [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); })) {
                    const auto moving = [](const AnimationTrack& t) {
                        for (size_t f = 1; f < t.rotations.size(); ++f) {
                            const Quat& a = t.rotations[0];
                            const Quat& b = t.rotations[f];
                            if (std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z) + std::abs(a.w - b.w) >
                                1e-4f) {
                                return true;
                            }
                        }
                        for (size_t f = 1; f < t.translations.size(); ++f) {
                            const Vec3 d = t.translations[f] - t.translations[0];
                            if (std::abs(d.x) + std::abs(d.y) + std::abs(d.z) > 1e-4f) return true;
                        }
                        return false;
                    };
                    Animation& into = clips.back().animation;
                    int merged = 0;
                    for (const AnimationTrack& track : clip.tracks) {
                        if (!moving(track)) continue;
                        auto it = std::find_if(into.tracks.begin(), into.tracks.end(),
                                               [&](const AnimationTrack& t) { return t.bone_hash == track.bone_hash; });
                        if (it == into.tracks.end()) {
                            into.tracks.push_back(track);
                            ++merged;
                        } else if (!moving(*it)) {
                            *it = track;
                            ++merged;
                        }
                    }
                    std::cerr << std::format("    merged into {} ({} bones)\n", clips.back().name, merged);
                    continue;
                }
                clips.push_back({std::move(clip_name), std::move(clip)});
            }
            if (stride_speed > 0) {
                out << std::format("StrideSpeed = {:.3f}\n", stride_speed);
            }
        } else {
            std::cerr << std::format("  no animation bank {}\n", *bank_name);
        }
    }
    // A gunner's turret turns on its model (TurretNodeName, AimerNodeName):
    // its nodes are kept, as a walker's are (a clip of none if it has none).
    const bool aimed = std::any_of(vehicle.properties.begin(), vehicle.properties.end(), [](const auto& p) {
        return p.first == odf_hash("TurretNodeName") || p.first == odf_hash("AimerNodeName");
    });
    if (aimed && clips.empty()) {
        Animation rest;
        rest.frame_count = 1;
        clips.push_back({"rest", std::move(rest)});
    }
    // Unposed first: its box (posed, segments sit in their bones' spaces).
    const ModelExport model = export_model(library, geometry, out_dir, out_dir / "textures", textures_written);
    std::optional<ModelExport> posed;
    if (!clips.empty()) {
        // (A walker's solids through its steps: sweep_solids.)
        posed = export_model(library, geometry, out_dir, out_dir / "textures", textures_written, clips, {}, {}, {}, {},
                             kind == "walker");
        std::cerr << std::format("  posed: {} segments, {} skipped, {} clips\n", posed->segments, posed->skipped,
                                 clips.size());
    }
    out << "Model = " << geometry << ".gltf\n";
    // Its body, for walls and hits: the box round what's drawn (its
    // collision primitives can sit off it: the speeder bike's are 0.7 m
    // high), else round its collision (mesh and primitives), in game space
    // (Battlefront's as it stands).
    const std::vector<CollisionTriangle> collision = model_collision(library, geometry);
    if (model.segments > 0 && model.min[1] < model.max[1]) {
        out << std::format("Bounds = {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}\n", model.min[0], model.min[1],
                           model.min[2], model.max[0], model.max[1], model.max[2]);
    } else if (!collision.empty()) {
        std::array<float, 3> lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const CollisionTriangle& triangle : collision) {
            for (const auto& p : {triangle.a, triangle.b, triangle.c}) {
                for (size_t k = 0; k < 3; ++k) {
                    lo[k] = std::min(lo[k], p[k]);
                    hi[k] = std::max(hi[k], p[k]);
                }
            }
        }
        out << std::format("Bounds = {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}\n", lo[0], lo[1], lo[2], hi[0], hi[1],
                           hi[2]);
    }
    // Its box landed, where its landed pose (the takeoff clip's first frame)
    // stands apart from its model's own by more than a few centimeters: the
    // droid starfighter on its folded wings, its body 5 m up, where its box
    // lay flat on the ground under it (admin report 375). Every other
    // flyer's model rests in its landed pose already.
    if (model.segments > 0 && posed && posed->landed && posed->landed_min[1] < posed->landed_max[1]) {
        float apart = 0;
        for (size_t k = 0; k < 3; ++k) {
            apart = std::max({apart, std::abs(posed->landed_min[k] - model.min[k]),
                              std::abs(posed->landed_max[k] - model.max[k])});
        }
        if (apart > 0.05f) {
            out << std::format("LandedBounds = {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}\n", posed->landed_min[0],
                               posed->landed_min[1], posed->landed_min[2], posed->landed_max[0],
                               posed->landed_max[1], posed->landed_max[2]);
        }
    }
    // A flyer's solids landed, to players on foot: boxes round the columns
    // of what's drawn in its landed pose low enough to walk into (core
    // landed_solids_of), so a body walks under the droid starfighter's belly,
    // 5 m up, and is stopped by its legs (the owner, 2026-12-30: "yes,
    // landed ships should block players").
    if (kind == "flyer") {
        const auto& drawn = posed && posed->landed ? posed->solid_triangles : model.solid_triangles;
        std::vector<std::array<core::Vec3, 3>> triangles;
        triangles.reserve(drawn.size());
        for (const auto& t : drawn) {
            triangles.push_back({core::Vec3{t[0][0], t[0][1], t[0][2]}, core::Vec3{t[1][0], t[1][1], t[1][2]},
                                 core::Vec3{t[2][0], t[2][1], t[2][2]}});
        }
        const auto solids = core::landed_solids_of(triangles);
        for (const auto& [lo, hi] : solids) {
            out << std::format("LandedSolid = {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}\n", lo.x, lo.y, lo.z, hi.x,
                               hi.y, hi.z);
        }
        std::cerr << std::format("  landed: {} solids from {} triangles\n", solids.size(), triangles.size());
    } else {
        // A ground vehicle's solids, to players on foot: the same columns of
        // what's drawn of it, a walker's through every step of its clips
        // (where its legs go in any of them), so a body walks under an
        // AT-AT's belly and is stopped by its legs; a hover vehicle's or
        // turret's, its model as it stands (the owner, 2026-12-30: "lets
        // handle speedersm tanks walkers bots and creatures then").
        const auto& drawn = posed && !posed->solid_triangles.empty() ? posed->solid_triangles : model.solid_triangles;
        std::vector<std::array<core::Vec3, 3>> triangles;
        triangles.reserve(drawn.size());
        for (const auto& t : drawn) {
            triangles.push_back({core::Vec3{t[0][0], t[0][1], t[0][2]}, core::Vec3{t[1][0], t[1][1], t[1][2]},
                                 core::Vec3{t[2][0], t[2][1], t[2][2]}});
        }
        const auto solids = core::landed_solids_of(triangles);
        for (const auto& [lo, hi] : solids) {
            out << std::format("Solid = {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}\n", lo.x, lo.y, lo.z, hi.x, hi.y,
                               hi.z);
        }
        std::cerr << std::format("  solid: {} boxes from {} triangles\n", solids.size(), triangles.size());
    }
    // Where each gun's shots leave the model (bug report 265).
    const std::vector<std::vector<WeaponFirePoints>> fire_points = vehicle_fire_points(vehicle);
    // The pilot's weapons: WeaponName entries before the second section.
    int sections = 0;
    int weapons = 0;
    std::vector<CarriedWeapon> carried;
    for (const auto& [hash, value] : vehicle.properties) {
        if (hash == odf_hash("FlyerSection") || hash == odf_hash("WalkerSection")) {
            ++sections;
        } else if (sections <= 1 && hash == odf_hash("WeaponName")) {
            carried.push_back({value});
        } else if (sections <= 1 && !carried.empty() && hash == odf_hash("WeaponAmmo")) {
            carried.back().ammo = value;
        }
    }
    for (const CarriedWeapon& weapon : carried) {
        const OdfClass def = library.classes().resolve(weapon.name);
        const OdfClass ordnance = ordnance_of(def, library.classes());
        const std::string projectile = projectile_of(def, ordnance);
        if (projectile.empty() || weapons >= 2) {
            std::cerr << std::format("  skipped {} ({}, ordnance {})\n", weapon.name, def.base, ordnance.base);
            continue;
        }
        write_weapon(out, "weapon", weapon, library.classes(), projectile);
        write_fire_points(out, fire_points, 0, weapon.name);
        std::cerr << std::format("  weapon {} ({}, {})\n", weapon.name, projectile, ordnance.type);
        ++weapons;
    }
    // Its damage effects: smoking, sparking and burning as it's hurt (each
    // DamageEffect while its health is between DamageStartPercent and
    // DamageStopPercent, at its DamageAttachPoint hardpoint), as [damage]s.
    {
        struct Damage {
            double start = 100, stop = 0;
            std::string effect, at;
        };
        std::vector<Damage> damages;
        for (const auto& [hash, value] : vehicle.properties) {
            if (hash == odf_hash("DamageStartPercent")) {
                damages.push_back({});
                damages.back().start = std::atof(value.c_str());
            } else if (!damages.empty() && hash == odf_hash("DamageStopPercent")) {
                damages.back().stop = std::atof(value.c_str());
            } else if (!damages.empty() && hash == odf_hash("DamageEffect")) {
                damages.back().effect = lowercase(value);
            } else if (!damages.empty() && hash == odf_hash("DamageAttachPoint")) {
                damages.back().at = value;
            }
        }
        Skeleton skeleton;
        if (const UcfbNode* skel = library.skeleton(geometry)) {
            skeleton = read_skeleton(*skel);
        }
        for (const Damage& d : damages) {
            if (d.effect.empty()) continue;
            std::string bone = d.at;
            for (const ModelBone& b : skeleton.bones) {
                if (lowercase(b.name) == lowercase(d.at)) bone = b.name;
            }
            const auto p = skeleton.model_transform(bone).position;  // (its origin if no such hardpoint)
            out << std::format("\n[damage]\nEffect = {}\nStart = {:g}\nStop = {:g}\nAt = {:.3f} {:.3f} {:.3f}\n", d.effect,
                               d.start, d.stop, p[0], p[1], p[2]);
        }
    }
    // Its wheels and treads (each WheelSection), as [wheel]s: Battlefront
    // scrolls the texture of what the model node WheelTexture names draws by
    // the vehicle's speed and turn (OdfWheel); the client scrolls the node's
    // mesh, else the Materials listed (wheel_materials).
    for (const OdfWheel& wheel : vehicle_wheels(vehicle)) {
        const std::vector<std::string> materials = wheel_materials(library, geometry, wheel.node);
        out << "\n[wheel]\nNode = " << lowercase(wheel.node) << "\n";
        if (!materials.empty()) {
            out << "Materials =";
            for (const std::string& m : materials) out << " " << m;
            out << "\n";
        }
        out << std::format("VelocToU = {:g}\nVelocToV = {:g}\nOmegaToU = {:g}\nOmegaToV = {:g}\n", wheel.veloc_to_u,
                           wheel.veloc_to_v, wheel.omega_to_u, wheel.omega_to_v);
        std::cerr << std::format("  wheel {} ({} material(s))\n", wheel.node, materials.size());
    }
    // Its gunners' seats: each later section (the hover tank's TURRET1) with
    // its eye, aim limits and weapons ([weapon]s with Seat = its number);
    // one without weapons is left out.
    struct Aimer {
        std::string node;
        std::string yaw, pitch;  // AimerYawLimits, AimerPitchLimits ("" unset)
    };
    struct Seat {
        std::string name;
        std::map<std::string, std::string> values;
        std::vector<CarriedWeapon> weapons;
        std::string turret_node;
        std::vector<Aimer> aimers;
        std::string pending_yaw, pending_pitch;  // limits before their node
    };
    std::vector<Seat> seats;
    sections = 0;
    for (const auto& [hash, value] : vehicle.properties) {
        if (hash == odf_hash("FlyerSection") || hash == odf_hash("WalkerSection")) {
            if (++sections >= 2) seats.push_back({value, {}, {}});
        } else if (seats.empty()) {
            continue;
        } else if (hash == odf_hash("WeaponName")) {
            seats.back().weapons.push_back({value});
        } else if (hash == odf_hash("WeaponAmmo") && !seats.back().weapons.empty()) {
            seats.back().weapons.back().ammo = value;
        } else if (hash == odf_hash("TurretNodeName")) {
            seats.back().turret_node = value;
        } else if (hash == odf_hash("AimerNodeName")) {
            // Limits given before a node are its; those after, the last node's
            // (Battlefront's files have it both ways).
            Seat& seat = seats.back();
            seat.aimers.push_back({value, seat.pending_yaw, seat.pending_pitch});
            seat.pending_yaw.clear();
            seat.pending_pitch.clear();
        } else if (hash == odf_hash("AimerYawLimits") || hash == odf_hash("AimerPitchLimits")) {
            Seat& seat = seats.back();
            const bool yaw = hash == odf_hash("AimerYawLimits");
            if (!seat.aimers.empty() && (yaw ? seat.aimers.back().yaw : seat.aimers.back().pitch).empty()) {
                (yaw ? seat.aimers.back().yaw : seat.aimers.back().pitch) = value;
            } else {
                (yaw ? seat.pending_yaw : seat.pending_pitch) = value;
            }
        } else {
            for (const char* key : {"EyePointOffset", "YawLimits", "PitchLimits", "TrackCenter", "TrackOffset"}) {
                if (hash == odf_hash(key)) seats.back().values[key] = value;
            }
        }
    }
    int seat_number = 0;
    for (const Seat& seat : seats) {
        std::vector<std::pair<CarriedWeapon, std::string>> usable;
        for (const CarriedWeapon& weapon : seat.weapons) {
            const OdfClass def = library.classes().resolve(weapon.name);
            const std::string projectile = projectile_of(def, ordnance_of(def, library.classes()));
            if (!projectile.empty() && usable.size() < 2) {
                usable.push_back({weapon, projectile});
            } else {
                std::cerr << std::format("  seat {}: skipped {}\n", seat.name, weapon.name);
            }
        }
        if (usable.empty()) {
            continue;
        }
        ++seat_number;
        out << "\n[seat]\nName = " << seat.name << "\n";
        for (const auto& [key, value] : seat.values) {
            out << key << " = " << value << "\n";
        }
        // Its turret on the model: the node that turns with the gunner's aim
        // (TurretNodeName, else an aimer that only yaws) and the one that
        // tilts with it (an aimer that only pitches).
        const auto zero = [](const std::string& limits) {
            std::istringstream in(limits);
            double lo = 0, hi = 0;
            in >> lo >> hi;
            return lo == 0 && hi == 0;
        };
        std::string turret = seat.turret_node, tilt;
        for (const Aimer& aimer : seat.aimers) {
            if (turret.empty() && zero(aimer.pitch) && !zero(aimer.yaw)) turret = aimer.node;
            if (tilt.empty() && zero(aimer.yaw) && !zero(aimer.pitch)) tilt = aimer.node;
        }
        if (!turret.empty()) out << "TurretNode = " << lowercase(turret) << "\n";
        if (!tilt.empty()) out << "PitchNode = " << lowercase(tilt) << "\n";
        // A tow cable (Battlefront's towcableweapon: the snowspeeder's rear
        // gun): how near a walker must be to lock on, and how long locking
        // takes (LockOnRange, LockTime).
        for (const auto& [weapon, projectile] : usable) {
            const OdfClass def = library.classes().resolve(weapon.name);
            if (def.base == "towcableweapon") {
                out << "TowCable = " << def.get("LockOnRange").value_or("70") << " "
                    << def.get("LockTime").value_or("0.4") << "\n";
                std::cerr << std::format("  seat {}: tow cable {}\n", seat.name, weapon.name);
            }
        }
        for (const auto& [weapon, projectile] : usable) {
            write_weapon(out, "weapon", weapon, library.classes(), projectile);
            write_fire_points(out, fire_points, size_t(&seat - seats.data()) + 1, weapon.name);
            out << "Seat = " << seat_number << "\n";
            std::cerr << std::format("  seat {} ({}): weapon {} ({})\n", seat_number, seat.name, weapon.name, projectile);
        }
    }
    out << chunk_sections;
    if (chunks_written > 0) std::cerr << std::format("  {} chunk(s)\n", chunks_written);
    if (!out) {
        throw std::runtime_error("cannot write " + (out_dir / (name + ".ini")).string());
    }
    std::cerr << std::format("{} ({}): model {} ({} segments, {} skipped), {} weapon(s); wrote {}\n", name, kind,
                             geometry, model.segments, model.skipped, weapons, out_dir.string());
    return 0;
}

std::string json_string(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += uint8_t(c) < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

// Writes a Battlefront II map for the game: its terrain as a heightfield
// bake (<map>.r32/.json, like swgtool bake-terrain), its object placements in
// game space (<map>.objects.json), and a game mode's command posts as a map
// file for battlefields (<map>_<mode>.ini), with its boundary and the death
// regions named by --death (the mission script's AddDeathRegion). Each game
// mode is a sublevel; other modes' are left out, and so are any --skip
// layers (e.g. the other era's props) and --open objects (by name: ones
// fought open, Kashyyyk's wooden barricades, or killed by the mission script,
// KillObject: left out as if destroyed, and a command post with them). Like
// the script, --team <post>=<n> sets a post's starting team (SetObjectTeam)
// and --disable <name> drops the AI barriers of that name (DisableBarriers).
// --drop-boundary <path> leaves a boundary path out (the Death Star's cuts
// through the station's south end, where two of its posts are; sealed,
// with its falls death regions, it needs none).
// --drawn-walls <model> adds the walls a model draws to its collision, for
// soldiers (drawn_walls): Battlefront's own leaves some out, and soldiers
// walked through them off the map (Tantive IV's escape pods, bug report 75).
int cmd_export_map(const std::vector<std::string>& args) {
    if (args.size() < 4 || args[2] != "-o") {
        std::cerr << usage;
        return 2;
    }
    const std::string map = args[1];
    const std::filesystem::path out_dir = args[3];
    std::string mode = "conquest";
    std::string mode_layer;  // --layer: the mode's sublevel by its layer's exact name (lowercase)
    std::string sky_code;
    std::vector<std::string> skipped;
    // --skip-sublevel: another mode's sublevel by the name its mission script
    // reads (spa3_campaign), whose layers' names don't say so (spa3_c_turrets,
    // spa3_swing_camp: bug report 97, kept as era props).
    std::vector<std::string> skipped_sublevels;
    std::vector<std::string> deaths;
    std::vector<std::string> landings;
    std::vector<std::string> opened;
    std::vector<std::string> disabled;
    std::vector<std::string> dropped_boundaries;
    std::vector<std::string> drawn_wall_models;  // --drawn-walls (lowercase)
    std::optional<std::array<double, 2>> fly_height;
    double world_extents = 0;
    int score_limit = 0;
    std::vector<std::pair<std::string, std::vector<std::string>>> shield_links;
    std::vector<std::pair<std::string, std::vector<std::string>>> destroy_links;
    std::vector<std::pair<std::string, std::vector<std::string>>> turret_mainframes;
    std::vector<std::pair<std::string, std::vector<std::string>>> kill_turrets;
    struct SpaceSystemArg {
        std::string object, team, kind, points, label;
    };
    std::vector<SpaceSystemArg> space_systems;
    const auto split_csv = [](const std::string& s) {
        std::vector<std::string> parts;
        std::istringstream ss(s);
        for (std::string item; std::getline(ss, item, ',');) {
            if (!item.empty()) {
                parts.push_back(item);
            }
        }
        return parts;
    };
    // What the mission script does when an object is destroyed (OnObjectKill)
    // and stands again (OnObjectRespawn), by the object's name (lowercase):
    // a world animation group it plays (and rewinds), a looping one it
    // pauses, a death region it removes; and how fast the object mends.
    std::map<std::string, double> regens;
    std::map<std::string, std::string> kill_plays, kill_stops, kill_removes;
    // Groups the script plays at the start (lowercase): what they move stands
    // where they leave it. Death regions it turns on and off on a timer:
    // first on after `first` s, for `on` s, then off for `off` s, and again.
    std::vector<std::string> start_plays;
    std::map<std::string, std::array<double, 3>> timed_deaths;
    std::map<std::string, std::string> teams;  // post name (lowercase) -> team
    // object name (lowercase) -> property, value: the mission script's
    // SetProperty (a door's IsLocked, a post's SpawnPath or CaptureRegion)
    std::vector<std::tuple<std::string, std::string, std::string>> sets;
    // A flag mode's flags (the mission script's AddFlag / ObjectiveOneFlagCTF
    // tables): flag object (lowercase) -> owning team ("0" neutral, "1",
    // "2"); capture region (lowercase) -> the team that scores there.
    std::vector<std::pair<std::string, std::string>> flags, flag_captures;
    for (size_t i = 4; i + 1 < args.size(); i += 2) {
        if (args[i] == "--mode") {
            mode = args[i + 1];
        } else if (args[i] == "--layer") {
            mode_layer = lowercase(args[i + 1]);
        } else if (args[i] == "--sky") {
            sky_code = lowercase(args[i + 1]);
        } else if (args[i] == "--skip") {
            skipped.push_back(args[i + 1]);
        } else if (args[i] == "--skip-sublevel") {
            skipped_sublevels.push_back(args[i + 1]);
        } else if (args[i] == "--death") {
            deaths.push_back(args[i + 1]);
        } else if (args[i] == "--landing") {
            landings.push_back(args[i + 1]);
        } else if (args[i] == "--fly-height") {
            double lo = 0, hi = 0;
            char comma = 0;
            if (!(std::istringstream(args[i + 1]) >> lo >> comma >> hi) || comma != ',' || lo >= hi) {
                std::cerr << usage;
                return 2;
            }
            fly_height = {lo, hi};
        } else if (args[i] == "--extents") {
            world_extents = std::atof(args[i + 1].c_str());
        } else if (args[i] == "--score-limit") {
            score_limit = std::atoi(args[i + 1].c_str());
        } else if (args[i] == "--shield" || args[i] == "--link" || args[i] == "--turret-mainframe" ||
                   args[i] == "--kill-turrets") {
            const size_t eq = args[i + 1].find('=');
            if (eq == std::string::npos) {
                std::cerr << usage;
                return 2;
            }
            const std::string key = lowercase(args[i + 1].substr(0, eq));
            std::vector<std::string> targets = split_csv(args[i + 1].substr(eq + 1));
            for (std::string& t : targets) {
                t = lowercase(t);
            }
            auto& dst = args[i] == "--shield" ? shield_links
                        : args[i] == "--link" ? destroy_links
                        : args[i] == "--turret-mainframe" ? turret_mainframes
                                                          : kill_turrets;
            dst.emplace_back(key, std::move(targets));
        } else if (args[i] == "--system") {
            const size_t eq = args[i + 1].find('=');
            if (eq == std::string::npos) {
                std::cerr << usage;
                return 2;
            }
            SpaceSystemArg sys;
            sys.object = lowercase(args[i + 1].substr(0, eq));
            std::istringstream rest(args[i + 1].substr(eq + 1));
            if (!std::getline(rest, sys.team, ':') || !std::getline(rest, sys.kind, ':') ||
                !std::getline(rest, sys.points, ':')) {
                std::cerr << usage;
                return 2;
            }
            std::getline(rest, sys.label);
            space_systems.push_back(std::move(sys));
        } else if (args[i] == "--open") {
            opened.push_back(lowercase(args[i + 1]));
        } else if (args[i] == "--disable") {
            disabled.push_back(lowercase(args[i + 1]));
        } else if (args[i] == "--drop-boundary") {
            dropped_boundaries.push_back(lowercase(args[i + 1]));
        } else if (args[i] == "--drawn-walls") {
            drawn_wall_models.push_back(lowercase(args[i + 1]));
        } else if (args[i] == "--team") {
            const size_t eq = args[i + 1].find('=');
            if (eq == std::string::npos) {
                std::cerr << usage;
                return 2;
            }
            teams[lowercase(args[i + 1].substr(0, eq))] = args[i + 1].substr(eq + 1);
        } else if (args[i] == "--flag" || args[i] == "--flag-capture") {
            const size_t eq = args[i + 1].find('=');
            const std::string team = eq == std::string::npos ? "" : args[i + 1].substr(eq + 1);
            if (team != "0" && team != "1" && team != "2") {
                std::cerr << usage;
                return 2;
            }
            if (args[i] == "--flag-capture" && team == "0") {
                std::cerr << usage;
                return 2;
            }
            (args[i] == "--flag" ? flags : flag_captures).emplace_back(lowercase(args[i + 1].substr(0, eq)), team);
        } else if (args[i] == "--start-plays") {
            start_plays.push_back(lowercase(args[i + 1]));
        } else if (args[i] == "--timed-death") {
            const std::string& value = args[i + 1];
            const size_t eq = value.find('=');
            std::array<double, 3> timing{};
            char comma1 = 0, comma2 = 0;
            if (eq == std::string::npos ||
                !(std::istringstream(value.substr(eq + 1)) >> timing[0] >> comma1 >> timing[1] >> comma2 >> timing[2]) ||
                comma1 != ',' || comma2 != ',') {
                std::cerr << usage;
                return 2;
            }
            timed_deaths[lowercase(value.substr(0, eq))] = timing;
            deaths.push_back(value.substr(0, eq));
        } else if (args[i] == "--regen" || args[i] == "--kill-plays" || args[i] == "--kill-stops" ||
                   args[i] == "--kill-removes") {
            const size_t eq = args[i + 1].find('=');
            if (eq == std::string::npos) {
                std::cerr << usage;
                return 2;
            }
            const std::string object = lowercase(args[i + 1].substr(0, eq)), value = args[i + 1].substr(eq + 1);
            if (args[i] == "--regen") {
                regens[object] = std::atof(value.c_str());
            } else {
                (args[i] == "--kill-plays" ? kill_plays : args[i] == "--kill-stops" ? kill_stops : kill_removes)[object] =
                    lowercase(value);
            }
        } else if (args[i] == "--set") {
            const std::string& set = args[i + 1];
            const size_t dot = set.find('.'), eq = set.find('=');
            if (dot == std::string::npos || eq == std::string::npos || eq < dot) {
                std::cerr << usage;
                return 2;
            }
            sets.emplace_back(lowercase(set.substr(0, dot)), set.substr(dot + 1, eq - dot - 1), set.substr(eq + 1));
        }
    }
    const std::string folder = map.substr(0, 3);
    std::vector<uint8_t> bytes = read_file(std::filesystem::path(args[0]) / folder / (map + ".lvl"));
    Level level = read_level(parse_ucfb(bytes));
    // What the mission script sets, over what the map says (the last value
    // of a property is the one read).
    for (const auto& [name, property, value] : sets) {
        size_t found = 0;
        for (WorldItem& object : level.objects) {
            if (lowercase(object.name) == name) {
                object.properties.emplace_back(odf_hash(property), value);
                ++found;
            }
        }
        if (found == 0) {
            std::cerr << std::format("set: no object {}\n", name);
        }
    }
    // Models and textures: the map's own, then the shared props' (ingame.lvl).
    AssetLibrary library;
    library.add(std::move(bytes));
    if (const std::filesystem::path ingame = std::filesystem::path(args[0]) / "ingame.lvl";
        std::filesystem::exists(ingame)) {
        library.add(read_file(ingame));
    }
    if (sky_code.empty() && folder == "spa" && level.sky.dome_models.empty()) {
        static const std::map<std::string, std::string> space_skies{
            {"spa1", "yav"}, {"spa3", "kas"}, {"spa6", "myg"}, {"spa7", "fel"}, {"spa8", "hot"}, {"spa9", "tat"},
        };
        if (const auto it = space_skies.find(lowercase(map)); it != space_skies.end()) {
            sky_code = it->second;
        }
    }
    if (!sky_code.empty()) {
        const std::filesystem::path spa_sky = std::filesystem::path(args[0]) / "spa" / "spa_sky.lvl";
        if (std::filesystem::exists(spa_sky)) {
            std::vector<uint8_t> sky_bytes = read_file(spa_sky);
            const uint32_t sky_hash = odf_hash(sky_code);
            if (!merge_sky_sublevel(parse_ucfb(sky_bytes), sky_hash, level.sky)) {
                std::cerr << std::format("sky: no sublevel '{}' in spa_sky.lvl\n", sky_code);
            }
            library.add_sublevel(std::move(sky_bytes), sky_hash);
        } else {
            std::cerr << "sky: missing " << spa_sky.string() << "\n";
        }
    }
    std::filesystem::create_directories(out_dir);
    // A map without terrain (aboard Tantive IV): a flat stand-in under
    // everything, the game's ground to fall to, not drawn (`hidden` in the
    // json), with a death region over it (below).
    const bool no_terrain = level.terrain.cells == 0;
    Terrain stand_in;
    double fall_y = 0;
    // The water's rectangles (Battlefront x0 z0 x1 z1) and heights.
    std::vector<std::array<double, 5>> water_boxes;
    if (no_terrain) {
        double reach = 0, low = 1e9;
        for (const WorldItem& object : level.objects) {
            reach = std::max({reach, std::abs(double(object.position[0])), std::abs(double(object.position[2]))});
            low = std::min(low, double(object.position[1]));
        }
        stand_in.name = map;
        stand_in.unit = 8;
        stand_in.cells = std::max(8, int(std::ceil((reach + 64) * 2 / stand_in.unit / 8)) * 8);
        fall_y = (low < 1e8 ? low : 0) - 60;
        const size_t points = size_t(stand_in.cells + 1) * size_t(stand_in.cells + 1);
        stand_in.heights.assign(points, float(fall_y));
        stand_in.light.assign(points, {128, 128, 128});
        std::cerr << std::format("terrain: none; a stand-in {} m square at {:.1f} m\n", stand_in.cells * stand_in.unit,
                                 fall_y);
    }
    const Terrain& terrain = no_terrain ? stand_in : level.terrain;
    const int samples = terrain.cells + 1;
    const std::filesystem::path texture_dir = out_dir / "textures";
    const std::filesystem::path model_dir = out_dir / "models";
    std::set<std::string> textures;  // written (lowercase names)
    // A texture's file relative to out_dir, written on first use; "" if
    // missing.
    const auto texture_file = [&](const std::string& name) -> std::string {
        const std::string key = lowercase(name);
        if (key.empty()) {
            return "";
        }
        if (!textures.contains(key)) {
            if (!export_texture(library, key, texture_dir / (key + ".png"))) {
                std::cerr << "texture " << name << ": not found or not decodable\n";
                return "";
            }
            textures.insert(key);
        }
        return "textures/" + key + ".png";
    };
    // A model's file relative to out_dir, written on first use; "" if missing.
    std::map<std::string, std::string> models;  // lowercase name -> file
    const auto model_file = [&](const std::string& name, const std::vector<ModelClip>& clips = {}) -> std::string {
        const std::string key = lowercase(name);
        if (const auto it = models.find(key); it != models.end()) {
            return it->second;
        }
        std::string file;
        if (library.model(key) != nullptr) {
            try {
                const ModelExport written = export_model(library, key, model_dir, texture_dir, textures, clips);
                file = "models/" + key + ".gltf";
                if (written.skipped > 0 || !written.missing_textures.empty()) {
                    std::cerr << std::format("model {}: {} segments, {} skipped, {} missing textures\n", key,
                                             written.segments, written.skipped, written.missing_textures.size());
                }
            } catch (const std::exception& error) {
                std::cerr << "model " << key << ": " << error.what() << "\n";
            }
        } else {
            std::cerr << "model " << key << ": not found\n";
        }
        models[key] = file;
        return file;
    };

    // Terrain bake, its texture layers (weights per sample in RGBA splat
    // maps, four layers each), baked lighting, and the map's sky and lights.
    // The bake's grids are laid out as Galaxies' are (core::Heightfield: a
    // row's columns run along game -x, column c at x = -(origin_x + c
    // spacing)), and Battlefront's x is the game's: each row is written
    // backwards. (Its origin is the middle of the map, so origin_x stays.)
    const auto mirrored = [&](size_t p) {
        const size_t row = p / size_t(samples), column = p % size_t(samples);
        return row * size_t(samples) + (size_t(samples) - 1 - column);
    };
    {
        std::vector<float> heights(terrain.heights.size());
        for (size_t p = 0; p < heights.size(); ++p) {
            heights[p] = terrain.heights[mirrored(p)];
        }
        std::ofstream r32(out_dir / (map + ".r32"), std::ios::binary);
        r32.write(reinterpret_cast<const char*>(heights.data()), std::streamsize(heights.size() * 4));
        // Its cutters, in game space, one per line: center x y z, radius,
        // then each plane's nx ny nz d (core::load_bake).
        {
            std::ofstream cuts(out_dir / (map + ".cuts"), std::ios::binary);
            cuts << "# " << map << "'s terrain cutters: center x y z, radius, then planes (nx ny nz d), game space\n";
            for (const TerrainCut& cut : terrain.cuts) {
                cuts << std::format("{:.3f} {:.3f} {:.3f} {:.3f}", cut.center[0], cut.center[1], cut.center[2],
                                    cut.radius);
                for (const auto& plane : cut.planes) {
                    cuts << std::format("  {:.5f} {:.5f} {:.5f} {:.4f}", plane[0], plane[1], plane[2], plane[3]);
                }
                cuts << "\n";
            }
        }
        const size_t points = size_t(samples) * size_t(samples);
        std::vector<std::string> splat_maps;
        for (size_t first = 0; first < terrain.layer_weights.size(); first += 4) {
            swg::ImageRgba splat{uint32_t(samples), uint32_t(samples), std::vector<uint8_t>(points * 4, 0)};
            for (size_t p = 0; p < points; ++p) {
                for (size_t c = 0; c < 4 && first + c < terrain.layer_weights.size(); ++c) {
                    splat.pixels[p * 4 + c] = terrain.layer_weights[first + c][mirrored(p)];
                }
            }
            splat_maps.push_back(std::format("{}.splat{}.png", map, first / 4));
            swg::write_png(out_dir / splat_maps.back(), splat);
        }
        swg::ImageRgba light{uint32_t(samples), uint32_t(samples), std::vector<uint8_t>(points * 4, 255)};
        for (size_t p = 0; p < points; ++p) {
            const auto& texel = terrain.light[mirrored(p)];
            std::copy(texel.begin(), texel.end(), light.pixels.begin() + std::ptrdiff_t(p * 4));
        }
        swg::write_png(out_dir / (map + ".light.png"), light);

        const auto [low, high] = std::minmax_element(terrain.heights.begin(), terrain.heights.end());
        const auto color = [](const std::array<float, 3>& c, float scale) {
            return std::format("[{:.3f}, {:.3f}, {:.3f}]", c[0] * scale, c[1] * scale, c[2] * scale);
        };
        std::ofstream json(out_dir / (map + ".json"), std::ios::binary);
        json << "{\n  \"source\": " << json_string(map + ".lvl (Battlefront II)") << ",\n  \"samples\": " << samples
             << ",\n  \"spacing\": " << terrain.unit << ",\n  \"origin_x\": " << terrain.origin_x()
             << ",\n  \"origin_z\": " << terrain.origin_z() << ",\n  \"min_height\": " << *low
             << ",\n  \"max_height\": " << *high << (no_terrain ? ",\n  \"hidden\": true" : "")
             << ",\n  \"format\": \"float32 little-endian, row-major, rows along +Z, columns along -X\",\n  \"texture_layers\": [";
        for (size_t i = 0; i < terrain.texture_layers.size(); ++i) {
            json << (i ? ", " : "") << json_string(terrain.texture_layers[i]);
        }
        // Splat and light maps: one pixel per sample, laid out as the
        // heights (rows along +Z, columns along game -x).
        json << "],\n  \"terrain_layers\": [";
        for (size_t i = 0; i < terrain.texture_layers.size(); ++i) {
            json << (i ? ",\n    " : "\n    ") << "{\"name\": " << json_string(terrain.texture_layers[i])
                 << ", \"texture\": " << json_string(texture_file(terrain.texture_layers[i]))
                 << ", \"scale\": " << terrain.texture_scales[i] << "}";
        }
        json << "\n  ],\n  \"splat_maps\": [";
        for (size_t i = 0; i < splat_maps.size(); ++i) {
            json << (i ? ", " : "") << json_string(splat_maps[i]);
        }
        json << "],\n  \"light_map\": " << json_string(map + ".light.png")
             << ",\n  \"detail_texture\": " << json_string(texture_file(terrain.detail_texture));
        // The HUD's minimap image, north up: <map>_map, or named for the
        // map's world layers (Yavin's yavin1_map, its layers yavin1_*).
        // Where it lies isn't stored with it: a battlefield file sets that
        // (Minimap).
        std::string minimap = map + "_map";
        for (const std::string& layer : level.layers) {
            if (library.texture(lowercase(minimap)) != nullptr) {
                break;
            }
            minimap = layer.substr(0, layer.find('_')) + "_map";
        }
        if (library.texture(lowercase(minimap)) == nullptr) {
            minimap = map + "_map";
        }
        json << ",\n  \"minimap\": " << json_string(texture_file(minimap));

        // The sky and lights. The sun shines along its local +Z (ASSUMPTION),
        // turned by its rotation (w, x, y, z) in the paths' frame: negate z
        // for the world layers' (the game's).
        const LevelSky& sky = level.sky;
        json << ",\n  \"environment\": {\n    \"fog\": " << (sky.fog ? "true" : "false")
             << ",\n    \"fog_color\": " << color(sky.fog_color, 1 / 255.0f)
             << ",\n    \"near_scene_range\": [";
        for (size_t i = 0; i < sky.near_scene_range.size(); ++i) {
            json << (i ? ", " : "") << sky.near_scene_range[i];
        }
        json << "],\n    \"fog_range\": [";
        for (size_t i = 0; i < sky.fog_range.size(); ++i) {
            json << (i ? ", " : "") << sky.fog_range[i];
        }
        json << "],\n    \"far_scene_range\": [";
        for (size_t i = 0; i < sky.far_scene_range.size(); ++i) {
            json << (i ? ", " : "") << sky.far_scene_range[i];
        }
        json << "],\n    \"ambient_top\": " << color(sky.ambient_top, 1 / 255.0f)
             << ",\n    \"ambient_bottom\": " << color(sky.ambient_bottom, 1 / 255.0f);
        // The dome, and the models drawn with it: each with how far down,
        // how far it follows the camera and how fast it turns.
        if (!sky.dome_models.empty()) {
            json << ",\n    \"sky_dome\": " << json_string(model_file(sky.dome_models[0].geometry));
            json << ",\n    \"sky_domes\": [";
            for (size_t i = 0; i < sky.dome_models.size(); ++i) {
                const SkyDomeModel& dome = sky.dome_models[i];
                json << (i ? ", " : "")
                     << std::format("{{\"model\": {}, \"offset\": {}, \"movement_scale\": {}, \"rotation_speed\": {}}}",
                                    json_string(model_file(dome.geometry)), dome.offset, dome.movement_scale,
                                    dome.rotation_speed);
            }
            json << "]";
        }
        const LevelLight* sun = nullptr;
        for (const LevelLight& l : level.lights) {
            if (l.type == 1 && (sun == nullptr || lowercase(l.name) == lowercase(sky.sun))) {
                sun = &l;
            }
        }
        const auto direction = [](const LevelLight& l) {
            const auto [w, x, y, z] = l.rotation;
            // q * (0, 0, 1) * q^-1: the rotation matrix's third column.
            const std::array<float, 3> along{2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
            return std::format("[{:.4f}, {:.4f}, {:.4f}]", along[0], along[1], -along[2]);
        };
        if (sun != nullptr) {
            json << std::format(",\n    \"sun\": {{\"direction\": {}, \"color\": {}, \"baked\": {}}}", direction(*sun),
                                color(sun->color, 1), sun->baked ? "true" : "false");
        }
        // The second global light (Light2), on what the baked light isn't:
        // soldiers. Coruscant's temple has no ambient light; its "BACK" light
        // is what shows soldiers indoors, out of the sun.
        for (const LevelLight& l : level.lights) {
            if (l.type == 1 && &l != sun && !sky.back.empty() && lowercase(l.name) == lowercase(sky.back)) {
                json << std::format(",\n    \"back\": {{\"direction\": {}, \"color\": {}}}", direction(l),
                                    color(l.color, 1));
                break;
            }
        }
        json << ",\n    \"lights\": [";
        size_t lights = 0;
        for (const LevelLight& l : level.lights) {
            if (l.type != 2) {
                continue;  // omni lights only for now
            }
            json << (lights++ ? ",\n      " : "\n      ")
                 << std::format("{{\"position\": [{:.3f}, {:.3f}, {:.3f}], \"color\": {}, \"range\": {}}}",
                                l.position[0], l.position[1], l.position[2], color(l.color, 1), l.range);
        }
        json << "\n    ]";

        // The fog cloud: big soft sprites drifting at a height (Effect("FogCloud")).
        const auto numbers = [](const LevelEffect* effect, const char* property) {
            const ConfigRecord* record = effect ? effect->get(property) : nullptr;
            return record ? record->numbers : std::vector<float>{};
        };
        const auto number_list = [](const std::vector<float>& values, float scale) {
            std::string out = "[";
            for (size_t i = 0; i < values.size(); ++i) {
                out += std::format("{}{}", i ? ", " : "", values[i] * scale);
            }
            return out + "]";
        };
        const auto text_of = [](const LevelEffect* effect, const char* property) {
            const ConfigRecord* record = effect ? effect->get(property) : nullptr;
            return record ? record->text : std::string();
        };
        const LevelEffect* cloud = level.effect("FogCloud");
        if (cloud != nullptr && !numbers(cloud, "Enable").empty() && numbers(cloud, "Enable")[0] != 0) {
            const auto first = [&](const char* property, float otherwise) {
                const std::vector<float> values = numbers(cloud, property);
                return values.empty() ? otherwise : values[0];
            };
            std::vector<float> velocity = numbers(cloud, "Velocity");
            velocity.resize(2, 0.0f);
            json << ",\n    \"fog_cloud\": {\"texture\": " << json_string(texture_file(text_of(cloud, "Texture")))
                 << ", \"range\": " << number_list(numbers(cloud, "Range"), 1)
                 << ", \"color\": " << number_list(numbers(cloud, "Color"), 1 / 255.0f)
                 << std::format(", \"velocity\": [{}, {}]", velocity[0], velocity[1])
                 << std::format(", \"rotation\": {}, \"height\": {}, \"particle_size\": {}, \"density\": {}}}",
                                first("Rotation", 0), first("Height", 0), first("ParticleSize", 1),
                                first("ParticleDensity", 0));
        }
        json << "\n  }";

        // Water: each layer's surface as rectangles in game space (runs of
        // wet cells, merged down the rows), within the terrain; the look from
        // Effect("Water").
        const LevelWater& water = level.water;
        size_t rectangles = 0;
        if (!water.layers.empty()) {
            const LevelEffect* look = level.effect("Water");
            json << ",\n  \"water\": {\n    \"texture\": " << json_string(texture_file(text_of(look, "MainTexture")))
                 << ",\n    \"cell_size\": " << water.cell_size
                 << ",\n    \"tile\": " << number_list(numbers(look, "Tile"), 1)
                 << ",\n    \"velocity\": " << number_list(numbers(look, "Velocity"), 1)
                 << ",\n    \"refraction_color\": " << number_list(numbers(look, "RefractionColor"), 1 / 255.0f)
                 << ",\n    \"reflection_color\": " << number_list(numbers(look, "ReflectionColor"), 1 / 255.0f)
                 << ",\n    \"underwater_color\": " << number_list(numbers(look, "UnderwaterColor"), 1 / 255.0f)
                 << ",\n    \"fresnel\": " << number_list(numbers(look, "FresnelMinMax"), 1);
            // Animated normal maps: a name prefix, a frame count and a rate.
            const ConfigRecord* normals = look ? look->get("NormalMapTextures") : nullptr;
            json << ",\n    \"normal_maps\": [";
            if (normals != nullptr && !normals->numbers.empty()) {
                const int frames = std::clamp(int(normals->numbers[0]), 0, 64);
                for (int i = 0; i < frames; ++i) {
                    json << (i ? ", " : "") << json_string(texture_file(normals->text + std::to_string(i)));
                }
            }
            json << "],\n    \"normal_map_rate\": "
                 << (normals != nullptr && normals->numbers.size() >= 2 ? normals->numbers[1] : 0.0f);
            json << ",\n    \"surfaces\": [";
            const double extent = terrain.cells * terrain.unit;
            const double low_x = terrain.origin_x(), high_x = low_x + extent;
            const double low_z = terrain.origin_z(), high_z = low_z + extent;
            for (size_t layer = 0; layer < water.layers.size(); ++layer) {
                const WaterLayer& surface = water.layers[layer];
                // Runs per row as [first, last] columns, then rows merged
                // while a run repeats.
                struct Run {
                    int first, last, row_first, row_last;
                };
                std::vector<Run> open, done;
                for (int row = 0; row < water.cells; ++row) {
                    std::vector<Run> next;
                    for (int column = 0; column < water.cells;) {
                        if (water.at(column, row) != &surface) {
                            ++column;
                            continue;
                        }
                        int last = column;
                        while (last + 1 < water.cells && water.at(last + 1, row) == &surface) {
                            ++last;
                        }
                        Run run{column, last, row, row};
                        for (const Run& above : open) {
                            if (above.first == column && above.last == last && above.row_last == row - 1) {
                                run.row_first = above.row_first;
                            }
                        }
                        next.push_back(run);
                        column = last + 1;
                    }
                    for (const Run& above : open) {
                        const bool continued = std::any_of(next.begin(), next.end(), [&](const Run& r) {
                            return r.row_first == above.row_first && r.first == above.first && r.last == above.last;
                        });
                        if (!continued) {
                            done.push_back(above);
                        }
                    }
                    open = next;
                }
                done.insert(done.end(), open.begin(), open.end());
                json << (layer ? ",\n      " : "\n      ") << "{\"name\": " << json_string(surface.name)
                     << ", \"height\": " << surface.height
                     << std::format(", \"color\": [{:.3f}, {:.3f}, {:.3f}, {:.3f}]", surface.color[0] / 255.0f,
                                    surface.color[1] / 255.0f, surface.color[2] / 255.0f, surface.color[3] / 255.0f)
                     << ", \"rectangles\": [";
                size_t written = 0;
                for (const Run& run : done) {
                    // Battlefront x and z (the game's), clipped to the terrain.
                    const double x0 = std::max(low_x, double(water.origin[0]) + run.first * double(water.cell_size));
                    const double x1 = std::min(high_x, double(water.origin[0]) + (run.last + 1) * double(water.cell_size));
                    const double z0 = std::max(low_z, double(water.origin[1]) + run.row_first * double(water.cell_size));
                    const double z1 =
                        std::min(high_z, double(water.origin[1]) + (run.row_last + 1) * double(water.cell_size));
                    if (x0 >= x1 || z0 >= z1) {
                        continue;
                    }
                    json << (written++ ? ", " : "") << std::format("[{}, {}, {}, {}]", x0, z0, x1, z1);
                    water_boxes.push_back({x0, z0, x1, z1, double(surface.height)});
                }
                json << "]}";
                rectangles += written;
            }
            json << "\n    ]\n  }";
        }
        json << "\n}\n";
        std::cerr << std::format("terrain: {} x {} samples, {} m apart, heights {:.2f}..{:.2f} m, {} filled holes, "
                                 "{} texture layers\n",
                                 samples, samples, terrain.unit, *low, *high, terrain.missing,
                                 terrain.texture_layers.size());
        std::cerr << std::format("water: {} layers, {} rectangles; fog cloud: {}\n", water.layers.size(), rectangles,
                                 cloud != nullptr ? "yes" : "no");
    }

    // The game mode's sublevel. Its layers are named for the mode
    // (dag1_conquest, tat2_con, myg1_cp-conquest; with others, like
    // hoth_cps). Failing that (Felucia's and Mustafar's conquest is a lone
    // "_design" layer), it's the one sublevel with command posts that no
    // other mode's name claims. Other sublevels without command posts are
    // era props (Dagobah's X-wing), kept unless skipped.
    const auto ends_with = [](const std::string& text, std::string_view end) {
        return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
    };
    const std::vector<std::string> mode_names =
        mode == "conquest" ? std::vector<std::string>{"_conquest", "_con", "_cp-conquest"}
        : mode == "assault"
            ? std::vector<std::string>{"_assault", "_ass", "_ass_hangar", "_ass_spawn", "_ass_paths", "swingassault",
                                       "_obj_hangar", "_obj_spawn", "_obj_paths", "swing_obj"}
            : mode == "deathmatch" ? std::vector<std::string>{"_hunt"}  // Battlefront's name for it
                                   : std::vector<std::string>{"_" + mode};
    // A sublevel's name hash, as level files store it (FNV-1a over c | 0x20,
    // which unlike odf_hash turns '_' into 0x7f): what a mission script's
    // ReadDataFile names (hoth_XL).
    const auto sublevel_hash = [](std::string_view name) {
        uint32_t hash = 2166136261u;
        for (const char c : name) {
            hash ^= uint32_t(uint8_t(c) | 0x20);
            hash *= 16777619u;
        }
        return hash;
    };
    const auto named_for_mode = [&](const std::string& layer) {
        const std::string name = lowercase(layer);
        if (!mode_layer.empty()) {
            return name == mode_layer;  // --layer: the one the mission script reads (kamino1_1CTF)
        }
        return std::any_of(mode_names.begin(), mode_names.end(), [&](const std::string& m) { return ends_with(name, m); });
    };
    const auto named_for_other_mode = [&](const std::string& layer) {
        const std::string name = lowercase(layer);
        for (const char* other : {"conquest", "_con", "ctf", "flag", "_eli", "hunt", "tdm", "campaign", "objective",
                                  "_obj", "assault", "assult", "_ass_", "xl"}) {
            if (name.find(other) != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    std::set<uint32_t> post_sublevels;  // sublevels with command posts
    for (const WorldItem& object : level.objects) {
        if (object.sublevel != 0 && (!object.get("CaptureRegion").empty() || !object.get("ControlRegion").empty())) {
            post_sublevels.insert(object.sublevel);
        }
    }
    uint32_t mode_sublevel = 0;
    std::string mode_layers;  // its layers, for the map file's header
    for (int pass = 0; pass < 2 && mode_sublevel == 0; ++pass) {
        for (const auto& [hash, layers] : level.sublevels) {
            const bool chosen =
                !mode_layer.empty() ? pass == 0 && (hash == sublevel_hash(mode_layer) ||
                                                    std::any_of(layers.begin(), layers.end(), named_for_mode))
                : pass == 0         ? std::any_of(layers.begin(), layers.end(), named_for_mode)
                                    : post_sublevels.contains(hash) && std::none_of(layers.begin(), layers.end(), named_for_other_mode);
            if (chosen) {
                mode_sublevel = hash;
                for (const std::string& layer : layers) {
                    mode_layers += (mode_layers.empty() ? "" : ", ") + layer;
                }
                break;
            }
        }
    }
    if (mode_sublevel == 0) {
        for (const auto& [hash, layers] : level.sublevels) {
            std::cerr << std::format("  sublevel {:08x}:", hash);
            for (const std::string& layer : layers) {
                std::cerr << " " << layer;
            }
            std::cerr << "\n";
        }
        throw std::runtime_error("no " + mode + " sublevel");
    }
    std::set<uint32_t> modes;  // every game mode's sublevel
    for (const auto& [hash, layers] : level.sublevels) {
        if (post_sublevels.contains(hash) || std::any_of(layers.begin(), layers.end(), named_for_other_mode)) {
            modes.insert(hash);
        }
    }
    for (const std::string& name : skipped_sublevels) {
        if (sublevel_hash(name) != mode_sublevel) modes.insert(sublevel_hash(name));
    }
    const auto included_in = [&](const std::string& layer, uint32_t sublevel) {
        if (std::find(skipped.begin(), skipped.end(), layer) != skipped.end()) {
            return false;
        }
        return sublevel == 0 || sublevel == mode_sublevel || !modes.contains(sublevel);
    };
    const auto included = [&](const auto& item) { return included_in(item.layer, item.sublevel); };
    // Paths of what's included: base layers' are grouped by their layer's
    // name hash, a sublevel's by its hash.
    std::set<uint32_t> path_groups;
    for (const auto& [layer, group] : level.layer_groups) {
        if (group == odf_hash(layer) && std::find(skipped.begin(), skipped.end(), layer) == skipped.end()) {
            path_groups.insert(group);
        }
    }
    for (const auto& [hash, layers] : level.sublevels) {
        if (hash == mode_sublevel || !modes.contains(hash)) {
            path_groups.insert(hash);
        }
    }

    // What can be destroyed, in the order the objects come (their indices),
    // as the objects below go. Includes weaponless ship subsystem `armedbuilding`
    // ODFs (capital ship engines/bridge/comms/sensors/life-support/mainframe)
    // whose MaxHealth < 500000, skipping the 999999 hull pieces, unless a
    // LinkedShields lists them: a capital ship's hull is in its shield (spa3's
    // cis_fly_fedcruiser0..4), so a shot on it drains the shield all its
    // systems share, as Battlefront's OnObjectDamageName has it.
    const auto shield_target = [&](const std::string& name) {
        const std::string n = lowercase(name);
        return std::any_of(shield_links.begin(), shield_links.end(), [&](const auto& link) {
            return std::find(link.second.begin(), link.second.end(), n) != link.second.end();
        });
    };
    const auto is_destructible_class = [&](const OdfClass& resolved, double max_health, const std::string& name) {
        if (max_health <= 0 || !resolved.get("GeometryName")) {
            return false;
        }
        const std::string base = lowercase(resolved.base);
        if (base == "destructablebuilding") {
            return true;
        }
        return base == "armedbuilding" && (max_health < 500000.0 || shield_target(name)) &&
               !resolved.get("WeaponName") && !resolved.get("TurretNodeName");
    };
    std::map<std::string, int> destructible_index;  // object name (lowercase) -> index
    for (const WorldItem& object : level.objects) {
        if (!included(object) || std::find(opened.begin(), opened.end(), lowercase(object.name)) != opened.end() ||
            library.classes().find(object.type) == nullptr) {
            continue;
        }
        const OdfClass resolved = library.classes().resolve(object.type);
        const std::string set_health = object.get("MaxHealth");
        const double max_health =
            std::atof((set_health.empty() ? resolved.get("MaxHealth").value_or("0") : set_health).c_str());
        if (is_destructible_class(resolved, max_health, object.name)) {
            const int index = int(destructible_index.size());
            destructible_index.emplace(lowercase(object.name), index);
        }
    }
    // World animations by the object they move (lowercase): its group, and
    // the destructible whose fate plays or stops it (-1: none) and how.
    struct ObjectAnimation {
        const WorldAnimationGroup* group;
        const WorldAnimation* animation;
        int trigger = -1;
        std::string mode;  // "plays" or "stops", with a trigger; "start": played at the start (stands at its end)
    };
    std::map<std::string, std::vector<ObjectAnimation>> object_animations;
    std::set<std::string> groups_seen;  // the same group in several included layers: once
    for (const WorldAnimationGroup& group : level.animation_groups) {
        if (!included(group) || !groups_seen.insert(lowercase(group.name)).second) {
            continue;
        }
        ObjectAnimation found{&group, nullptr};
        if (std::find(start_plays.begin(), start_plays.end(), lowercase(group.name)) != start_plays.end()) {
            found.mode = "start";
        }
        for (const auto& [table, how] : {std::pair{&kill_plays, "plays"}, std::pair{&kill_stops, "stops"}}) {
            for (const auto& [object, name] : *table) {
                if (name == lowercase(group.name) && destructible_index.contains(object)) {
                    found.trigger = destructible_index[object];
                    found.mode = how;
                }
            }
        }
        for (const auto& [animation_name, object] : group.members) {
            for (const WorldAnimation& animation : level.animations) {
                if (lowercase(animation.name) == lowercase(animation_name)) {
                    found.animation = &animation;
                    object_animations[lowercase(object)].push_back(found);
                    break;  // the same animation in several layers: the first
                }
            }
        }
    }

    // Objects, in game space (Battlefront's as it stands).
    core::MapCollision collision;
    std::vector<std::string> powerups;  // the health and ammo droids' lines for the map file
    std::vector<std::string> doors;     // the doors' lines (core::Door)
    std::vector<std::string> destructibles;  // what can be destroyed: lines (core::Destructible)
    std::map<std::string, std::vector<CollisionTriangle>> shapes;  // model -> its collision
    {
        std::ofstream json(out_dir / (map + ".objects.json"), std::ios::binary);
        json << "{\n  \"map\": " << json_string(map) << ",\n  \"objects\": [";
        size_t written = 0;
        size_t left_open = 0;
        size_t doors_open = 0, doors_shut = 0;
        for (const WorldItem& object : level.objects) {
            if (!included(object)) {
                continue;
            }
            if (std::find(opened.begin(), opened.end(), lowercase(object.name)) != opened.end()) {
                ++left_open;
                continue;
            }
            // The rotation's stored triples are columns; `basis` is row-major.
            const auto& r = object.rotation;
            const std::array<float, 9> basis{r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8]};
            // Where a world animation leaves it at a time: moved (game space)
            // and turned in its own axes (game space, row-major). Keys are
            // linear between, held past the ends; a rotation key's angles
            // turn about x, then y, then z (ASSUMPTION, as the client has it).
            struct Pose {
                core::Vec3 offset;
                std::array<double, 9> turn{1, 0, 0, 0, 1, 0, 0, 0, 1};
            };
            const auto pose_at = [&](const WorldAnimation& animation, float time) {
                const auto sample = [&](const std::vector<WorldAnimation::Key>& keys) {
                    std::array<float, 3> v{};
                    for (size_t k = 0; k < keys.size(); ++k) {
                        if (k == 0 || time >= keys[k].time) {
                            v = keys[k].value;
                        }
                        if (k > 0 && time > keys[k - 1].time && time < keys[k].time) {
                            const float t = (time - keys[k - 1].time) / (keys[k].time - keys[k - 1].time);
                            for (size_t i = 0; i < 3; ++i) {
                                v[i] = keys[k - 1].value[i] + (keys[k].value[i] - keys[k - 1].value[i]) * t;
                            }
                            break;
                        }
                    }
                    return v;
                };
                Pose pose;
                const auto o = sample(animation.positions);
                const core::Vec3 m{o[0], o[1], o[2]};
                pose.offset = animation.local ? core::Vec3{basis[0] * m.x + basis[1] * m.y + basis[2] * m.z,
                                                           basis[3] * m.x + basis[4] * m.y + basis[5] * m.z,
                                                           basis[6] * m.x + basis[7] * m.y + basis[8] * m.z}
                                              : m;
                const auto e = sample(animation.rotations);
                const double ax = e[0], ay = e[1], az = e[2];
                const std::array<double, 9> rx{1, 0, 0, 0, std::cos(ax), -std::sin(ax), 0, std::sin(ax), std::cos(ax)};
                const std::array<double, 9> ry{std::cos(ay), 0, std::sin(ay), 0, 1, 0, -std::sin(ay), 0, std::cos(ay)};
                const std::array<double, 9> rz{std::cos(az), -std::sin(az), 0, std::sin(az), std::cos(az), 0, 0, 0, 1};
                const auto mul = [](const std::array<double, 9>& a, const std::array<double, 9>& b) {
                    std::array<double, 9> c{};
                    for (int i = 0; i < 3; ++i) {
                        for (int j = 0; j < 3; ++j) {
                            for (int k = 0; k < 3; ++k) {
                                c[size_t(i * 3 + j)] += a[size_t(i * 3 + k)] * b[size_t(k * 3 + j)];
                            }
                        }
                    }
                    return c;
                };
                pose.turn = mul(rz, mul(ry, rx));
                return pose;
            };
            const auto last_time = [](const WorldAnimation& animation) {
                float last = 0;
                for (const auto* keys : {&animation.positions, &animation.rotations}) {
                    for (const auto& key : *keys) {
                        last = std::max(last, key.time);
                    }
                }
                return last;
            };
            // Where it stands: where a group the script plays at the start
            // leaves it (unless something destroyed moves it too: its keys
            // say where it stands then).
            Pose rest;
            const ObjectAnimation* kill_moves = nullptr;
            if (const auto it = object_animations.find(lowercase(object.name)); it != object_animations.end()) {
                for (const ObjectAnimation& a : it->second) {
                    if (a.mode == "plays") {
                        kill_moves = &a;
                    }
                }
                for (const ObjectAnimation& a : it->second) {
                    if (a.mode == "start" && kill_moves == nullptr) {
                        rest = pose_at(*a.animation, last_time(*a.animation));
                    }
                }
            }
            // ...its game-space basis and position, so posed.
            std::array<double, 9> rest_basis{};
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    for (int k = 0; k < 3; ++k) {
                        rest_basis[size_t(i * 3 + j)] += basis[size_t(i * 3 + k)] * rest.turn[size_t(k * 3 + j)];
                    }
                }
            }
            const core::Vec3 rest_position = core::Vec3{object.position[0], object.position[1], object.position[2]} + rest.offset;
            // A model point (Battlefront's) in game space, posed.
            const auto posed = [&](const std::array<float, 3>& p, const Pose& pose) {
                const double x = p[0], y = p[1], z = p[2];
                const auto& t = pose.turn;
                const double tx = t[0] * x + t[1] * y + t[2] * z, ty = t[3] * x + t[4] * y + t[5] * z,
                             tz = t[6] * x + t[7] * y + t[8] * z;
                return core::Vec3{basis[0] * tx + basis[1] * ty + basis[2] * tz + object.position[0],
                                  basis[3] * tx + basis[4] * ty + basis[5] * tz + object.position[1],
                                  basis[6] * tx + basis[7] * ty + basis[8] * tz + object.position[2]} +
                       pose.offset;
            };
            // The class's model (GeometryName), if it has one, and its
            // collision, placed in game space.
            std::string model;
            std::string door_json;
            std::string destructible_json;
            std::string animation_json;
            if (library.classes().find(object.type) != nullptr) {
                const OdfClass resolved = library.classes().resolve(object.type);
                // A door's opening: its class's Animation clip from the
                // AnimationName bank, written with its model.
                std::vector<ModelClip> clips;
                if (lowercase(resolved.base) == "door") {
                    const auto bank_name = resolved.get("AnimationName");
                    const auto clip_name = resolved.get("Animation");
                    const UcfbNode* bank = bank_name ? library.animation_bank(*bank_name) : nullptr;
                    const UcfbNode* bin = bank ? bank->child("BIN_") : nullptr;
                    if (bin != nullptr && clip_name) {
                        for (Animation& clip : parse_animation_bank(bin->data)) {
                            if (clip.name_hash == name_hash(*clip_name)) {
                                clips.push_back({lowercase(*clip_name), std::move(clip)});
                                break;
                            }
                        }
                    }
                    if (clips.empty()) {
                        std::cerr << std::format("door {}: no clip {} in bank {}\n", object.name,
                                                 clip_name.value_or("?"), bank_name.value_or("?"));
                    }
                }
                // A turret (the map's own armedbuilding class with a gun: a
                // space map's capital ship and frigate guns) is a vehicle the
                // server places ([turret], below), drawn turning and dying
                // there; its model here as well stood still beside it and
                // stayed, floating, when its frigate was destroyed. Ground
                // maps' turrets are side/tur.lvl's, never in the library.
                const bool turret = lowercase(resolved.base) == "armedbuilding" &&
                                    (resolved.get("WeaponName") || resolved.get("TurretNodeName"));
                if (const auto geometry = resolved.get("GeometryName"); geometry && !turret) {
                    model = model_file(*geometry, clips);
                    // By model and what the class says its soldiers,
                    // ordnance and vehicles meet.
                    const CollisionUse use = collision_use(resolved);
                    std::string key = lowercase(*geometry);
                    for (const auto& names : {use.soldiers, use.ordnance, use.vehicles,
                                              std::optional(use.vehicles_only)}) {
                        key += '|';
                        for (const std::string& name : names.value_or(std::vector<std::string>{"*"})) {
                            key += name + ',';
                        }
                    }
                    auto shape = shapes.find(key);
                    if (shape == shapes.end()) {
                        std::vector<CollisionTriangle> triangles = model_collision(library, *geometry, use);
                        if (std::find(drawn_wall_models.begin(), drawn_wall_models.end(), lowercase(*geometry)) !=
                            drawn_wall_models.end()) {
                            const std::vector<CollisionTriangle> walls = drawn_walls(library, *geometry);
                            std::cerr << std::format("drawn walls: {} triangles for {}\n", walls.size(), *geometry);
                            triangles.insert(triangles.end(), walls.begin(), walls.end());
                        }
                        shape = shapes.emplace(key, std::move(triangles)).first;
                    }
                    // Doors (class "door": Polis Massa's) open as soldiers
                    // come (core::Door); soldiers pass them, so their
                    // collision is left out, and a shut one stops shots
                    // with its box. Not a locked one (IsLocked, as Kamino's
                    // mission script sets some of its pod rooms' doors):
                    // shut, its collision the map's.
                    const bool locked = std::atof(object.get("IsLocked").c_str()) != 0;
                    const bool door = lowercase(resolved.base) == "door";
                    if (door) {
                        ++(locked ? doors_shut : doors_open);
                    }
                    if (door && !locked) {
                        // Its trigger: AnimationTrigger's hardpoint (a bone of
                        // its model) and radius; its box: the model's
                        // collision that stops ordnance (or all of it), in its
                        // own axes; both in Battlefront's coordinates, as the
                        // map file has them.
                        const auto to_world = [&](const std::array<float, 3>& p) {
                            return std::array<double, 3>{r[0] * p[0] + r[3] * p[1] + r[6] * p[2] + object.position[0],
                                                         r[1] * p[0] + r[4] * p[1] + r[7] * p[2] + object.position[1],
                                                         r[2] * p[0] + r[5] * p[1] + r[8] * p[2] + object.position[2]};
                        };
                        std::string hardpoint;
                        double radius = 3;
                        std::istringstream(resolved.get("AnimationTrigger").value_or("")) >> hardpoint >> radius;
                        std::array<float, 3> trigger_local{0, 1, 0};
                        if (const UcfbNode* skel = library.skeleton(*geometry); skel && !hardpoint.empty()) {
                            const Skeleton skeleton = read_skeleton(*skel);
                            const bool found = std::any_of(skeleton.bones.begin(), skeleton.bones.end(), [&](const ModelBone& b) {
                                return lowercase(b.name) == lowercase(hardpoint);
                            });
                            if (found) {
                                for (const ModelBone& b : skeleton.bones) {
                                    if (lowercase(b.name) == lowercase(hardpoint)) {
                                        trigger_local = skeleton.model_transform(b.name).position;
                                    }
                                }
                            } else {
                                std::cerr << std::format("door {}: no hardpoint {}\n", object.name, hardpoint);
                            }
                        }
                        std::array<float, 3> low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
                        const bool any_ordnance = std::any_of(shape->second.begin(), shape->second.end(),
                                                              [](const CollisionTriangle& t) { return t.ordnance; });
                        for (const CollisionTriangle& t : shape->second) {
                            if (any_ordnance && !t.ordnance) {
                                continue;
                            }
                            for (const auto& p : {t.a, t.b, t.c}) {
                                for (size_t i = 0; i < 3; ++i) {
                                    low[i] = std::min(low[i], p[i]);
                                    high[i] = std::max(high[i], p[i]);
                                }
                            }
                        }
                        if (low[0] <= high[0]) {
                            const auto trigger = to_world(trigger_local);
                            const auto center = to_world({(low[0] + high[0]) / 2, (low[1] + high[1]) / 2,
                                                          (low[2] + high[2]) / 2});
                            const double open_time =
                                clips.empty() || clips[0].animation.frame_count < 2
                                    ? 1.0
                                    : double(clips[0].animation.frame_count - 1) / animation_fps;
                            std::string line = std::format(
                                "Door = {:.2f} {:.2f} {:.2f} {:g} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}",
                                trigger[0], trigger[1], trigger[2], radius, open_time, center[0], center[1], center[2],
                                std::max(0.05f, (high[0] - low[0]) / 2), std::max(0.05f, (high[1] - low[1]) / 2),
                                std::max(0.05f, (high[2] - low[2]) / 2));
                            for (int row = 0; row < 3; ++row) {
                                for (int column = 0; column < 3; ++column) {
                                    line += std::format(" {:.4f}", r[size_t(column * 3 + row)]);
                                }
                            }
                            const std::string open_sound = lowercase(first_token(resolved.get("OpenSound").value_or("")));
                            const std::string close_sound = lowercase(first_token(resolved.get("CloseSound").value_or("")));
                            door_json = std::format(
                                ", \"door\": {{\"index\": {}, \"animation\": {}, \"time\": {:.3f}, "
                                "\"open_sound\": {}, \"close_sound\": {}}}",
                                doors.size(), json_string(clips.empty() ? "" : clips[0].name), open_time,
                                json_string(open_sound), json_string(close_sound));
                            doors.push_back(line);
                        } else {
                            std::cerr << std::format("door {}: no collision for its box\n", object.name);
                        }
                    }
                    // Something that can be destroyed (a "destructablebuilding"
                    // with health): its collision is its part's, there while it
                    // stands; its wreck's (DestroyedGeometryName) there once
                    // it's destroyed. Its bounds (game space) and explosion
                    // (ExplosionName's) go in the map file.
                    // Its MaxHealth: the mission script's (--set), over its class's.
                    const std::string set_health = object.get("MaxHealth");
                    const double max_health =
                        std::atof((set_health.empty() ? resolved.get("MaxHealth").value_or("0") : set_health).c_str());
                    const bool destructible = is_destructible_class(resolved, max_health, object.name);
                    int16_t part = destructible ? int16_t(destructibles.size() + 1) : int16_t(0);
                    // Moved by a world animation that a destroyed object
                    // plays: where it rests while that stands, where the
                    // animation leaves it once it's destroyed (its last
                    // position key; ASSUMPTION: rotation keys don't move its
                    // collision).
                    // Moved by a world animation a destroyed object plays: where
                    // its first keys have it while that stands, its last once
                    // it's destroyed.
                    Pose standing = rest;
                    std::optional<Pose> moved;
                    if (kill_moves != nullptr && !destructible) {
                        part = int16_t(core::moved_part + kill_moves->trigger + 1);
                        standing = pose_at(*kill_moves->animation, 0);
                        moved = pose_at(*kill_moves->animation, last_time(*kill_moves->animation));
                    }
                    core::Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
                    const auto add = [&](const std::vector<CollisionTriangle>& triangles, int16_t as,
                                         const Pose& pose) {
                        for (const CollisionTriangle& t : triangles) {
                            // Battlefront's collision winds the other way
                            // round from the game's (facing out: core::World).
                            core::MapCollision::Triangle placed{
                                posed(t.a, pose), posed(t.c, pose), posed(t.b, pose),
                                uint8_t((t.soldiers ? core::blocks_characters : 0) |
                                        (t.ordnance ? core::blocks_shots : 0) |
                                        (t.vehicles ? core::blocks_vehicles : 0)),
                                as};
                            if (as > 0) {
                                for (const core::Vec3& p : {placed.a, placed.b, placed.c}) {
                                    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                                    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
                                }
                            }
                            collision.triangles.push_back(placed);
                        }
                    };
                    add(door && !locked ? std::vector<CollisionTriangle>{} : shape->second, part, standing);
                    if (moved) {
                        add(shape->second, int16_t(-part), *moved);
                    }
                    if (destructible) {
                        std::string wreck;
                        if (const auto destroyed = resolved.get("DestroyedGeometryName")) {
                            wreck = model_file(*destroyed);
                            if (library.model(*destroyed) != nullptr) {
                                add(model_collision(library, *destroyed, collision_use(resolved)), int16_t(-part), rest);
                            }
                        }
                        if (low.x > high.x) {
                            // No collision: a meter round where it stands.
                            const core::Vec3 at{object.position[0], object.position[1] + 1, object.position[2]};
                            low = at - core::Vec3{1, 1, 1};
                            high = at + core::Vec3{1, 1, 1};
                        }
                        double damage = 0, inner = 0, outer = 0;
                        std::string effect;
                        std::string explosion_sound;
                        if (const auto name = resolved.get("ExplosionName")) {
                            const OdfClass explosion = library.classes().resolve(*name);
                            damage = std::atof(explosion.get("Damage").value_or("0").c_str());
                            // Its radii, or one: DamageRadius (ASSUMPTION: full
                            // at the middle, falling to nothing there).
                            inner = std::atof(explosion.get("DamageRadiusInner").value_or("0").c_str());
                            outer = std::atof(
                                explosion.get("DamageRadiusOuter").value_or(explosion.get("DamageRadius").value_or("0")).c_str());
                            effect = lowercase(explosion.get("Effect").value_or(""));
                            explosion_sound = lowercase(first_token(explosion.get("SoundProperty").value_or("")));
                        }
                        const core::Vec3 center = (low + high) * 0.5, half = (high - low) * 0.5;
                        // Its damage effects (smoke, sparks, flames at its
                        // hardpoints while its health is between a start and
                        // a stop percent: DamageStartPercent,
                        // DamageStopPercent, DamageEffect, DamageEffectScale,
                        // DamageAttachPoint, in that order per effect), the
                        // hardpoints in its own axes (game space); and the
                        // chunks it throws when destroyed (ChunkGeometryName,
                        // ChunkSpeed, ChunkUpFactor per chunk).
                        Skeleton skeleton;
                        if (const UcfbNode* skel = library.skeleton(*geometry)) {
                            skeleton = read_skeleton(*skel);
                        }
                        std::string damage_effects, chunks;
                        struct Damage {
                            double start = 100, stop = 0, scale = 1;
                            std::string effect, at;
                        };
                        std::vector<Damage> damages;
                        struct Chunk {
                            std::string model;
                            double speed = 5, up = 0;
                        };
                        std::vector<Chunk> chunk_list;
                        for (const auto& [hash, value] : resolved.properties) {
                            if (hash == odf_hash("DamageStartPercent")) {
                                damages.push_back({});
                                damages.back().start = std::atof(value.c_str());
                            } else if (!damages.empty() && hash == odf_hash("DamageStopPercent")) {
                                damages.back().stop = std::atof(value.c_str());
                            } else if (!damages.empty() && hash == odf_hash("DamageEffect")) {
                                damages.back().effect = lowercase(value);
                            } else if (!damages.empty() && hash == odf_hash("DamageEffectScale")) {
                                damages.back().scale = std::atof(value.c_str());
                            } else if (!damages.empty() && hash == odf_hash("DamageAttachPoint")) {
                                damages.back().at = value;
                            } else if (hash == odf_hash("ChunkGeometryName")) {
                                chunk_list.push_back({model_file(value), 5, 0});
                            } else if (!chunk_list.empty() && hash == odf_hash("ChunkSpeed")) {
                                chunk_list.back().speed = std::atof(value.c_str());
                            } else if (!chunk_list.empty() && hash == odf_hash("ChunkUpFactor")) {
                                chunk_list.back().up = std::atof(value.c_str());
                            }
                        }
                        for (const Damage& d : damages) {
                            if (d.effect.empty()) {
                                continue;
                            }
                            std::string bone = d.at;  // its hardpoint, by name whatever the case
                            for (const ModelBone& b : skeleton.bones) {
                                if (lowercase(b.name) == lowercase(d.at)) {
                                    bone = b.name;
                                }
                            }
                            const auto p = skeleton.model_transform(bone).position;  // (origin if no such bone)
                            damage_effects += std::format(
                                "{}{{\"effect\": {}, \"start\": {:g}, \"stop\": {:g}, \"scale\": {:g}, "
                                "\"at\": [{:g}, {:g}, {:g}]}}",
                                damage_effects.empty() ? "" : ", ", json_string(d.effect), d.start, d.stop, d.scale,
                                p[0], p[1], p[2]);
                        }
                        for (const Chunk& c : chunk_list) {
                            if (!c.model.empty()) {
                                chunks += std::format("{}{{\"model\": {}, \"speed\": {:g}, \"up\": {:g}}}",
                                                      chunks.empty() ? "" : ", ", json_string(c.model), c.speed, c.up);
                            }
                        }
                        destructible_json = std::format(
                            ", \"destructible\": {{\"index\": {}, \"health\": {:g}, \"destroyed_model\": {}, "
                            "\"explosion_effect\": {}, \"explosion_sound\": {}, \"explosion_radius\": {:g}, "
                            "\"center\": [{:.2f}, {:.2f}, {:.2f}], \"damage_effects\": [{}], \"chunks\": [{}]}}",
                            destructibles.size(), max_health, json_string(wreck), json_string(effect),
                            json_string(explosion_sound), outer, center.x, center.y, center.z, damage_effects,
                            chunks);
                        const auto regen = regens.find(lowercase(object.name));
                        destructibles.push_back(std::format(
                            "Destructible = {:g} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:g} {:g} {:g} {:g} {}",
                            max_health, center.x, center.y, center.z, std::max(0.05, half.x), std::max(0.05, half.y),
                            std::max(0.05, half.z), damage, inner, outer,
                            regen == regens.end() ? 0.0 : regen->second, object.name));
                    }
                }
            }
            // The world animations moving it: their keys (game space, as
            // Battlefront's), whether they play from the start, and the
            // destructible that plays or stops them.
            if (const auto it = object_animations.find(lowercase(object.name)); it != object_animations.end()) {
                animation_json = ", \"animations\": [";
                size_t listed = 0;
                for (size_t i = 0; i < it->second.size(); ++i) {
                    const ObjectAnimation& a = it->second[i];
                    if (a.mode == "start") {
                        continue;  // played at the start: it stands where that leaves it
                    }
                    const auto keys = [](const std::vector<WorldAnimation::Key>& list) {
                        std::string out = "[";
                        for (size_t k = 0; k < list.size(); ++k) {
                            out += std::format("{}[{:g}, {:g}, {:g}, {:g}]", k ? ", " : "", list[k].time,
                                               list[k].value[0], list[k].value[1], list[k].value[2]);
                        }
                        return out + "]";
                    };
                    float length = a.animation->length;
                    for (const auto* list : {&a.animation->positions, &a.animation->rotations}) {
                        for (const auto& key : *list) {
                            length = std::max(length, key.time);
                        }
                    }
                    animation_json += std::format(
                        "{}{{\"group\": {}, \"start\": {}, \"loop\": {}, \"local\": {}, \"length\": {:g}, "
                        "\"positions\": {}, \"rotations\": {}, \"destructible\": {}, \"mode\": {}}}",
                        listed++ ? ", " : "", json_string(a.group->name), a.group->play_at_start ? "true" : "false",
                        a.animation->loop ? "true" : "false", a.animation->local ? "true" : "false", length,
                        keys(a.animation->positions), keys(a.animation->rotations), a.trigger, json_string(a.mode));
                }
                animation_json += "]";
            }
            // A command post's hologram: its owner's insignia floating over it
            // (HoloOdf, HoloImageGeometry per side), and its minimap icon.
            std::string hologram;
            if (library.classes().find(object.type) != nullptr) {
                const OdfClass resolved = library.classes().resolve(object.type);
                if (const auto holo_odf = resolved.get("HoloOdf")) {
                    const OdfClass holo = library.classes().resolve(*holo_odf);
                    const auto number = [&](std::string_view name, double fallback) {
                        const auto value = holo.get(name);
                        return value ? std::atof(value->c_str()) : fallback;
                    };
                    const auto color = [&](std::string_view name) {
                        const std::string value = holo.get(name).value_or("255 255 255");
                        int r = 255, g = 255, b = 255;
                        std::istringstream(value) >> r >> g >> b;
                        return std::format("[{:.3f}, {:.3f}, {:.3f}]", r / 255.0, g / 255.0, b / 255.0);
                    };
                    std::string images;
                    for (const auto& [hash, value] : resolved.properties) {
                        if (hash != odf_hash("HoloImageGeometry")) {
                            continue;
                        }
                        const size_t space = value.find(' ');
                        if (space == std::string::npos) {
                            continue;
                        }
                        const std::string file = model_file(value.substr(0, space));
                        if (!file.empty()) {
                            images += (images.empty() ? "" : ", ") + json_string(lowercase(value.substr(space + 1))) +
                                      ": " + json_string(file);
                        }
                    }
                    hologram = std::format(
                        ", \"hologram\": {{\"images\": {{{}}}, \"height\": {}, \"size\": {}, \"rotate_rate\": {}, "
                        "\"light_radius\": {}, \"friendly_color\": {}, \"enemy_color\": {}, \"neutral_color\": {}, "
                        "\"map_texture\": {}, \"map_scale\": {}}}",
                        images, number("HoloHeight", 3.5), number("HoloSize", 2.5), number("HoloRotateRate", 0.2),
                        number("HoloLightRadius", 8.0), color("FriendlyColor"), color("EnemyColor"),
                        color("NeutralColor"), json_string(texture_file(resolved.get("MapTexture").value_or(""))),
                        std::atof(resolved.get("MapScale").value_or("1").c_str()));
                }
            }
            // A health or ammo droid ("powerupstation"): what it gives, how
            // often (PowerupDelay, SoldierHealth, SoldierAmmo, Radius if the
            // class sets one) for the map file, and how it idles for drawing
            // (IdleRotateSpeed, IdleWaitTime: the health droid turns and
            // pauses; IdleWobbleFactor: the GONK rocks) and its map icon.
            std::string powerup;
            if (library.classes().find(object.type) != nullptr) {
                const OdfClass resolved = library.classes().resolve(object.type);
                if (lowercase(resolved.base) == "powerupstation") {
                    const auto number = [&](std::string_view name, double fallback) {
                        const auto value = resolved.get(name);
                        return value ? std::atof(value->c_str()) : fallback;
                    };
                    const double radius = number("Radius", core::PowerupStation::default_radius);
                    const double delay = number("PowerupDelay", 1);
                    const double health = number("SoldierHealth", 0);
                    const double ammo = number("SoldierAmmo", 0);
                    if (delay > 0 && (health > 0 || ammo > 0)) {
                        powerups.push_back(std::format("Powerup = {:.2f} {:.2f} {:.2f} {:g} {:g} {:g} {:g}",
                                                       object.position[0], object.position[1], object.position[2],
                                                       radius, delay, health, ammo));
                        powerup = std::format(
                            ", \"powerup\": {{\"kind\": {}, \"radius\": {:g}, \"delay\": {:g}, \"health\": {:g}, "
                            "\"ammo\": {:g}, \"idle_rotate_speed\": {:g}, \"idle_wait_time\": {:g}, "
                            "\"wobble\": {:g}, \"map_texture\": {}}}",
                            json_string(health > 0 ? "health" : "ammo"), radius, delay, health, ammo,
                            number("IdleRotateSpeed", 0), number("IdleWaitTime", 0), number("IdleWobbleFactor", 0),
                            json_string(lowercase(resolved.get("MapTexture").value_or(""))));
                    }
                }
            }
            json << (written++ ? ",\n" : "\n") << "    {\"layer\": " << json_string(object.layer)
                 << ", \"class\": " << json_string(object.type) << ", \"name\": " << json_string(object.name)
                 << ", \"model\": " << json_string(model) << hologram << powerup << door_json << destructible_json << animation_json
                 << std::format(", \"position\": [{}, {}, {}], \"basis\": [", rest_position.x, rest_position.y,
                                rest_position.z);
            for (size_t i = 0; i < 9; ++i) {
                json << (i ? ", " : "") << float(rest_basis[i]);
            }
            json << "]}";
        }
        json << "\n  ]\n}\n";
        std::cerr << std::format("objects: {} of {} placed ({} left open); {} models, {} textures\n", written,
                                 level.objects.size(), left_open, models.size(), textures.size());
        core::save_map_collision(collision, core::map_collision_path(out_dir / map));
        std::cerr << std::format("collision: {} triangles; doors: {} open, {} locked shut\n",
                                 collision.triangles.size(), doors_open, doors_shut);
    }

    // The mode's command posts: capture regions, starting teams, spawn points.
    std::ofstream ini(out_dir / (map + "_" + mode + ".ini"), std::ios::binary);
    const double edge_x = terrain.origin_x(), edge_z = terrain.origin_z();
    const double extent = terrain.cells * terrain.unit;
    ini << "; " << map << "'s " << mode << " (" << mode_layers
        << "), written by bf2tool export-map from your own Battlefront II install.\n"
           "; Game data: don't commit or share it. Positions are Battlefront coordinates (x z).\n\n[map]\nName = "
        << map << "\nTerrain = " << map << "\n"
        << std::format("Bounds = {} {} {} {}\n", edge_x, edge_z, edge_x + extent, edge_z + extent);
    if (fly_height) {
        ini << std::format("FlyHeight = {:g} {:g}\n", (*fly_height)[0], (*fly_height)[1]);
    }
    if (score_limit > 0) {
        ini << std::format("ScoreLimit = {}\n", score_limit);
    }
    // The AI barriers that stop soldiers: places bots keep out of when they can.
    size_t barriers = 0;
    for (const LevelBarrier& barrier : level.barriers) {
        if (!included(barrier) || !(barrier.flags & 1) ||
            std::find(disabled.begin(), disabled.end(), lowercase(barrier.name)) != disabled.end()) {
            continue;
        }
        ini << "Barrier =";
        for (const auto& corner : barrier.corners()) {
            ini << std::format(" {:.2f} {:.2f}", corner[0], corner[1]);
        }
        ini << "\n";
        ++barriers;
    }
    std::cerr << std::format("barriers: {} of {}\n", barriers, level.barriers.size());
    if (std::getenv("BF2_BARRIERS")) {
        for (const LevelBarrier& barrier : level.barriers) {
            std::cerr << std::format("  barrier {} ({}, flags {}) at {:.0f} {:.0f}, {:.0f} x {:.0f}\n", barrier.name,
                                     barrier.layer, barrier.flags, barrier.position[0], barrier.position[2],
                                     barrier.half_size[0] * 2, barrier.half_size[1] * 2);
        }
    }
    // The playable area: the paths the map's boundaries list (Felucia's are
    // four overlapping rings, "warning1".."Warning4"), or, in a map listing
    // none, the paths named "boundary..." (Polis Massa's "Boundry1"). Each
    // once: a sublevel may repeat its mode's copy.
    const auto is_boundary = [&](const LevelPath& path) {
        if (level.boundary_paths.empty()) {
            const std::string name = lowercase(path.name);
            return name.starts_with("boundary") || name.starts_with("boundry");
        }
        const uint32_t hash = odf_hash(path.name);
        return std::any_of(level.boundary_paths.begin(), level.boundary_paths.end(), [&](const auto& listed) {
            return listed.second == hash && (listed.first == path.group || path_groups.contains(listed.first));
        });
    };
    std::vector<std::vector<PathNode>> boundaries;
    for (const LevelPath& path : level.paths) {
        if (!path_groups.contains(path.group) || path.nodes.size() < 3 || !is_boundary(path)) {
            continue;
        }
        if (std::find(dropped_boundaries.begin(), dropped_boundaries.end(), lowercase(path.name)) !=
            dropped_boundaries.end()) {
            std::cerr << std::format("boundary: {} left out\n", path.name);
            continue;
        }
        const bool repeat = std::any_of(boundaries.begin(), boundaries.end(), [&](const auto& nodes) {
            return nodes.size() == path.nodes.size() &&
                   std::equal(nodes.begin(), nodes.end(), path.nodes.begin(),
                              [](const PathNode& a, const PathNode& b) { return a.position == b.position; });
        });
        if (!repeat) {
            boundaries.push_back(path.nodes);
            std::cerr << std::format("boundary: {} ({} points)\n", path.name, path.nodes.size());
            ini << "Boundary =";
            for (const PathNode& node : path.nodes) {
                ini << std::format(" {:.2f} {:.2f}", node.position[0], node.position[2]);
            }
            ini << "\n";
        }
    }
    if (boundaries.empty() && world_extents > 0) {
        ini << std::format("Boundary = -{0:g} -{0:g} {0:g} -{0:g} {0:g} {0:g} -{0:g} {0:g}\n", world_extents);
    }
    // Hangar landing regions (`AddLandingRegion`), where flyers can land and
    // take off cleanly inside space maps.
    const auto write_region = [&](const char* key, const WorldItem& region) {
        const auto& r = region.rotation;  // stored columns
        ini << std::format("{} = {} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", key, region.type, region.position[0],
                           region.position[1], region.position[2], region.size[0], region.size[1], region.size[2]);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                ini << std::format(" {:.4f}", r[size_t(column * 3 + row)]);
            }
        }
    };
    size_t landing_regions = 0;
    for (const WorldItem& region : level.regions) {
        if (!included(region)) {
            continue;
        }
        const bool named = std::any_of(landings.begin(), landings.end(), [&](const std::string& name) {
            return lowercase(region.name) == lowercase(name) || lowercase(region.get("Name")) == lowercase(name);
        });
        if (!named) {
            continue;
        }
        write_region("LandingRegion", region);
        ini << "\n";
        ++landing_regions;
    }
    // Death regions: shape, center (x y z), size, and rotation (rows), as
    // Battlefront stores them.
    size_t death_regions = 0;
    for (const WorldItem& region : level.regions) {
        if (!included(region)) {
            continue;
        }
        const bool named = std::any_of(deaths.begin(), deaths.end(), [&](const std::string& death) {
            return lowercase(region.name) == lowercase(death) || lowercase(region.get("Name")) == lowercase(death);
        });
        if (!named) {
            continue;
        }
        const auto& r = region.rotation;  // stored columns
        ini << std::format("DeathRegion = {} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", region.type, region.position[0],
                           region.position[1], region.position[2], region.size[0], region.size[1], region.size[2]);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                ini << std::format(" {:.4f}", r[size_t(column * 3 + row)]);
            }
        }
        // Only while the object whose destruction removes it stands; on a
        // timer.
        for (const auto& [object, name] : kill_removes) {
            if ((name == lowercase(region.name) || name == lowercase(region.get("Name"))) &&
                destructible_index.contains(object)) {
                ini << " standing " << destructible_index[object];
            }
        }
        for (const auto& [name, timing] : timed_deaths) {
            if (name == lowercase(region.name) || name == lowercase(region.get("Name"))) {
                ini << std::format(" timed {:g} {:g} {:g}", timing[0], timing[1], timing[2]);
            }
        }
        ini << "\n";
        ++death_regions;
    }
    // A flag mode's flags (core::Flag): the flag objects where they stand,
    // and the capture regions (core::FlagCapture), as death regions are.
    for (const auto& [name, owner] : flags) {
        const auto it = std::find_if(level.objects.begin(), level.objects.end(), [&](const WorldItem& object) {
            return included(object) && lowercase(object.name) == name;
        });
        if (it == level.objects.end()) {
            throw std::runtime_error("no flag object " + name + " in the " + mode + " layers");
        }
        ini << std::format("Flag = {} {:.2f} {:.2f} {:.2f}\n", owner, it->position[0], it->position[1], it->position[2]);
    }
    for (const auto& [name, team] : flag_captures) {
        // The region's own name first, its Name property only if none has
        // it: the two needn't agree. Kashyyyk's CTF homes have their Names
        // crossed (flag1_home, around flag 1, is Name flag2_home, and the
        // other way round); matching either sent both captures to flag 2's.
        auto it = std::find_if(level.regions.begin(), level.regions.end(), [&](const WorldItem& region) {
            return included(region) && lowercase(region.name) == name;
        });
        if (it == level.regions.end()) {
            it = std::find_if(level.regions.begin(), level.regions.end(), [&](const WorldItem& region) {
                return included(region) && lowercase(region.get("Name")) == name;
            });
        }
        if (it == level.regions.end()) {
            throw std::runtime_error("no capture region " + name + " in the " + mode + " layers");
        }
        const auto& r = it->rotation;  // stored columns
        ini << std::format("FlagCapture = {} {} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", team, it->type,
                           it->position[0], it->position[1], it->position[2], it->size[0], it->size[1], it->size[2]);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                ini << std::format(" {:.4f}", r[size_t(column * 3 + row)]);
            }
        }
        ini << "\n";
    }
    if (!flags.empty()) {
        std::cerr << std::format("flags: {}; capture regions: {}\n", flags.size(), flag_captures.size());
    }
    // Damage regions: the map's own, always on (no script adds them): a
    // region whose class is "damageregion damagerate=<n> personscale=<n>
    // vehiclescale=<n> ...", hurting soldiers in it by damagerate times
    // personscale a second (personscale defaults to 1) and vehicles by
    // damagerate times vehiclescale (0 unless it's named: Polis Massa's
    // vacuum names only soldiers, so AATs hover through it, and their
    // crews with them). Mustafar's lava, some 1000 a second; the heat near
    // it, 50.
    size_t damage_regions = 0;
    for (const WorldItem& region : level.regions) {
        std::istringstream words(lowercase(region.name));
        std::string word;
        if (!included(region) || !(words >> word) || word != "damageregion") {
            continue;
        }
        double rate = 0, scale = 1, vehicle_scale = 0;
        while (words >> word) {
            const size_t equals = word.find('=');
            if (equals == std::string::npos) {
                continue;
            }
            const std::string key = word.substr(0, equals);
            const double value = std::atof(word.c_str() + equals + 1);
            if (key == "damagerate") {
                rate = value;
            } else if (key == "personscale") {
                scale = value;
            } else if (key == "vehiclescale") {
                vehicle_scale = value;
            }
        }
        if (rate * scale <= 0) {
            continue;
        }
        const auto& r = region.rotation;  // stored columns
        ini << std::format("DamageRegion = {:g} {} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", rate * scale, region.type,
                           region.position[0], region.position[1], region.position[2], region.size[0], region.size[1],
                           region.size[2]);
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                ini << std::format(" {:.4f}", r[size_t(column * 3 + row)]);
            }
        }
        ini << std::format(" vehicles {:g}\n", rate * vehicle_scale);
        ++damage_regions;
    }
    for (const std::string& line : powerups) {
        ini << line << "\n";
    }
    for (const std::string& line : doors) {
        ini << line << "\n";
    }
    for (const std::string& line : destructibles) {
        ini << line << "\n";
    }
    for (const auto& [controller, targets] : shield_links) {
        ini << "ShieldLink = " << controller;
        for (const std::string& t : targets) ini << " " << t;
        ini << "\n";
    }
    for (const auto& [source, targets] : destroy_links) {
        ini << "DestroyLink = " << source;
        for (const std::string& t : targets) ini << " " << t;
        ini << "\n";
    }
    for (const auto& [mainframe, targets] : turret_mainframes) {
        ini << "TurretMainframe = " << mainframe;
        for (const std::string& t : targets) ini << " " << t;
        ini << "\n";
    }
    for (const auto& [source, targets] : kill_turrets) {
        ini << "DestroyTurrets = " << source;
        for (const std::string& t : targets) ini << " " << t;
        ini << "\n";
    }
    for (const SpaceSystemArg& sys : space_systems) {
        ini << std::format("SpaceSystem = {} {} {} {} {}\n", sys.object, sys.team, sys.kind, sys.points, sys.label);
    }
    if (no_terrain) {
        // Off the ship: on-foot soldiers falling to the stand-in ground die,
        // while flyers in 3D space pass freely unless hitting FlyHeight.
        const double half = terrain.cells * terrain.unit / 2;
        ini << std::format("DeathRegion = box 0 {:.2f} 0 {:.2f} 20 {:.2f} 1 0 0 0 1 0 0 0 1{}\n", fall_y + 20, half,
                           half, fly_height ? " characters" : "");
        ++death_regions;
    }
    // Deep water: soldiers can't swim, so whoever is more than drown_depth
    // under its surface dies, as in Battlefront (ASSUMPTION: its soldier
    // class has nothing on water but splashes, and its maps keep soldiers
    // out of deep water or kill them there; Yavin has a spawn point on its
    // riverbed 2 m under, so it's deeper than that). Shallower is waded:
    // Yavin's river, Kashyyyk's shore, Dagobah's swamp, Jabba's rancor
    // pit's pool. Deeper dies: Kamino's sea, Naboo's canals (3.5 m),
    // Felucia's pond (8.8).
    constexpr double drown_depth = 2.5;
    double bottom = fall_y;
    if (!no_terrain) {
        bottom = *std::min_element(level.terrain.heights.begin(), level.terrain.heights.end()) - 10;
    }
    for (const auto& [x0, z0, x1, z1, height] : water_boxes) {
        const double top = height - drown_depth;
        if (top > bottom) {
            ini << std::format("DeathRegion = box {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f} 1 0 0 0 1 0 0 0 1\n",
                               (x0 + x1) / 2, (top + bottom) / 2, (z0 + z1) / 2, (x1 - x0) / 2, (top - bottom) / 2,
                               (z1 - z0) / 2);
            ++death_regions;
        }
    }
    std::cerr << std::format(
        "boundaries: {}; landing regions: {}; death regions: {} ({} named); damage regions: {}; droids: {}\n",
        boundaries.size(), landing_regions, death_regions, deaths.size(), damage_regions, powerups.size());
    int posts = 0;
    for (const WorldItem& object : level.objects) {
        const std::string reg_name =
            !object.get("CaptureRegion").empty() ? object.get("CaptureRegion") : object.get("ControlRegion");
        // The flag and Deathmatch (Hunt) layers' spawn-only posts (com_bldg_controlzone_ctf):
        // a spawn path and a team, no capture region.
        const bool spawn_only = reg_name.empty() && mode != "conquest" && mode != "assault" &&
                                object.sublevel == mode_sublevel && !object.get("SpawnPath").empty() &&
                                lowercase(object.type).find("controlzone") != std::string::npos;
        if (!included(object) || (reg_name.empty() && !spawn_only) ||
            std::find(opened.begin(), opened.end(), lowercase(object.name)) != opened.end()) {
            continue;
        }
        const uint32_t obj_group = object.sublevel ? object.sublevel : odf_hash(object.layer);
        const bool capturable = !object.get("CaptureRegion").empty();
        const WorldItem* capture = reg_name.empty() ? nullptr : level.region(reg_name, object.sublevel);
        // Outside conquest and assault posts are spawn points (a script may
        // point their capture region at a death region to keep them so:
        // Kamino's 1-flag cp11 and cp22): placed by the post itself.
        const bool fought_over = mode == "conquest" || mode == "assault";
        const auto& at = capture && fought_over ? capture->position : object.position;
        ini << "\n[post]\nName = " << (object.get("Label").empty() ? object.name : object.get("Label")) << "\n"
            << std::format("Position = {:.2f} {:.2f}\n", at[0], at[2])
            // The post object itself (its console), on the floor the post
            // is fought over.
            << std::format("Console = {:.2f} {:.2f} {:.2f}\n", object.position[0], object.position[2],
                           object.position[1]);
        if (!capturable) {
            ini << "Capturable = 0\n";
        }
        if (capture != nullptr) {
            // ASSUMPTION: a capture cylinder's SIZE x is its radius.
            ini << std::format("Radius = {:.2f}\n", std::max(capture->size[0], capture->size[2]));
            // How high it reaches (a sphere's radius, else half its y
            // size), and the post itself: a bunker's post isn't taken from
            // the hill over it.
            const double half = capture->type == "sphere" ? capture->size[0] : capture->size[1];
            const double post_y = object.position[1];
            ini << std::format("Altitude = {:.2f} {:.2f}\n", std::min(capture->position[1] - half, post_y - 0.5),
                               std::max(capture->position[1] + half, post_y + 2.0));
        }
        std::string team = object.get("Team");
        if (const auto set = teams.find(lowercase(object.name)); set != teams.end()) {
            team = set->second;
        }
        if (team == "1" || team == "2") {
            ini << "Owner = " << team << "\n";
        }
        // Where natives friendly to its holder spawn (its AllyPath): heights
        // given.
        if (const LevelPath* allies = level.path_in(object.get("AllyPath"), obj_group)) {
            for (const PathNode& node : allies->nodes) {
                ini << std::format("AllySpawnPoint = {:.2f} {:.2f} {:.2f}\n", node.position[0], node.position[2],
                                   node.position[1]);
            }
        }
        if (const LevelPath* spawns = level.path_in(object.get("SpawnPath"), obj_group)) {
            for (const PathNode& node : spawns->nodes) {
                ini << std::format("SpawnPoint = {:.2f} {:.2f} {:.2f}\n", node.position[0], node.position[2],
                                   node.position[1]);
            }
        }
        ++posts;
    }
    // Vehicle spawns ("com_item_vehicle_spawn", in the mode's layers): the
    // post whose holder gets a vehicle there (ControlZone), the class for
    // each side and role (Class<Side><ATK|DEF>: Endor's speeder bikes for
    // the attacker's and the defender's side alike, its AT-STs the Empire's
    // as defender), how long a destroyed or abandoned one takes to come back
    // (SpawnTime), how long one left empty away from it lasts
    // (ExpireTimeField), and which way it faces (its local +z).
    int vehicle_spawns = 0;
    for (const WorldItem& object : level.objects) {
        if (!included(object) || lowercase(object.type) != "com_item_vehicle_spawn" ||
            std::find(opened.begin(), opened.end(), lowercase(object.name)) != opened.end()) {
            continue;
        }
        std::vector<std::string> classes;
        for (const char* side : {"All", "Imp", "Rep", "Cis", "His", "Loc"}) {
            for (const char* role : {"ATK", "DEF"}) {
                const std::string value = object.get(std::string("Class") + side + role);
                if (!value.empty()) {
                    classes.push_back(std::format("Class = {} {} {}", lowercase(side), lowercase(role),
                                                  lowercase(value)));
                }
            }
        }
        if (classes.empty()) {
            continue;
        }
        // The post by the name the map file gives it (its Label, else its own).
        std::string post = object.get("ControlZone");
        for (const WorldItem& other : level.objects) {
            if (included(other) &&
                (!other.get("CaptureRegion").empty() || !other.get("ControlRegion").empty()) &&
                lowercase(other.name) == lowercase(post)) {
                post = other.get("Label").empty() ? other.name : other.get("Label");
            }
        }
        ini << "\n[vehicle_spawn]\nName = " << object.name << "\n"
            << std::format("Position = {:.2f} {:.2f} {:.2f}\n", object.position[0], object.position[2],
                           object.position[1])
            << std::format("Forward = {:.4f} {:.4f}\n", object.rotation[6], object.rotation[8]);
        if (!post.empty()) {
            ini << "Post = " << post << "\n";
        }
        for (const char* key : {"SpawnTime", "ExpireTimeField"}) {
            if (const std::string value = object.get(key); !value.empty()) {
                ini << key << " = " << value << "\n";
            }
        }
        for (const std::string& line : classes) {
            ini << line << "\n";
        }
        ++vehicle_spawns;
    }
    std::cerr << std::format("vehicle spawns: {}\n", vehicle_spawns);
    // Turrets: objects of side/tur.lvl's or the map's own armedbuilding classes
    // with weapons/aimers (Naboo's laser turrets, space capital/frigate turrets),
    // for whoever mans them or automated mainframe defense.
    std::set<std::string> turret_classes;
    if (const auto tur = std::filesystem::path(args[0]) / "side" / "tur.lvl"; std::filesystem::exists(tur)) {
        OdfLibrary turrets;
        const std::vector<uint8_t> tur_bytes = read_file(tur);
        turrets.add(parse_ucfb(tur_bytes));
        for (const OdfClass& odf : turrets.all()) {
            if (lowercase(turrets.resolve(odf.type).base) == "armedbuilding") {
                turret_classes.insert(lowercase(odf.type));
            }
        }
    }
    for (const OdfClass& odf : library.classes().all()) {
        const OdfClass resolved = library.classes().resolve(odf.type);
        if (lowercase(resolved.base) == "armedbuilding" &&
            (resolved.get("WeaponName") || resolved.get("TurretNodeName"))) {
            turret_classes.insert(lowercase(odf.type));
        }
    }
    int turret_count = 0;
    for (const WorldItem& object : level.objects) {
        if (!included(object) || std::find(opened.begin(), opened.end(), lowercase(object.name)) != opened.end() ||
            !turret_classes.contains(lowercase(object.type))) {
            continue;
        }
        ini << "\n[turret]\nName = " << object.name << "\nClass = " << lowercase(object.type) << "\n"
            << std::format("Position = {:.2f} {:.2f} {:.2f}\n", object.position[0], object.position[2],
                           object.position[1])
            << std::format("Forward = {:.4f} {:.4f}\n", object.rotation[6], object.rotation[8]);
        std::string team = object.get("Team");
        if (const auto it = teams.find(lowercase(object.name)); it != teams.end()) {
            team = it->second;
        }
        if (team == "1" || team == "2") {
            ini << "Team = " << team << "\n";
        }
        ++turret_count;
    }
    int chair_count = 0;
    for (const WorldItem& object : level.objects) {
        if (!included(object) || std::find(opened.begin(), opened.end(), lowercase(object.name)) != opened.end() ||
            library.classes().find(object.type) == nullptr) {
            continue;
        }
        const OdfClass resolved = library.classes().resolve(object.type);
        if (lowercase(resolved.base) != "remoteterminal") {
            continue;
        }
        ini << "\n[turret_chair]\nName = " << object.name << "\n"
            << std::format("Position = {:.2f} {:.2f} {:.2f}\n", object.position[0], object.position[2],
                           object.position[1])
            << std::format("Forward = {:.4f} {:.4f}\n", object.rotation[6], object.rotation[8]);
        std::string team = object.get("Team");
        if (const auto it = teams.find(lowercase(object.name)); it != teams.end()) {
            team = it->second;
        }
        if (team == "1" || team == "2") {
            ini << "Team = " << team << "\n";
        }
        ++chair_count;
    }
    std::cerr << std::format("turrets: {}; turret chairs: {}\n", turret_count, chair_count);
    if (std::getenv("BF2_MODE_OBJECTS")) {
        for (const WorldItem& object : level.objects) {
            if (object.sublevel == mode_sublevel) {
                std::cerr << std::format("  object {} ({}) at {:.0f} {:.0f} {:.0f}:", object.name, object.type,
                                         object.position[0], object.position[1], object.position[2]);
                for (const auto& [hash, value] : object.properties) {
                    std::cerr << std::format(" {:08x}={}", hash, value);
                }
                std::cerr << "\n";
            }
        }
    }
    std::cerr << std::format("{} ({}): {} command posts\nwrote {}\n", mode, mode_layers, posts, out_dir.string());
    if (posts == 0) {
        throw std::runtime_error("no command posts in " + mode + " (" + mode_layers + ")");
    }
    return 0;
}

void write_hud_node(std::ostream& out, const HudNode& node, int depth) {
    const std::string indent(size_t(depth) * 2, ' ');
    out << indent << "{\"keyword\": " << json_string(node.keyword);
    if (node.has_text) {
        out << ", \"text\": " << json_string(node.text);
    }
    if (!node.values.empty()) {
        out << ", \"values\": [";
        for (size_t i = 0; i < node.values.size(); ++i) {
            out << (i ? ", " : "");
            if (node.values[i].is_text) {
                out << json_string(node.values[i].text);
            } else {
                out << std::format("{:.6g}", node.values[i].number);
            }
        }
        out << "]";
    }
    if (!node.children.empty()) {
        out << ", \"children\": [\n";
        for (size_t i = 0; i < node.children.size(); ++i) {
            write_hud_node(out, node.children[i], depth + 1);
            out << (i + 1 < node.children.size() ? ",\n" : "\n");
        }
        out << indent << "]";
    }
    out << "}";
}

void collect_strings(const HudNode& node, std::set<std::string>& out) {
    if (node.has_text && !node.text.empty()) {
        out.insert(lowercase(node.text));
    }
    for (const HudNode& child : node.children) {
        collect_strings(child, out);
    }
}

// Battlefront's cloth ("CLTH": a capture-the-flag flag's banner, which the
// game simulates hanging from its pole) as a still mesh, as it rests:
// `<model_dir>/<name>.gltf`, double-sided and alpha-tested, its texture
// written to `texture_dir` if it isn't yet. Its chunks: INFO (the model it
// hangs from), NAME, PRNT, XFRM, then DATA: the texture's name, the vertex
// count, positions, uvs, the fixed (pinned) vertex count, a weight count,
// the triangle count and the triangles (then the simulation's constraints).
// False if it can't be read.
bool export_cloth(const AssetLibrary& library, const UcfbNode& clth, const std::filesystem::path& model_dir,
                  const std::filesystem::path& texture_dir, std::set<std::string>& textures,
                  std::string& name) {
    std::span<const uint8_t> data;
    for (size_t at = 0; at + 8 <= clth.data.size();) {
        const std::string tag(reinterpret_cast<const char*>(clth.data.data() + at), 4);
        uint32_t size = 0;
        std::memcpy(&size, clth.data.data() + at + 4, 4);
        if (at + 8 + size > clth.data.size()) {
            return false;
        }
        const auto payload = clth.data.subspan(at + 8, size);
        if (tag == "NAME") {
            name = lowercase(std::string(reinterpret_cast<const char*>(payload.data()),
                                         strnlen(reinterpret_cast<const char*>(payload.data()), payload.size())));
        } else if (tag == "DATA") {
            data = payload;
        }
        at += 8 + ((size + 3) & ~3u);
    }
    if (name.empty() || data.empty()) {
        return false;
    }
    size_t at = 0;
    const auto u32 = [&](uint32_t& out) {
        if (at + 4 > data.size()) {
            return false;
        }
        std::memcpy(&out, data.data() + at, 4);
        at += 4;
        return true;
    };
    const size_t text_end = std::find(data.begin(), data.end(), uint8_t(0)) - data.begin();
    if (text_end >= data.size()) {
        return false;
    }
    const std::string texture = lowercase(std::string(reinterpret_cast<const char*>(data.data()), text_end));
    at = text_end + 1;
    uint32_t count = 0;
    if (!u32(count) || count == 0 || at + size_t(count) * 20 > data.size()) {
        return false;
    }
    std::vector<swbfo::Vec3> positions(count);
    std::vector<std::array<float, 2>> uvs(count);
    for (uint32_t i = 0; i < count; ++i) {
        std::memcpy(&positions[i], data.data() + at + size_t(i) * 12, 12);
    }
    at += size_t(count) * 12;
    for (uint32_t i = 0; i < count; ++i) {
        std::memcpy(uvs[i].data(), data.data() + at + size_t(i) * 8, 8);
    }
    at += size_t(count) * 8;
    uint32_t fixed = 0, weights = 0, triangles = 0;
    if (!u32(fixed) || !u32(weights)) {
        return false;
    }
    for (uint32_t i = 0; i < weights; ++i) {  // bone names (none in the flags')
        const auto end = std::find(data.begin() + at, data.end(), uint8_t(0));
        if (end == data.end()) {
            return false;
        }
        at = size_t(end - data.begin()) + 1;
    }
    if (!u32(triangles) || triangles == 0 || at + size_t(triangles) * 12 > data.size()) {
        return false;
    }
    std::vector<uint32_t> indices(size_t(triangles) * 3);
    std::memcpy(indices.data(), data.data() + at, indices.size() * 4);
    if (*std::max_element(indices.begin(), indices.end()) >= count) {
        return false;
    }
    // Smooth normals from the faces.
    std::vector<swbfo::Vec3> normals(count);
    for (size_t t = 0; t + 2 < indices.size(); t += 3) {
        const swbfo::Vec3 a = positions[indices[t]], b = positions[indices[t + 1]], c = positions[indices[t + 2]];
        const swbfo::Vec3 u{b.x - a.x, b.y - a.y, b.z - a.z}, v{c.x - a.x, c.y - a.y, c.z - a.z};
        const swbfo::Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        for (size_t k = 0; k < 3; ++k) {
            swbfo::Vec3& out = normals[indices[t + k]];
            out = {out.x + n.x, out.y + n.y, out.z + n.z};
        }
    }
    for (swbfo::Vec3& n : normals) {
        const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        n = length > 1e-6f ? swbfo::Vec3{n.x / length, n.y / length, n.z / length} : swbfo::Vec3{0, 0, 1};
    }

    swg::Gltf gltf;
    swg::Gltf::Primitive primitive;
    primitive.attributes["POSITION"] = gltf.add_vec3(positions, true);
    primitive.attributes["NORMAL"] = gltf.add_vec3(normals, false);
    primitive.attributes["TEXCOORD_0"] = gltf.add_vec2(uvs);
    primitive.indices = gltf.add_indices(indices);
    swg::Gltf::Material material;
    material.name = texture.empty() ? "untextured" : texture;
    if (!texture.empty() && !textures.contains(texture) &&
        export_texture(library, texture, texture_dir / (texture + ".png"))) {
        textures.insert(texture);
    }
    if (textures.contains(texture)) {
        material.texture = int(gltf.images.size());
        gltf.images.push_back(
            (std::filesystem::relative(texture_dir, model_dir) / (texture + ".png")).generic_string());
    }
    material.alpha_mode = "MASK";
    material.double_sided = true;
    primitive.material = 0;
    gltf.materials.push_back(material);
    gltf.meshes.push_back({name, {primitive}, {}});
    swg::Gltf::Node node;
    node.name = name;
    node.mesh = 0;
    gltf.nodes.push_back(node);
    gltf.scene_nodes = {0};
    gltf.write(model_dir / (name + ".gltf"));
    return true;
}

// Writes Battlefront II's HUD for the game's UI: its layouts (hud.json:
// "layouts", each a tree of elements and properties), its fonts ("fonts":
// glyph metrics; pages as PNG), and the textures and models the layouts name
// (textures/, models/ as glTF), plus every texture in ingame.lvl and
// common.lvl (icons, markers, the menus' buttons and borders), and its English
// strings.
int cmd_export_hud(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path lvl_dir = args[0];
    const std::filesystem::path out_dir = option(args, "-o");
    if (out_dir.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path texture_dir = out_dir / "textures";
    const std::filesystem::path model_dir = out_dir / "models";
    std::filesystem::create_directories(texture_dir);
    std::filesystem::create_directories(model_dir);

    AssetLibrary library;
    std::vector<std::vector<uint8_t>> bytes;
    std::vector<UcfbNode> roots;
    bytes.reserve(3);
    roots.reserve(3);
    for (const char* file : {"ingame.lvl", "common.lvl", "core.lvl"}) {
        bytes.push_back(read_file(lvl_dir / file));
        library.add(bytes.back());
        roots.push_back(parse_ucfb(bytes.back()));
    }

    // Layouts.
    std::vector<std::pair<std::string, std::vector<HudNode>>> layouts;
    std::set<std::string> strings;
    visit_ucfb(roots[0], [&](const UcfbNode& node, int) {
        if (node.tag != "hud_") {
            return;
        }
        std::vector<HudNode> tree = read_config_tree(node);
        if (tree.empty()) {
            return;
        }
        for (const HudNode& element : tree) {
            collect_strings(element, strings);
        }
        layouts.emplace_back(tree.front().text, std::move(tree));
    });

    // Textures and models the layouts name; dropped pickup models from
    // ingame.lvl (class "powerupitem"); every texture in ingame.lvl and
    // common.lvl.
    std::set<std::string> textures;
    std::set<std::string> exported_models;
    std::vector<std::string> models;
    const auto maybe_export_model = [&](const std::string& name) {
        const std::string key = lowercase(name);
        if (key.empty() || exported_models.contains(key) || library.model(key) == nullptr) {
            return;
        }
        const ModelExport written = export_model(library, key, model_dir, texture_dir, textures);
        if (written.segments > 0) {
            exported_models.insert(key);
            models.push_back(key);
        }
    };
    for (const std::string& name : strings) {
        if (library.texture(name) != nullptr && export_texture(library, name, texture_dir / (name + ".png"))) {
            textures.insert(name);
        }
        maybe_export_model(name);
    }
    for (const OdfClass& odf : library.classes().all()) {
        const OdfClass resolved = library.classes().resolve(odf.type);
        if (lowercase(resolved.base) == "powerupitem") {
            if (const auto geom = resolved.get("GeometryName")) {
                maybe_export_model(*geom);
            }
        }
    }
    // Capture the flag's flags: each side's pole, standing and as carried
    // (com_item_flag's and the modes' GeometryName / CarriedGeometryName),
    // and their banners, which are cloth (export_cloth).
    for (const char* side : {"neutral", "alliance", "imperial", "republic", "cis"}) {
        maybe_export_model(std::string("com_icon_") + side + "_flag");
        maybe_export_model(std::string("com_icon_") + side + "_flag_carried");
    }
    for (const UcfbNode& child : roots[0].children) {
        std::string cloth;
        if (child.tag == "CLTH" && export_cloth(library, child, model_dir, texture_dir, textures, cloth)) {
            models.push_back(cloth);
        }
    }
    // Every texture of ingame.lvl (icons, markers, the stats screens') and
    // common.lvl (the menus' art).
    for (const UcfbNode* root : {&roots[0], &roots[1]}) {
        for (const UcfbNode& child : root->children) {
            if (child.tag == "tex_") {
                const std::string name = lowercase(child.name());
                if (!textures.contains(name) && export_texture(library, name, texture_dir / (name + ".png"))) {
                    textures.insert(name);
                }
            }
        }
    }

    // Fonts.
    std::vector<Font> fonts;
    visit_ucfb(roots[2], [&](const UcfbNode& node, int) {
        if (node.tag == "font") {
            fonts.push_back(read_font(node));
        }
    });

    // English strings (core.lvl's "english" Locl), by key hash.
    std::vector<std::pair<uint32_t, std::string>> english;
    visit_ucfb(roots[2], [&](const UcfbNode& node, int) {
        if (node.tag == "Locl" && node.name() == "english") {
            english = read_strings(node);
        }
    });

    std::ofstream out(out_dir / "hud.json");
    out << "{\n\"layouts\": {\n";
    for (size_t i = 0; i < layouts.size(); ++i) {
        out << json_string(layouts[i].first) << ": [\n";
        for (size_t j = 0; j < layouts[i].second.size(); ++j) {
            write_hud_node(out, layouts[i].second[j], 1);
            out << (j + 1 < layouts[i].second.size() ? ",\n" : "\n");
        }
        out << "]" << (i + 1 < layouts.size() ? ",\n" : "\n");
    }
    out << "},\n\"fonts\": {\n";
    for (size_t i = 0; i < fonts.size(); ++i) {
        const Font& font = fonts[i];
        out << json_string(font.name) << ": {\"line_height\": " << font.line_height << ", \"pages\": [";
        for (size_t p = 0; p < font.pages.size(); ++p) {
            const std::string page = lowercase(font.pages[p]->name());
            if (const auto image = read_texture(*font.pages[p])) {
                swg::write_png(texture_dir / (page + ".png"), *image);
            }
            out << (p ? ", " : "") << json_string(page);
        }
        out << "],\n  \"glyphs\": [";
        for (size_t g = 0; g < font.glyphs.size(); ++g) {
            const FontGlyph& glyph = font.glyphs[g];
            out << (g ? ",\n    " : "\n    ")
                << std::format("[{}, {}, {}, {}, {}, {}, {}, {:.6g}, {:.6g}, {:.6g}, {:.6g}]", glyph.character,
                               glyph.page, glyph.advance, glyph.x_offset, glyph.width, glyph.top,
                               glyph.bottom, glyph.uv[0], glyph.uv[1], glyph.uv[2], glyph.uv[3]);
        }
        out << "]}" << (i + 1 < fonts.size() ? ",\n" : "\n");
    }
    out << "},\n\"glyph_fields\": [\"character\", \"page\", \"advance\", \"x_offset\", \"width\", "
           "\"top\", \"bottom\", \"u0\", \"u1\", \"v0\", \"v1\"],\n\"textures\": [";
    size_t n = 0;
    for (const std::string& name : textures) {
        out << (n++ ? ", " : "") << json_string(name);
    }
    out << "],\n\"models\": [";
    for (size_t i = 0; i < models.size(); ++i) {
        out << (i ? ", " : "") << json_string(models[i]);
    }
    out << "],\n\"strings\": {";
    for (size_t i = 0; i < english.size(); ++i) {
        out << (i ? ",\n  " : "\n  ") << std::format("\"{:08x}\": ", english[i].first)
            << json_string(english[i].second);
    }
    out << "\n}\n}\n";
    std::cout << layouts.size() << " layouts, " << fonts.size() << " fonts, " << textures.size() << " textures, "
              << models.size() << " models, " << english.size() << " strings\n";
    return 0;
}

// Writes Battlefront II's loading screens: every texture of _lvl_pc/load/*.lvl
// as PNG (textures/): each map's backdrops (tat2.lvl: mos_1 ... mos_4),
// load.lvl's tip box and "loading" art, common.lvl's default backdrop; and
// loadscreens.json: which backdrops each load file holds ("maps", by file
// stem) and load.lvl's load display config ("layout", the HUD layouts'
// encoding).
int cmd_export_loadscreens(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path load_dir = std::filesystem::path(args[0]) / "load";
    const std::filesystem::path out_dir = option(args, "-o");
    if (out_dir.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path texture_dir = out_dir / "textures";
    std::filesystem::create_directories(texture_dir);

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(load_dir)) {
        if (entry.is_regular_file() && lowercase(entry.path().extension().string()) == ".lvl") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::vector<std::pair<std::string, std::vector<std::string>>> maps;
    std::vector<HudNode> layout;
    size_t written = 0;
    for (const std::filesystem::path& file : files) {
        const std::vector<uint8_t> bytes = read_file(file);
        if (bytes.size() < 16) {
            continue;  // shell.lvl: empty
        }
        const UcfbNode root = parse_ucfb(bytes);
        std::vector<std::string> names;
        visit_ucfb(root, [&](const UcfbNode& node, int) {
            if (node.tag == "tex_") {
                const std::string name = lowercase(node.name());
                if (const auto image = read_texture(node)) {
                    swg::write_png(texture_dir / (name + ".png"), *image);
                    names.push_back(name);
                    ++written;
                }
            } else if (node.tag == "load" && layout.empty()) {
                layout = read_config_tree(node);
            }
        });
        if (!names.empty()) {
            maps.emplace_back(lowercase(file.stem().string()), std::move(names));
        }
    }

    std::ofstream out(out_dir / "loadscreens.json");
    out << "{\n\"maps\": {";
    for (size_t i = 0; i < maps.size(); ++i) {
        out << (i ? ",\n  " : "\n  ") << json_string(maps[i].first) << ": [";
        for (size_t j = 0; j < maps[i].second.size(); ++j) {
            out << (j ? ", " : "") << json_string(maps[i].second[j]);
        }
        out << "]";
    }
    out << "\n},\n\"layout\": [\n";
    for (size_t i = 0; i < layout.size(); ++i) {
        write_hud_node(out, layout[i], 1);
        out << (i + 1 < layout.size() ? ",\n" : "\n");
    }
    out << "]\n}\n";
    std::cout << maps.size() << " load files, " << written << " textures, " << layout.size() << " layout records\n";
    return 0;
}

// Writes Battlefront II's front end's textures: every texture of
// _lvl_pc/shell.lvl as PNG (textures/): the interface's blueprint backdrops
// (iface_bg_1, iface_bg_2), star_flare, the planet halo, the four sides'
// seals, the shell's tab and the rest (the game's title and Character
// Select: game/ui/shell_art.gd).
int cmd_export_shell(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path out_dir = option(args, "-o");
    if (out_dir.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path texture_dir = out_dir / "textures";
    std::filesystem::create_directories(texture_dir);
    const std::vector<uint8_t> bytes = read_file(std::filesystem::path(args[0]) / "shell.lvl");
    const UcfbNode root = parse_ucfb(bytes);
    size_t written = 0;
    visit_ucfb(root, [&](const UcfbNode& node, int) {
        if (node.tag != "tex_") {
            return;
        }
        if (const auto image = read_texture(node)) {
            swg::write_png(texture_dir / (lowercase(node.name()) + ".png"), *image);
            ++written;
        }
    });
    std::cout << written << " textures\n";
    return 0;
}

// Writes Battlefront II's projectile & weapon effects (<name>.json), their
// particle and laser textures (textures/), and shared ordnance & muzzle flash
// models (models/) from ingame.lvl and side/*.lvl.
// A map's weather, from its world effects (the fx__ chunk whose Effect
// records include Precipitation, Wind and Lightning): as JSON for the game
// (game/rendering/weather.gd), and what it names (its precipitation's
// texture, its ground effect: the rain's splashes).
struct MapWeather {
    bool found = false;
    std::string json;
    std::string texture;
    std::string ground_effect;
};

MapWeather read_map_weather(const UcfbNode& root) {
    MapWeather out;
    const uint32_t effect = effect_name_hash("Effect");
    visit_ucfb(root, [&](const UcfbNode& node, int) {
        if (out.found || node.tag != "fx__") {
            return;
        }
        const std::vector<HudNode> tree = read_config_tree(node);
        const auto block = [&](std::string_view name) -> const HudNode* {
            for (const HudNode& n : tree) {
                if (n.hash == effect && n.has_text && lowercase(n.text) == lowercase(std::string(name))) {
                    return &n;
                }
            }
            return nullptr;
        };
        const HudNode* rain = block("Precipitation");
        const HudNode* wind = block("Wind");
        const HudNode* lightning = block("Lightning");
        if (rain == nullptr && wind == nullptr && lightning == nullptr) {
            return;
        }
        out.found = true;
        const auto field = [](const HudNode* b, std::string_view key) -> const HudNode* {
            if (b == nullptr) return nullptr;
            const uint32_t h = effect_name_hash(key);
            for (const HudNode& c : b->children) {
                if (c.hash == h) return &c;
            }
            return nullptr;
        };
        const auto numbers = [&](const HudNode* b, std::string_view key) {
            std::string s = "[";
            if (const HudNode* f = field(b, key)) {
                for (size_t i = 0; i < f->values.size(); ++i) {
                    if (!f->values[i].is_text) s += std::format("{}{}", s.size() > 1 ? ", " : "", f->values[i].number);
                }
            }
            return s + "]";
        };
        const auto text = [&](const HudNode* b, std::string_view key) {
            const HudNode* f = field(b, key);
            return f != nullptr && f->has_text ? lowercase(f->text) : std::string();
        };
        const auto on = [&](const HudNode* b) {
            const HudNode* f = field(b, "Enable");
            return b != nullptr && (f == nullptr || f->values.empty() || f->values[0].number != 0);
        };
        std::string json = "{";
        if (on(rain)) {
            out.texture = text(rain, "Texture");
            out.ground_effect = text(rain, "GroundEffect");
            json += std::format(
                "\n  \"precipitation\": {{\"type\": \"{}\", \"texture\": \"{}\", \"size\": {}, \"color\": {}, "
                "\"range\": {}, \"velocity\": {}, \"velocity_range\": {}, \"density\": {}, \"alpha\": {}, "
                "\"streak_length\": {}, \"rotation_range\": {}, \"ground_effect\": \"{}\", "
                "\"ground_effects_per_sec\": {}, \"ground_effect_spread\": {}}}",
                text(rain, "Type"), out.texture, numbers(rain, "ParticleSize"), numbers(rain, "Color"),
                numbers(rain, "Range"), numbers(rain, "Velocity"), numbers(rain, "VelocityRange"),
                numbers(rain, "ParticleDensity"), numbers(rain, "AlphaMinMax"), numbers(rain, "StreakLength"),
                numbers(rain, "RotationRange"), out.ground_effect, numbers(rain, "GroundEffectsPerSec"),
                numbers(rain, "GroundEffectSpread"));
        }
        if (on(wind)) {
            json += std::format("{}\n  \"wind\": {{\"velocity\": {}}}", json.size() > 1 ? "," : "",
                                numbers(wind, "Velocity"));
        }
        if (on(lightning)) {
            json += std::format("{}\n  \"lightning\": {{\"color\": {}, \"sound\": \"{}\"}}",
                                json.size() > 1 ? "," : "", numbers(lightning, "Color"), text(lightning, "SoundCrack"));
        }
        out.json = json + "\n}\n";
    });
    return out;
}

// A map's rain shadows: its regions of the "rainshadow" class (their name),
// where Battlefront drew none of its weather: its indoors (Kamino's
// stations, Hoth's hangars). As JSON for its weather (weather.gd): shape,
// center, size and rotation (rows), as its death regions are written.
std::string rain_shadows_json(const UcfbNode& root) {
    Level level;
    try {
        level = read_level(root);
    } catch (const std::exception&) {
        return {};
    }
    std::string list;
    for (const WorldItem& region : level.regions) {
        if (!lowercase(region.name).starts_with("rainshadow")) {
            continue;
        }
        const auto& r = region.rotation;  // stored columns
        std::string rows;
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                rows += std::format("{}{:.4f}", rows.empty() ? "" : ", ", r[size_t(column * 3 + row)]);
            }
        }
        list += std::format("{}\n    {{\"shape\": \"{}\", \"center\": [{:.2f}, {:.2f}, {:.2f}], "
                            "\"size\": [{:.2f}, {:.2f}, {:.2f}], \"rotation\": [{}]}}",
                            list.empty() ? "" : ",", lowercase(region.type), region.position[0], region.position[1],
                            region.position[2], region.size[0], region.size[1], region.size[2], rows);
    }
    return list.empty() ? std::string() : "\"rain_shadows\": [" + list + "\n  ]";
}

int cmd_export_effects(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path lvl_dir = args[0];
    const std::filesystem::path out_dir = option(args, "-o");
    if (out_dir.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path texture_dir = out_dir / "textures";
    const std::filesystem::path model_dir = out_dir / "models";
    std::filesystem::create_directories(texture_dir);
    std::filesystem::create_directories(model_dir);

    std::vector<std::filesystem::path> lvl_files{lvl_dir / "ingame.lvl"};
    for (const char* side : {"imp", "all", "rep", "cis", "tur"}) {
        if (const auto p = lvl_dir / "side" / (std::string(side) + ".lvl"); std::filesystem::exists(p)) {
            lvl_files.push_back(p);
        }
    }
    // --map <map>: a map's level too, for what its destructibles name
    // (their damage smoke and sparks, their chunks' trails, their explosions)
    // and its weather (write_map_weather).
    std::vector<std::pair<std::string, size_t>> map_levels;  // map, its index in lvl_files
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == "--map") {
            const std::string map = args[i + 1];
            if (const auto p = lvl_dir / map.substr(0, 3) / (map + ".lvl"); std::filesystem::exists(p)) {
                map_levels.emplace_back(map, lvl_files.size());
                lvl_files.push_back(p);
            } else {
                std::cerr << "no level " << p.string() << "\n";
            }
        }
    }
    AssetLibrary library;
    std::vector<std::vector<uint8_t>> bytes;
    std::vector<UcfbNode> roots;
    bytes.reserve(lvl_files.size());
    roots.reserve(lvl_files.size());
    for (const auto& file : lvl_files) {
        bytes.push_back(read_file(file));
        library.add(bytes.back());
        roots.push_back(parse_ucfb(bytes.back()));
    }

    // Index all fx__ chunks by their 4-byte NAME hash (c | 0x20 FNV-1a).
    std::map<uint32_t, const UcfbNode*> fx_by_hash;
    for (const UcfbNode& root : roots) {
        visit_ucfb(root, [&](const UcfbNode& node, int) {
            if (node.tag != "fx__") {
                return;
            }
            if (const UcfbNode* name = node.child("NAME"); name && name->data.size() == 4) {
                uint32_t hash = 0;
                std::memcpy(&hash, name->data.data(), 4);
                fx_by_hash.emplace(hash, &node);
            }
        });
    }

    // Collect every effect, laser texture, and ordnance model referenced by
    // any weapon, ordnance, or explosion ODF, plus shared muzzle/explosion FX.
    std::set<std::string> effect_names{"com_sfx_ord_exp", "com_sfx_explosion_lg", "com_sfx_explosion_sm",
                                       "com_sfx_weap_flame_exp_md", "com_sfx_weap_flame_exp_sm",
                                       "com_sfx_watersplash_ord", "com_sfx_watersplash_lg"};
    std::set<std::string> laser_textures{"com_sfx_laser_red", "com_sfx_laser_blue", "com_sfx_laser_green",
                                         "com_sfx_laser_yellow", "com_sfx_laser_orange", "com_sfx_laser_purple",
                                         "com_sfx_meshmuzzleflash", "com_sfx_smoke3"};
    std::set<std::string> model_names{"com_weap_inf_grenadethermal_ord", "com_weap_missile", "com_sfx_muzzleflash",
                                      "com_item_healthrecharge_dst", "com_item_weaponrecharge_dst"};

    for (const OdfClass& odf : library.classes().all()) {
        if (odf.kind == "entc") {
            // What can be destroyed: its damage effects and chunks' trails.
            const OdfClass resolved = library.classes().resolve(odf.type);
            const std::string base = lowercase(resolved.base);
            if (base == "destructablebuilding") {
                for (const auto& [hash, value] : resolved.properties) {
                    if ((hash == odf_hash("DamageEffect") || hash == odf_hash("ChunkTrailEffect")) && !value.empty()) {
                        effect_names.insert(lowercase(value));
                    } else if ((hash == odf_hash("ChunkSmokeEffect") || hash == odf_hash("ChunkTerrainEffect")) &&
                               !value.empty()) {
                        effect_names.insert(lowercase(first_token(value)));
                    }
                }
            }
            // Vehicles' (and turrets'): smoking and burning as they're hurt,
            // a hover vehicle's wake, a flyer's contrail and engines' glow,
            // a walker's footfalls, and the chunks they fly apart into
            // destroyed (trailing smoke, bursting as they land, smoking where
            // they lie).
            if (base == "hover" || base == "walker" || base == "commandwalker" || base == "flyer" ||
                base == "commandflyer" || base == "armedbuilding") {
                for (const auto& [hash, value] : resolved.properties) {
                    if ((hash == odf_hash("DamageEffect") || hash == odf_hash("WakeEffect") ||
                         hash == odf_hash("ContrailEffect") || hash == odf_hash("ChunkTrailEffect") ||
                         hash == odf_hash("StompEffect") || hash == odf_hash("ThrustEffect") ||
                         hash == odf_hash("ChunkSmokeEffect") || hash == odf_hash("ChunkTerrainEffect")) &&
                        !value.empty()) {
                        effect_names.insert(lowercase(first_token(value)));
                    }
                }
            }
            // A soldier class's jetpack flame (the jet trooper's, the dark
            // trooper's, the Fetts'): our jetpacks' (items.cpp gadget_weapon).
            if (const auto jet = resolved.get("JetEffect"); jet && !jet->empty()) {
                effect_names.insert(lowercase(first_token(*jet)));
            }
            continue;
        }
        if (odf.kind != "wpnc" && odf.kind != "ordc" && odf.kind != "expc") {
            continue;
        }
        const OdfClass resolved = library.classes().resolve(odf.type);
        // (A ship's shield struck, ImpactEffectShield; an explosion's debris'
        // smoke, ChunkTrailEffect: bug report 358.)
        for (const char* key : {"TrailEffect", "ImpactEffectSoft", "ImpactEffectTerrain", "ImpactEffectRigid",
                                "ImpactEffectStatic", "ImpactEffectWater", "ImpactEffectShield", "ImpactEffect",
                                "Effect", "WaterEffect", "ChunkTrailEffect"}) {
            if (const auto v = resolved.get(key); v && !v->empty()) {
                effect_names.insert(lowercase(*v));
            }
        }
        if (const auto tex = resolved.get("LaserTexture"); tex && !tex->empty()) {
            laser_textures.insert(lowercase(*tex));
        }
        if (odf.kind == "ordc") {
            if (const auto geom = resolved.get("GeometryName"); geom && !geom->empty()) {
                model_names.insert(lowercase(*geom));
            }
        }
    }

    // Each map's weather, and its precipitation's texture and ground effect.
    std::filesystem::create_directories(out_dir / "weather");
    size_t weathers = 0;
    for (const auto& [map, index] : map_levels) {
        const MapWeather weather = read_map_weather(roots[index]);
        if (!weather.found) {
            continue;
        }
        if (!weather.texture.empty()) {
            laser_textures.insert(weather.texture);
        }
        if (!weather.ground_effect.empty()) {
            effect_names.insert(weather.ground_effect);
        }
        // Its rain shadows after the rest.
        std::string json = weather.json;
        if (const std::string shadows = rain_shadows_json(roots[index]); !shadows.empty()) {
            const size_t end = json.rfind("\n}");
            json.insert(end, std::string(end > 1 ? "," : "") + "\n  " + shadows);
        }
        std::ofstream(out_dir / "weather" / (map + ".json"), std::ios::binary) << json;
        ++weathers;
    }

    std::set<std::string> textures;
    for (const std::string& tex : laser_textures) {
        if (library.texture(tex) != nullptr && export_texture(library, tex, texture_dir / (tex + ".png"))) {
            textures.insert(tex);
        }
    }

    size_t exported_effects = 0;
    for (const std::string& name : effect_names) {
        const auto it = fx_by_hash.find(effect_name_hash(name));
        if (it == fx_by_hash.end()) {
            continue;
        }
        const std::vector<EffectEmitter> emitters = read_effect(*it->second);
        if (emitters.empty()) {
            continue;
        }
        for (const EffectEmitter& e : emitters) {
            if (!e.texture.empty() && !textures.contains(e.texture) && library.texture(e.texture) != nullptr &&
                export_texture(library, e.texture, texture_dir / (e.texture + ".png"))) {
                textures.insert(e.texture);
            }
        }
        std::ofstream out(out_dir / (name + ".json"), std::ios::binary);
        write_effect_json(out, emitters);
        ++exported_effects;
    }

    size_t exported_models = 0;
    for (const std::string& name : model_names) {
        if (library.model(name) == nullptr) {
            continue;
        }
        const ModelExport written = export_model(library, name, model_dir, texture_dir, textures);
        if (written.segments > 0) {
            ++exported_models;
        }
    }

    std::cout << exported_effects << " effects, " << textures.size() << " textures, " << exported_models << " models, "
              << weathers << " maps' weather\n";
    return 0;
}

// Writes Battlefront II's sound effects, voice-overs, and music as WAV files
// plus `sounds.json` from `sound/` banks and streams.
int cmd_export_audio(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path lvl_dir = args[0];
    const std::filesystem::path out_dir = option(args, "-o");
    if (out_dir.empty()) {
        std::cerr << usage;
        return 2;
    }
    std::filesystem::create_directories(out_dir / "sfx");
    std::filesystem::create_directories(out_dir / "vo");
    std::filesystem::create_directories(out_dir / "music");

    SoundLibrary library;
    // core.lvl holds the menus' own sounds (shell_menu_*, shell_select_change,
    // shell_keyboard_*), which the pause menu plays in a battle too.
    if (const auto core = lvl_dir / "core.lvl"; std::filesystem::exists(core)) {
        library.add_file(core);
    }
    const std::filesystem::path sound_dir = lvl_dir / "sound";
    for (const char* priority : {"common.bnk", "global.lvl", "shell.lvl"}) {
        if (const auto p = sound_dir / priority; std::filesystem::exists(p)) {
            library.add_file(p);
        }
    }
    if (std::filesystem::exists(sound_dir)) {
        std::vector<std::filesystem::path> extra;
        for (const auto& entry : std::filesystem::directory_iterator(sound_dir)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".lvl") {
                continue;
            }
            const std::string name = lowercase(entry.path().filename().string());
            if (name == "global.lvl" || name == "shell.lvl") {
                continue;
            }
            extra.push_back(entry.path());
        }
        std::sort(extra.begin(), extra.end());
        for (const auto& p : extra) {
            library.add_file(p);
        }
    }

    // Collect sound names referenced by ODFs in ingame.lvl, every side/*.lvl
    // and the space maps' levels: the turrets (side/tur.lvl) and the space
    // ships' turrets (spa/spa*.lvl) are exported as vehicles too, and their
    // guns were silent while only the four armies' sides were read (bug
    // report 217).
    std::set<std::string> names;
    {
        OdfLibrary odfs;
        std::vector<std::filesystem::path> lvl_files{lvl_dir / "ingame.lvl"};
        for (const char* folder : {"side", "spa"}) {
            const std::filesystem::path dir = lvl_dir / folder;
            if (!std::filesystem::exists(dir)) {
                continue;
            }
            std::vector<std::filesystem::path> found;
            for (const auto& entry : std::filesystem::directory_iterator(dir)) {
                if (entry.is_regular_file() && lowercase(entry.path().extension().string()) == ".lvl") {
                    found.push_back(entry.path());
                }
            }
            std::sort(found.begin(), found.end());
            lvl_files.insert(lvl_files.end(), found.begin(), found.end());
        }
        for (const auto& file : lvl_files) {
            if (std::filesystem::exists(file)) {
                const std::vector<uint8_t> bytes = read_file(file);
                odfs.add(parse_ucfb(bytes));
            }
        }
        for (const OdfClass& odf : odfs.all()) {
            const OdfClass resolved = odfs.resolve(odf.type);
            // (Every value a key has: a flyer's BoostSound lists one for each
            // speed it shifts at, bug report 218.)
            for (const char* key : {"FireSound", "FireEmptySound", "ReloadSound", "OverheatSound", "OverheatStopSound",
                                    "WeaponChangeSound", "ChangeModeSound", "FireLoopSound", "BarrelSound",
                                    "OrdnanceSound", "CollisionOtherSound", "CollisionSound", "SoundProperty",
                                    "PowerupSound",
                                    "HurtSound", "DeathSound", "OpenSound", "CloseSound", "EngineSound", "TurnOnSound",
                                    "TurnOffSound", "SkidSound", "BoostSound", "FootstepSound"}) {
                const uint32_t key_hash = odf_hash(key);
                for (const auto& [hash, v] : resolved.properties) {
                    if (hash != key_hash) {
                        continue;
                    }
                    const std::string tok = lowercase(first_token(v));
                    if (!tok.empty()) {
                        names.insert(tok);
                    }
                }
            }
            for (const auto& [hash, value] : resolved.properties) {
                if (hash == WALKER_STEP_SOUND && !value.empty()) {
                    names.insert(lowercase(first_token(value)));
                }
            }
        }
    }

    // Core gameplay, impacts, doors, pickups, command posts, and UI sounds.
    for (const char* core_name : {
             "imp_weap_ord_exp", "imp_weap_ord_exp_lg", "com_weap_throw", "com_weap_inf_grenade_bounce",
             "com_weap_inf_ammo_empty", "com_weap_powerup_pickup", "com_weap_ammo_pickup", "health_recharge",
             "com_item_gonkrecharge", "com_weap_obj_small_exp", "com_weap_obj_med_exp", "com_weap_obj_large_exp",
             "com_weap_obj_huge_exp", "com_blg_commandpost_capture", "com_blg_commandpost_lost",
             "com_blg_commandpost_charge", "com_blg_commandpost_discharge", "com_blg_commandpost_dispute",
             "door_open", "door_close", "big_door_open", "big_door_close", "blast_door_open", "blast_door_close",
             "shell_select_unit", "shell_menu_enter", "shell_menu_exit", "shell_select_change", "shell_menu_accept",
             "shell_menu_cancel", "shell_menu_error", "shell_keyboard_key", "shell_keyboard_backspace",
             "droid_death"}) {
        names.insert(core_name);
    }
    // Lightsabers (docs/JEDI.md, J3): the hum, on and off, hit, deflect and
    // block (com_weap_inf_lightsaber's), and the swings the combos' states
    // sound (Sound("saber_swing") ...).
    for (const char* saber_name : {"com_inf_saber_ambient", "com_inf_saber_on", "com_inf_saber_off",
                                   "imp_weap_lightsabre_hit", "imp_weap_lightsabre_deflect", "imp_weap_lightsabre_block",
                                   "saber_swing", "saber_attack_three", "saber_double", "saber_triple", "saber_throw",
                                   "saber_twirl"}) {
        names.insert(saber_name);
    }

    // Faction VO & soldier chatter.
    for (const char* side : {"all", "imp", "rep", "cis"}) {
        for (const char* suffix : {"_off_com_report_captured_commandpost", "_off_com_report_lost_commandpost",
                                   "_off_com_report_us_overwhelmed", "_off_com_report_enemy_losing",
                                   "_off_victory_im", "_off_defeat_im", "_inf_com_chatter_wound",
                                   "_inf_com_chatter_death"}) {
            names.insert(std::string(side) + suffix);
        }
    }

    // Per-planet/faction music cues ("spa": the space maps', as their mission
    // scripts' SetAmbientMusic name them), and the menus' own music: the
    // title screen's (ScriptCB_SetShellMusic) and Galactic Conquest's. The
    // game's music player and jukebox play them (game/audio/music_catalog.gd).
    for (const char* side : {"all", "imp", "rep", "cis"}) {
        for (const char* planet : {"cor", "dag", "dea", "end", "fel", "geo", "hot", "kam", "kas", "mus", "myg",
                                   "nab", "pol", "tan", "tat", "uta", "yav", "spa"}) {
            for (const char* cue : {"start", "middle", "end", "victory", "defeat"}) {
                names.insert(std::string(side) + "_" + planet + "_amb_" + cue);
            }
        }
    }
    for (const char* menu_music : {"shell_soundtrack", "metagame_menu_music"}) {
        names.insert(menu_music);
    }

    struct ExportedClip {
        std::string rel_path;
        std::string category;
        float weight = 1.0f;
    };
    std::map<std::tuple<std::string, uint32_t, uint32_t>, std::string> written_clips;
    size_t sfx_count = 0, vo_count = 0, music_count = 0;
    uint64_t total_bytes = 0;

    auto ensure_clip = [&](const SoundClipRef& clip) -> std::string {
        const std::string cat = clip.stream_hash == 0 ? "sfx" : (clip.channels > 1 ? "music" : "vo");
        const auto key = std::make_tuple(cat, clip.stream_hash, clip.sample_hash);
        if (const auto it = written_clips.find(key); it != written_clips.end()) {
            return it->second;
        }
        const std::string file_name = std::format("{:08x}.wav", clip.sample_hash);
        const std::string rel = cat + "/" + file_name;
        const std::filesystem::path dst = out_dir / cat / file_name;
        const std::vector<int16_t> pcm = decode_clip(clip);
        write_wav(dst, pcm, clip.sample_rate, clip.channels);
        total_bytes += std::filesystem::file_size(dst);
        if (cat == "sfx") ++sfx_count;
        else if (cat == "vo") ++vo_count;
        else ++music_count;
        written_clips.emplace(key, rel);
        return rel;
    };

    auto collect_clips = [&](const SoundProp& prop) -> std::pair<std::string, std::vector<ExportedClip>> {
        std::vector<ExportedClip> out;
        std::string cat = prop.kind == SoundProp::Kind::sample ? "sfx" : "vo";
        for (const auto& [hash, weight] : prop.entries) {
            const SoundClipRef* clip = prop.kind == SoundProp::Kind::sample
                                           ? library.find_sample(hash)
                                           : library.find_segment(prop.stream_hash, hash);
            if (!clip) {
                continue;
            }
            const std::string rel = ensure_clip(*clip);
            cat = clip->stream_hash == 0 ? "sfx" : (clip->channels > 1 ? "music" : "vo");
            out.push_back({rel, cat, weight});
        }
        return {cat, out};
    };

    std::ofstream json(out_dir / "sounds.json", std::ios::binary);
    json << "{\n  \"sounds\": {\n";
    size_t resolved_count = 0;
    // The names nothing was written for (a name each iteration checks for the
    // one before it, as every way out of one is a continue).
    std::vector<std::string> unresolved;
    const std::string* previous = nullptr;
    size_t count_before = 0;
    for (const std::string& name : names) {
        if (previous && resolved_count == count_before) {
            unresolved.push_back(*previous);
        }
        previous = &name;
        count_before = resolved_count;
        // An engine: its SoundLayered's loops, each with the graphs that set
        // its pitch and gain from the vehicle's state.
        if (const SoundParameterized* engine = library.find_parameterized(sound_name_hash(name))) {
            const auto layered = library.resolve(engine->layered_hash);
            if (!layered) {
                continue;
            }
            static const std::map<uint32_t, std::string> parameters = {
                {sound_name_hash("Speed"), "speed"},
                {sound_name_hash("Acceleration"), "acceleration"},
                {sound_name_hash("TurnOnTime"), "turn_on_time"},
                {sound_name_hash("TurnOffTime"), "turn_off_time"},
                {sound_name_hash("Health"), "health"},
            };
            static const uint32_t H_Pitch = sound_name_hash("Pitch");
            static const uint32_t H_Gain = sound_name_hash("Gain");
            std::string body;
            size_t written = 0;
            for (const SoundProp::Layer& layer : layered->layers) {
                const auto child = library.resolve(layer.prop_hash);
                if (!child) {
                    continue;
                }
                auto [_, clips] = collect_clips(*child);
                if (clips.empty()) {
                    continue;
                }
                std::string controls;
                for (const SoundParameterized::Layer& p : engine->layers) {
                    if (p.name_hash != layer.name_hash) continue;
                    for (const SoundParameterized::Control& c : p.controls) {
                        const auto param = parameters.find(c.parameter);
                        const auto* points = library.find_graph(c.graph);
                        if (param == parameters.end() || !points || (c.target != H_Pitch && c.target != H_Gain)) {
                            continue;
                        }
                        controls += std::format("{}{{\"parameter\": \"{}\", \"target\": \"{}\", \"points\": [",
                                                controls.empty() ? "" : ", ", param->second,
                                                c.target == H_Pitch ? "pitch" : "gain");
                        for (size_t k = 0; k < points->size(); ++k) {
                            controls += std::format("{}[{:g}, {:g}]", k ? ", " : "", (*points)[k].first,
                                                    (*points)[k].second);
                        }
                        controls += "]}";
                    }
                }
                body += std::format("{}{{\"gain\": {:g}, \"pitch\": {:g}, \"min_distance\": {:g}, "
                                    "\"max_distance\": {:g}, \"clips\": [",
                                    written++ ? ", " : "", child->gain, child->pitch, child->min_distance,
                                    child->max_distance);
                for (size_t c = 0; c < clips.size(); ++c) {
                    body += std::format("{}{{\"file\": {}, \"weight\": {:g}}}", c ? ", " : "",
                                        json_string(clips[c].rel_path), clips[c].weight);
                }
                body += "], \"controls\": [" + controls + "]}";
            }
            if (written > 0) {
                json << (resolved_count++ ? ",\n" : "") << "    " << json_string(name)
                     << ": {\"kind\": \"engine\", \"layers\": [" << body << "]}";
            }
            continue;
        }
        const auto prop_opt = library.resolve(sound_name_hash(name));
        if (!prop_opt) {
            continue;
        }
        const SoundProp& prop = *prop_opt;
        if (prop.kind == SoundProp::Kind::layered) {
            struct ResolvedLayer {
                float delay = 0.0f;
                SoundProp child;
                std::vector<ExportedClip> clips;
            };
            std::vector<ResolvedLayer> layers;
            for (const auto& layer : prop.layers) {
                const auto child_opt = library.resolve(layer.prop_hash);
                if (!child_opt) {
                    continue;
                }
                auto [_, clips] = collect_clips(*child_opt);
                if (!clips.empty()) {
                    layers.push_back({layer.delay, *child_opt, std::move(clips)});
                }
            }
            if (layers.empty()) {
                continue;
            }
            json << (resolved_count++ ? ",\n" : "") << "    " << json_string(name) << ": {\"kind\": \"layered\", \"layers\": [";
            for (size_t i = 0; i < layers.size(); ++i) {
                const auto& l = layers[i];
                json << (i ? ", " : "")
                     << std::format("{{\"delay\": {:g}, \"gain\": {:g}, \"pitch\": {:g}, \"min_distance\": {:g}, "
                                    "\"max_distance\": {:g}, \"mode_3d\": {}, \"clips\": [",
                                    l.delay, l.child.gain, l.child.pitch, l.child.min_distance, l.child.max_distance,
                                    l.child.mode_3d ? "true" : "false");
                for (size_t c = 0; c < l.clips.size(); ++c) {
                    json << (c ? ", " : "")
                         << std::format("{{\"file\": {}, \"weight\": {:g}}}", json_string(l.clips[c].rel_path),
                                        l.clips[c].weight);
                }
                json << "]}";
            }
            json << "]}";
            continue;
        }

        auto [cat, clips] = collect_clips(prop);
        if (clips.empty()) {
            continue;
        }
        json << (resolved_count++ ? ",\n" : "") << "    " << json_string(name)
             << std::format(": {{\"kind\": {}, \"gain\": {:g}, \"gain_dev\": {:g}, \"pitch\": {:g}, \"pitch_dev\": {:g}, "
                            "\"min_distance\": {:g}, \"max_distance\": {:g}, \"rolloff\": {:g}, "
                            "\"play_probability\": {:g}, \"looping\": {}, \"mode_3d\": {}, \"clips\": [",
                            json_string(cat), prop.gain, prop.gain_dev, prop.pitch, prop.pitch_dev, prop.min_distance,
                            prop.max_distance, prop.rolloff, prop.play_probability, prop.looping ? "true" : "false",
                            prop.mode_3d ? "true" : "false");
        for (size_t c = 0; c < clips.size(); ++c) {
            json << (c ? ", " : "")
                 << std::format("{{\"file\": {}, \"weight\": {:g}}}", json_string(clips[c].rel_path), clips[c].weight);
        }
        json << "]}";
    }
    json << "\n  }\n}\n";
    if (previous && resolved_count == count_before) {
        unresolved.push_back(*previous);
    }

    std::cout << std::format("{} sounds ({} sfx, {} vo, {} music, {:.1f} MB)\n", resolved_count, sfx_count, vo_count,
                             music_count, double(total_bytes) / (1024.0 * 1024.0));
    if (!unresolved.empty()) {
        std::cout << unresolved.size() << " named sounds have none in the banks:";
        for (const std::string& name : unresolved) {
            std::cout << " " << name;
        }
        std::cout << "\n";
    }
    return 0;
}

int cmd_check(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& item : std::filesystem::recursive_directory_iterator(args[0])) {
        if (item.is_regular_file() && item.path().extension() == ".lvl") {
            files.push_back(item.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::map<std::string, uint64_t> content_tags;  // chunks directly inside lvl_ sublevels or the root
    std::vector<std::string> failures;
    uint64_t total_bytes = 0;
    for (const auto& path : files) {
        try {
            const std::vector<uint8_t> bytes = read_file(path);
            total_bytes += bytes.size();
            const UcfbNode root = parse_ucfb(bytes);
            visit_ucfb(root, [&](const UcfbNode& node, int depth) {
                if (depth == 0 || node.tag == "lvl_") {
                    for (const UcfbNode& child : node.children) {
                        if (child.tag != "lvl_") {
                            content_tags[child.tag] += 1;
                        }
                    }
                }
            });
        } catch (const std::exception& e) {
            failures.push_back(std::filesystem::relative(path, args[0]).string() + ": " + e.what());
        }
    }

    std::vector<std::pair<std::string, uint64_t>> rows(content_tags.begin(), content_tags.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::cout << std::format("{} .lvl files, {:.1f} MB, {} failed\n\nContent chunks:\n", files.size(),
                             double(total_bytes) / (1024.0 * 1024.0), failures.size());
    for (const auto& [tag, count] : rows) {
        std::cout << std::format("  {}  {:>7}\n", tag, count);
    }
    for (const std::string& failure : failures) {
        std::cout << "  FAILED " << failure << "\n";
    }
    return failures.empty() ? 0 : 1;
}

int cmd_export_character(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path dir = args[0];
    const std::filesystem::path out_dir = option(args, "-o");
    if (out_dir.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path explicit_lvl = dir / (args[1] + ".lvl");
    const std::filesystem::path side_lvl =
        std::filesystem::exists(explicit_lvl) ? explicit_lvl : dir / "side" / (args[1] + ".lvl");
    AssetLibrary library;
    for (const std::filesystem::path& path : {side_lvl, dir / "ingame.lvl"}) {
        if (std::filesystem::exists(path)) {
            library.add(read_file(path));
        }
    }

    const std::string target = lowercase(args[2]);
    std::string model_name = target;
    std::string anim_prefix = "human";
    std::string override_texture;  // a class's recolor of its model (OverrideTexture)
    bool walker_body = false;      // a walkerdroid (the droideka): its own skeleton and clips
    if (library.classes().find(target) != nullptr) {
        try {
            const OdfClass cls = library.classes().resolve(target);
            if (const auto g = cls.get("GeometryName")) model_name = lowercase(*g);
            if (const auto a = cls.get("AnimationName")) anim_prefix = lowercase(*a);
            if (const auto t = cls.get("OverrideTexture")) override_texture = lowercase(*t);
            walker_body = lowercase(cls.base) == "walkerdroid";
        } catch (...) {
        }
    }
    if (library.model(model_name) == nullptr) {
        throw std::runtime_error(model_name + " model not found in " + side_lvl.string());
    }
    if (model_name.find("bdroid") != std::string::npos && model_name.find("sbdroid") == std::string::npos) {
        anim_prefix = "bdroid";
    } else if (model_name.find("sbdroid") != std::string::npos) {
        anim_prefix = "sbdroid";
    } else if (model_name.find("magnaguard") != std::string::npos) {
        anim_prefix = "magnaguard";
    }

    struct LoadedBank {
        std::string prefix;
        bool native = false;
        std::vector<Animation> anims;
    };
    std::vector<LoadedBank> banks;
    const auto load_bank = [&](const std::string& bank_name, const std::string& prefix, bool native) {
        if (const UcfbNode* zaa = library.animation_bank(bank_name)) {
            if (const UcfbNode* bin = zaa->child("BIN_")) {
                banks.push_back({prefix, native, parse_animation_bank(bin->data)});
            }
        }
    };
    if (anim_prefix != "human") {
        load_bank(anim_prefix, anim_prefix, true);
        if (anim_prefix == "magnaguard") {
            load_bank("bdroid", "bdroid", false);
        }
    }
    for (const char* hb : {"human_0", "human_1", "human_2", "human_3", "human_4"}) {
        load_bank(hb, "human", anim_prefix == "human");
    }

    // A body of its own skeleton, which the human clips don't fit: General
    // Grievous (his class's SkeletonName "grevious": no neck, one spine bone,
    // four arms). Played as they are, the human clips put his head where a
    // human's neck puts its head, 0.5 m down in his chest. He gets his own
    // bank's clips where it has them (its stands, runs, walks, crouches,
    // jumps, falls, landings, dive and flinch: <skeleton>_sabre_<posture>_*),
    // his front arms holding the gun as the human clip holds it; the rest
    // (shots, reloads, deaths, riding, the saber banks) are the human clips
    // retargeted onto his bones (retarget::retarget_body), his back arms as
    // his idle holds them. His front arms, shoulders and spine are named as a
    // human's (rArm, rClav, spine1) and he's given a hold point (hold_r), so
    // the game aims, holds and fires with them as with anyone's.
    std::string own_skeleton;  // its bank's name ("grevious"), else ""
    std::vector<Animation> own_anims;
    std::string skeleton_name;  // its class's SkeletonName ("yoda"), else ""
    if (anim_prefix == "human" && !walker_body) {
        std::optional<OdfClass> cls;
        if (library.classes().find(target) != nullptr) {
            cls = library.classes().resolve(target);
        } else {
            for (const OdfClass& c : library.classes().all()) {
                const auto g = c.get("GeometryName");
                if (c.kind == "entc" && g && lowercase(*g) == model_name) {
                    cls = library.classes().resolve(c.type);
                    break;
                }
            }
        }
        if (cls) {
            if (const auto s = cls->get("SkeletonName")) {
                skeleton_name = lowercase(s->substr(0, s->find(' ')));
            }
        }
        const AnimationSkeleton body = model_animation_skeleton(library, model_name);
        if (!skeleton_name.empty() && skeleton_name != "human" && body.find(name_hash("bone_neck")) < 0) {
            if (const UcfbNode* zaa = library.animation_bank(skeleton_name)) {
                if (const UcfbNode* bin = zaa->child("BIN_")) {
                    own_skeleton = skeleton_name;
                    own_anims = parse_animation_bank(bin->data);
                }
            }
        }
    }

    static const std::vector<std::string> required_clips = {
        "human_rifle_stand_idle_emote_full",
        "human_rifle_stand_runforward",
        "human_rifle_stand_runbackward",
        "human_rifle_stand_shoot_full",
        "human_rifle_stand_reload_full",
        "human_rifle_stand_shoot_secondary_full",
        "human_rifle_stand_hitfront",
        "human_rifle_stand_death_forward",
        "human_rifle_stand_death_backward",
        "human_rifle_crouch_idle_emote_full",
        "human_rifle_crouch_walkforward",
        "human_rifle_crouch_walkbackward",
        "human_rifle_crouch_shoot_full",
        "human_rifle_crouch_reload_full",
        "human_rifle_diveforward",
        "human_rifle_jump",
        "human_rifle_fall",
        "human_rifle_landsoft",
        "human_pistol_stand_runforward",
        "human_pistol_stand_shoot",
        "human_pistol_stand_reload",
        "human_pistol_crouch_walkforward",
        "human_pistol_crouch_shoot",
        "human_pistol_crouch_reload",
        "human_bazooka_stand_idle_emote",
        "human_bazooka_stand_runforward",
        "human_bazooka_stand_runbackward",
        "human_bazooka_stand_shoot_full",
        "human_bazooka_stand_reload_full",
        "human_bazooka_crouch_idle_emote",
        "human_bazooka_crouch_walkforward",
        "human_bazooka_crouch_walkbackward",
        "human_bazooka_crouch_shoot",
        "human_bazooka_crouch_reload",
        // Riders' (human_4, as export-species has them): without them a clone
        // or droid on a speeder bike or at a turret stood upright beside it.
        "human_speederbike_9pose",
        "human_barc_9pose",
        "human_stap_ride",
        "human_speederbike_sit",
        "human_minigun_9pose",
        "human_dishcannon_9pose",
        "human_drive",
        "human_drivesnowspeeder",
        "human_ride",
    };

    // A bank's clip for one of the suffixes, or nullptr.
    const auto bank_clip = [](const LoadedBank& bank, const std::vector<std::string>& suffixes) -> const Animation* {
        for (const std::string& sv : suffixes) {
            const uint32_t h = name_hash(bank.prefix + "_" + sv);
            for (const Animation& anim : bank.anims) {
                if (anim.name_hash == h) {
                    return &anim;
                }
            }
        }
        return nullptr;
    };
    // `from`'s track stretched to `frames` frames (one cycle onto one cycle).
    const auto resampled = [](const AnimationTrack& from, uint32_t from_frames, uint32_t frames) {
        AnimationTrack out{from.bone_hash, {}, {}};
        if (from.rotations.empty() || from_frames == 0) {
            return out;
        }
        for (uint32_t f = 0; f < frames; ++f) {
            const float at = frames < 2 ? 0.0f : float(f) * float(from_frames - 1) / float(frames - 1);
            const uint32_t a = std::min(uint32_t(at), from_frames - 1);
            const uint32_t b = std::min(a + 1, from_frames - 1);
            const float s = at - float(a);
            const Quat& p = from.rotations[a];
            Quat q = from.rotations[b];
            if (p.w * q.w + p.x * q.x + p.y * q.y + p.z * q.z < 0) {
                q = {-q.w, -q.x, -q.y, -q.z};
            }
            Quat r{p.w + (q.w - p.w) * s, p.x + (q.x - p.x) * s, p.y + (q.y - p.y) * s, p.z + (q.z - p.z) * s};
            const float len = std::sqrt(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z);
            out.rotations.push_back(len > 0 ? Quat{r.w / len, r.x / len, r.y / len, r.z / len} : p);
        }
        return out;
    };
    // The names a clip may go by in a bank, after its prefix.
    const auto variants_of = [](const std::string& target_clip) {
        const std::string suffix = target_clip.rfind("human_", 0) == 0 ? target_clip.substr(6) : target_clip;
        std::vector<std::string> suffix_variants = {suffix};
        if (suffix.size() > 5 && suffix.compare(suffix.size() - 5, 5, "_full") == 0) {
            suffix_variants.push_back(suffix.substr(0, suffix.size() - 5));
        }
        if (suffix == "rifle_stand_idle_emote_full") {
            suffix_variants.push_back("rifle_stand_idle_emote");
            suffix_variants.push_back("rifle_stand_idle");
        }
        return suffix_variants;
    };
    // The human bank's own clip (whatever bank the body plays first), or nullptr.
    const auto human_clip = [&](const std::string& target_clip) -> const Animation* {
        for (const LoadedBank& bank : banks) {
            if (bank.prefix != "human") continue;
            if (const Animation* anim = bank_clip(bank, variants_of(target_clip))) return anim;
        }
        return nullptr;
    };
    const auto find_clip = [&](const std::string& target_clip) -> std::optional<ModelClip> {
        const std::vector<std::string> suffix_variants = variants_of(target_clip);
        for (size_t i = 0; i < banks.size(); ++i) {
            const Animation* anim = bank_clip(banks[i], suffix_variants);
            if (anim == nullptr) {
                continue;
            }
            Animation copy = *anim;
            if (!banks[i].native && anim_prefix != "human") {
                for (AnimationTrack& t : copy.tracks) {
                    t.translations.clear();
                }
            }
            // A droid's clip moves only the bones it changes (its runs and
            // idles have no legs); the game takes the rest from the banks
            // after it (bdroid, then human), as theirs: without them a droid
            // hopped along on its hips' bob, its legs still.
            for (size_t j = i + 1; j < banks.size() && anim_prefix != "human"; ++j) {
                const Animation* below = bank_clip(banks[j], suffix_variants);
                if (below == nullptr) {
                    continue;
                }
                for (const AnimationTrack& track : below->tracks) {
                    if (copy.track(track.bone_hash) == nullptr) {
                        copy.tracks.push_back(resampled(track, below->frame_count, copy.frame_count));
                    }
                }
            }
            return ModelClip{target_clip, std::move(copy)};
        }
        return std::nullopt;
    };

    std::vector<ModelClip> clips;
    // --saber-banks: Battlefront II's saber banks whole (human_sabre,
    // human_doublesabre and Vader's), as export-species' --bf2-sabre gives
    // a species, in place of every other clip: the melee combos' clips for
    // Battlefront's own bodies (characters/bf2_melee: game/rendering/
    // emote_clips.gd lays them on any bodysuit's skeleton, bone by bone, as
    // Battlefront plays a bank on any soldier). Rotations only, but the
    // hips' (bone_root): another body's bones keep their own lengths. Vader's
    // hips go where this body's stand (his skeleton is taller).
    const bool saber_only = std::find(args.begin(), args.end(), "--saber-banks") != args.end();
    // Each saber bank's clips the combos play (and the soldier postures), with
    // the bank's skeleton: fn(name, clip, skeleton).
    const auto for_each_saber_clip = [&](const auto& fn) {
        std::vector<std::vector<uint8_t>> keep;
        std::set<std::string> combo_clip_names;
        for (const SideCombo& combo : all_side_combos(dir, keep)) {
            const std::set<std::string> c = combo_clips(combo.tree);
            combo_clip_names.insert(c.begin(), c.end());
        }
        for (const auto& [side, bank] : {std::pair{"all", "human_sabre"}, std::pair{"jed", "human_doublesabre"},
                                         std::pair{"imp", "vader"}}) {
            const std::vector<uint8_t> bytes = read_file(dir / "side" / (std::string(side) + ".lvl"));
            const UcfbNode root = parse_ucfb(bytes);
            const AnimationSkeleton bank_skeleton = parse_animation_skeleton(bank_payload(root, "zaf_", bank));
            std::map<uint32_t, std::string> names;
            for (const std::string& name : saber_clip_candidates(bank, combo_clip_names)) {
                names.emplace(name_hash(name), name);
            }
            size_t count = 0;
            for (Animation& a : parse_animation_bank(bank_payload(root, "zaa_", bank))) {
                const auto it = names.find(a.name_hash);
                if (it == names.end()) continue;
                fn(it->second, std::move(a), bank_skeleton);
                ++count;
            }
            std::cerr << std::format("saber bank {}: {} clips\n", bank, count);
        }
    };
    if (saber_only) {
        const AnimationSkeleton body = model_animation_skeleton(library, model_name);
        const auto root_rest = [](const AnimationSkeleton& sk) -> std::optional<Vec3> {
            const int i = sk.find(name_hash("bone_root"));
            if (i < 0) return std::nullopt;
            return sk.joints[size_t(i)].translation;
        };
        const std::optional<Vec3> body_root = root_rest(body);
        for_each_saber_clip([&](const std::string& name, Animation a, const AnimationSkeleton& bank_skeleton) {
            const std::optional<Vec3> bank_root = root_rest(bank_skeleton);
            for (AnimationTrack& t : a.tracks) {
                if (t.bone_hash != name_hash("bone_root")) {
                    t.translations.clear();
                } else if (body_root && bank_root) {
                    for (Vec3& v : t.translations) {
                        v = Vec3{v.x - bank_root->x + body_root->x, v.y - bank_root->y + body_root->y,
                                 v.z - bank_root->z + body_root->z};
                    }
                }
            }
            clips.push_back(ModelClip{name, std::move(a)});
        });
    }

    // Its own skeleton's clips (own_skeleton, above): the body with a hold
    // point under its right front hand, and how a clip of the human's (or a
    // saber bank's) is made for it.
    AnimationSkeleton own_body;
    std::vector<ModelBone> own_bones;  // added to the model's skeleton: the hold point
    // A hold point (hp_weapons) for a model without one, on its bone `hold`
    // names as its parent, into own_bones.
    const auto add_hold_point = [&](const AnimationJoint& hold) {
        const Skeleton model_skeleton = library.read_skeleton_of(model_name);
        for (const ModelBone& b : model_skeleton.bones) {
            if (name_hash(b.name) == hold.parent_hash) {
                ModelBone point{.name = "hp_weapons", .parent = b.name};
                const Vec3 axes[3] = {rotate(hold.rotation, Vec3{1, 0, 0}), rotate(hold.rotation, Vec3{0, 1, 0}),
                                      rotate(hold.rotation, Vec3{0, 0, 1})};
                for (int c = 0; c < 3; ++c) {
                    point.rotation[size_t(c * 3 + 0)] = axes[c].x;
                    point.rotation[size_t(c * 3 + 1)] = axes[c].y;
                    point.rotation[size_t(c * 3 + 2)] = axes[c].z;
                }
                point.position = {hold.translation.x, hold.translation.y, hold.translation.z};
                own_bones.push_back(point);
            }
        }
    };
    const std::vector<retarget::BodyMapping> own_mapping = retarget::grievous_mapping();
    std::set<uint32_t> own_arms;  // what holds the gun: shoulders, front arms, hands, hold point
    std::optional<AnimationSkeleton> human_skeleton;
    const Animation* own_idle = nullptr;
    // Its own bank's clip for a posture (<skeleton>_sabre_<rest>[_full]), or nullptr.
    const auto own_clip = [&](const std::string& rest) -> const Animation* {
        for (const std::string& n : {own_skeleton + "_sabre_" + rest, own_skeleton + "_sabre_" + rest + "_full"}) {
            for (const Animation& a : own_anims) {
                if (a.name_hash == name_hash(n)) return &a;
            }
        }
        return nullptr;
    };
    if (!own_skeleton.empty()) {
        const std::vector<uint8_t> ingame = read_file(dir / "ingame.lvl");
        human_skeleton = parse_animation_skeleton(bank_payload(parse_ucfb(ingame), "zaf_", "human_0"));
        own_body = model_animation_skeleton(library, model_name);
        const AnimationJoint hold = retarget::weapon_point(own_body, *human_skeleton, own_mapping);
        own_body.joints.push_back(hold);
        add_hold_point(hold);
        for (const retarget::BodyMapping& m : own_mapping) {
            for (const char* part : {"clavicle", "upperarm", "forearm", "hand"}) {
                if (m.source.find(part) != std::string::npos) own_arms.insert(name_hash(m.target));
            }
        }
        own_arms.insert(name_hash("hp_weapons"));
        own_idle = own_clip("stand_idle_emote");
        std::cerr << std::format("{}: its own skeleton's bank {} ({} clips)\n", model_name, own_skeleton,
                                 own_anims.size());
    }
    // A clip of `source`'s skeleton (the human's, a saber bank's) for it: its
    // own bank's clip of that posture, the front arms as `clip` holds the gun,
    // where it has one and the posture is one of moving or standing (a
    // swing's own timing differs from the combos'); else `clip` retargeted.
    static const std::set<std::string> own_postures = {
        "stand_idle_emote", "stand_runforward", "stand_runbackward", "stand_walkforward", "stand_walkbackward",
        "crouch_idle_emote", "crouch_walkforward", "crouch_walkbackward", "diveforward", "jump", "fall",
        "landsoft", "landhard", "sprint", "stand_hitfront", "stand_turnleft", "stand_turnright"};
    const auto for_own_body = [&](const std::string& name, const Animation& clip,
                                  const AnimationSkeleton& source) -> Animation {
        // The posture: the name after its bank and weapon set ("human_rifle_").
        std::string rest = name.substr(std::min(name.size(), name.find('_', name.find('_') + 1) + 1));
        if (rest.size() > 5 && rest.ends_with("_full")) rest.resize(rest.size() - 5);
        Animation made;
        if (const Animation* own = own_postures.contains(rest) ? own_clip(rest) : nullptr) {
            const Animation arms = retarget::retarget_body(own_body, source, clip, own_mapping, own->frame_count, own_idle);
            made = retarget::overlay_bones(own_body, *own, arms, own_arms);
        } else {
            made = retarget::retarget_body(own_body, source, clip, own_mapping, 0, own_idle);
        }
        made.name_hash = name_hash(name);
        return made;
    };
    if (walker_body && !saber_only) {
        // A walker body (the droideka: a walkerdroid, its own legs and
        // skeleton): its own bank's clips, which Battlefront names bare
        // ("roll", not "cis_walk_droideka_roll"), as <body>_<name> (a clip
        // whose name isn't known, by its hash). No soldier's clips: none fit.
        static const std::vector<std::string> walker_clip_names = {
            "idle", "roll", "fold", "unfold", "turnl", "turnr", "walkforward", "walkbackward", "walkleft",
            "walkright", "death", "hit", "shoot", "fire", "stand", "fall", "land", "jump"};
        const std::string body = model_name.substr(model_name.rfind('_') + 1);
        for (const LoadedBank& bank : banks) {
            if (!bank.native) continue;
            for (const Animation& anim : bank.anims) {
                std::string name = std::format("{}_{:08x}", body, anim.name_hash);
                for (const std::string& n : walker_clip_names) {
                    if (name_hash(n) == anim.name_hash) name = body + "_" + n;
                }
                clips.push_back(ModelClip{name, anim});
            }
        }
    }
    // Every other body (but a walker's) keeps its own proportions: the
    // clips' turns on its bones at their own lengths, the hips moved as far
    // as its legs fold (fit_clip_to_body). As written, the clips carried the
    // human's bone lengths, and each body was stretched or squashed to a
    // human's: Yoda ran on human legs, an Ewok's feet hung under its ankles,
    // a Wookiee's arms were a human's long. A body without a hold point of
    // its own (Yoda) takes its skeleton's (his class's SkeletonName's: his
    // saber hand's), else the human's, its hand that much smaller.
    std::optional<AnimationSkeleton> fit_body, fit_source;
    static const std::set<std::string> rider_clips = {
        "human_speederbike_9pose", "human_barc_9pose", "human_stap_ride", "human_speederbike_sit", "human_minigun_9pose",
        "human_dishcannon_9pose", "human_drive", "human_drivesnowspeeder", "human_ride"};
    if (own_skeleton.empty() && !walker_body && !saber_only) {
        const std::vector<uint8_t> ingame = read_file(dir / "ingame.lvl");
        fit_source = parse_animation_skeleton(bank_payload(parse_ucfb(ingame), "zaf_", "human_0"));
        fit_body = model_animation_skeleton(library, model_name);
        const int hand = fit_body->find(name_hash("bone_r_hand"));
        if (fit_body->find(name_hash("hp_weapons")) < 0 && hand >= 0) {
            std::optional<AnimationJoint> hold;
            if (!skeleton_name.empty() && skeleton_name != "human") {
                try {
                    const std::vector<uint8_t> side_bytes = read_file(side_lvl);
                    const AnimationSkeleton own = parse_animation_skeleton(
                        bank_payload(parse_ucfb(side_bytes), "zaf_", skeleton_name));
                    if (const int h = own.find(name_hash("hp_weapons"));
                        h >= 0 && own.joints[size_t(h)].parent_hash == name_hash("bone_r_hand")) {
                        hold = own.joints[size_t(h)];
                    }
                } catch (const std::exception&) {
                }
            }
            if (!hold) {
                const int h = fit_source->find(name_hash("hp_weapons"));
                const int sh = fit_source->find(name_hash("bone_r_hand"));
                if (h >= 0) {
                    hold = fit_source->joints[size_t(h)];
                    if (sh >= 0 && length(fit_source->joints[size_t(sh)].translation) > 0) {
                        hold->translation = hold->translation * (length(fit_body->joints[size_t(hand)].translation) /
                                                                 length(fit_source->joints[size_t(sh)].translation));
                    }
                }
            }
            if (hold) {
                fit_body->joints.push_back(*hold);
                add_hold_point(*hold);
            }
        }
    }
    for (const std::string& name : walker_body || saber_only ? std::vector<std::string>{} : required_clips) {
        if (auto clip = find_clip(name)) {
            if (!own_skeleton.empty()) {
                clip->animation = for_own_body(name, clip->animation, *human_skeleton);
            } else if (fit_body) {
                // (Feet planted by its own hips' motion, or where it has none
                // (a droid's crouch and landing, the Magnaguard's stand: their
                // hips stayed at standing height, the feet up to 0.5 m off the
                // floor) by the human clip's, but in the air or dying (its own
                // jump, dive or death throws its legs where the human's
                // don't). A rider's hips stay where the pose has them, on its
                // seat, whatever its size.)
                const Animation* plant = nullptr;
                if (!rider_clips.contains(name)) {
                    const AnimationTrack* hips = clip->animation.track(name_hash("bone_root"));
                    bool airborne = false;
                    for (const char* w : {"death", "jump", "fall", "dive"}) {
                        airborne = airborne || name.find(w) != std::string::npos;
                    }
                    plant = hips != nullptr && !hips->translations.empty() ? &clip->animation
                            : airborne                                       ? nullptr
                                                                             : human_clip(name);
                }
                Animation fitted = fit_clip_to_body(*fit_body, *fit_source, clip->animation, plant);
                if (rider_clips.contains(name)) {
                    for (AnimationTrack& t : fitted.tracks) {
                        if (t.bone_hash == name_hash("bone_root")) {
                            t.translations = clip->animation.track(t.bone_hash)->translations;
                        }
                    }
                }
                clip->animation = std::move(fitted);
            }
            clips.push_back(std::move(*clip));
        }
    }

    // --swg: Galaxies' own clips, as every species has them (dancing, music,
    // swimming, empty-handed, melee: swg::galaxies_body_clips; with
    // --clips-from an ini's Animation lines, what actions play: surveying,
    // crafting, healing), retargeted from Galaxies' human skeleton onto this
    // body's own: a player in a bodysuit dances, plays and works as anyone
    // does (game/rendering/soldier.gd plays them by name). A body the
    // General Grievous takes them on his own mapping (his front arms; his back
    // arms as his idle holds them).
    size_t galaxies_clips = 0;
    if (const std::string swg_dir = option(args, "--swg"); !swg_dir.empty() && !walker_body && !saber_only) {
        std::vector<std::string> wanted = swg::galaxies_body_clips();
        if (const std::string clips_from = option(args, "--clips-from"); !clips_from.empty()) {
            swg::add_clips_from_ini(wanted, clips_from);
        }
        swg::TreLibrary tre(swg_dir);
        const swg::Skeleton human = swg::load_appearance_skeleton(tre, "appearance/hum_m.sat");
        const AnimationSkeleton body = !own_skeleton.empty() ? own_body
                                       : fit_body           ? *fit_body
                                                            : model_animation_skeleton(library, model_name);
        const std::vector<retarget::BoneMapping> mapping =
            own_skeleton.empty() ? retarget::humanoid_mapping() : retarget::grievous_galaxies_mapping();
        std::vector<ModelClip> galaxies;
        try {
            for (const std::string& stem : wanted) {
                const std::string ans = "appearance/animation/" + stem + ".ans";
                if (!tre.contains(ans)) {
                    continue;
                }
                const swg::AnimationClip clip =
                    swg::sample_animation(swg::parse_keyframe_animation(tre.read(ans)), human, stem);
                galaxies.push_back(ModelClip{stem, retarget::retarget_to_battlefront(body, human, clip, mapping)});
                if (own_idle != nullptr) {
                    retarget::hold_untracked(body, galaxies.back().animation, *own_idle);
                }
            }
            galaxies_clips = galaxies.size();
            for (ModelClip& clip : galaxies) {
                clips.push_back(std::move(clip));
            }
        } catch (const std::exception& e) {
            std::cerr << std::format("{}: no Galaxies clips ({})\n", model_name, e.what());
        }
    }

    std::map<std::string, std::string> bone_rename{
        {"bone_root", "root"},
        {"bone_a_spine", "spine1"},
        {"bone_b_spine", "spine2"},
        {"bone_ribcage", "spine3"},
        {"bone_neck", "neck"},
        {"bone_head", "Head"},
        {"bone_l_clavicle", "lClav"},
        {"bone_l_upperarm", "lArm"},
        {"bone_l_forearm", "lForeArm"},
        {"bone_l_hand", "lWrist"},
        {"bone_r_clavicle", "rClav"},
        {"bone_r_upperarm", "rArm"},
        {"bone_r_forearm", "rForeArm"},
        {"bone_r_hand", "rWrist"},
        {"hp_weapons", "hold_r"},
        {"bone_l_thigh", "lThigh"},
        {"bone_l_calf", "lShin"},
        {"bone_l_foot", "lAnkle"},
        {"bone_l_toe", "lToe"},
        {"bone_r_thigh", "rThigh"},
        {"bone_r_calf", "rShin"},
        {"bone_r_foot", "rAnkle"},
        {"bone_r_toe", "rToe"},
    };

    if (!own_skeleton.empty()) {
        // (Its arms the game moves by a human's names.)
        for (const auto& [from, to] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"bone_abdomen", "spine1"},
                 {"bone_l_shoulder", "lClav"},
                 {"bone_lf_upperarm", "lArm"},
                 {"bone_lf_forearm", "lForeArm"},
                 {"bone_lf_hand", "lWrist"},
                 {"bone_r_shoulder", "rClav"},
                 {"bone_rf_upperarm", "rArm"},
                 {"bone_rf_forearm", "rForeArm"},
                 {"bone_rf_hand", "rWrist"}}) {
            bone_rename[from] = to;
        }
    }

    const std::string opt_name = option(args, "--name");
    const std::string out_name = opt_name.empty() ? target : lowercase(opt_name);
    std::set<std::string> textures_written;
    const ModelExport written = export_model(library, model_name, out_dir, out_dir, textures_written, clips,
                                             bone_rename, out_name, override_texture, own_bones);
    if (!own_skeleton.empty()) {
        // Its own melee file (<name>_melee.gltf, which game/rendering/
        // emote_clips.gd takes before the shared bf2_melee): the saber banks
        // retarget onto its bones, as the shared file's can't be laid on them.
        std::vector<ModelClip> melee;
        for_each_saber_clip([&](const std::string& name, Animation a, const AnimationSkeleton& bank_skeleton) {
            melee.push_back(ModelClip{name, for_own_body(name, a, bank_skeleton)});
        });
        export_model(library, model_name, out_dir, out_dir, textures_written, melee, bone_rename,
                     out_name + "_melee", override_texture, own_bones);
        std::cout << std::format("{} melee clips -> {}/{}_melee.gltf\n", melee.size(), out_dir.string(), out_name);
    }
    std::cout << std::format("exported {} -> {}/{}.gltf ({} segments, {} clips ({} Galaxies'), {} textures)\n",
                             model_name, out_dir.string(), out_name, written.segments, clips.size(), galaxies_clips,
                             textures_written.size());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::string command = argv[1];
    const std::vector<std::string> args(argv + 2, argv + argc);
    try {
        if (command == "tree") {
            return cmd_tree(args);
        }
        if (command == "list") {
            return cmd_list(args);
        }
        if (command == "check") {
            return cmd_check(args);
        }
        if (command == "skeleton") {
            return cmd_skeleton(args);
        }
        if (command == "anims") {
            return cmd_anims(args);
        }
        if (command == "combos") {
            return cmd_combos(args);
        }
        if (command == "saber-clips") {
            return cmd_saber_clips(args);
        }
        if (command == "export-combos") {
            return cmd_export_combos(args);
        }
        if (command == "odf") {
            return cmd_odf(args);
        }
        if (command == "export-loadout") {
            return cmd_export_loadout(args);
        }
        if (command == "export-weapon") {
            return cmd_export_weapon(args);
        }
        if (command == "export-map") {
            return cmd_export_map(args);
        }
        if (command == "export-hud") {
            return cmd_export_hud(args);
        }
        if (command == "export-loadscreens") {
            return cmd_export_loadscreens(args);
        }
        if (command == "export-shell") {
            return cmd_export_shell(args);
        }
        if (command == "export-effects") {
            return cmd_export_effects(args);
        }
        if (command == "export-audio") {
            return cmd_export_audio(args);
        }
        if (command == "export-vehicle") {
            return cmd_export_vehicle(args);
        }
        if (command == "export-character") {
            return cmd_export_character(args);
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    std::cerr << usage;
    return 2;
}
