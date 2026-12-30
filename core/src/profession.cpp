#include "swbfo/core/profession.h"

#include <cmath>
#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <map>
#include <sstream>
#include <stdexcept>

namespace swbfo::core {

namespace {

constexpr std::array<std::string_view, 6> category_names{"armor", "weapon", "gathering",
                                                         "crafting", "specialist", "companion"};

bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

bool truthy(std::string_view v) {
    return same(v, "true") || same(v, "yes") || v == "1";
}

std::vector<std::string> split_list(std::string_view text) {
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

WeaponModifier parse_weapon_modifier(const std::string& text, const std::string& where) {
    static constexpr std::array<std::pair<std::string_view, WeaponModifier::Field>, size_t(WeaponModifier::last_field) + 1>
        fields_by_name{{
            {"spread", WeaponModifier::spread},
            {"heat", WeaponModifier::heat},
            {"reload", WeaponModifier::reload},
            {"recovery", WeaponModifier::recovery},
            {"range", WeaponModifier::range},
            {"speed", WeaponModifier::speed},
            {"lunge", WeaponModifier::lunge},
            {"disrupt", WeaponModifier::disrupt},
            {"velocity", WeaponModifier::velocity},
            {"headshot", WeaponModifier::headshot},
            {"crit", WeaponModifier::crit},
            {"vehicle", WeaponModifier::vehicle},
            {"shield", WeaponModifier::shield},
            {"swap", WeaponModifier::swap},
            {"recoil", WeaponModifier::recoil},
            {"aim", WeaponModifier::aim},
            {"reach", WeaponModifier::reach},
            {"bloom", WeaponModifier::bloom},
            {"body", WeaponModifier::body},
            {"blast", WeaponModifier::blast},
            {"blast_damage", WeaponModifier::blast_damage},
            {"effect", WeaponModifier::effect},
            {"carry", WeaponModifier::carry},
            {"holster_cool", WeaponModifier::holster_cool},
            {"flank", WeaponModifier::flank},
            {"guard", WeaponModifier::guard},
            {"block", WeaponModifier::block},
            {"parry", WeaponModifier::parry},
            {"combo", WeaponModifier::combo},
            {"ricochet", WeaponModifier::ricochet},
            {"pierce", WeaponModifier::pierce},
            {"proximity", WeaponModifier::proximity},
            {"deflect", WeaponModifier::deflect},
            {"knockback", WeaponModifier::knockback},
            {"sprint_reload", WeaponModifier::sprint_reload},
            {"roll_fire", WeaponModifier::roll_fire},
            {"holster_reload", WeaponModifier::holster_reload},
            {"riposte", WeaponModifier::riposte},
            {"unblockable", WeaponModifier::unblockable},
        }};
    std::istringstream fields(text);
    std::string name, op;
    double value = 0;
    if (!(fields >> name >> op >> value) || (op != "*" && op != "+")) {
        throw std::runtime_error(where + ": Weapon is \"<field> * <n>\" (or \"<field> + <n>\" for ricochet, pierce, proximity, deflect, knockback and the switches), not \"" + text + "\"");
    }
    for (const auto& [n, f] : fields_by_name) {
        if (same(n, name)) {
            if (WeaponModifier::additive(f) != (op == "+")) {
                throw std::runtime_error(where + ": weapon handling " + name + " is " +
                                         (WeaponModifier::additive(f) ? "added (+)" : "multiplied (*)"));
            }
            return {f, value};
        }
    }
    throw std::runtime_error(where + ": unknown weapon handling " + name);
}

// "Modifier = <stat> ..." and "Weapon = <field> * <n>" lines with a prefix
// (only "" now: a perk's).
void read_perk(const Ini::Section& section, std::string_view prefix, ProfessionPerk& perk, const std::string& where) {
    for (const auto& [key, value] : section.values) {
        if (!(key.size() > prefix.size() && same(std::string_view(key).substr(0, prefix.size()), prefix))) {
            continue;
        }
        const std::string_view rest = std::string_view(key).substr(prefix.size());
        if (same(rest, "Modifier")) {
            perk.stats.push_back(parse_stat_modifier(value, where));
        } else if (same(rest, "Weapon")) {
            perk.weapons.push_back(parse_weapon_modifier(value, where));
        }
    }
}

void add_perk(ProfessionPerk& to, const ProfessionPerk& from, int times = 1) {
    for (int i = 0; i < times; ++i) {
        to.stats.insert(to.stats.end(), from.stats.begin(), from.stats.end());
        to.weapons.insert(to.weapons.end(), from.weapons.begin(), from.weapons.end());
    }
}

int armor_weight(std::string_view armor_class) {
    if (armor_class == "light") return 1;
    if (armor_class == "medium") return 2;
    if (armor_class == "heavy") return 3;
    return 0;
}

} // namespace

std::optional<ProfessionCategory> profession_category_from_name(std::string_view name) {
    for (size_t i = 0; i < category_names.size(); ++i) {
        if (same(category_names[i], name)) {
            return ProfessionCategory(i);
        }
    }
    return std::nullopt;
}

std::string_view profession_category_name(ProfessionCategory category) {
    return category_names[size_t(category)];
}

std::string_view perk_pool_name(PerkPool pool) {
    return pool == PerkPool::combat ? "combat" : "noncombat";
}

ProfessionPerk parse_perk_changes(const Ini::Section& s, const std::string& where) {
    ProfessionPerk changes;
    read_perk(s, "", changes, where);
    return changes;
}

TriggeredPerk parse_triggered_perk(const Ini::Section& s, const std::string& id, const std::string& name,
                                   const ProfessionPerk& changes, const std::string& at) {
    const std::string trigger_name = s.get("Trigger").value_or("");
    const auto trigger = perk_trigger_from_name(trigger_name);
    if (!trigger) {
        throw std::runtime_error(at + ": perk " + id + ": unknown Trigger " + trigger_name);
    }
    TriggeredPerk t;
    t.id = id;
    t.name = name;
    t.trigger = *trigger;
    t.after = s.number("After", 0);
    t.below = s.number("Below", 0);
    t.within = s.number("Within", 0);
    t.chain = s.number("Chain", 0);
    t.chance = std::clamp(s.number("Chance", 1), 0.0, 1.0);
    t.aimed = truthy(s.get("Aimed").value_or("false"));
    t.mark = s.number("Mark", 0);
    t.duration = s.number("Duration", 0);
    t.cooldown = s.number("Cooldown", 0);
    t.stamina = s.number("Stamina", 0);
    t.shield = s.number("Shield", 0);
    t.cool = s.number("Cool", 0);
    t.reload = truthy(s.get("Reload").value_or("false"));
    t.recharge = truthy(s.get("Recharge").value_or("false"));
    t.cloak = s.number("Cloak", 0);
    t.crit = truthy(s.get("Crit").value_or("false"));
    t.target_duration = s.number("TargetDuration", 0);
    t.damage_taken = s.number("DamageTaken", 1);
    t.resist = s.number("Resist", 0);
    t.one_hit = truthy(s.get("OneHit").value_or("false"));
    t.once_per_life = truthy(s.get("OncePerLife").value_or("false"));
    t.headshot = truthy(s.get("Headshot").value_or("false"));
    t.hits = std::max(0, int(s.number("Hits", 0)));
    t.damage = s.number("Damage", 1);
    t.fuel = s.number("Fuel", 0);
    t.ally_radius = s.number("AllyRadius", 0);
    t.ally_duration = s.number("AllyDuration", 0);
    for (const auto& [key, value] : s.values) {
        if (same(key, "TargetModifier")) t.target.push_back(parse_stat_modifier(value, at));
        if (same(key, "AllyModifier")) t.ally.push_back(parse_stat_modifier(value, at));
    }
    if (t.duration > 0 && t.cooldown > 0) {
        throw std::runtime_error(at + ": perk " + id + ": a Duration or a Cooldown, not both");
    }
    // Stances hold while they last; anything else needs a time
    // for its modifiers to last.
    const bool lasting = !changes.empty() || t.damage_taken != 1 || t.resist != 0;
    if (lasting && !is_stance(t.trigger) && t.trigger != PerkTrigger::unhit &&
        t.trigger != PerkTrigger::low_health && t.duration <= 0) {
        throw std::runtime_error(at + ": perk " + id + " needs a Duration for what it changes");
    }
    if (!lasting && t.stamina == 0 && t.shield == 0 && t.cool == 0 && !t.reload && !t.recharge &&
        t.cloak == 0 && t.mark == 0 && !t.crit && t.target.empty() &&
        t.damage == 1 && t.fuel == 0 && t.ally.empty()) {
        throw std::runtime_error(at + ": perk " + id + "'s Trigger does nothing");
    }
    if ((t.aimed || t.mark > 0) && t.trigger != PerkTrigger::hit) {
        throw std::runtime_error(at + ": perk " + id + ": Aimed and Mark are a hit's");
    }
    if ((t.headshot || t.hits > 0) && t.trigger != PerkTrigger::hit) {
        throw std::runtime_error(at + ": perk " + id + ": Headshot and Hits are a hit's");
    }
    if ((t.damage != 1) != (t.trigger == PerkTrigger::opening)) {
        throw std::runtime_error(at + ": perk " + id + ": Damage is an opening's, and an opening needs it");
    }
    if (!t.ally.empty() && (t.ally_radius <= 0 || t.ally_duration <= 0)) {
        throw std::runtime_error(at + ": perk " + id + "'s AllyModifier needs an AllyRadius and an AllyDuration");
    }
    if (!t.target.empty() && t.target_duration <= 0) {
        throw std::runtime_error(at + ": perk " + id + "'s TargetModifier needs a TargetDuration");
    }
    return t;
}

void ProfessionBook::load(const std::filesystem::path& path) {
    parse(Ini::load(path), path.string());
}

void ProfessionBook::parse(const Ini& ini, const std::string& where) {
    professions_.clear();
    for (const Ini::Section& s : ini.sections()) {
        if (s.name.empty() && s.values.empty()) {
            continue;  // before the first section
        }
        if (same(s.name, "curve")) {
            curve_.base = s.number("Base", curve_.base);
            curve_.per_level = s.number("PerLevel", curve_.per_level);
            curve_.square = s.number("Square", curve_.square);
            curve_.doubles_from = s.number("DoublesFrom", curve_.doubles_from);
            curve_.doubles_every = s.number("DoublesEvery", curve_.doubles_every);
            if (s.get("Pace") || s.get("BattlePace")) {
                throw std::runtime_error(where + ": [curve] Pace and BattlePace are gone: every amount is written "
                                                 "as granted (docs/XP_BALANCE.md, 4.1)");
            }
            if (curve_.base <= 0 || curve_.per_level < 0 || curve_.square < 0 || curve_.doubles_every < 0) {
                throw std::runtime_error(where + ": [curve] needs Base > 0, and PerLevel, Square and DoublesEvery >= 0");
            }
            fill_totals();
        } else if (same(s.name, "profession")) {
            ProfessionDef def;
            def.id = s.get("Id").value_or("");
            if (def.id.empty()) {
                throw std::runtime_error(where + ": a [profession] without an Id");
            }
            if (find(def.id) != nullptr) {
                throw std::runtime_error(where + ": profession " + def.id + " twice");
            }
            const std::string at = where + " (" + def.id + ")";
            def.name = s.get("Name").value_or(def.id);
            def.description = s.get("Description").value_or("");
            const std::string category = s.get("Category").value_or("");
            const auto cat = profession_category_from_name(category);
            if (!cat) {
                throw std::runtime_error(at + ": unknown Category " + category);
            }
            def.category = *cat;
            def.wave = s.get("Wave").value_or("7A");
            def.available = truthy(s.get("Available").value_or("true"));
            if (const auto a = s.get("Archetypes")) {
                def.archetypes = split_list(*a);
                for (const std::string& id : def.archetypes) {
                    if (!weapon_archetype_from_name(id)) {
                        throw std::runtime_error(at + ": unknown weapon archetype " + id);
                    }
                }
            }
            def.armor_class = s.get("ArmorClass").value_or("");
            if (def.category == ProfessionCategory::armor && def.armor_class != "none" &&
                armor_weight(def.armor_class) == 0) {
                throw std::runtime_error(at + ": an armor profession's ArmorClass is none, light, medium or heavy");
            }
            def.earns = s.get("Earns").value_or("");
            // Its pool: weapons and armor fight; gathering and crafting don't;
            // a specialist or companion profession says (Pool = combat or noncombat).
            const bool fights = def.category == ProfessionCategory::weapon || def.category == ProfessionCategory::armor ||
                                def.category == ProfessionCategory::specialist ||
                                def.category == ProfessionCategory::companion;
            const std::string pool = s.get("Pool").value_or(fights ? "combat" : "noncombat");
            if (pool != "combat" && pool != "noncombat") {
                throw std::runtime_error(at + ": Pool is combat or noncombat");
            }
            def.pool = pool == "combat" ? PerkPool::combat : PerkPool::noncombat;
            def.first_perk_level = int(s.number("FirstPerk", perk_levels[0]));
            if (def.first_perk_level != 1 && def.first_perk_level != perk_levels[0]) {
                throw std::runtime_error(at + ": FirstPerk is 1 or 5");
            }
            def.unlock = s.get("Unlock").value_or("");
            professions_.push_back(std::move(def));
        } else if (same(s.name, "perk")) {
            if (professions_.empty()) {
                throw std::runtime_error(where + ": a [perk] before any [profession]");
            }
            ProfessionDef& def = professions_.back();
            const std::string at = where + " (" + def.id + ")";
            ProfessionPerkDef perk;
            perk.id = s.get("Id").value_or("");
            if (perk.id.empty()) {
                throw std::runtime_error(at + ": a [perk] without an Id");
            }
            if (find_perk(perk.id) != nullptr) {
                throw std::runtime_error(at + ": perk " + perk.id + " twice");
            }
            perk.level = int(s.number("Level", 0));
            const auto tiers = def.perk_tiers();
            if (std::find(tiers.begin(), tiers.end(), perk.level) == tiers.end()) {
                throw std::runtime_error(std::format("{}: perk {}'s Level is {}, 25, 45, 65 or 85", at, perk.id,
                                                     def.first_perk_level));
            }
            for (const auto& [key, value] : s.values) {
                if (same(key, "Ability")) perk.abilities.push_back(value);
                if (same(key, "Grants")) perk.grants.push_back(value);
                if (same(key, "Bonus")) {
                    const size_t sp = value.find_last_of(" \t");
                    char* end = nullptr;
                    const std::string num = sp == std::string::npos ? std::string() : value.substr(sp + 1);
                    const double v = num.empty() ? 0.0 : std::strtod(num.c_str(), &end);
                    if (sp == std::string::npos || end == nullptr || *end != '\0') {
                        throw std::runtime_error(at + ": perk " + perk.id + "'s Bonus is <key> <number>");
                    }
                    std::string k = value.substr(0, sp);
                    while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
                    perk.bonuses.emplace_back(std::move(k), v);
                }
            }
            const std::string choice = s.get("Choice").value_or("");
            if (choice != "A" && choice != "B") {
                throw std::runtime_error(at + ": perk " + perk.id + "'s Choice is A or B");
            }
            perk.choice = choice[0];
            perk.name = s.get("Name").value_or(perk.id);
            perk.description = s.get("Description").value_or("");
            perk.needs = s.get("Needs").value_or("");
            if (!perk.needs.empty() && perk.needs != "trigger" && perk.needs != "mechanic") {
                throw std::runtime_error(at + ": perk " + perk.id + "'s Needs is trigger or mechanic");
            }
            if (const auto a = s.get("Archetypes")) {
                perk.archetypes = split_list(*a);
                for (const std::string& id : perk.archetypes) {
                    if (std::find(def.archetypes.begin(), def.archetypes.end(), id) == def.archetypes.end()) {
                        throw std::runtime_error(at + ": perk " + perk.id + " is for " + id + ", not " + def.id + "'s");
                    }
                }
            }
            read_perk(s, "", perk.perk, at);
            if (s.get("Trigger")) {
                if (!perk.needs.empty()) {
                    throw std::runtime_error(at + ": perk " + perk.id + " has a Trigger and Needs");
                }
                perk.trigger = parse_triggered_perk(s, perk.id, perk.name, perk.perk, at);
            }
            def.perks.push_back(std::move(perk));
        } else {
            throw std::runtime_error(where + ": unknown section [" + s.name + "]");
        }
    }
    for (ProfessionDef& def : professions_) {
        if (!def.chooses()) {
            continue;
        }
        std::stable_sort(def.perks.begin(), def.perks.end(), [](const ProfessionPerkDef& a, const ProfessionPerkDef& b) {
            return a.level != b.level ? a.level < b.level : a.choice < b.choice;
        });
        // Two at each level: an A and a B.
        for (const int level : def.perk_tiers()) {
            int a = 0, b = 0;
            for (const ProfessionPerkDef& perk : def.perks) {
                if (perk.level == level) (perk.choice == 'A' ? a : b) += 1;
            }
            if (a != 1 || b != 1) {
                throw std::runtime_error(std::format("{} ({}): level {} needs one perk A and one perk B", where, def.id,
                                                     level));
            }
        }
    }
}

const ProfessionDef* ProfessionBook::find(std::string_view id) const {
    for (const ProfessionDef& def : professions_) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

const ProfessionPerkDef* ProfessionBook::find_perk(std::string_view id, const ProfessionDef** owner) const {
    for (const ProfessionDef& def : professions_) {
        for (const ProfessionPerkDef& perk : def.perks) {
            if (perk.id == id) {
                if (owner != nullptr) *owner = &def;
                return &perk;
            }
        }
    }
    return nullptr;
}

const ProfessionDef* ProfessionBook::for_archetype(std::string_view archetype) const {
    if (archetype.empty()) return nullptr;
    for (const ProfessionDef& def : professions_) {
        if (std::find(def.archetypes.begin(), def.archetypes.end(), archetype) != def.archetypes.end()) {
            return &def;
        }
    }
    return nullptr;
}

const ProfessionDef* ProfessionBook::for_armor(std::string_view armor_class) const {
    for (const ProfessionDef& def : professions_) {
        if (def.category == ProfessionCategory::armor && def.armor_class == armor_class) {
            return &def;
        }
    }
    return nullptr;
}

int64_t XpCurve::step(int level) const {
    if (level >= profession_max_level) return 0;
    const double l = double(std::max(1, level));
    double xp = base + per_level * (l - 1.0) + square * l * l;
    if (doubles_every > 0) xp += std::pow(2.0, (l - doubles_from) / doubles_every);
    return int64_t(std::llround(xp));
}

int64_t XpCurve::total(int level) const {
    level = std::clamp(level, 1, profession_max_level);
    int64_t sum = 0;
    for (int l = 1; l < level; ++l) sum += step(l);
    return sum;
}

int64_t map_xp_level_for_level(int64_t xp, const XpCurve& from, const XpCurve& to) {
    if (xp <= 0) return xp;
    const int64_t from_top = from.total(profession_max_level);
    const int64_t to_top = to.total(profession_max_level);
    if (xp >= from_top) {
        return to_top + int64_t(std::llround(double(xp - from_top) * double(to_top) / double(from_top)));
    }
    int level = 1;
    while (level < profession_max_level && xp >= from.total(level + 1)) ++level;
    const double share = double(xp - from.total(level)) / double(from.step(level));
    // (Rounded down, so never into the next level.)
    return to.total(level) + int64_t(std::floor(share * double(to.step(level))));
}

int64_t level_unit_xp(int level) {
    const int l = std::clamp(level, 1, content_top_level);
    return int64_t(std::llround(1.3 * (28.0 + 8.3 * double(l))));
}

double level_gap_share(int profession_level, int content_level) {
    if (content_level <= 0) return 1.0;
    const int gap = std::min(profession_level, content_top_level) - content_level;
    return gap <= 5 ? 1.0 : std::max(0.1, 1.0 - 0.1 * double(gap - 5));
}

int64_t level_gap_xp(int64_t xp, int profession_level, int content_level) {
    const double share = level_gap_share(profession_level, content_level);
    if (xp <= 0 || share >= 1.0) return xp;
    return std::max(xp_floor(xp), int64_t(std::llround(double(xp) * share)));
}

void ProfessionBook::fill_totals() {
    int64_t sum = 0;
    totals_[0] = 0;
    for (int l = 1; l <= profession_max_level; ++l) {
        totals_[size_t(l)] = sum;
        sum += curve_.step(l);
    }
}

int64_t ProfessionBook::xp_to_next(int level) const {
    return curve_.step(level);
}

int64_t ProfessionBook::xp_for_level(int level) const {
    return totals_[size_t(std::clamp(level, 1, profession_max_level))];
}

int ProfessionBook::level_for(int64_t xp) const {
    int level = 1;
    while (level < profession_max_level && xp >= xp_for_level(level + 1)) {
        ++level;
    }
    return level;
}

int64_t profession_xp(std::span<const ProfessionProgress> progress, std::string_view id) {
    for (const ProfessionProgress& p : progress) {
        if (p.id == id) return p.xp;
    }
    return 0;
}

int64_t add_profession_xp(std::vector<ProfessionProgress>& progress, std::string_view id, int64_t xp) {
    for (ProfessionProgress& p : progress) {
        if (p.id == id) {
            p.xp = std::max<int64_t>(0, p.xp + xp);
            return p.xp;
        }
    }
    progress.push_back({std::string(id), std::max<int64_t>(0, xp)});
    return progress.back().xp;
}

const ProfessionProgress* find_progress(std::span<const ProfessionProgress> progress, std::string_view id) {
    for (const ProfessionProgress& p : progress) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

ProfessionProgress& progress_for(std::vector<ProfessionProgress>& progress, std::string_view id) {
    for (ProfessionProgress& p : progress) {
        if (p.id == id) return p;
    }
    progress.push_back({std::string(id)});
    return progress.back();
}

int learned_count(const ProfessionDef&, const ProfessionProgress& progress) {
    return int(progress.perks.size());
}

int perks_learned(const ProfessionBook& book, std::span<const ProfessionProgress> progress, PerkPool pool) {
    int count = 0;
    for (const ProfessionProgress& p : progress) {
        if (const ProfessionDef* def = book.find(p.id); def != nullptr && def->pool == pool) {
            count += learned_count(*def, p);
        }
    }
    return count;
}

double perk_bonus(const ProfessionBook& book, std::span<const std::string> perks, std::string_view key) {
    double total = 0.0;
    for (const std::string& id : perks) {
        if (const ProfessionPerkDef* perk = book.find_perk(id)) {
            for (const auto& [k, v] : perk->bonuses) {
                if (k == key) total += v;
            }
        }
    }
    return total;
}

double perk_bonus(const ProfessionBook& book, std::span<const ProfessionProgress> progress, std::string_view profession,
                  std::string_view key) {
    const ProfessionProgress* p = find_progress(progress, profession);
    return p == nullptr ? 0.0 : perk_bonus(book, std::span<const std::string>(p->perks), key);
}

bool has_grant(const ProfessionBook& book, std::span<const ProfessionProgress> progress, std::string_view profession,
               std::string_view grant) {
    const ProfessionProgress* p = find_progress(progress, profession);
    if (p == nullptr) return false;
    for (const std::string& id : p->perks) {
        const ProfessionPerkDef* perk = book.find_perk(id);
        if (perk != nullptr && std::find(perk->grants.begin(), perk->grants.end(), grant) != perk->grants.end()) {
            return true;
        }
    }
    return false;
}

bool licensed(const ProfessionBook& book, std::span<const ProfessionProgress> progress, std::string_view id) {
    const ProfessionDef* def = book.find(id);
    if (def == nullptr || !def->available) return false;
    if (def->category == ProfessionCategory::weapon || def->category == ProfessionCategory::armor) return true;
    if (!def->chooses()) return false;  // (nothing to learn)
    // A licence tier (FirstPerk = 1): one of its level-1 perks; else none needed.
    if (def->first_perk_level > 1) return true;
    const ProfessionProgress* p = find_progress(progress, id);
    if (p == nullptr) return false;
    return std::any_of(p->perks.begin(), p->perks.end(), [&](const std::string& known) {
        const ProfessionPerkDef* perk = book.find_perk(known);
        return perk != nullptr && perk->level == def->first_perk_level;
    });
}

namespace {

TrainResult refused(std::string message) {
    return {false, 0, std::move(message)};
}

std::string full_message(const ProfessionBook& book, std::span<const ProfessionProgress> progress, PerkPool pool) {
    return std::format("You know {} of {} {} perks already: give one up first.", perks_learned(book, progress, pool),
                       perk_cap, pool == PerkPool::combat ? "combat" : "non-combat");
}

} // namespace

TrainResult learn_perk(const ProfessionBook& book, std::vector<ProfessionProgress>& progress, std::string_view perk_id,
                       int64_t credits) {
    const ProfessionDef* def = nullptr;
    const ProfessionPerkDef* perk = book.find_perk(perk_id, &def);
    if (perk == nullptr || !def->available) {
        return refused("There's no such perk.");
    }
    const ProfessionProgress* mine = find_progress(progress, def->id);
    if (book.level_for(mine ? mine->xp : 0) < perk->level) {
        return refused(std::format("{} needs {} level {}.", perk->name, def->name, perk->level));
    }
    if (mine != nullptr) {
        for (const std::string& known : mine->perks) {
            const ProfessionPerkDef* other = book.find_perk(known);
            if (other == perk) {
                return refused(std::format("You know {} already.", perk->name));
            }
            if (other != nullptr && other->level == perk->level) {
                return refused(std::format("You know {} at level {}: give it up to learn {}.", other->name, perk->level,
                                           perk->name));
            }
        }
    }
    if (perks_learned(book, progress, def->pool) >= perk_cap) {
        return refused(full_message(book, progress, def->pool));
    }
    const bool paid_before = mine != nullptr && std::find(mine->paid_perks.begin(), mine->paid_perks.end(), perk->id) !=
                                                    mine->paid_perks.end();
    const int64_t cost = paid_before ? 0 : perk_cost(perk->level);
    if (credits < cost) {
        return refused(std::format("{} Cr to learn {}.", cost, perk->name));
    }
    ProfessionProgress& p = progress_for(progress, def->id);
    p.perks.push_back(perk->id);
    if (!paid_before) p.paid_perks.push_back(perk->id);
    return {true, cost,
            cost > 0 ? std::format("Learned {} ({}) for {} Cr", perk->name, def->name, cost)
                     : std::format("Learned {} ({})", perk->name, def->name)};
}

TrainResult forget(const ProfessionBook& book, std::vector<ProfessionProgress>& progress, std::string_view id) {
    const ProfessionDef* def = nullptr;
    if (const ProfessionPerkDef* perk = book.find_perk(id, &def)) {
        for (ProfessionProgress& p : progress) {
            if (p.id != def->id) continue;
            const auto it = std::find(p.perks.begin(), p.perks.end(), perk->id);
            if (it == p.perks.end()) break;
            p.perks.erase(it);
            return {true, 0, std::format("Gave up {} ({})", perk->name, def->name)};
        }
        return refused(std::format("You don't know {}.", perk->name));
    }
    return refused("There's nothing like that to give up.");
}

std::vector<std::string> routed_professions(const ProfessionBook& book, const Loadout& loadout) {
    std::vector<std::string> out;
    // A real weapon first (primary, then sidearm); fists only with none.
    const ProfessionDef* weapon_def = nullptr;
    for (const bool fists : {false, true}) {
        for (const int slot : {primary_slot, sidearm_slot}) {
            const WeaponDef* w = weapon_in_slot(loadout, slot);
            if (w == nullptr || is_unarmed(*w) != fists) continue;
            if ((weapon_def = book.for_archetype(w->archetype)) != nullptr) break;
        }
        if (weapon_def != nullptr) break;
    }
    if (weapon_def != nullptr) out.push_back(weapon_def->id);
    if (const ProfessionDef* def = book.for_armor(loadout.armor_class.empty() ? "none" : loadout.armor_class)) {
        out.push_back(def->id);
    }
    return out;
}

int combat_level(const ProfessionBook& book, const Loadout& loadout, std::span<const ProfessionProgress> progress) {
    int sum = 0, count = 0;
    for (const std::string& id : routed_professions(book, loadout)) {
        sum += book.level_for(profession_xp(progress, id));
        ++count;
    }
    return count == 0 ? 1 : std::max(1, (sum + count / 2) / count);
}

double level_damage_factor(int attacker_level, int victim_level) {
    return std::max(level_damage_floor, 1.0 + level_damage_step * double(attacker_level - victim_level));
}

double world_growth(int level) {
    return (world_growth_base + std::clamp(level, 1, 100)) / (world_growth_base + world_growth_reference);
}

double gear_growth(int level) {
    return (1.0 + 0.01 * std::clamp(level, 1, 100)) / (1.0 + 0.01 * world_growth_reference);
}

double combat_level_bonus(int level) {
    return std::max(1.0, world_growth(level) / gear_growth(level));
}

const ProfessionDef* mark_profession(const ProfessionBook& book, const ItemDef& def) {
    if (def.kind == ItemKind::weapon) return book.for_archetype(weapon_archetype_info(def.archetype).id);
    if (def.kind == ItemKind::armor) return book.for_armor(def.armor_class);
    if (def.kind == ItemKind::ship_part) return book.find("pilot");  // a ship part's: its pilot's
    if (is_line_garb(def)) return book.find(def.garb_line);          // Doctor's or Force garb: its wearer's
    return nullptr;
}

int level_for_item(const ProfessionBook& book, const ItemDef& def, std::span<const ProfessionProgress> progress) {
    if (const ProfessionDef* p = mark_profession(book, def)) {
        return book.level_for(profession_xp(progress, p->id));
    }
    int level = 1;
    for (const ProfessionProgress& p : progress) {
        level = std::max(level, book.level_for(p.xp));
    }
    return level;
}

bool can_use_mark(const ProfessionBook& book, const ItemDef& def, int mark,
                  std::span<const ProfessionProgress> progress) {
    return clamp_mark(mark) == 0 || level_for_item(book, def, progress) >= mark_level(mark);
}

int quartermaster_gear_mark(const ProfessionBook& book, const ItemDef& def,
                            std::span<const ProfessionProgress> progress) {
    return clamp_mark(level_for_item(book, def, progress) / 10);
}

int64_t perk_cost(int level) {
    if (level <= 1) return 0;
    if (level <= 25) return 500;
    if (level <= 50) return 2500;
    if (level <= 75) return 7500;
    return 20000;
}

ProfessionPerk profession_perks(const ProfessionDef& def, const ProfessionProgress& progress, int level) {
    ProfessionPerk perk;
    for (const ProfessionPerkDef& p : def.perks) {
        if (p.needs.empty() && !p.trigger && p.level <= level &&
            std::find(progress.perks.begin(), progress.perks.end(), p.id) != progress.perks.end()) {
            add_perk(perk, p.perk);
        }
    }
    return perk;
}

void apply_profession_perks(Loadout& loadout, const ProfessionBook& book, std::span<const ProfessionProgress> progress) {
    Gear perks{"specializations", "specialization", {}};
    const std::string armor = loadout.armor_class.empty() ? "none" : loadout.armor_class;
    // (Its weapons' signatures stay: they're the weapons' own, not trained.)
    std::erase_if(loadout.triggered, [](const TriggeredPerk& p) { return !p.signature; });
    for (const ProfessionProgress& mine : progress) {
        const ProfessionDef* def = book.find(mine.id);
        if (def == nullptr || !def->available) {
            continue;
        }
        if (def->category == ProfessionCategory::armor && def->armor_class != armor) {
            continue;  // trained for other armor than this loadout's
        }
        if (!licensed(book, progress, def->id)) {
            continue;  // not licensed: none of it
        }
        if (def->category == ProfessionCategory::weapon &&
            std::none_of(loadout.weapons.begin(), loadout.weapons.end(), [&](const std::optional<WeaponDef>& w) {
                return w && std::find(def->archetypes.begin(), def->archetypes.end(), w->archetype) !=
                                def->archetypes.end();
            })) {
            continue;  // none of its weapons carried
        }
        const int level = book.level_for(mine.xp);
        const ProfessionPerk perk = profession_perks(*def, mine, level);
        perks.modifiers.insert(perks.modifiers.end(), perk.stats.begin(), perk.stats.end());
        // Handling, each perk's to the weapons it's for (its own, or all the profession's).
        std::vector<std::pair<const std::vector<std::string>*, const std::vector<WeaponModifier>*>> handling;
        for (const ProfessionPerkDef& p : def->perks) {
            if (p.needs.empty() && !p.trigger && p.level <= level && !p.perk.weapons.empty() &&
                std::find(mine.perks.begin(), mine.perks.end(), p.id) != mine.perks.end()) {
                handling.push_back({p.archetypes.empty() ? &def->archetypes : &p.archetypes, &p.perk.weapons});
            }
        }
        // (An armor profession's perks handle every weapon: Tactical Swap.)
        const bool every_weapon = def->category == ProfessionCategory::armor;
        for (const auto& [archetypes, mods] : handling) {
            for (std::optional<WeaponDef>& w : loadout.weapons) {
                if (!w || (!every_weapon &&
                           std::find(archetypes->begin(), archetypes->end(), w->archetype) == archetypes->end())) {
                    continue;
                }
                for (const WeaponModifier& m : *mods) {
                    apply_weapon_modifier(*w, m);
                }
            }
        }
        // Triggered perks: carried for the simulation and the server to fire,
        // each with the weapon slots it's for.
        for (const ProfessionPerkDef& p : def->perks) {
            if (!p.trigger || p.level > level || int(loadout.triggered.size()) >= max_perk_timers ||
                std::find(mine.perks.begin(), mine.perks.end(), p.id) == mine.perks.end()) {
                continue;
            }
            TriggeredPerk t = *p.trigger;
            t.stats = p.perk.stats;
            t.weapons = p.perk.weapons;
            if (def->category == ProfessionCategory::weapon) {
                const std::vector<std::string>& archetypes = p.archetypes.empty() ? def->archetypes : p.archetypes;
                for (int slot = 0; slot < weapon_slots; ++slot) {
                    const auto& w = loadout.weapons[size_t(slot)];
                    if (w && std::find(archetypes.begin(), archetypes.end(), w->archetype) != archetypes.end()) {
                        t.slots = uint8_t(t.slots | (1u << slot));
                    }
                }
                if (t.slots == 0) continue;  // none of its weapons carried
            }
            loadout.triggered.push_back(std::move(t));
        }
    }
    if (!perks.modifiers.empty()) {
        loadout.gear.push_back(std::move(perks));
    }
}

std::vector<std::pair<std::string, double>> armor_xp_shares(const ProfessionBook& book, const Loadout& loadout) {
    std::vector<std::pair<std::string, double>> out;
    if (loadout.armor_class.empty()) return out;
    std::map<std::string, int> counts;
    for (const std::string& c : loadout.armor_pieces) ++counts[c.empty() ? "none" : c];
    if (counts.empty()) counts["none"] = 1;
    int total = 0;
    for (const auto& [c, n] : counts) total += n;
    for (const auto& [c, n] : counts) {
        if (const ProfessionDef* def = book.for_armor(c); def && def->available) {
            out.emplace_back(def->id, double(n) / double(total));
        }
    }
    return out;
}

std::string loadout_armor_class(std::span<const std::string> piece_classes) {
    std::array<int, 4> counts{};
    for (const std::string& c : piece_classes) {
        ++counts[size_t(armor_weight(c))];
    }
    // The most pieces, clothing ("none") counting too; on a tie the heavier
    // (the loop keeps the later, heavier one).
    int best = 0, most = counts[0];
    for (int w = 1; w <= 3; ++w) {
        if (counts[size_t(w)] > 0 && counts[size_t(w)] >= most) {
            most = counts[size_t(w)];
            best = w;
        }
    }
    return best == 0 ? "none" : best == 1 ? "light" : best == 2 ? "medium" : "heavy";
}

} // namespace swbfo::core
