#include "swbfo/core/bot_roster.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <set>
#include <stdexcept>

#include "swbfo/core/crafting.h"
#include "swbfo/core/ini.h"

namespace swbfo::core {

// game/items/bot_roster.ini, as it was built (core/CMakeLists.txt writes
// this from the file, in pieces: core/embed_roster.cmake).
extern const char* const bot_roster_parts[];
extern const size_t bot_roster_part_count;

namespace {

bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::string trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

std::vector<std::string> words(std::string_view s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        const size_t start = i;
        while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i > start) out.emplace_back(s.substr(start, i - start));
    }
    return out;
}

// "a, b c, d": its comma-separated entries, trimmed (none for an empty line).
std::vector<std::string> entries(std::string_view s) {
    std::vector<std::string> out;
    if (trim(s).empty()) return out;
    size_t start = 0;
    while (true) {
        const size_t comma = s.find(',', start);
        out.push_back(trim(s.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start)));
        if (comma == std::string_view::npos) break;
        start = comma + 1;
    }
    return out;
}

// --- Reading the file ---

// What a [kit] or [loadout] writes about one slot.
struct SlotText {
    enum class Is : uint8_t {
        unwritten,  // its named loadout's
        item,       // `item`: its own (an empty id: none)
        grade,      // its named loadout's item at item.grade
    };
    Is is = Is::unwritten;
    BotItem item;
};

// A [kit] or [loadout] as it's written, slot by slot.
struct LoadoutText {
    std::array<SlotText, 3> weapons;
    SlotText shield;
    std::array<SlotText, worn_slots.size()> armor;
    SlotText suit;
    std::array<SlotText, worn_slots.size()> looks;
};

BotItem take(const SlotText& own, const BotItem& theirs) {
    switch (own.is) {
    case SlotText::Is::item:
        return own.item;
    case SlotText::Is::grade:
        return {theirs.id, own.item.grade};
    case SlotText::Is::unwritten:
        break;
    }
    return theirs;
}

// `text` over `kit` (a named loadout's gear; nothing for one that stands
// alone): its gear.
void fill(BotLoadoutPlan& plan, const LoadoutText& text, const BotLoadoutPlan& kit) {
    for (size_t i = 0; i < plan.weapons.size(); ++i) plan.weapons[i] = take(text.weapons[i], kit.weapons[i]);
    plan.shield = take(text.shield, kit.shield);
    for (size_t i = 0; i < plan.armor.size(); ++i) plan.armor[i] = take(text.armor[i], kit.armor[i]);
    plan.suit = take(text.suit, {kit.suit}).id;
    for (size_t i = 0; i < plan.looks.size(); ++i) plan.looks[i] = take(text.looks[i], {kit.looks[i]}).id;
}

// A worn slot by its key (Helmet ... Back), or -1.
int worn_slot_index(std::string_view key) {
    for (size_t i = 0; i < worn_slots.size(); ++i) {
        if (same(key, worn_slots[i])) return int(i);
    }
    return -1;
}

int weapon_slot_index(std::string_view key) {
    for (size_t i = 0; i < bot_weapon_slots.size(); ++i) {
        if (same(key, bot_weapon_slots[i])) return int(i);
    }
    return -1;
}

struct Reader {
    std::string_view where;
    const Ini::Section* section = nullptr;
    size_t index = 0;
    std::string bot;  // the [bot] being read, for errors

    [[noreturn]] void fail(const std::string& what) const {
        throw std::runtime_error(std::format("{}: [{}] #{}{}: {}", where, section ? section->name : "", index + 1,
                                             bot.empty() ? "" : " (" + bot + ")", what));
    }

