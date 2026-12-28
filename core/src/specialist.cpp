#include "swbfo/core/specialist.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <format>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/crafting.h"
#include "swbfo/core/ships.h"

namespace swbfo::core {

namespace {

bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

bool truthy(std::string_view v) {
    return same(v, "true") || same(v, "yes") || v == "1";
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> out;
    std::string item;
    for (const char c : text) {
        if (c == separator) {
            out.push_back(std::move(item));
            item.clear();
        } else {
            item += c;
        }
    }
    out.push_back(std::move(item));
    return out;
}

std::vector<std::string> split_words(std::string_view text) {
    std::vector<std::string> out;
    std::string item;
    for (const char c : text) {
        if (c == ',' || c == ' ' || c == '\t') {
            if (!item.empty()) out.push_back(std::move(item));
            item.clear();
        } else {
            item += c;
        }
    }
    if (!item.empty()) out.push_back(std::move(item));
    return out;
}

// Fields of saved records: '%' escapes the characters that separate them.
std::string escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '%' || c == '|' || c == '\t' || c == '\n' || c == '\r' || c == ',' || c == ';') {
            out += std::format("%{:02X}", static_cast<unsigned char>(c));
        } else {
            out += c;
        }
    }
    return out;
}

std::string unescape(std::string_view text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return -1;
            };
            const int hi = hex(text[i + 1]), lo = hex(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out += char(hi * 16 + lo);
                i += 2;
                continue;
            }
        }
        out += text[i];
    }
    return out;
}

double to_double(const std::string& text, double fallback = 0) {
    try {
        size_t used = 0;
        const double v = std::stod(text, &used);
        return std::isfinite(v) ? v : fallback;
    } catch (const std::exception&) {
        return fallback;
    }
}

int64_t to_int(const std::string& text, int64_t fallback = 0) {
    try {
        return std::stoll(text);
    } catch (const std::exception&) {
        return fallback;
    }
}

uint64_t to_uint(const std::string& text) {
    try {
        return std::stoull(text);
    } catch (const std::exception&) {
        return 0;
    }
}

constexpr std::array<std::string_view, 32> effect_names{
    "buff",          "heal",        "heal_area", "damage_area",      "hazard",
    "cleanse",       "revive",      "cloak",     "mark",             "snare",
    "jump",          "deploy",      "strike",    "supply",           "vehicle_repair",
    "vehicle_guard", "companion_repair", "companion_overcharge", "perform", "track",
    "seeker",        "hvt",         "sample_dna",
    "blind",         "vehicle_boost", "vehicle_flare", "companion_self_destruct",
    "force_push",    "force_pull",    "choke",     "lightning",     "saber_throw",
};
constexpr std::array<std::string_view, 5> target_names{"self", "ally", "enemy", "ground", "creature"};
constexpr std::array<std::string_view, 9> deploy_names{"none",         "heal_aura", "buff_aura", "sensor",
                                                       "trap",         "spawn_beacon", "camp", "rest", "barricade"};

template <typename E, size_t N>
std::optional<E> from_names(const std::array<std::string_view, N>& names, std::string_view name) {
    for (size_t i = 0; i < N; ++i) {
        if (same(names[i], name)) return E(i);
    }
    return std::nullopt;
}

// A droid's and a module's materials are their schematics' now
// (schematics.ini, docs/CRAFTING.md, Droids): refuse one left here.
void refuse_materials(const Ini::Section& s, const std::string& where) {
    for (const auto& [key, value] : s.values) {
        if (same(key, "Material")) {
            throw std::runtime_error(where + ": a droid's materials are its schematic's (schematics.ini), not Material");
        }
    }
}

DamageType read_damage_type(const Ini::Section& s, std::string_view key, DamageType fallback, const std::string& where) {
    const auto text = s.get(key);
    if (!text) return fallback;
    const auto type = damage_type_from_name(*text);
    if (!type) throw std::runtime_error(where + ": unknown damage type " + *text);
    return *type;
}

}  // namespace

std::optional<AbilityEffect> ability_effect_from_name(std::string_view name) {
    return from_names<AbilityEffect>(effect_names, name);
}
std::string_view ability_effect_name(AbilityEffect effect) {
    return size_t(effect) < effect_names.size() ? effect_names[size_t(effect)] : "buff";
}
std::optional<AbilityTarget> ability_target_from_name(std::string_view name) {
    return from_names<AbilityTarget>(target_names, name);
}
std::string_view ability_target_name(AbilityTarget target) {
    return size_t(target) < target_names.size() ? target_names[size_t(target)] : "self";
}
std::optional<DeployKind> deploy_kind_from_name(std::string_view name) {
    return from_names<DeployKind>(deploy_names, name);
}
std::string_view deploy_kind_name(DeployKind kind) {
    return size_t(kind) < deploy_names.size() ? deploy_names[size_t(kind)] : "none";
}
std::string_view companion_kind_name(CompanionKind kind) {
    return kind == CompanionKind::droid ? "droid" : "creature";
}
std::string_view companion_role_name(CompanionRole role) {
    return role == CompanionRole::recon ? "recon" : role == CompanionRole::support ? "support" : "combat";
}

// ---------------------------------------------------------------------------
// The book

void SpecialistBook::load(const std::filesystem::path& path) {
    parse(Ini::load(path), path.string());
    // Creatures' Signatures (docs/COMPANIONS.md, 3): the hubs folder beside
    // the professions one (game/professions/specialists.ini: game/hubs).
    const std::filesystem::path hubs = path.parent_path().parent_path() / "hubs";
    std::error_code ec;
    if (std::filesystem::exists(hubs / "npc_specials.ini", ec)) load_signatures(hubs);
}

void SpecialistBook::load_signatures(const std::filesystem::path& hubs) {
    npc_specials_ = NpcSpecialBook::load(hubs / "npc_specials.ini");
    signatures_.clear();
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(hubs, ec)) {
        const std::string name = entry.path().filename().string();
        if (entry.is_regular_file() && name.size() > 11 && name.ends_with("_spawns.ini")) files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());  // (the same merge on every machine)
    for (const std::filesystem::path& file : files) {
        const Ini ini = Ini::load(file);
        for (const Ini::Section& sec : ini.sections()) {
            if (!same(sec.name, "creature_type")) continue;
            const std::string look = sec.get("Template").value_or("");
            if (look.empty()) continue;
            auto it = std::find_if(signatures_.begin(), signatures_.end(),
                                   [&](const auto& e) { return same(e.first, look); });
            if (it == signatures_.end()) {
                signatures_.push_back({look, {}});
                it = signatures_.end() - 1;
            }
            // Every planet's entries for the look, merged: each special once
            // (its highest rank), the first spit.
            const std::vector<std::string> entries = split_words(sec.get("Specials").value_or(""));
            for (const SpecialUse& use : npc_specials_.resolve_all(entries)) {
                auto have = std::find_if(it->second.uses.begin(), it->second.uses.end(),
                                         [&](const SpecialUse& u) { return u.special == use.special; });
                if (have == it->second.uses.end()) {
                    it->second.uses.push_back(use);
                } else {
                    have->rank = std::max(have->rank, use.rank);
                }
            }
            if (!it->second.spit) {
                if (const auto spit = sec.get("Spit"); spit && !spit->empty()) it->second.spit = npc_specials_.spit_index(*spit);
            }
        }
    }
}

const CompanionSignature* SpecialistBook::signature(std::string_view look) const {
    for (const auto& [l, sig] : signatures_) {
        if (same(l, look)) return &sig;
    }
    return nullptr;
}

const CompanionPerk* SpecialistBook::companion_perk(int mark, int column) const {
    for (const CompanionPerk& p : perks_) {
        if (p.mark == mark && p.column == column) return &p;
    }
    return nullptr;
}

