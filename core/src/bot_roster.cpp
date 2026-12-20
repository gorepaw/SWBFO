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

    // "<id>" or "<id> <grade>"; "none" (or nothing): no item.
    BotItem item(std::string_view key, std::string_view text) const {
        const auto w = words(text);
        if (w.empty() || (w.size() == 1 && same(w[0], "none"))) return {};
        if (w.size() > 2) fail(std::format("{} = {}: an item id and its grade", key, text));
        BotItem it{w[0], ItemGrade::standard};
        if (w.size() == 2) {
            const auto g = item_grade_from_name(w[1]);
            if (!g) fail(std::format("{}: no grade {} (Flawed, Standard, Fine, Exceptional, Legendary)", key, w[1]));
            it.grade = *g;
        }
        return it;
    }

    std::vector<BotItem> items(std::string_view key, std::string_view text) const {
        std::vector<BotItem> out;
        for (const std::string& e : entries(text)) {
            BotItem it = item(key, e);
            if (!it.id.empty()) out.push_back(std::move(it));
        }
        return out;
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

RosterDef parse_bot_roster(std::string_view text, std::string_view where) {
    const Ini ini = Ini::parse(text);
    RosterDef def;
    Reader rd{where};
    RosterSide* side = nullptr;
    RosterBot* bot = nullptr;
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
            BotLoadoutPlan& lo = bot->loadouts.emplace_back();
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Name")) {
                    lo.name = trim(v);
                } else if (same(k, "Weight")) {
                    lo.weight = rd.integer(k, v);
                } else if (same(k, "Weapons")) {
                    const auto e = entries(v);
                    if (e.size() != 3) rd.fail(std::format("Weapons = {}: three, primary, sidearm, secondary (none for none)", v));
                    for (size_t i = 0; i < 3; ++i) lo.weapons[i] = rd.item(k, e[i]);
                } else if (same(k, "Shield")) {
                    lo.shield = rd.item(k, v);
                } else if (same(k, "Armor")) {
                    lo.armor = rd.items(k, v);
                } else if (same(k, "Suit")) {
                    lo.suit = trim(v);
                    if (same(lo.suit, "none")) lo.suit.clear();
                } else if (same(k, "Look")) {
                    for (const std::string& e : entries(v)) {
                        if (!e.empty()) lo.looks.push_back(e);
                    }
                } else {
                    rd.fail("no key " + k);
                }
            }
        } else {
            rd.fail("no section [" + name + "] in a roster (side, bot, loadout)");
        }
    }
    return def;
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
                constexpr const char* slots[] = {"primary", "sidearm", "secondary"};
                if (lo.weapons[0].id.empty()) say(lw + " has no primary");
                if (catalog == nullptr) continue;
                for (size_t i = 0; i < 3; ++i) {
                    const std::string& id = lo.weapons[i].id;
                    if (id.empty()) continue;
                    const ItemDef* d = catalog->find(id);
                    if (d == nullptr) {
                        say(std::format("{}: its {} {} isn't in the catalog", lw, slots[i], id));
                    } else if (d->kind != ItemKind::weapon) {
                        say(std::format("{}: its {} {} isn't a weapon", lw, slots[i], id));
                    } else if (!ours(*d)) {
                        say(std::format("{}: its {} {} is the {}'s", lw, slots[i], id, d->faction));
                    } else if (d->slot != slots[i]) {
                        say(std::format("{}: its {} {} is a {}", lw, slots[i], id, d->slot));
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
                    } else if (i == 2 && d->archetype != WeaponArchetype::grenade &&
                               d->archetype != WeaponArchetype::placed && d->archetype != WeaponArchetype::utility) {
                        // (A tactical shot, a wrist rocket's say: bug report 105.)
                        say(std::format("{}: its secondary {} isn't a grenade, a mine or a tactical shot, all a bot uses",
                                        lw, id));
                    }
                }
                if (!lo.shield.id.empty()) {
                    const ItemDef* d = catalog->find(lo.shield.id);
                    if (d == nullptr || d->kind != ItemKind::deflector_shield) {
                        say(std::format("{}: its Shield {} isn't a deflector shield", lw, lo.shield.id));
                    } else if (!ours(*d)) {
                        say(std::format("{}: its Shield {} is the {}'s", lw, lo.shield.id, d->faction));
                    }
                }
                std::set<std::string> gear_slots;
                for (const BotItem& piece : lo.armor) {
                    const ItemDef* d = catalog->find(piece.id);
                    if (d == nullptr) {
                        say(std::format("{}: {} isn't in the catalog", lw, piece.id));
                    } else if (!is_worn_slot(d->slot) || !item_fits_slot(*d, d->slot, false)) {
                        say(std::format("{}: {} isn't something to wear", lw, piece.id));
                    } else if (!ours(*d)) {
                        say(std::format("{}: {} is the {}'s", lw, piece.id, d->faction));
                    } else if (!gear_slots.insert(d->slot).second) {
                        say(std::format("{}: two pieces on its {} ({} and another)", lw, d->slot, piece.id));
                    }
                }
                if (!lo.suit.empty()) {
                    const ItemDef* d = catalog->find(lo.suit);
                    if (d == nullptr || d->kind != ItemKind::bodysuit || d->slot != full_body_slot) {
                        say(std::format("{}: {} isn't a bodysuit in the catalog", lw, lo.suit));
                    } else if (!ours(*d)) {
                        say(std::format("{}: {} is the {}'s bodysuit", lw, lo.suit, d->faction));
                    }
                }
                std::set<std::string> look_slots;
                for (const std::string& id : lo.looks) {
                    const ItemDef* d = catalog->find(id);
                    if (d == nullptr) {
                        say(std::format("{}: its look {} isn't in the catalog", lw, id));
                    } else if (!is_worn_slot(d->slot) || !item_fits_slot(*d, d->slot, true)) {
                        say(std::format("{}: {} can't be shown as a look", lw, id));
                    } else if (!ours(*d)) {
                        say(std::format("{}: its look {} is the {}'s", lw, id, d->faction));
                    } else if (!look_slots.insert(d->slot).second) {
                        say(std::format("{}: two looks on its {} ({} and another)", lw, d->slot, id));
                    }
                }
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
        // Nothing worn at all: its plain clothes, as a player's.
        if (worn.empty()) worn = plain_clothes(*catalog, bot.species, bot.gender);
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