    int integer(std::string_view key, std::string_view text) const {
        const std::string t = trim(text);
        int v = 0;
        const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), v);
        if (ec != std::errc() || end != t.data() + t.size()) fail(std::format("{} = {} isn't a whole number", key, text));
        return v;
    }

    bool flag(std::string_view key, std::string_view text) const {
        const std::string t = trim(text);
        if (same(t, "yes") || same(t, "true") || t == "1") return true;
        if (same(t, "no") || same(t, "false") || t == "0") return false;
        fail(std::format("{} = {}: yes or no", key, text));
    }

    Species species(std::string_view text) const {
        const auto s = species_from_name(trim(text));
        if (!s) fail(std::format("no species {}", text));
        return *s;
    }

    Gender gender(std::string_view text) const {
        const auto g = gender_from_name(trim(text));
        if (!g) fail(std::format("no gender {}", text));
        return *g;
    }

    ItemGrade grade(std::string_view key, std::string_view text) const {
        const auto g = item_grade_from_name(text);
        if (!g) fail(std::format("{}: no grade {} (Flawed, Standard, Fine, Exceptional, Legendary)", key, text));
        return *g;
    }

    // A slot's value: "<id>" or "<id> <grade>" (its own item); "none" (or
    // nothing): no item; a grade alone: its named loadout's item at it.
    SlotText slot(std::string_view key, std::string_view text) const {
        const auto w = words(text);
        if (w.empty() || (w.size() == 1 && same(w[0], "none"))) return {SlotText::Is::item, {}};
        if (w.size() == 1 && item_grade_from_name(w[0])) return {SlotText::Is::grade, {"", grade(key, w[0])}};
        if (w.size() > 2) fail(std::format("{} = {}: an item id and its grade, none, or a grade alone", key, text));
        return {SlotText::Is::item, {w[0], w.size() == 2 ? grade(key, w[1]) : ItemGrade::standard}};
    }

    // "<id>" or "none": an item with no grade (a bodysuit, a look).
    SlotText bare(std::string_view key, std::string_view text) const {
        const auto w = words(text);
        if (w.empty() || (w.size() == 1 && same(w[0], "none"))) return {SlotText::Is::item, {}};
        if (w.size() > 1) fail(std::format("{} = {}: an item id, or none", key, text));
        return {SlotText::Is::item, {w[0], ItemGrade::standard}};
    }

    // A slot's key of a [kit] or [loadout] into `out`; false for any other key.
    bool gear(LoadoutText& out, const std::string& key, std::string_view value) const {
        if (const int w = weapon_slot_index(key); w >= 0) {
            out.weapons[size_t(w)] = slot(key, value);
        } else if (same(key, "Shield")) {
            out.shield = slot(key, value);
        } else if (const int a = worn_slot_index(key); a >= 0) {
            out.armor[size_t(a)] = slot(key, value);
        } else if (same(key, "Suit")) {
            out.suit = bare(key, value);
        } else if (same(key, "Look")) {
            // "<slot> <id>, ...": what shows on each slot ("<slot> none": as worn).
            for (const std::string& e : entries(value)) {
                const auto w = words(e);
                const int at = w.size() == 2 ? worn_slot_index(w[0]) : -1;
                if (at < 0) fail(std::format("Look = ...{}...: a worn slot and what shows there, each (helmet armor_x_helmet)", e));
                out.looks[size_t(at)] = bare(key, w[1]);
            }
        } else if (same(key, "Weapons")) {
            fail("Weapons: each weapon goes on its own key: Primary, Sidearm, Secondary");
        } else if (same(key, "Armor")) {
            fail("Armor: each piece goes on its slot's key: Helmet, Chest, Biceps, Bracers, Gloves, Belt, Leggings, Boots, Back");
        } else {
            return false;
        }
        return true;
    }

    // "<name> <number>, ...".
    std::vector<std::pair<std::string, int>> pairs(std::string_view key, std::string_view text) const {
        std::vector<std::pair<std::string, int>> out;
        for (const std::string& e : entries(text)) {
            const auto w = words(e);
            if (w.size() != 2) fail(std::format("{} = ...{}...: a name and a number, each", key, e));
            out.emplace_back(w[0], integer(key, w[1]));
        }
        return out;
    }
};

std::string number_text(int percent) {
    return std::format("{}", percent / 100.0);
}

std::string json_text(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out + "\"";
}

std::string override_of(std::string_view model) {
    return model.starts_with("override:") ? std::string(model) : "override:" + std::string(model);
}

} // namespace

const RosterSide* RosterDef::side(std::string_view faction) const {
    for (const RosterSide& s : sides) {
        if (s.faction == faction) return &s;
    }
    return nullptr;
}

const BotLoadoutPlan* RosterSide::kit(std::string_view name) const {
    for (const BotLoadoutPlan& k : kits) {
        if (k.name == name) return &k;
    }
    return nullptr;
}