void SpecialistBook::parse(const Ini& ini, const std::string& where) {
    abilities_.clear();
    companions_.clear();
    modules_.clear();
    augments_.clear();
    slices_.clear();
    perks_.clear();
    for (const Ini::Section& s : ini.sections()) {
        const std::string here = where + " [" + s.name + "] " + s.get("Id").value_or("?");
        if (same(s.name, "ability")) {
            AbilityDef a;
            a.id = s.get("Id").value_or("");
            a.name = s.get("Name").value_or(a.id);
            a.description = s.get("Description").value_or("");
            a.profession = s.get("Profession").value_or("");
            if (a.id.empty() || a.profession.empty()) throw std::runtime_error(here + ": an ability needs Id and Profession");
            a.level = std::clamp(int(s.number("Level", 1)), 1, profession_max_level);
            const std::string effect = s.get("Effect").value_or("buff");
            const auto e = ability_effect_from_name(effect);
            if (!e) throw std::runtime_error(here + ": unknown Effect " + effect);
            a.effect = *e;
            const std::string target = s.get("Target").value_or("self");
            const auto t = ability_target_from_name(target);
            if (!t) throw std::runtime_error(here + ": unknown Target " + target);
            a.target = *t;
            const std::string deploy = s.get("Deploy").value_or("none");
            const auto d = deploy_kind_from_name(deploy);
            if (!d) throw std::runtime_error(here + ": unknown Deploy " + deploy);
            a.deploy = *d;
            if (a.effect == AbilityEffect::deploy && a.deploy == DeployKind::none) {
                throw std::runtime_error(here + ": a deploy ability needs Deploy");
            }
            a.cooldown = std::max(0.0, s.number("Cooldown", 10));
            a.range = std::max(0.0, s.number("Range", 0));
            a.radius = std::max(0.0, s.number("Radius", 0));
            a.duration = std::max(0.0, s.number("Duration", 0));
            a.amount = s.number("Amount", 0);
            a.delay = std::max(0.0, s.number("Delay", 0));
            a.channel = std::max(0.0, s.number("Channel", 0));
            a.channel_name = s.get("ChannelName").value_or("");
            a.damage_type = read_damage_type(s, "DamageType", a.damage_type, here);
            for (const auto& [key, value] : s.values) {
                if (same(key, "Modifier")) a.modifiers.push_back(parse_stat_modifier(value, here));
            }
            const std::string where_used = s.get("Where").value_or("both");
            a.match_only = same(where_used, "match");
            a.world_only = same(where_used, "world");
            a.xp = int64_t(std::max(0.0, s.number("XP", 320)));
            a.flair = truthy(s.get("Flair").value_or("false"));
            a.unmark = truthy(s.get("Unmark").value_or("false"));
            a.force = std::max(0.0, s.number("Force", 0));
            a.force_rate = std::max(0.0, s.number("ForceRate", 0));
            a.hold = truthy(s.get("Hold").value_or("false"));
            a.amount_far = s.number("AmountFar", 0);
            if ((a.effect == AbilityEffect::choke || a.effect == AbilityEffect::lightning) != a.hold) {
                throw std::runtime_error(here + ": Choke and Lightning are held (Hold = true), and only they are");
            }
            a.arc = std::clamp(s.number("Arc", 0), 0.0, 360.0);
            a.targets = std::max(0, int(s.number("Targets", 0)));
            a.knockback = std::max(0.0, s.number("Knockback", 0));
            a.stagger = std::max(0.0, s.number("Stagger", 0));
            a.speed = std::max(0.0, s.number("Speed", 0));
            a.return_time = std::max(0.0, s.number("ReturnTime", 0));
            if (a.effect == AbilityEffect::saber_throw && (a.range <= 0 || a.speed <= 0 || a.return_time <= 0)) {
                throw std::runtime_error(here + ": a Saber Throw needs Range, Speed and ReturnTime");
            }
            if ((a.effect == AbilityEffect::force_push || a.effect == AbilityEffect::force_pull ||
                 a.effect == AbilityEffect::choke || a.effect == AbilityEffect::lightning) &&
                (a.range <= 0 || a.arc <= 0)) {
                throw std::runtime_error(here + ": a Force cone needs Range and Arc");
            }
            if (ability(a.id)) throw std::runtime_error(here + ": a second ability " + a.id);
            abilities_.push_back(std::move(a));
        } else if (same(s.name, "companion")) {
            CompanionTemplate c;
            c.id = s.get("Id").value_or("");
            c.name = s.get("Name").value_or(c.id);
            if (c.id.empty()) throw std::runtime_error(here + ": a companion needs Id");
            c.kind = same(s.get("Kind").value_or("creature"), "droid") ? CompanionKind::droid : CompanionKind::creature;
            const std::string role = s.get("Role").value_or("combat");
            c.role = same(role, "recon") ? CompanionRole::recon : same(role, "support") ? CompanionRole::support
                                                                                         : CompanionRole::combat;
            c.look = s.get("Look").value_or("");
            c.tier = std::clamp(int(s.number("Tier", 1)), 1, 5);
            c.level = std::clamp(int(s.number("Level", 1)), 1, profession_max_level);
            c.build_level = std::clamp(int(s.number("BuildLevel", 1)), 1, profession_max_level);
            c.health = std::max(1.0, s.number("Health", c.health));
            c.damage = std::max(0.0, s.number("Damage", c.damage));
            c.damage_type = read_damage_type(s, "DamageType", c.kind == CompanionKind::droid ? DamageType::laser
                                                                                              : DamageType::melee, here);
            c.attack_range = std::max(1.0, s.number("AttackRange", c.kind == CompanionKind::droid ? 18.0 : 2.5));
            c.attack_cooldown = std::max(0.2, s.number("AttackCooldown", c.attack_cooldown));
            c.speed = std::max(0.5, s.number("Speed", c.speed));
            c.radius = std::max(0.1, s.number("Radius", c.radius));
            c.height = std::max(0.1, s.number("Height", c.height));
            c.mitigation = std::clamp(s.number("Mitigation", 0), 0.0, 0.8);
            c.mountable = truthy(s.get("Mountable").value_or("false"));
            c.mount_item = s.get("MountItem").value_or("");
            refuse_materials(s, here);
            if (companion(c.id)) throw std::runtime_error(here + ": a second companion " + c.id);
            companions_.push_back(std::move(c));
        } else if (same(s.name, "droid_module")) {
            DroidModule m;
            m.id = s.get("Id").value_or("");
            m.name = s.get("Name").value_or(m.id);
            m.description = s.get("Description").value_or("");
            if (m.id.empty()) throw std::runtime_error(here + ": a module needs Id");
            // (Only primary functions since docs/COMPANIONS.md, 4: the core
            // and utility modules are [companion_augment]s.)
            if (const auto bay = s.get("Bay"); bay && !same(*bay, "primary")) {
                throw std::runtime_error(here + ": a droid module is a primary function; core and utility ones are "
                                                "[companion_augment]s");
            }
            m.level = std::clamp(int(s.number("Level", 25)), 1, profession_max_level);
            m.health = std::max(0.1, s.number("Health", 1));
            m.damage = std::max(0.0, s.number("Damage", 1));
            m.speed = std::max(0.1, s.number("Speed", 1));
            m.mitigation = std::clamp(s.number("Mitigation", 0), -0.5, 0.5);
            if (s.get("DamageType")) m.damage_type = read_damage_type(s, "DamageType", DamageType::laser, here);
            if (const auto role = s.get("Role")) {
                m.role = same(*role, "recon") ? CompanionRole::recon : same(*role, "support") ? CompanionRole::support
                                                                                               : CompanionRole::combat;
            }
            refuse_materials(s, here);
            if (module(m.id)) throw std::runtime_error(here + ": a second droid module " + m.id);
            modules_.push_back(std::move(m));
        } else if (same(s.name, "companion_augment")) {
            CompanionAugment a;
            a.id = s.get("Id").value_or("");
            a.name = s.get("Name").value_or(a.id);
            a.description = s.get("Description").value_or("");
            if (a.id.empty()) throw std::runtime_error(here + ": an augment needs Id");
            const std::string fits = lower(s.get("Fits").value_or(""));
            if (fits != "creature" && fits != "droid") throw std::runtime_error(here + ": Fits is creature or droid");
            a.fits = fits == "droid" ? CompanionKind::droid : CompanionKind::creature;
            a.profession = s.get("Profession").value_or("");
            if (a.profession.empty()) throw std::runtime_error(here + ": an augment needs the Profession that crafts it");
            a.level = std::clamp(int(s.number("Level", 1)), 1, profession_max_level);
            a.health = std::max(0.1, s.number("Health", 1));
            a.damage = std::max(0.1, s.number("Damage", 1));
            a.rate = std::max(0.1, s.number("Rate", 1));
            a.speed = std::max(0.1, s.number("Speed", 1));
            a.healing = std::max(0.1, s.number("Healing", 1));
            a.ion_taken = std::clamp(s.number("IonTaken", 1), 0.0, 2.0);
            a.mitigation = std::clamp(s.number("Mitigation", 0), -0.5, 0.5);
            a.mend = std::clamp(s.number("Mend", 0), 0.0, 0.2);
            a.spot = std::clamp(s.number("Spot", 0), 0.0, 100.0);
            a.worth = s.number("Worth", 0);
            if (s.get("DamageType")) a.damage_type = read_damage_type(s, "DamageType", DamageType::melee, here);
            refuse_materials(s, here);
            if (augment(a.id) || module(a.id)) throw std::runtime_error(here + ": a second augment or module " + a.id);
            augments_.push_back(std::move(a));
        } else if (same(s.name, "companion_perk")) {
            CompanionPerk p;
            p.id = s.get("Id").value_or("");
            p.name = s.get("Name").value_or(p.id);
            p.description = s.get("Description").value_or("");
            p.support = s.get("Support").value_or("");
            if (p.id.empty() || p.description.empty()) throw std::runtime_error(here + ": a companion perk needs Id and Description");
            p.mark = int(s.number("Mk", 0));
            if (p.mark < 1 || p.mark > companion_perk_tiers) throw std::runtime_error(here + ": Mk is 1 to 10");
            const std::string column = lower(s.get("Column").value_or(""));
            if (column != "a" && column != "b" && column != "c") throw std::runtime_error(here + ": Column is A, B or C");
            p.column = column[0] - 'a';
            p.health = std::max(0.1, s.number("Health", 1));
            p.damage = std::max(0.1, s.number("Damage", 1));
            p.rate = std::max(0.1, s.number("Rate", 1));
            p.speed = std::max(0.1, s.number("Speed", 1));
            p.mitigation = std::clamp(s.number("Mitigation", 0), 0.0, 0.2);
            p.reach = std::clamp(s.number("Reach", 0), 0.0, 10.0);
            p.notice = std::clamp(s.number("Notice", 0), 0.0, 20.0);
            p.sprint = std::clamp(s.number("Sprint", 1), 0.2, 1.0);
            if (const auto b = s.get("Behavior")) {
                const auto parsed = companion_behavior_from_name(*b);
                if (!parsed || *parsed == CompanionBehavior::none) throw std::runtime_error(here + ": unknown Behavior " + *b);
                p.behavior = *parsed;
            }
            refuse_materials(s, here);
            if (companion_perk(p.mark, p.column)) throw std::runtime_error(here + ": a second perk at that Mk and column");
            for (const CompanionPerk& other : perks_) {
                if (other.id == p.id) throw std::runtime_error(here + ": a second companion perk " + p.id);
            }
            perks_.push_back(std::move(p));
        } else if (same(s.name, "slice")) {
            SliceDef sl;
            sl.id = s.get("Id").value_or("");
            sl.name = s.get("Name").value_or(sl.id);
            sl.description = s.get("Description").value_or("");
            if (sl.id.empty()) throw std::runtime_error(here + ": a slice needs Id");
            sl.applies = lower(s.get("Applies").value_or("weapon"));
            if (sl.applies != "weapon" && sl.applies != "armor") {
                throw std::runtime_error(here + ": Applies is weapon or armor");
            }
            sl.level = std::clamp(int(s.number("Level", 1)), 1, profession_max_level);
            sl.damage = s.number("Damage", 1);
            sl.rate = s.number("Rate", 1);
            sl.heat = s.number("Heat", 1);
            sl.spread = s.number("Spread", 1);
            sl.range = s.number("Range", 1);
            sl.reload = s.number("Reload", 1);
            for (const auto& [key, value] : s.values) {
                if (same(key, "Modifier")) sl.modifiers.push_back(parse_stat_modifier(value, here));
            }
            slices_.push_back(std::move(sl));
        } else if (same(s.name, "inspiration")) {
            InspirationDef in;
            in.id = s.get("Id").value_or("");
            in.name = s.get("Name").value_or(in.id);
            in.description = s.get("Description").value_or("");
            if (in.id.empty()) throw std::runtime_error(here + ": an inspiration needs Id");
            in.kind = lower(s.get("Kind").value_or("combat"));
            if (in.kind != "combat" && in.kind != "progression") {
                throw std::runtime_error(here + ": Kind is combat or progression");
            }
            in.level = std::clamp(int(s.number("Level", 1)), 1, profession_max_level);
            for (const auto& [key, value] : s.values) {
                if (same(key, "Modifier")) in.modifiers.push_back(parse_stat_modifier(value, here));
            }
            if (in.modifiers.empty()) throw std::runtime_error(here + ": an inspiration needs a Modifier");
            inspirations_.push_back(std::move(in));
        }
    }
    for (const CompanionTemplate& c : companions_) {
        if (c.mountable && c.mount_item.empty()) {
            throw std::runtime_error(where + ": mountable companion " + c.id + " needs MountItem");
        }
    }
    // Companion perks: none (a book without them), or all thirty.
    if (!perks_.empty() && perks_.size() != size_t(companion_perk_tiers) * 3) {
        throw std::runtime_error(where + ": companion perks are three at each Mk from I to X (thirty)");
    }
}

const AbilityDef* SpecialistBook::ability(std::string_view id) const {
    for (const AbilityDef& a : abilities_) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const CompanionTemplate* SpecialistBook::companion(std::string_view id) const {
    for (const CompanionTemplate& c : companions_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

const CompanionTemplate* SpecialistBook::companion_for_look(std::string_view look) const {
    for (const CompanionTemplate& c : companions_) {
        if (c.kind == CompanionKind::creature && same(c.look, look)) return &c;
    }
    return nullptr;
}

const DroidModule* SpecialistBook::module(std::string_view id) const {
    for (const DroidModule& m : modules_) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

const CompanionAugment* SpecialistBook::augment(std::string_view id) const {
    for (const CompanionAugment& a : augments_) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const SliceDef* SpecialistBook::slice(std::string_view id) const {
    for (const SliceDef& s : slices_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const InspirationDef* SpecialistBook::inspiration(std::string_view id) const {
    for (const InspirationDef& i : inspirations_) {
        if (i.id == id) return &i;
    }
    return nullptr;
}

ProfessionStanding profession_standing(const ProfessionBook& professions, std::span<const ProfessionProgress> progress,
                                       std::string_view id) {
    ProfessionStanding out;
    for (const ProfessionProgress& p : progress) {
        if (p.id == id) {
            out.level = professions.level_for(p.xp);
            // Licensed, and the highest tier known.
            if (const ProfessionDef* def = professions.find(id); def != nullptr && def->chooses()) {
                out.trained = licensed(professions, progress, id) ? 1 : 0;
                for (const std::string& known : p.perks) {
                    if (const ProfessionPerkDef* perk = professions.find_perk(known); perk && out.trained > 0) {
                        out.trained = std::max(out.trained, perk->level);
                    }
                }
            }
            return out;
        }
    }
    out.level = professions.level_for(0);
    return out;
}

std::vector<std::string> unlocked_abilities(const SpecialistBook& book, const ProfessionBook& professions,
                                            std::span<const ProfessionProgress> progress, bool in_match) {
    std::vector<std::string> out;
    for (const AbilityDef& a : book.abilities()) {
        if ((in_match && a.world_only) || (!in_match && a.match_only)) continue;
        const ProfessionDef* def = professions.find(a.profession);
        if (def == nullptr || !def->available) continue;
        // The abilities its known perks teach.
        const ProfessionProgress* p = find_progress(progress, def->id);
        const bool taught = p != nullptr && std::any_of(p->perks.begin(), p->perks.end(), [&](const std::string& id) {
            const ProfessionPerkDef* perk = professions.find_perk(id);
            return perk != nullptr && std::find(perk->abilities.begin(), perk->abilities.end(), a.id) != perk->abilities.end();
        });
        if (taught) out.push_back(a.id);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Timed effects

Deployable structure_of(const ItemDef& def, const ItemInstance& inst) {
    // (Kits made before H6 carry Wide Perimeter's, Long Encampment's and
    // Fortified Camp's marks; those are every kit's own numbers now, so
    // they're left unread.)
    Deployable d;
    d.kind = deploy_kind_from_name(def.structure).value_or(DeployKind::rest);
    d.ability = def.id;
    const double grade = food_grade_duration(inst.grade);
    d.radius = def.structure_radius;
    d.remaining = def.structure_minutes * 60.0 * grade;
    d.amount = def.structure_heal * grade;
    d.cover = def.structure_cover;
    return d;
}

TimedEffect structure_rest_status(const Deployable& d) {
    TimedEffect e;
    e.id = std::string(structure_rest_effect);
    e.name = d.kind == DeployKind::camp ? "Field Camp" : "Rest Spot";
    e.source = d.owner;
    e.remaining = e.duration = std::max(0.0, d.remaining);
    e.heal_per_second = std::max(0.0, d.amount);
    e.flags = effect_flag::shown_only;
    return e;
}

TimedEffect meal_effect(const ItemDef& def, const ItemInstance& inst) {
    const auto factor = [&](std::string_view key) {
        const std::string v = item_json_field(inst.color_json, key);
        const double f = v.empty() ? 1.0 : std::strtod(v.c_str(), nullptr);
        return f > 0.0 ? f : 1.0;
    };
    TimedEffect e;
    e.id = def.buff_id.empty() ? std::string(meal_effect_id) : "buff:" + def.buff_id;
    e.name = def.buff_id.empty() ? "Well Fed: " + def.display_name : def.display_name;
    e.remaining = e.duration = def.buff_minutes * 60.0 * food_grade_duration(inst.grade) * factor("simmer");
    const double stronger = inst.grade >= ItemGrade::exceptional ? factor("signature") : 1.0;
    for (StatModifier m : def.buff) {
        m.add *= stronger;
        m.multiply = 1.0 + (m.multiply - 1.0) * stronger;
        e.modifiers.push_back(m);
    }
    return e;
}

bool add_effect(std::vector<TimedEffect>& effects, TimedEffect effect) {
    effect.duration = std::max(effect.duration, effect.remaining);
    for (TimedEffect& e : effects) {
        if (e.id == effect.id) {
            const bool changed = e.modifiers.size() != effect.modifiers.size() ||
                                 !std::equal(e.modifiers.begin(), e.modifiers.end(), effect.modifiers.begin(),
                                             [](const StatModifier& x, const StatModifier& y) {
                                                 return x.stat == y.stat && x.add == y.add && x.multiply == y.multiply;
                                             });
            effect.remaining = std::max(effect.remaining, e.remaining);
            e = std::move(effect);
            return changed;
        }
    }
    const bool stats = !effect.modifiers.empty();
    effects.push_back(std::move(effect));
    return stats;
}

bool tick_effects(std::vector<TimedEffect>& effects, double dt) {
    bool changed = false;
    for (TimedEffect& e : effects) {
        e.remaining -= dt;
    }
    std::erase_if(effects, [&](const TimedEffect& e) {
        if (e.remaining > 0) return false;
        changed = changed || !e.modifiers.empty();
        return true;
    });
    return changed;
}

bool remove_effects(std::vector<TimedEffect>& effects, uint16_t flags) {
    bool changed = false;
    std::erase_if(effects, [&](const TimedEffect& e) {
        if ((e.flags & flags) == 0) return false;
        changed = changed || !e.modifiers.empty();
        return true;
    });
    return changed;
}

bool has_effect_flag(std::span<const TimedEffect> effects, uint16_t flag) {
    return std::any_of(effects.begin(), effects.end(), [&](const TimedEffect& e) { return (e.flags & flag) != 0; });
}

std::optional<Gear> effects_gear(std::span<const TimedEffect> effects) {
    Gear gear{"effects", "effects", {}};
    for (const TimedEffect& e : effects) {
        gear.modifiers.insert(gear.modifiers.end(), e.modifiers.begin(), e.modifiers.end());
    }
    if (gear.modifiers.empty()) return std::nullopt;
    return gear;
}

// ---------------------------------------------------------------------------
// Companions

std::string_view companion_lean_name(CompanionLean lean) {
    switch (lean) {
    case CompanionLean::sturdy: return "Sturdy";
    case CompanionLean::fierce: return "Fierce";
    case CompanionLean::swift: return "Swift";
    case CompanionLean::balanced: break;
    }
    return "Balanced";
}

CompanionLeanMults companion_lean_mults(CompanionLean lean) {
    // A sidegrade (docs/COMPANIONS.md, 2): what it gains, it gives up.
    switch (lean) {
    case CompanionLean::sturdy: return {1.06, 0.95, 1.0};
    case CompanionLean::fierce: return {0.95, 1.06, 1.0};
    case CompanionLean::swift: return {0.96, 1.0, 1.08};
    case CompanionLean::balanced: break;
    }
    return {};
}

ItemGrade companion_grade_from_quality(double quality) {
    return quality < 0.4 ? ItemGrade::flawed
           : quality < 0.7 ? ItemGrade::standard
           : quality < 0.9 ? ItemGrade::fine
                           : ItemGrade::exceptional;
}

int companion_mark_for_level(int handling_level) {
    return std::clamp(handling_level / 10, 0, companion_max_mark);
}

int companion_mark_level(int mark) {
    return std::clamp(mark, 0, companion_max_mark) * 10;
}

int companion_filled_sockets(const CompanionRecord& record) {
    int filled = 0;
    for (size_t i = 0; i < record.augments.size() && int(i) < std::clamp(record.sockets, 0, companion_max_sockets); ++i) {
        if (!record.augments[i].empty()) ++filled;
    }
    return filled;
}

int companion_mark_cost(int mark) {
    return mark >= companion_max_mark ? 0 : 30 * (std::max(0, mark) + 1);
}

double companion_kill_units(int owner_level, int enemy_level, double weight) {
    const int gap = std::min(owner_level, 90) - enemy_level;
    const double share = gap <= 5 ? 1.0 : std::max(0.1, 1.0 - 0.1 * (gap - 5));
    return std::max(0.0, weight) * share;
}

int add_companion_progress(CompanionRecord& record, double units, int handling_level) {
    record.mark = std::clamp(record.mark, 0, companion_max_mark);
    int gained = 0;
    if (units > 0 && record.mark < companion_max_mark && handling_level >= companion_mark_level(record.mark + 1)) {
        record.mark_xp += units;
    }
    while (record.mark < companion_max_mark && handling_level >= companion_mark_level(record.mark + 1) &&
           record.mark_xp >= companion_mark_cost(record.mark)) {
        record.mark_xp -= companion_mark_cost(record.mark);
        ++record.mark;
        ++gained;
    }
    // Its owner's last Mk (or X): nothing waits toward the next.
    if (record.mark >= companion_max_mark || handling_level < companion_mark_level(record.mark + 1)) record.mark_xp = 0;
    return gained;
}

CompanionStats companion_stats(const SpecialistBook& book, const CompanionTemplate& tpl, const CompanionRecord& record) {
    CompanionStats out;
    // docs/COMPANIONS.md: its Mk (x1 to x2, as gear's), its grade, and each
    // filled socket's 2.5% (augment_socket_bonus) on health and damage; its
    // lean and baked-in bonuses as they are.
    const CompanionLeanMults lean = companion_lean_mults(record.lean);
    const double power = mark_scale(std::clamp(record.mark, 0, companion_max_mark)) * grade_stat_mult(record.grade) *
                         (1 + augment_socket_bonus * companion_filled_sockets(record));
    out.max_health = tpl.health * lean.health * record.health * power;
    out.damage = tpl.damage * lean.damage * record.damage * power;
    out.damage_type = tpl.damage_type;
    out.attack_range = tpl.attack_range;
    out.attack_cooldown = tpl.attack_cooldown;
    out.speed = tpl.speed * lean.speed * record.speed;
    out.mitigation = tpl.mitigation;
    out.role = tpl.role;
    out.healing = 25 * power;
    out.spot = tpl.role == CompanionRole::recon ? 25 : 0;
    // Its primary function (a droid's).
    for (const std::string& id : record.modules) {
        const DroidModule* m = book.module(id);
        if (m == nullptr) continue;
        out.max_health *= m->health;
        out.damage *= m->damage;
        out.speed *= m->speed;
        out.mitigation += m->mitigation;
        if (m->damage_type) out.damage_type = *m->damage_type;
        if (m->role) {
            out.role = *m->role;
            if (out.role == CompanionRole::recon) out.spot = std::max(out.spot, 25.0);
        }
    }
    // Its augments (docs/COMPANIONS.md, 4), each socket's.
    const int sockets = std::clamp(record.sockets, 0, companion_max_sockets);
    for (int i = 0; i < sockets && i < int(record.augments.size()); ++i) {
        const CompanionAugment* a = book.augment(record.augments[size_t(i)]);
        if (a == nullptr || a->fits != tpl.kind) continue;
        out.max_health *= a->health;
        out.damage *= a->damage;
        out.attack_cooldown /= a->rate;
        out.speed *= a->speed;
        out.healing *= a->healing;
        out.ion_taken *= a->ion_taken;
        out.mitigation += a->mitigation;
        out.mend = std::max(out.mend, a->mend);
        out.spot = std::max(out.spot, a->spot);
        if (a->damage_type) out.damage_type = *a->damage_type;
    }
    // Its companion perks (docs/COMPANIONS.md, 3): a pick at each Mk it has
    // reached. A support companion reads damage and attack rate as healing.
    const bool support = out.role == CompanionRole::support;
    for (int t = 0; t < companion_perk_tiers && t < record.mark; ++t) {
        const int pick = record.perks[size_t(t)];
        const CompanionPerk* p = pick >= 1 && pick <= 3 ? book.companion_perk(t + 1, pick - 1) : nullptr;
        if (p == nullptr) continue;
        out.max_health *= p->health;
        if (support) {
            out.healing *= p->damage * p->rate;
        } else {
            out.damage *= p->damage;
            out.attack_cooldown /= p->rate;
        }
        out.speed *= p->speed;
        out.mitigation += p->mitigation;
        out.reach += p->reach;
        out.notice += p->notice;
        out.sprint_drain *= p->sprint;
        if ((record.behaviors_off & (1u << t)) == 0) out.behaviors |= companion_behavior_bit(p->behavior);
    }
    out.mitigation = std::clamp(out.mitigation, 0.0, 0.8);
    return out;
}

std::string companion_perk_pick_problem(const CompanionRecord& record, int mark, int choice) {
    if (mark < 1 || mark > companion_perk_tiers) return "no such Mk";
    if (choice < 0 || choice > 3) return "no such companion perk";
    if (choice != 0 && record.mark < mark) {
        return std::format("{} isn't {} yet", record.name, mark_name(mark));
    }
    return {};
}

CompanionBehavior companion_pick_behavior(const SpecialistBook& book, const CompanionRecord& record, int mark) {
    if (mark < 1 || mark > companion_perk_tiers) return CompanionBehavior::none;
    const int pick = record.perks[size_t(mark - 1)];
    const CompanionPerk* p = pick >= 1 && pick <= 3 ? book.companion_perk(mark, pick - 1) : nullptr;
    return p != nullptr ? p->behavior : CompanionBehavior::none;
}

namespace {
constexpr std::array<std::string_view, 18> behavior_names{
    "none",    "signature", "taunt",    "sniff",     "pounce",   "bodyguard", "fetch",      "flank",      "intercept",
    "hunters_mark", "rend", "rally",    "distract",  "bloodlust", "evasion", "throat",     "last_stand", "second_wind"};
}  // namespace

std::optional<CompanionBehavior> companion_behavior_from_name(std::string_view name) {
    for (size_t i = 0; i < behavior_names.size(); ++i) {
        if (same(name, behavior_names[i])) return CompanionBehavior(i);
    }
    return std::nullopt;
}

std::string_view companion_behavior_name(CompanionBehavior behavior) {
    const auto i = size_t(behavior);
    return i < behavior_names.size() ? behavior_names[i] : std::string_view("none");
}

std::string check_droid_modules(const SpecialistBook& book, const CompanionTemplate& chassis,
                                std::span<const std::string> modules, int engineer_level) {
    if (chassis.kind != CompanionKind::droid) return chassis.name + " isn't a droid chassis";
    // One bay: its primary function (docs/COMPANIONS.md, 4).
    for (const std::string& id : modules) {
        if (const CompanionAugment* a = book.augment(id)) {
            return a->name + " is an enhancement now: fit it into an enhancement slot from the datapad";
        }
        const DroidModule* m = book.module(id);
        if (m == nullptr) return "unknown module " + id;
        if (m->level > engineer_level) return std::format("{} needs Droid Engineer {}", m->name, m->level);
    }
    if (modules.size() > 1) return "one primary function per droid";
    return {};
}

std::string companion_augment_fit_problem(const CompanionAugment& augment, const CompanionTemplate& tpl,
                                          const CompanionRecord& record, int socket) {
    if (augment.fits != tpl.kind) {
        return std::format("{} fits {}, not {}", augment.name, augment.fits == CompanionKind::droid ? "droids" : "creatures",
                           record.name.empty() ? tpl.name : record.name);
    }
    const int sockets = std::clamp(record.sockets, 0, companion_max_sockets);
    if (sockets == 0) return std::format("{} has no enhancement slots", record.name.empty() ? tpl.name : record.name);
    if (socket < 0 || socket >= sockets) return "no such slot";
    return {};
}

std::string fit_companion_augment(CompanionRecord& record, std::string_view augment_id, int socket) {
    const int sockets = std::clamp(record.sockets, 0, companion_max_sockets);
    if (socket < 0 || socket >= sockets) return {};
    if (int(record.augments.size()) < sockets) record.augments.resize(size_t(sockets));
    std::string destroyed = std::move(record.augments[size_t(socket)]);
    record.augments[size_t(socket)] = std::string(augment_id);
    return destroyed;
}

double companion_augment_score(const CompanionAugment& a) {
    return std::log(a.health) + std::log(a.damage * a.rate * a.healing) + 0.5 * std::log(a.speed) +
           std::log(1 / (1 - std::clamp(a.mitigation, -0.5, 0.5))) + a.worth;
}

double companion_template_score(const CompanionTemplate& tpl) {
    const double effective_health = tpl.health / (1 - std::clamp(tpl.mitigation, 0.0, 0.8));
    if (tpl.role == CompanionRole::support) return effective_health;
    return effective_health * tpl.damage / std::max(tpl.attack_cooldown, 0.1);
}

double companion_template_budget(const CompanionTemplate& tpl) {
    const double size = tpl.tactical() ? 1.0 : companion_big_bonus;
    switch (tpl.role) {
        case CompanionRole::support: return companion_support_health * size;
        case CompanionRole::recon: return companion_combat_budget * companion_recon_share * size;
        case CompanionRole::combat: break;
    }
    return companion_combat_budget * size;
}

void migrate_droid_modules(CompanionRecord& record) {
    static constexpr std::array<std::string_view, 4> became_augments{"dmod_armor_plating", "dmod_servo_motors",
                                                                     "dmod_scanner", "dmod_reinforced_chassis"};
    std::vector<std::string> moved;
    std::erase_if(record.modules, [&](const std::string& id) {
        if (std::find(became_augments.begin(), became_augments.end(), id) == became_augments.end()) return false;
        moved.push_back(id);
        return true;
    });
    if (moved.empty()) return;
    // Filled sockets, after any already there (at most 3; the live check
    // found no droid with modules, so a fourth is dropped).
    std::erase(record.augments, std::string());
    for (std::string& id : moved) {
        if (int(record.augments.size()) >= companion_max_sockets) break;
        record.augments.push_back(std::move(id));
    }
    record.sockets = std::clamp(std::max(record.sockets, int(record.augments.size())), 0, companion_max_sockets);
}

double egg_sample_quality(const DnaSample& a, const DnaSample* b) {
    return std::clamp(b ? a.quality * 0.6 + b->quality * 0.4 : a.quality, 0.0, 1.0);
}

CompanionGradeOdds egg_grade_odds(double sample_quality, int bio_level, double exceptional_mult) {
    const double s = std::clamp(sample_quality, 0.0, 1.0);
    const double m = 1 + 9 * s * s;
    const double ex = std::min(gear_exceptional_most, (gear_exceptional_base + gear_exceptional_step * s) *
                                                          std::sqrt(m) * std::max(1.0, exceptional_mult));
    // Gear's bell (CraftingBook::grade_odds) over Flawed, Standard and Fine.
    const double center =
        std::min(gear_center_cap, 0.3 + 1.5 * s + 0.3 * std::clamp(bio_level, 0, profession_max_level) / 100.0);
    constexpr double spread = 0.75;
    std::array<double, 3> w{};
    double total = 0;
    for (size_t k = 0; k < w.size(); ++k) {
        const double d = double(k) - center;
        w[k] = std::exp(-d * d / (2 * spread * spread));
        total += w[k];
    }
    return {w[0] / total * (1 - ex), w[1] / total * (1 - ex), w[2] / total * (1 - ex), ex};
}

std::array<double, 4> egg_socket_odds(double sample_quality) {
    // (socket_odds' m = 1 + 9 x focus: focus s².)
    const double s = std::clamp(sample_quality, 0.0, 1.0);
    return socket_odds(int(std::lround(100 * s * s)));
}

ItemGrade roll_companion_grade(const CompanionGradeOdds& odds, double unit_roll) {
    const double r = std::clamp(unit_roll, 0.0, 0.999999);
    if (r < odds[3]) return ItemGrade::exceptional;
    if (r < odds[3] + odds[2]) return ItemGrade::fine;
    if (r < odds[3] + odds[2] + odds[1]) return ItemGrade::standard;
    return ItemGrade::flawed;
}

std::string companion_sockets_note(int sockets) {
    return sockets <= 0 ? std::string() : std::format(", {} enhancement slot{}", sockets, sockets == 1 ? "" : "s");
}

CompanionLean roll_companion_lean(double unit_roll) {
    return CompanionLean(std::clamp(int(std::clamp(unit_roll, 0.0, 1.0) * companion_lean_count), 0, companion_lean_count - 1));
}

CompanionLean spliced_lean(const CompanionTemplate& first, const CompanionTemplate& second, double unit_roll) {
    if (second.health > first.health) return CompanionLean::sturdy;
    if (second.damage / std::max(0.1, second.attack_cooldown) > first.damage / std::max(0.1, first.attack_cooldown)) {
        return CompanionLean::fierce;
    }
    if (second.speed > first.speed) return CompanionLean::swift;
    return roll_companion_lean(unit_roll);
}

double dna_quality(int bio_level, double luck) {
    const double floor = 0.2 + std::clamp(bio_level, 0, profession_max_level) * 0.004;
    return std::clamp(floor + std::clamp(luck, 0.0, 1.0) * 0.35, 0.0, 1.0);
}

CompanionRecord engineer_egg(const DnaSample& a, const DnaSample* b, int bio_level, uint16_t colors,
                             const CompanionRolls& rolls, double exceptional_mult, double hybrid_bonus) {
    CompanionRecord r;
    r.template_id = a.template_id;
    r.origin = "hatched";
    // docs/COMPANIONS.md, 2 and 4: its samples' quality is the main thing
    // behind its grade and sockets.
    const double s = egg_sample_quality(a, b);
    r.grade = roll_companion_grade(egg_grade_odds(s, bio_level, exceptional_mult), rolls.grade);
    r.sockets = roll_sockets(egg_socket_odds(s), rolls.sockets);
    r.lean = roll_companion_lean(rolls.lean);
    if (b && b->template_id != a.template_id) {
        // Another creature's DNA spliced in: hardier, a little slower.
        r.health = 1.1 + std::max(0.0, hybrid_bonus);
        r.damage = 1 + std::max(0.0, hybrid_bonus);
        r.speed = 0.97;
    }
    r.colors = colors == 0 ? 1 : colors;
    return r;
}

namespace {

// A companion saved before Mks and grades: what its traits had over its
// quality's (a spliced egg's, a mutation's) stays, as baked-in bonuses.
double old_trait_bonus(double trait, double base, double lo, double hi) {
    return base > 0 ? std::clamp(trait / base, lo, hi) : 1.0;
}

}  // namespace

std::string format_companion(const CompanionRecord& r) {
    std::string modules;
    for (size_t i = 0; i < r.modules.size(); ++i) {
        if (i) modules += ',';
        modules += escape(r.modules[i]);
    }
    std::string augments;
    for (size_t i = 0; i < r.augments.size(); ++i) {
        if (i) augments += ',';
        augments += escape(r.augments[i]);
    }
    std::string perks;
    for (const uint8_t p : r.perks) perks += char('0' + std::min<uint8_t>(p, 3));
    // Field 4 was its quality before Mks and grades (docs/COMPANIONS.md); it's
    // its grade now, and 21 fields mark the new layout.
    return std::format("{}|{}|{}|{}|{}|{:.4f}|{:.4f}|{:.4f}|{}|{}|{}|{}|{}|{}|{}|{:.2f}|{}|{}|{}|{}|{}", r.id,
                       escape(r.template_id), escape(r.name), escape(r.origin), int(r.grade), r.health, r.damage,
                       r.speed, r.colors, modules, r.mount ? 1 : 0, r.tactical ? 1 : 0, r.extra_bay ? 1 : 0,
                       r.hardened ? 1 : 0, r.mark, r.mark_xp, int(r.lean), r.sockets, augments, perks, r.behaviors_off);
}

std::optional<CompanionRecord> parse_companion(std::string_view line) {
    const std::vector<std::string> f = split(line, '|');
    if (f.size() < 11) return std::nullopt;
    CompanionRecord r;
    r.id = to_uint(f[0]);
    r.template_id = unescape(f[1]);
    r.name = unescape(f[2]);
    r.origin = unescape(f[3]);
    r.health = std::clamp(to_double(f[5], 1), 0.1, 3.0);
    r.damage = std::clamp(to_double(f[6], 1), 0.1, 3.0);
    r.speed = std::clamp(to_double(f[7], 1), 0.1, 3.0);
    r.colors = uint16_t(std::clamp<int64_t>(to_int(f[8]), 0, 65535));
    if (!f[9].empty()) {
        for (const std::string& m : split(f[9], ',')) {
            if (!m.empty()) r.modules.push_back(unescape(m));
        }
    }
    r.mount = f[10] == "1";
    r.tactical = f.size() > 11 && f[11] == "1";  // (saved before Tactical Strain: not)
    r.extra_bay = f.size() > 12 && f[12] == "1";  // (and before the Droid Engineer's perks)
    r.hardened = f.size() > 13 && f[13] == "1";
    if (f.size() >= 21) {
        r.grade = clamp_grade(int(to_int(f[4])));
        r.mark = int(std::clamp<int64_t>(to_int(f[14]), -1, companion_max_mark));
        r.mark_xp = std::max(0.0, to_double(f[15], 0));
        r.lean = CompanionLean(std::clamp<int64_t>(to_int(f[16]), 0, companion_lean_count - 1));
        r.sockets = int(std::clamp<int64_t>(to_int(f[17]), 0, companion_max_sockets));
        if (!f[18].empty() || r.sockets > 0) {
            for (const std::string& a : split(f[18], ',')) r.augments.push_back(unescape(a));
        }
        r.augments.resize(size_t(r.sockets));
        for (size_t i = 0; i < r.perks.size() && i < f[19].size(); ++i) {
            const char c = f[19][i];
            r.perks[i] = c >= '0' && c <= '3' ? uint8_t(c - '0') : 0;
        }
        r.behaviors_off = uint16_t(std::clamp<int64_t>(to_int(f[20]), 0, 65535));
    } else {
        // Saved before Mks and grades (docs/COMPANIONS.md, 10): its quality
        // becomes its grade, what its traits had over that quality's stays as
        // baked-in bonuses, and its Mk waits for its owner's level (-1).
        const double q = std::clamp(to_double(f[4], 0.5), 0.0, 1.0);
        r.grade = companion_grade_from_quality(q);
        double bh = 0.9 + 0.2 * q, bd = 0.9 + 0.2 * q, bs = 1.0;  // tamed
        if (r.origin == "hatched") {
            bh = 0.85 + 0.35 * q;
            bd = 0.85 + 0.3 * q;
            bs = 0.95 + 0.1 * q;
        } else if (r.origin == "assembled") {
            bh = bd = 0.9 + 0.25 * q;
        }
        r.health = old_trait_bonus(r.health, bh, 1.0, 1.6);
        r.damage = old_trait_bonus(r.damage, bd, 1.0, 1.6);
        r.speed = old_trait_bonus(r.speed, bs, 0.9, 1.3);
        r.mark = -1;
    }
    if (r.template_id.empty()) return std::nullopt;
    migrate_droid_modules(r);
    return r;
}

std::string format_samples(std::span<const DnaSample> samples) {
    std::string out;
    for (const DnaSample& s : samples) {
        out += std::format("{}|{}|{:.4f}\n", s.id, escape(s.template_id), s.quality);
    }
    return out;
}

std::vector<DnaSample> parse_samples(std::string_view text) {
    std::vector<DnaSample> out;
    for (const std::string& line : split(text, '\n')) {
        const std::vector<std::string> f = split(line, '|');
        if (f.size() < 3 || f[1].empty()) continue;
        out.push_back({to_uint(f[0]), unescape(f[1]), std::clamp(to_double(f[2], 0.5), 0.0, 1.0)});
    }
    return out;
}

// ---------------------------------------------------------------------------
// Companions as items (docs/COMPANIONS.md, 7)

int familiar_sockets(ItemGrade grade) {
    return grade >= ItemGrade::legendary ? 3 : grade >= ItemGrade::exceptional ? 2 : 1;
}

CompanionRecord familiar_companion(const ItemDef& def, double lean_roll) {
    CompanionRecord r;
    r.template_id = def.companion;
    // A catalog egg (UseLabel = Hatch: the starter egg Beastmaster Yarsa
    // gives, admin request 241) hatches as an egg does, at its Grade
    // (Standard if none) with no sockets; a familiar unpacks.
    const bool hatched = def.use_label == "Hatch";
    r.origin = hatched ? "hatched" : "familiar";
    r.grade = def.grade.value_or(hatched ? ItemGrade::standard : ItemGrade::exceptional);
    r.sockets = hatched ? 0 : familiar_sockets(r.grade);
    r.lean = roll_companion_lean(lean_roll);
    if (!def.companion_module.empty()) r.modules.push_back(def.companion_module);
    return r;
}

std::optional<CompanionRecord> carried_companion(const ItemDef& def, const ItemInstance& inst) {
    if (!def.companion.empty()) return familiar_companion(def);
    if (!is_companion_item(def)) return std::nullopt;
    return parse_companion(item_json_field(inst.color_json, "companion"));
}

bool is_companion_item(const ItemDef& def) {
    return def.id == creature_egg_item || def.id == companion_droid_item || def.id == creature_carrier_item || !def.companion.empty();
}

// ---------------------------------------------------------------------------
// Terminal jobs

std::string job_quest_id(uint64_t id) {
    return std::format("mission:job:{}", id);
}

uint64_t job_of_quest(std::string_view quest_id) {
    constexpr std::string_view prefix = "mission:job:";
    if (!quest_id.starts_with(prefix)) return 0;
    uint64_t id = 0;
    for (const char c : quest_id.substr(prefix.size())) {
        if (c < '0' || c > '9') return 0;
        id = id * 10 + uint64_t(c - '0');
    }
    return id;
}

namespace {

std::string job_vec(Vec3 v) {
    return std::format("{} {} {}", v.x, v.y, v.z);
}

std::optional<Vec3> parse_job_vec(const std::string& text) {
    std::istringstream in(text);
    Vec3 v;
    if (!(in >> v.x >> v.y >> v.z) || !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
        return std::nullopt;
    }
    return v;
}

} // namespace

std::string format_jobs(std::span<const Job> jobs) {
    std::string out;
    const auto put = [&](std::string_view key, std::string_view value) {
        out += key;
        out += '\t';
        out += escape(value);
        out += '\n';
    };
    const auto num = [](const auto value) { return std::format("{}", value); };
    for (const Job& j : jobs) {
        put("job", num(int(j.kind)));
        put("title", j.quest.title);
        put("summary", j.quest.summary);
        put("giver", j.quest.giver);
        put("level", num(j.quest.level));
        put("credits", num(j.quest.reward.credits));
        put("experience", num(j.quest.reward.experience));
        put("target", j.target_name);
        put("waypoint", job_vec(j.waypoint));
        put("radius", num(j.radius));
        put("step", num(j.step));
        put("progress", num(j.progress));
        put("needed", num(j.needed));
        put("profession", j.profession);
        put("item", j.item);
        put("town", j.town);
        put("planet", j.planet);
        put("tier", num(j.tier));
        put("guards", num(j.guards));
        put("ambushed", j.ambushed ? "1" : "0");
        put("min_mark", num(j.min_mark));
        put("min_grade", num(j.min_grade));
        for (const QuestStep& s : j.quest.steps) {
            put("s", num(int(s.kind)));
            put("s.text", s.text);
            if (!s.target.empty()) put("s.target", s.target);
            put("s.count", num(s.count));
            if (s.where) put("s.where", job_vec(*s.where));
            put("s.radius", num(s.radius));
            if (!s.look.empty()) put("s.look", s.look);
            for (const Vec3& p : s.spots) put("s.spot", job_vec(p));
        }
    }
    return out;
}

std::vector<Job> parse_jobs(std::string_view text) {
    std::vector<Job> out;
    Job* j = nullptr;
    QuestStep* s = nullptr;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = std::min(text.find('\n', start), text.size());
        const std::string_view line = text.substr(start, end - start);
        start = end + 1;
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos) continue;
        const std::string key(line.substr(0, tab));
        const std::string value = unescape(line.substr(tab + 1));
        if (key == "job") {
            const int64_t kind = to_int(value, -1);
            s = nullptr;
            // (A capture-alive job, 13, went with taming: admin request 241.)
            if (kind < 0 || kind > int64_t(JobKind::supply_run)) {
                j = nullptr;  // (one this server doesn't know: its lines are skipped)
                continue;
            }
            j = &out.emplace_back();
            j->kind = JobKind(kind);
            j->quest.mission = true;
            continue;
        }
        if (j == nullptr) continue;
        if (key == "s") {
            const int64_t kind = to_int(value, -1);
            if (kind < 0 || kind > int64_t(QuestStepKind::emote)) {
                j = nullptr;  // (a step it can't play: the job's left out)
                out.pop_back();
                s = nullptr;
                continue;
            }
            s = &j->quest.steps.emplace_back();
            s->kind = QuestStepKind(kind);
            continue;
        }
        if (key.starts_with("s.")) {
            if (s == nullptr) continue;
            if (key == "s.text") s->text = value;
            else if (key == "s.target") s->target = value;
            else if (key == "s.count") s->count = int(std::max<int64_t>(1, to_int(value, 1)));
            else if (key == "s.where") s->where = parse_job_vec(value);
            else if (key == "s.radius") s->radius = std::max(0.0, to_double(value));
            else if (key == "s.look") s->look = value;
            else if (key == "s.spot") {
                if (const auto p = parse_job_vec(value)) s->spots.push_back(*p);
            }
            continue;
        }
        if (key == "title") j->quest.title = value;
        else if (key == "summary") j->quest.summary = value;
        else if (key == "giver") j->quest.giver = value;
        else if (key == "level") j->quest.level = int(std::clamp<int64_t>(to_int(value, 1), 1, 100));
        else if (key == "credits") j->quest.reward.credits = std::max<int64_t>(0, to_int(value));
        else if (key == "experience") j->quest.reward.experience = std::max<int64_t>(0, to_int(value));
        // (Saved before the Pace was written into the numbers, 2026-12-22: x8.)
        else if (key == "xp") j->quest.reward.experience = 8 * std::max<int64_t>(0, to_int(value));
        else if (key == "target") j->target_name = value;
        else if (key == "waypoint") j->waypoint = parse_job_vec(value).value_or(Vec3{});
        else if (key == "radius") j->radius = std::max(0.0, to_double(value, 10));
        else if (key == "step") j->step = int(std::max<int64_t>(0, to_int(value)));
        else if (key == "progress") j->progress = std::max(0.0, to_double(value));
        else if (key == "needed") j->needed = std::max(0.0, to_double(value));
        else if (key == "profession") j->profession = value;
        else if (key == "item") j->item = value;
        else if (key == "town") j->town = value;
        else if (key == "planet") j->planet = value;
        else if (key == "tier") j->tier = int(std::clamp<int64_t>(to_int(value), 0, 10));
        else if (key == "guards") j->guards = int(std::clamp<int64_t>(to_int(value), 0, 20));
        else if (key == "ambushed") j->ambushed = value == "1";
        else if (key == "min_mark") j->min_mark = int(std::clamp<int64_t>(to_int(value), 0, 10));
        else if (key == "min_grade") j->min_grade = int(std::clamp<int64_t>(to_int(value), 0, 10));
    }
    // (A job with no steps, or past its last, can't be shown or played.)
    std::erase_if(out, [](const Job& k) { return k.quest.steps.empty() || size_t(k.step) >= k.quest.steps.size(); });
    return out;
}

const FactionTerminalSide* faction_terminal_side(std::string_view kind) {
    for (const FactionTerminalSide& side : faction_terminal_sides) {
        if (side.kind == kind) return &side;
    }
    return nullptr;
}

int64_t job_reward(JobKind kind, int tier, double distance) {
    const double d = std::max(0.0, distance);
    switch (kind) {
    case JobKind::npc_mark: return int64_t(150 * std::max(1, tier) + d * 0.5);
    case JobKind::pvp_mark: return pvp_bounty_base;
    case JobKind::contraband: return int64_t(100 + d * 0.8);
    case JobKind::track: return int64_t(80 + d * 0.4);
    case JobKind::gig: return 300;
    case JobKind::craft_order: return int64_t(60 * std::max(1, tier));
    case JobKind::survey: return int64_t(120 + 80 * std::max(1, tier));
    case JobKind::faction_destroy: return int64_t(200 * std::max(1, tier) + d * 0.5);
    case JobKind::faction_recon: return int64_t(90 * std::max(1, tier) + d * 0.4);
    case JobKind::faction_dispatch: return int64_t(80 + d * 0.3);
    case JobKind::harvest: return int64_t(100 + 70 * std::max(1, tier));
    case JobKind::salvage_site: return int64_t(180 * std::max(1, tier) + d * 0.4);
    case JobKind::supply_run: return int64_t(50 * std::max(1, tier) + d * 0.1);  // an item's
    }
    return 0;
}

bool mechanical_look(std::string_view look) {
    // Its file's name: "object/mobile/shared_battle_droid.iff" -> battle_droid,
    // "override:characters/cis_inf_bdroid/cis_inf_bdroid.gltf?..." -> cis_inf_bdroid.
    look = look.substr(0, look.find('?'));
    if (const size_t slash = look.find_last_of('/'); slash != std::string_view::npos) look.remove_prefix(slash + 1);
    look = look.substr(0, look.find('.'));
    if (look.starts_with("shared_")) look.remove_prefix(7);
    const std::string stem = lower(look);
    // People dressed as a trade ("dressed_droidengineer_trainer_...") are people.
    if (stem.starts_with("dressed_")) return false;
    for (const std::string_view part :
         {"droid", "probot", "3po", "cll8", "dark_trooper", "ev_9d9", "atst", "atat", "magnaguard"}) {
        if (stem.find(part) != std::string::npos) return true;
    }
    // The astromechs: r2, r3, r4, r5 (and their colors, r2_...).
    return stem.size() >= 2 && stem[0] == 'r' && stem[1] >= '2' && stem[1] <= '5' && (stem.size() == 2 || stem[2] == '_');
}

// ---------------------------------------------------------------------------
// The bazaar

int bazaar_listing_limit(int merchant_level) {
    // Anyone's 10, and more with Merchant levels (a Merchant's perks add more).
    return 10 + std::clamp(merchant_level, 0, profession_max_level) / 5;
}

double bazaar_fee_rate(int merchant_level) {
    return 0.06 - 0.04 * std::clamp(merchant_level, 0, profession_max_level) / profession_max_level;
}

int64_t bazaar_fee(int64_t price, int merchant_level, double cut, bool halved) {
    const double rate = std::max(0.0, bazaar_fee_rate(merchant_level) - std::max(0.0, cut)) * (halved ? 0.5 : 1.0);
    return std::max<int64_t>(price > 0 ? 1 : 0, int64_t(std::llround(double(price) * rate)));
}

PriceStats price_stats(std::span<const BazaarSale> sales, std::string_view def_id) {
    PriceStats out;
    int64_t total = 0;
    for (const BazaarSale& s : sales) {
        if (s.def_id != def_id) continue;
        if (out.count == 0) {
            out.low = out.high = s.price;
        }
        out.low = std::min(out.low, s.price);
        out.high = std::max(out.high, s.price);
        out.last = s.price;
        total += s.price;
        ++out.count;
    }
    if (out.count > 0) out.average = total / out.count;
    return out;
}

std::string format_listings(std::span<const BazaarListing> listings) {
    std::string out;
    for (const BazaarListing& l : listings) {
        out += std::format("{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}\n", l.id, l.seller, escape(l.seller_name),
                           escape(l.shop), l.item.id, escape(l.item.def_id), int(l.item.grade), l.item.quantity,
                           escape(l.item.custom_name), escape(l.item.color_json), l.price, l.listed_at, l.item.mark);
    }
    return out;
}

std::vector<BazaarListing> parse_listings(std::string_view text) {
    std::vector<BazaarListing> out;
    for (const std::string& line : split(text, '\n')) {
        const std::vector<std::string> f = split(line, '|');
        if (f.size() < 12) continue;
        BazaarListing l;
        l.id = to_uint(f[0]);
        l.seller = to_uint(f[1]);
        l.seller_name = unescape(f[2]);
        l.shop = unescape(f[3]);
        l.item.id = to_uint(f[4]);
        l.item.owner_id = l.seller;
        l.item.def_id = unescape(f[5]);
        l.item.grade = saved_grade(f[6]);
        l.item.quantity = int(std::clamp<int64_t>(to_int(f[7], 1), 1, 65535));
        l.item.custom_name = unescape(f[8]);
        l.item.color_json = unescape(f[9]);
        l.price = std::clamp<int64_t>(to_int(f[10]), 1, bazaar_max_price);
        l.listed_at = to_int(f[11]);
        if (f.size() > 12) l.item.mark = clamp_mark(int(to_int(f[12])));
        move_ship_part_tier(l.item);  // (a part listed before parts took marks)
        if (l.id == 0 || l.item.def_id.empty()) continue;
        out.push_back(std::move(l));
    }
    return out;
}

std::string format_sales(std::span<const BazaarSale> sales) {
    std::string out;
    for (const BazaarSale& s : sales) {
        out += std::format("{}|{}|{}\n", escape(s.def_id), s.price, s.at);
    }
    return out;
}

std::vector<BazaarSale> parse_sales(std::string_view text) {
    std::vector<BazaarSale> out;
    for (const std::string& line : split(text, '\n')) {
        const std::vector<std::string> f = split(line, '|');
        if (f.size() < 3 || f[0].empty()) continue;
        out.push_back({unescape(f[0]), to_int(f[1]), to_int(f[2])});
    }
    return out;
}

std::vector<BazaarListing> general_store_listings(const ItemCatalog& catalog) {
    std::vector<BazaarListing> out;
    for (const ItemDef& def : catalog.all()) {
        if (!def.basic || def.cost_credits <= 0) continue;
        BazaarListing l;
        l.id = general_store_listing_base + out.size();
        l.seller_name = std::string(general_store_seller);
        l.shop = std::string(general_store_shop);
        l.item.def_id = def.id;
        // Ammo a batch at a time (Standard Tibanna Cells: 100), as a gear vendor sells it.
        l.item.quantity = def.kind == ItemKind::ammo ? def.ammo_batch : 1;
        l.price = def.cost_credits;
        out.push_back(std::move(l));
    }
    return out;
}

bool listing_matches(const BazaarListing& listing, std::string_view item_name, std::string_view query) {
    const std::string haystack = lower(item_name) + " " + lower(listing.item.def_id) + " " + lower(listing.item.custom_name) +
                                 " " + lower(listing.shop) + " " + lower(listing.seller_name);
    for (const std::string& word : split_words(lower(query))) {
        if (haystack.find(word) == std::string::npos) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Slicing

namespace {

// An item's slice as saved: its id, and ":<power>" after it if not 1.
std::string saved_slice(const ItemInstance& item) {
    const std::string& json = item.color_json;
    const size_t key = json.find("\"slice\"");
    if (key == std::string::npos) return {};
    const size_t open = json.find('"', json.find(':', key + 7) + 1);
    if (open == std::string::npos) return {};
    const size_t close = json.find('"', open + 1);
    if (close == std::string::npos) return {};
    return json.substr(open + 1, close - open - 1);
}

} // namespace

std::string item_slice(const ItemInstance& item) {
    const std::string saved = saved_slice(item);
    return saved.substr(0, saved.find(':'));
}

double item_slice_power(const ItemInstance& item) {
    const std::string saved = saved_slice(item);
    const size_t colon = saved.find(':');
    if (colon == std::string::npos) return 1.0;
    char* end = nullptr;
    const double p = std::strtod(saved.c_str() + colon + 1, &end);
    return p > 0 && p < 10 ? p : 1.0;
}

SliceDef scaled_slice(const SliceDef& slice, double power) {
    SliceDef s = slice;
    const auto more = [&](double m) { return 1.0 + (m - 1.0) * power; };
    s.damage = more(s.damage);
    s.rate = more(s.rate);
    s.heat = more(s.heat);
    s.spread = more(s.spread);
    s.range = more(s.range);
    s.reload = more(s.reload);
    for (StatModifier& m : s.modifiers) {
        m.add *= power;
        m.multiply = more(m.multiply);
    }
    return s;
}

void set_item_slice(ItemInstance& item, std::string_view slice_id, double power) {
    std::string json = item.color_json;
    if (json.empty() || json.front() != '{' || json.back() != '}') json = "{}";
    // Drop any slice already there, with the comma that joined it.
    if (const size_t key = json.find("\"slice\""); key != std::string::npos) {
        const size_t open = json.find('"', json.find(':', key + 7) + 1);
        const size_t close = open == std::string::npos ? std::string::npos : json.find('"', open + 1);
        if (close != std::string::npos) {
            size_t from = key, to = close + 1;
            if (to < json.size() && json[to] == ',') {
                ++to;
            } else if (from > 0) {
                size_t back = from - 1;
                while (back > 0 && std::isspace(static_cast<unsigned char>(json[back]))) --back;
                if (json[back] == ',') from = back;
            }
            json.erase(from, to - from);
        }
    }
    if (!slice_id.empty()) {
        const bool empty = json.find_first_not_of(" {}") == std::string::npos;
        const std::string saved = std::abs(power - 1.0) < 1e-6 ? std::string(slice_id) : std::format("{}:{:.2f}", slice_id, power);
        json.insert(json.size() - 1, std::format("{}\"slice\":\"{}\"", empty ? "" : ",", saved));
    }
    item.color_json = json;
}

void apply_slice(WeaponDef& w, const SliceDef& s) {
    w.damage *= s.damage;
    if (w.damage_final > 0) w.damage_final *= s.damage;
    // Fire rate, heat and reload as an item's RateMult, HeatMult and
    // ReloadMult (within the gun's heat caps: bug report 213; on a gun on
    // heat a quicker reload cools it faster, loadout.h apply_heat_recovery).
    apply_weapon_knob(w, "RateMult", s.rate);
    apply_weapon_knob(w, "HeatMult", s.heat);
    w.yaw_spread *= s.spread;
    w.pitch_spread *= s.spread;
    w.spread_per_shot *= s.spread;
    w.damage_transition_delay *= s.range;
    w.bolt_life *= s.range;
    apply_weapon_knob(w, "ReloadMult", s.reload);
}

void apply_slice(Gear& gear, const SliceDef& s) {
    gear.modifiers.insert(gear.modifiers.end(), s.modifiers.begin(), s.modifiers.end());
}

// ---------------------------------------------------------------------------
// Entertainer

double inspiration_strength(int entertainer_level) {
    return 0.6 + 0.4 * double(std::clamp(entertainer_level, 1, profession_max_level)) / profession_max_level;
}

int64_t performance_tips(int entertainer_level, int audience) {
    return 1 + std::clamp(entertainer_level, 0, profession_max_level) / 50 + std::clamp(audience, 0, 8);
}

double inspiration_gain(double seconds, int band_size, bool band_leader, bool flourish) {
    // Each performer past the first a quarter more (a Band Leader's a half), up to a band of four.
    const double band = double(std::clamp(band_size, 1, 4) - 1) * (band_leader ? 0.5 : 0.25);
    return std::max(0.0, seconds) * inspiration_per_second * (1 + band) * (flourish ? 2 : 1);
}

std::string format_inspiration(const Inspiration& insp) {
    if (insp.id.empty() || insp.remaining <= 0) return {};
    return std::format("{} {:.0f} {:.3f}", insp.id, insp.remaining, insp.strength);
}

std::optional<Inspiration> parse_inspiration(std::string_view text) {
    std::istringstream in{std::string(text)};
    Inspiration insp;
    if (!(in >> insp.id >> insp.remaining >> insp.strength) || insp.id.empty() || insp.remaining <= 0) {
        return std::nullopt;
    }
    insp.strength = std::clamp(insp.strength, 0.0, 1.0);
    return insp;
}

TimedEffect inspiration_effect(const InspirationDef& def, const Inspiration& insp) {
    TimedEffect e;
    e.id = "inspiration";
    e.name = "Inspired: " + def.name;
    e.remaining = e.duration = std::max(0.0, insp.remaining);
    e.flags = effect_flag::inspired;
    for (StatModifier m : def.modifiers) {
        m.add *= insp.strength;
        m.multiply = 1 + (m.multiply - 1) * insp.strength;
        e.modifiers.push_back(m);
    }
    return e;
}

std::string bounty_mark_name(double first_roll, double last_roll) {
    static constexpr std::array<std::string_view, 16> firsts{"Dorn", "Vesk", "Talla", "Krin", "Mavo", "Shera", "Brask", "Oro",
                                                             "Jhess", "Tyber", "Nalla", "Corvin", "Rusk", "Ilsa", "Garro", "Pell"};
    static constexpr std::array<std::string_view, 14> lasts{"Rask", "Vantor", "Oskane", "Drell", "Mokk", "Sarn", "Tevari",
                                                            "Hoult", "Brennick", "Zayne", "Quell", "Marrow", "Kesh", "Dunmore"};
    const auto pick = [](const auto& list, double roll) {
        return list[std::min(list.size() - 1, size_t(std::clamp(roll, 0.0, 1.0) * double(list.size())))];
    };
    return std::format("{} {}", pick(firsts, first_roll), pick(lasts, last_roll));
}

static constexpr std::array<std::string_view, 12> quarry_names{"Old Scar",  "Ironhide",  "Red Fang",   "Bone-Eater",
                                                               "Greymane",  "Nightstalker", "Broken Horn", "Ashback",
                                                               "Longtooth", "Dune Ghost", "Splitclaw",  "the Widowmaker"};

std::string quarry_name(double roll) {
    return std::string(
        quarry_names[std::min(quarry_names.size() - 1, size_t(std::clamp(roll, 0.0, 1.0) * double(quarry_names.size())))]);
}

std::string quarry_base_name(std::string_view titled) {
    // One of the names quarry_name gives, followed by nothing or by " the
    // <kind>" (as many times as it grew): that name ("the Widowmaker" starts
    // with "the", so known names first, the longest that fits).
    std::string_view best;
    for (const std::string_view n : quarry_names) {
        if (titled.starts_with(n) && (titled.size() == n.size() || titled.substr(n.size()).starts_with(" the ")) &&
            n.size() > best.size()) {
            best = n;
        }
    }
    if (!best.empty()) return std::string(best);
    // Another name: up to its first " the ".
    const size_t cut = titled.find(" the ");
    return std::string(cut == std::string_view::npos ? titled : titled.substr(0, cut));
}

std::string format_posted_bounties(std::span<const PostedBounty> bounties) {
    std::string out;
    for (const PostedBounty& b : bounties) {
        out += std::format("{}\t{}\t{}\t{}\t{}\n", b.poster, b.poster_name, b.target, b.amount, b.expires);
    }
    return out;
}

std::vector<PostedBounty> parse_posted_bounties(std::string_view text) {
    std::vector<PostedBounty> out;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view line = text.substr(start, end - start);
        start = end + 1;
        std::vector<std::string> f;
        size_t a = 0;
        while (true) {
            const size_t b = line.find('\t', a);
            f.emplace_back(line.substr(a, b == std::string_view::npos ? std::string_view::npos : b - a));
            if (b == std::string_view::npos) break;
            a = b + 1;
        }
        if (f.size() != 5) continue;
        try {
            out.push_back({std::stoull(f[0]), f[1], f[2], std::stoll(f[3]), std::stoll(f[4])});
        } catch (const std::exception&) {
            continue;  // (a damaged line)
        }
    }
    return out;
}

double ability_potency(const AbilityDef& a, const CharacterStats& stats) {
    if (a.profession == "doctor" && a.effect == AbilityEffect::heal) return stats.heal_given;
    // (Not Saber Throw: that's the saber's, J7's balance.)
    if (a.force > 0 && (a.effect == AbilityEffect::heal_area || a.effect == AbilityEffect::choke ||
                        a.effect == AbilityEffect::lightning || a.effect == AbilityEffect::force_push ||
                        a.effect == AbilityEffect::force_pull)) {
        return stats.force_power;
    }
    return 1.0;
}

double ability_cooldown_for(const AbilityDef& a, const CharacterStats& stats) {
    return a.cooldown * stats.ability_cooldown * (a.profession == "doctor" ? stats.doctor_cooldown : 1.0);
}

}  // namespace swbfo::core