RosterDef parse_bot_roster(std::string_view text, std::string_view where) {
    const Ini ini = Ini::parse(text);
    RosterDef def;
    Reader rd{where};
    RosterSide* side = nullptr;
    RosterBot* bot = nullptr;
    // What each named loadout and bot's loadout writes, slot by slot: their
    // gear goes in once the whole file's read (a named loadout may come after
    // a bot that has it).
    struct Written {
        size_t side, bot, loadout;  // bot == npos: the side's named loadout `loadout`
        LoadoutText text;
    };
    constexpr size_t npos = size_t(-1);
    std::vector<Written> written;
    const auto& sections = ini.sections();
    for (size_t si = 0; si < sections.size(); ++si) {
        const Ini::Section& sec = sections[si];
        rd.section = &sec;
        rd.index = si;
        const std::string name = trim(sec.name);
        if (si == 0 && name.empty()) {  // (what comes before the first section)
            if (!sec.values.empty()) rd.fail("a key before any [section]");
            continue;
        }
        if (same(name, "side")) {
            rd.bot.clear();
            bot = nullptr;
            side = &def.sides.emplace_back();
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Faction")) {
                    side->faction = normalize_faction(trim(v));
                } else if (same(k, "Fallback")) {
                    side->fallback = trim(v);
                } else {
                    rd.fail("no key " + k);
                }
            }
        } else if (same(name, "kit")) {
            if (side == nullptr) rd.fail("comes before any [side]: it belongs to the [side] above it");
            rd.bot.clear();
            bot = nullptr;  // (a [loadout] after it is no bot's)
            Written& w = written.emplace_back(Written{def.sides.size() - 1, npos, side->kits.size(), {}});
            BotLoadoutPlan& kit = side->kits.emplace_back();
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Name")) {
                    kit.name = trim(v);
                } else if (same(k, "Weight")) {
                    rd.fail("a named loadout has no Weight: each bot's loadout has its own");
                } else if (!rd.gear(w.text, k, v)) {
                    rd.fail("no key " + k);
                }
            }
        } else if (same(name, "bot")) {
            if (side == nullptr) rd.fail("comes before any [side]: it belongs to the [side] above it");
            bot = &side->bots.emplace_back();
            rd.bot.clear();
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Name")) {
                    bot->name = trim(v);
                    rd.bot = bot->name;
                } else if (same(k, "Species")) {
                    bot->species = rd.species(v);
                } else if (same(k, "Gender")) {
                    bot->gender = rd.gender(v);
                } else if (same(k, "Height")) {
                    bot->body.height = rd.integer(k, v);
                } else if (same(k, "Shape")) {
                    bot->body.shape = rd.pairs(k, v);
                } else if (same(k, "Colors")) {
                    bot->body.colors = rd.pairs(k, v);
                } else if (same(k, "Hair")) {
                    bot->body.hair = trim(v);
                } else if (same(k, "Mk")) {
                    bot->mark = rd.integer(k, v);
                } else if (same(k, "EveryBattle")) {
                    bot->every_battle = rd.flag(k, v);
                } else {
                    rd.fail("no key " + k);
                }
            }
        } else if (same(name, "loadout")) {
            if (bot == nullptr) rd.fail("comes before any [bot]: it belongs to the [bot] above it");
            Written& w = written.emplace_back(
                Written{def.sides.size() - 1, side->bots.size() - 1, bot->loadouts.size(), {}});
            BotLoadoutPlan& lo = bot->loadouts.emplace_back();
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Name")) {
                    lo.name = trim(v);
                } else if (same(k, "Weight")) {
                    lo.weight = rd.integer(k, v);
                } else if (!rd.gear(w.text, k, v)) {
                    rd.fail("no key " + k);
                }
            }
        } else {
            rd.fail("no section [" + name + "] in a roster (side, kit, bot, loadout)");
        }
    }
    // The named loadouts' gear, then each bot's loadout's over its named one's.
    static const BotLoadoutPlan nothing;
    for (const Written& w : written) {
        if (w.bot == npos) {
            BotLoadoutPlan& kit = def.sides[w.side].kits[w.loadout];
            fill(kit, w.text, nothing);
        }
    }
    for (const Written& w : written) {
        if (w.bot == npos) continue;
        const RosterSide& s = def.sides[w.side];
        BotLoadoutPlan& lo = def.sides[w.side].bots[w.bot].loadouts[w.loadout];
        const BotLoadoutPlan* kit = s.kit(lo.name);
        fill(lo, w.text, kit ? *kit : nothing);
    }
    return def;
}

bool bot_uses_secondary(const ItemDef& def) {
    return def.archetype == WeaponArchetype::grenade || def.archetype == WeaponArchetype::placed ||
           def.archetype == WeaponArchetype::utility ||
           (def.archetype == WeaponArchetype::gadget && def.gadget == "repair") || is_jetpack(def);
}

std::vector<std::string> check_bot_roster(const RosterDef& def, const ItemCatalog* catalog) {
    std::vector<std::string> out;
    const auto say = [&](std::string s) { out.push_back(std::move(s)); };
    std::set<std::string> sides_seen, names;
    for (const RosterSide& s : def.sides) {
        const std::string who = s.faction.empty() ? std::string("a side") : s.faction;
        if (std::find(playable_factions.begin(), playable_factions.end(), s.faction) == playable_factions.end()) {
            say(who + ": Faction must be rebellion, empire, republic or separatists");
        }
        if (!sides_seen.insert(s.faction).second) say("two [side]s for " + who);
        if (s.fallback.empty()) say(who + " has no Fallback model");
        if (s.bots.empty()) say(who + " has no bots");
        // An item of its side's (or anyone's).
        const auto ours = [&](const ItemDef& d) {
            return d.faction.empty() || d.faction == "neutral" || d.faction == s.faction;
        };
        // A loadout's gear, said as `lw`'s. A bot's loadout with a named
        // loadout's gear: only what it has of its own (what's the same is
        // the named loadout's, said as its own).
        const auto check_gear = [&](const std::string& lw, const BotLoadoutPlan& lo, const BotLoadoutPlan* kit) {
            const auto theirs = [&](const BotItem& mine, const BotItem& kits) {
                return kit != nullptr && mine == kits;
            };
            if (lo.weapons[0].id.empty() && !theirs(lo.weapons[0], kit ? kit->weapons[0] : BotItem{})) {
                say(lw + " has no primary");
            }
            // A grade with nothing to be at (a grade alone on a slot its
            // named loadout leaves empty).
            const auto graded_nothing = [&](const BotItem& it, std::string_view slot, const BotItem& kits) {
                if (it.id.empty() && it.grade != ItemGrade::standard && !theirs(it, kits)) {
                    say(std::format("{}: its {} is {}, but it has no {}", lw, slot, item_grade_name(it.grade), slot));
                }
            };
            for (size_t i = 0; i < 3; ++i) {
                graded_nothing(lo.weapons[i], bot_weapon_slots[i], kit ? kit->weapons[i] : BotItem{});
            }
            graded_nothing(lo.shield, "shield", kit ? kit->shield : BotItem{});
            for (size_t i = 0; i < worn_slots.size(); ++i) {
                graded_nothing(lo.armor[i], worn_slots[i], kit ? kit->armor[i] : BotItem{});
            }
            if (catalog == nullptr) return;
            for (size_t i = 0; i < 3; ++i) {
                const std::string& id = lo.weapons[i].id;
                const std::string_view slot = bot_weapon_slots[i];
                if (id.empty() || (kit != nullptr && id == kit->weapons[i].id)) continue;
                const ItemDef* d = catalog->find(id);
                if (d == nullptr) {
                    say(std::format("{}: its {} {} isn't in the catalog", lw, slot, id));
                } else if (d->kind != ItemKind::weapon) {
                    say(std::format("{}: its {} {} isn't a weapon", lw, slot, id));
                } else if (!ours(*d)) {
                    say(std::format("{}: its {} {} is the {}'s", lw, slot, id, d->faction));
                } else if (d->slot != slot) {
                    say(std::format("{}: its {} {} is a {}", lw, slot, id, d->slot));
                } else if (i == 0) {
                    // What a bot can't fire: a weapon to charge (held down,
                    // it never lets go) or a flamer (in reach only).
                    const WeaponDef wd = catalog->resolve_weapon(*d);
                    if (wd.max_pressed_time > 0) {
                        say(std::format("{}: its primary {} has to be charged, and bots can't", lw, id));
                    }
                    if (d->archetype == WeaponArchetype::flamer || d->archetype == WeaponArchetype::beam_cannon) {
                        say(std::format("{}: its primary {} reaches too short for a bot's", lw, id));
                    }
                } else if (i == 2 && !bot_uses_secondary(*d)) {
                    // (A tactical shot, a wrist rocket's say: bug report 105.)
                    say(std::format("{}: its secondary {} isn't a grenade, a mine, a tactical shot, a fusion cutter or a "
                                    "jetpack, all a bot uses",
                                    lw, id));
                }
            }
            if (!lo.shield.id.empty() && !(kit != nullptr && lo.shield.id == kit->shield.id)) {
                const ItemDef* d = catalog->find(lo.shield.id);
                if (d == nullptr || d->kind != ItemKind::deflector_shield) {
                    say(std::format("{}: its Shield {} isn't a deflector shield", lw, lo.shield.id));
                } else if (!ours(*d)) {
                    say(std::format("{}: its Shield {} is the {}'s", lw, lo.shield.id, d->faction));
                }
            }
            for (size_t i = 0; i < worn_slots.size(); ++i) {
                const std::string& id = lo.armor[i].id;
                if (id.empty() || (kit != nullptr && id == kit->armor[i].id)) continue;
                const ItemDef* d = catalog->find(id);
                if (d == nullptr) {
                    say(std::format("{}: {} isn't in the catalog", lw, id));
                } else if (!is_worn_slot(d->slot) || !item_fits_slot(*d, d->slot, false)) {
                    say(std::format("{}: {} isn't something to wear", lw, id));
                } else if (!ours(*d)) {
                    say(std::format("{}: {} is the {}'s", lw, id, d->faction));
                } else if (d->slot != worn_slots[i]) {
                    say(std::format("{}: its {} {} goes on the {}", lw, worn_slots[i], id, d->slot));
                }
            }
            if (!lo.suit.empty() && !(kit != nullptr && lo.suit == kit->suit)) {
                const ItemDef* d = catalog->find(lo.suit);
                if (d == nullptr || d->kind != ItemKind::bodysuit || d->slot != full_body_slot) {
                    say(std::format("{}: {} isn't a bodysuit in the catalog", lw, lo.suit));
                } else if (!ours(*d)) {
                    say(std::format("{}: {} is the {}'s bodysuit", lw, lo.suit, d->faction));
                }
            }
            for (size_t i = 0; i < worn_slots.size(); ++i) {
                const std::string& id = lo.looks[i];
                if (id.empty() || (kit != nullptr && id == kit->looks[i])) continue;
                const ItemDef* d = catalog->find(id);
                if (d == nullptr) {
                    say(std::format("{}: its look {} isn't in the catalog", lw, id));
                } else if (!is_worn_slot(d->slot) || !item_fits_slot(*d, d->slot, true)) {
                    say(std::format("{}: {} can't be shown as a look", lw, id));
                } else if (!ours(*d)) {
                    say(std::format("{}: its look {} is the {}'s", lw, id, d->faction));
                } else if (d->slot != worn_slots[i]) {
                    say(std::format("{}: its {} look {} goes on the {}", lw, worn_slots[i], id, d->slot));
                }
            }
        };
        // Its named loadouts, each by its name.
        std::set<std::string> kit_names;
        for (const BotLoadoutPlan& k : s.kits) {
            const std::string kw = std::format("the {} loadout ({})", k.name, who);
            if (k.name.empty()) say(who + ": a named loadout with no Name");
            if (!k.name.empty() && !kit_names.insert(k.name).second) {
                say(std::format("{}: two of its named loadouts are called {}", who, k.name));
            }
            check_gear(kw, k, nullptr);
        }
        for (const RosterBot& b : s.bots) {
            const std::string what = b.name.empty() ? who + ": a bot with no Name" : std::format("{} ({})", b.name, who);
            if (b.name.empty()) say(what);
            if (!b.name.empty() && !names.insert(b.name).second) say(std::format("two bots are called {}", b.name));
            const auto percent = [&](const std::string& key, int v) {
                if (v < 0 || v > 100) say(std::format("{}: {} runs 0..100", what, key));
            };
            percent("Height", b.body.height);
            if (b.mark < 0 || b.mark > max_mark) say(std::format("{}: Mk runs 0..{}", what, max_mark));
            if (!b.loadouts.empty() && std::none_of(b.loadouts.begin(), b.loadouts.end(),
                                                    [](const BotLoadoutPlan& lo) { return lo.weight > 0; })) {
                say(what + ": every loadout's Weight is 0; one at least must be more");
            }
            for (const auto& [k, v] : b.body.shape) percent(k, v);
            for (const auto& [k, v] : b.body.colors) {
                if (v < 0) say(std::format("{}: color {} can't be below 0", what, k));
            }
            if (b.loadouts.size() != size_t(max_character_loadouts)) {
                say(std::format("{} has {} loadout{}; a bot has {}", what, b.loadouts.size(),
                                b.loadouts.size() == 1 ? "" : "s", max_character_loadouts));
            }
            for (size_t li = 0; li < b.loadouts.size(); ++li) {
                const BotLoadoutPlan& lo = b.loadouts[li];
                const std::string lw =
                    std::format("{}, loadout {}{}", what, li + 1, lo.name.empty() ? "" : " (" + lo.name + ")");
                if (lo.name.empty()) say(lw + " has no Name");
                if (lo.weight < 0 || lo.weight > max_loadout_weight) {
                    say(std::format("{}: Weight runs 0..{}", lw, max_loadout_weight));
                }
                check_gear(lw, lo, lo.name.empty() ? nullptr : s.kit(lo.name));
            }
        }
    }
    for (const std::string_view f : playable_factions) {
        if (def.side(f) == nullptr) say(std::format("no [side] for {}", f));
    }
    return out;
}

std::string_view stock_roster_text() {
    static const std::string text = [] {
        std::string t;
        for (size_t i = 0; i < bot_roster_part_count; ++i) t += bot_roster_parts[i];
        return t;
    }();
    return text;
}

const RosterDef& stock_roster_def() {
    static const RosterDef def = parse_bot_roster(stock_roster_text(), "game/items/bot_roster.ini (built in)");
    return def;
}

std::string bot_appearance_json(const BotBody& body) {
    std::string out = "{\"height\":" + number_text(body.height);
    if (!body.shape.empty()) {
        out += ",\"sliders\":{";
        for (size_t i = 0; i < body.shape.size(); ++i) {
            out += (i ? "," : "") + json_text(body.shape[i].first) + ":" + number_text(body.shape[i].second);
        }
        out += "}";
    }
    if (!body.colors.empty()) {
        out += ",\"colors\":{";
        for (size_t i = 0; i < body.colors.size(); ++i) {
            out += std::format("{}{}:{}", i ? "," : "", json_text(body.colors[i].first), body.colors[i].second);
        }
        out += "}";
    }
    if (!body.hair.empty()) out += ",\"hair\":" + json_text(body.hair);
    return out + "}";
}

std::vector<BotProfileEntry> build_bot_roster(const RosterDef& def) {
    std::vector<BotProfileEntry> roster;
    size_t total = 0;
    for (const RosterSide& side : def.sides) total += side.bots.size();
    roster.reserve(total);
    for (const RosterSide& side : def.sides) {
        for (const RosterBot& b : side.bots) {
            BotProfileEntry& e = roster.emplace_back();
            e.name = b.name;
            e.faction = side.faction;
            e.species = b.species;
            e.gender = b.gender;
            e.appearance = bot_appearance_json(b.body);
            e.plans = b.loadouts;
            e.fallback = override_of(side.fallback);
            e.mark = b.mark;
            e.every_match = b.every_battle;
        }
    }
    return roster;
}

std::vector<BotProfileEntry> build_stock_bot_roster() {
    return build_bot_roster(stock_roster_def());
}

BotLoadouts build_bot_loadouts(const BotProfileEntry& bot, const ItemCatalog* catalog) {
    BotLoadouts out;
    out.loadouts.reserve(bot.plans.size());
    out.worn.reserve(bot.plans.size());
    for (size_t s = 0; s < bot.plans.size(); ++s) {
        const BotLoadoutPlan& plan = bot.plans[s];
        if (catalog == nullptr) {
            Loadout lo;
            lo.name = plan.name;
            out.loadouts.push_back(std::move(lo));
            out.worn.emplace_back(bot.fallback);
            continue;
        }

        std::vector<ItemInstance> inv;
        uint64_t next_id = 1;
        const auto add_item = [&](const std::string& id, ItemGrade grade) -> std::pair<uint64_t, const ItemDef*> {
            const ItemDef* def = id.empty() ? nullptr : catalog->find(id);
            if (def == nullptr) return {0, nullptr};
            // Its Mk on whatever takes one (a suit or a look doesn't).
            const int mark = item_takes_marks(*def) ? clamp_mark(bot.mark) : 0;
            inv.push_back({next_id, 1, id, grade, "", painted_color_json(*def, bot.faction), 1, mark});
            return {next_id++, def};
        };

        CharacterLoadout cl;
        cl.slot_index = int(s);
        cl.name = plan.name;
        cl.primary_id = add_item(plan.weapons[0].id, plan.weapons[0].grade).first;
        cl.sidearm_id = add_item(plan.weapons[1].id, plan.weapons[1].grade).first;
        cl.secondary_id = add_item(plan.weapons[2].id, plan.weapons[2].grade).first;
        if (const uint64_t shield = add_item(plan.shield.id, plan.shield.grade).first) {
            cl.gear_ids["deflector_shield"] = shield;
        }
        for (const BotItem& piece : plan.armor) {
            const ItemDef* def = catalog->find(piece.id);
            if (def == nullptr || def->slot.empty() || cl.gear_ids.contains(def->slot)) continue;
            if (const uint64_t id = add_item(piece.id, piece.grade).first) cl.gear_ids[def->slot] = id;
        }
        // Its look: a bodysuit over everything, else what it shows in place
        // of what it wears.
        if (const uint64_t suit = add_item(plan.suit, ItemGrade::standard).first) {
            cl.appearance_ids[std::string(full_body_slot)] = suit;
        } else {
            for (const std::string& look : plan.looks) {
                const ItemDef* def = catalog->find(look);
                if (def == nullptr || def->slot.empty() || cl.appearance_ids.contains(def->slot)) continue;
                if (const uint64_t id = add_item(look, ItemGrade::standard).first) cl.appearance_ids[def->slot] = id;
            }
        }

        Loadout built = catalog->build_loadout(cl, inv, bot.species);
        // Bots never exhaust standard or heavy ammo during BF2 conquest matches.
        built.unified_standard_ammo = -1;
        built.unified_heavy_ammo = -1;
        std::string worn = resolve_worn_models(*catalog, cl, inv, bot.species, bot.gender);
        // Nothing worn at all (a jetpack's model on its back aside): its
        // plain clothes, as a player's.
        if (worn.empty() || worn.starts_with("prop:")) {
            const std::string plain = plain_clothes(*catalog, bot.species, bot.gender);
            worn = plain.empty() ? worn : worn.empty() ? plain : plain + "," + worn;
        }
        out.loadouts.push_back(std::move(built));
        out.worn.push_back(std::move(worn));
    }
    return out;
}

std::vector<double> bot_loadout_weights(const BotProfileEntry& bot) {
    std::vector<double> out;
    out.reserve(bot.plans.size());
    for (const BotLoadoutPlan& plan : bot.plans) out.push_back(double(std::max(0, plan.weight)));
    return out;
}

std::vector<const BotProfileEntry*> roster_for_faction(const std::vector<BotProfileEntry>& roster,
                                                       std::string_view faction) {
    const std::string norm = normalize_faction(faction);
    std::vector<const BotProfileEntry*> out;
    for (const BotProfileEntry& e : roster) {
        if (e.faction == norm) {
            out.push_back(&e);
        }
    }
    return out;
}

std::vector<const BotProfileEntry*> draft_order(const std::vector<const BotProfileEntry*>& pool,
                                                std::mt19937_64& random) {
    std::vector<const BotProfileEntry*> first, rest;
    for (const BotProfileEntry* e : pool) (e->every_match ? first : rest).push_back(e);
    const auto shuffle = [&](std::vector<const BotProfileEntry*>& v) {
        for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[size_t(random() % i)]);
    };
    shuffle(first);
    shuffle(rest);
    first.insert(first.end(), rest.begin(), rest.end());
    return first;
}

} // namespace swbfo::core
