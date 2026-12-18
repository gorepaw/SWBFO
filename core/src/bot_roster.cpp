#include "swbfo/core/bot_roster.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <set>
#include <span>
#include <stdexcept>

#include "swbfo/core/ini.h"

namespace swbfo::core {

// game/items/bot_roster.ini, as it was built (core/CMakeLists.txt writes
// this from the file: core/embed_roster.cmake).
extern const unsigned char bot_roster_ini[];
extern const size_t bot_roster_ini_size;

namespace {

uint64_t next_rng(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

double rand_unit(uint64_t& state) {
    return double(next_rng(state) >> 11) / double(1ull << 53);
}

size_t rand_index(uint64_t& state, size_t n) {
    return n == 0 ? 0 : size_t(next_rng(state) % n);
}

int rand_int(uint64_t& state, int lo, int hi) {  // [lo, hi]
    return lo + int(next_rng(state) % uint64_t(hi - lo + 1));
}

constexpr std::array<std::string_view, bot_role_count> role_ids{"soldier", "heavy",   "sniper",
                                                                "engineer", "officer", "special"};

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

// --- Reading the file ---

struct Reader {
    std::string_view where;
    const Ini::Section* section = nullptr;
    size_t index = 0;

    [[noreturn]] void fail(const std::string& what) const {
        throw std::runtime_error(std::format("{}: [{}] #{}: {}", where, section ? section->name : "", index + 1, what));
    }

    double number(std::string_view key, std::string_view text) const {
        const std::string t = trim(text);
        double v = 0;
        const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), v);
        if (ec != std::errc() || end != t.data() + t.size()) fail(std::format("{} = {} isn't a number", key, text));
        return v;
    }

    int integer(std::string_view key, std::string_view text) const {
        const double v = number(key, text);
        if (v != std::floor(v)) fail(std::format("{} = {} isn't a whole number", key, text));
        return int(v);
    }

    std::pair<double, double> range(std::string_view key, std::string_view text) const {
        const auto w = words(text);
        if (w.size() != 2) fail(std::format("{} = {}: two numbers, low and high", key, text));
        return {number(key, w[0]), number(key, w[1])};
    }

    BotRole role(std::string_view text) const {
        const std::string t = trim(text);
        for (size_t i = 0; i < role_ids.size(); ++i) {
            if (same(t, role_ids[i])) return BotRole(i);
        }
        fail(std::format("no role {} (soldier, heavy, sniper, engineer, officer, special)", text));
    }

    bool flag(std::string_view key, std::string_view text) const {
        const std::string t = trim(text);
        if (same(t, "yes") || same(t, "true") || t == "1") return true;
        if (same(t, "no") || same(t, "false") || t == "0") return false;
        fail(std::format("{} = {}: yes or no", key, text));
    }

    std::array<std::string, 3> weapons(std::string_view text) const {
        const auto w = words(text);
        if (w.size() != 3) fail(std::format("Weapons = {}: three item ids, primary, sidearm, secondary", text));
        return {w[0], w[1], w[2]};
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

    // "<role> <value>": one role's line of a side's Armor or Shield.
    void role_value(std::string_view key, std::string_view text, std::array<std::string, bot_role_count>& into) const {
        const auto w = words(text);
        if (w.size() != 2) fail(std::format("{} = {}: a role and an id", key, text));
        into[size_t(role(w[0]))] = w[1];
    }
};

// --- Names ---

// A pattern's pieces, read once: literal text, a word list's, a choice of
// words, or a number.
struct NamePiece {
    enum class Kind : uint8_t { text, list, choice, number } kind = Kind::text;
    std::string text;                  // text; list: its id
    std::vector<std::string> choices;  // choice
    int lo = 0, hi = 0, width = 0;     // number ({001-999}: width 3)
};

// Reads "{...}" tokens; `problem` set (and the pieces so far returned) on a
// malformed one.
std::vector<NamePiece> name_pieces(std::string_view pattern, std::string* problem) {
    std::vector<NamePiece> out;
    size_t i = 0;
    while (i < pattern.size()) {
        const size_t open = pattern.find('{', i);
        if (open != i) {
            NamePiece lit;
            lit.text = std::string(pattern.substr(i, open == std::string_view::npos ? std::string_view::npos : open - i));
            out.push_back(std::move(lit));
            if (open == std::string_view::npos) break;
        }
        const size_t close = pattern.find('}', open);
        if (close == std::string_view::npos) {
            if (problem) *problem = std::format("\"{}\": a {{ with no }}", pattern);
            return out;
        }
        const std::string_view token = pattern.substr(open + 1, close - open - 1);
        NamePiece piece;
        const size_t dash = token.find('-');
        const bool digits = !token.empty() && std::all_of(token.begin(), token.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c)) || c == '-';
        });
        if (token.find('|') != std::string_view::npos) {
            piece.kind = NamePiece::Kind::choice;
            size_t s = 0;
            while (true) {
                const size_t bar = token.find('|', s);
                piece.choices.emplace_back(token.substr(s, bar == std::string_view::npos ? std::string_view::npos : bar - s));
                if (bar == std::string_view::npos) break;
                s = bar + 1;
            }
        } else if (digits && dash != std::string_view::npos && dash > 0 && dash + 1 < token.size()) {
            piece.kind = NamePiece::Kind::number;
            const std::string_view lo = token.substr(0, dash), hi = token.substr(dash + 1);
            std::from_chars(lo.data(), lo.data() + lo.size(), piece.lo);
            std::from_chars(hi.data(), hi.data() + hi.size(), piece.hi);
            piece.width = lo.size() > 1 && lo.front() == '0' ? int(lo.size()) : 0;
            if (piece.hi < piece.lo && problem) *problem = std::format("\"{}\": {{{}}} runs backwards", pattern, token);
        } else {
            piece.kind = NamePiece::Kind::list;
            piece.text = std::string(token);
        }
        out.push_back(std::move(piece));
        i = close + 1;
    }
    return out;
}

struct NameMaker {
    const RosterDef& def;
    std::map<std::string, std::vector<std::vector<NamePiece>>, std::less<>> pieces;  // by style id: each pattern's

    explicit NameMaker(const RosterDef& d) : def(d) {
        for (const RosterNameStyle& style : def.names) {
            auto& into = pieces[style.id];
            for (const auto& p : style.patterns) into.push_back(name_pieces(p.text, nullptr));
        }
    }

    std::string make(std::string_view style_id, uint64_t& rng) const {
        const RosterNameStyle* style = def.name_style(style_id);
        const auto it = pieces.find(style_id);
        if (style == nullptr || it == pieces.end() || style->patterns.empty()) return "Bot";
        // One of its patterns by share (a draw only when there's a choice).
        size_t chosen = 0;
        if (style->patterns.size() > 1) {
            double given = 0;
            size_t even = 0;
            for (const auto& p : style->patterns) {
                if (p.share >= 0) {
                    given += p.share;
                } else {
                    ++even;
                }
            }
            const double each = even > 0 ? std::max(0.0, 1.0 - given) / double(even) : 0.0;
            const double total = even > 0 ? std::max(given, 1.0) : given;
            const double roll = rand_unit(rng) * total;
            double run = 0;
            chosen = style->patterns.size() - 1;
            for (size_t i = 0; i < style->patterns.size(); ++i) {
                run += style->patterns[i].share >= 0 ? style->patterns[i].share : each;
                if (roll < run) {
                    chosen = i;
                    break;
                }
            }
        }
        std::string out;
        for (const NamePiece& piece : it->second[chosen]) {
            switch (piece.kind) {
            case NamePiece::Kind::text:
                out += piece.text;
                break;
            case NamePiece::Kind::list: {
                const RosterWordList* list = def.list(piece.text);
                if (list != nullptr && !list->words.empty()) out += list->words[rand_index(rng, list->words.size())];
                break;
            }
            case NamePiece::Kind::choice:
                out += piece.choices[rand_index(rng, piece.choices.size())];
                break;
            case NamePiece::Kind::number: {
                const int n = rand_int(rng, piece.lo, std::max(piece.lo, piece.hi));
                out += piece.width > 0 ? std::format("{:0{}}", n, piece.width) : std::to_string(n);
                break;
            }
            }
        }
        return out;
    }

    // A name no other bot has (the hub keeps names unique in a battle).
    std::string unique(std::string_view style, uint64_t& rng, std::set<std::string>& used) const {
        for (int attempt = 0; attempt < 1000; ++attempt) {
            std::string name = make(style, rng);
            if (used.insert(name).second) return name;
        }
        const std::string base = make(style, rng);  // (a style run out of names: numbered)
        for (int n = 2;; ++n) {
            std::string name = std::format("{} {}", base, n);
            if (used.insert(name).second) return name;
        }
    }
};

// How many names a pattern can make (capped: only "fewer than needed" matters).
double name_capacity(const RosterDef& def, const std::vector<NamePiece>& pieces) {
    double n = 1;
    for (const NamePiece& piece : pieces) {
        switch (piece.kind) {
        case NamePiece::Kind::text:
            break;
        case NamePiece::Kind::list:
            n *= def.list(piece.text) ? double(def.list(piece.text)->words.size()) : 0.0;
            break;
        case NamePiece::Kind::choice:
            n *= double(piece.choices.size());
            break;
        case NamePiece::Kind::number:
            n *= double(std::max(0, piece.hi - piece.lo + 1));
            break;
        }
        n = std::min(n, 1e9);
    }
    return n;
}

// --- Kits and gear ---

bool kit_fits(const RosterKit& kit, std::string_view suit) {
    return kit.only.empty() || std::find(kit.only.begin(), kit.only.end(), suit) != kit.only.end();
}

// A kit for vehicles: a launcher whose rockets (or torpedoes) home on them
// (the MagnaGuard's Bulldog: a rapid one).
bool rocket_kit(const RosterKit& kit) {
    const std::string_view primary = kit.weapons[0];
    return primary.find("rocket") != std::string_view::npos ||
           primary.find("torpedo_launcher") != std::string_view::npos || primary == "wp_bf2_cis_bulldog";
}

// The kits a look may carry.
std::vector<const RosterKit*> kits_for(const RosterSide& side, const RosterLook& look) {
    std::vector<const RosterKit*> all;
    for (const RosterKit& kit : side.kits) {
        if (kit_fits(kit, look.suit) && (!look.special || !kit.only.empty())) all.push_back(&kit);
    }
    return all;
}

// Its five kits: its look's own first, then four more of its side's, drawn by
// how common each is (a look's own weapons own_kit_weight times as likely),
// none twice while there are others. One of them a rocket launcher (bug
// report 65: the owner wants nearly every bot to have one), the second drawn
// from its side's launchers unless its own is one; only a look with none of
// its own (a droideka) goes without.
std::array<const RosterKit*, max_character_loadouts> choose_kits(const RosterDef& def, const RosterSide& side,
                                                                 const RosterLook& look, uint64_t& rng) {
    std::array<const RosterKit*, max_character_loadouts> out{};
    const RosterKit* signature = &side.kits.front();
    for (const RosterKit& kit : side.kits) {
        if (kit.name == look.signature) signature = &kit;
    }
    out[0] = signature;
    const std::vector<const RosterKit*> all = kits_for(side, look);
    std::vector<const RosterKit*> left;
    for (const RosterKit* kit : all) {
        if (kit != signature) left.push_back(kit);
    }
    const double own = def.rules.own_kit_weight;
    const auto weight = [own](const RosterKit* kit) { return double(kit->weight) * (kit->only.empty() ? 1.0 : own); };
    const bool rockets_wanted = !rocket_kit(*signature) &&
                                std::any_of(left.begin(), left.end(), [](const RosterKit* kit) { return rocket_kit(*kit); });
    for (size_t s = 1; s < out.size(); ++s) {
        if (left.empty()) left = all;
        if (left.empty()) {
            out[s] = signature;
            continue;
        }
        const bool rockets_only = s == 1 && rockets_wanted;
        const auto drawn = [&](const RosterKit* kit) { return !rockets_only || rocket_kit(*kit); };
        double total = 0;
        for (const RosterKit* kit : left) total += drawn(kit) ? weight(kit) : 0.0;
        double roll = rand_unit(rng) * total;
        size_t chosen = left.size();
        for (size_t i = 0; i < left.size(); ++i) {
            if (!drawn(left[i])) continue;
            chosen = i;  // (the last drawable, should the roll run past them all)
            roll -= weight(left[i]);
            if (roll < 0) break;
        }
        if (chosen == left.size()) chosen = 0;
        out[s] = left[chosen];
        left.erase(left.begin() + std::ptrdiff_t(chosen));
    }
    return out;
}

std::string appearance_json(double height, double muscle) {
    return std::format("{{\"height\":{:.2f},\"muscle\":{:.2f}}}", height, muscle);
}

// A plan's armor: its set's pieces (an unknown set: none).
std::vector<std::string> armor_pieces(const RosterDef& def, std::string_view set) {
    const RosterArmorSet* found = def.armor_set(set);
    return found ? found->pieces : std::vector<std::string>{};
}

BotLoadoutPlan plan_of(const RosterDef& def, const RosterSide& side, const RosterKit& kit) {
    BotLoadoutPlan plan;
    plan.name = kit.name;
    plan.weapons = kit.weapons;
    plan.shield = !kit.shield.empty() ? kit.shield : side.shield[size_t(kit.role)];
    plan.armor = armor_pieces(def, side.armor[size_t(kit.role)]);
    return plan;
}

std::string override_of(std::string_view model) {
    return model.starts_with("override:") ? std::string(model) : "override:" + std::string(model);
}

BotProfileEntry plan_bot(const RosterDef& def, std::string name, const RosterSide& side, const RosterLook& look,
                         uint64_t& rng) {
    const RosterRules& r = def.rules;
    BotProfileEntry out;
    out.name = std::move(name);
    out.faction = side.faction;
    out.species = look.species;
    out.gender = Gender::male;  // (Battlefront's soldiers' models are)
    const double h = r.height_min + rand_unit(rng) * (r.height_max - r.height_min);
    const double m = r.muscle_min + rand_unit(rng) * (r.muscle_max - r.muscle_min);
    out.appearance = appearance_json(h, m);
    out.look = look.suit;
    // Each bot's gear centers on a grade of its own (mostly Standard and Fine).
    out.gear_tier = r.gear_tier_min + rand_unit(rng) * (r.gear_tier_max - r.gear_tier_min);
    out.gear_seed = next_rng(rng);
    out.gear_spread = r.gear_spread;
    out.fallback = override_of(side.fallback);
    out.plans.reserve(max_character_loadouts);
    for (const RosterKit* kit : choose_kits(def, side, look, rng)) out.plans.push_back(plan_of(def, side, *kit));
    return out;
}

uint64_t fnv1a(std::string_view s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (const char c : s) {
        h ^= static_cast<unsigned char>(c);
        h *= 0x100000001b3ull;
    }
    return h;
}

BotProfileEntry hand_bot(const RosterDef& def, const RosterSide& side, const RosterHandBot& hand) {
    BotProfileEntry out;
    out.name = hand.name;
    out.faction = side.faction;
    out.species = hand.species;
    out.gender = hand.gender;
    out.appearance = appearance_json(hand.height, hand.muscle);
    out.look = hand.look;
    out.gear_tier = hand.gear_tier;
    out.gear_seed = fnv1a(hand.name);  // (its own: nothing else in the file moves its gear)
    out.gear_spread = def.rules.gear_spread;
    out.fallback = override_of(side.fallback);
    out.hand_made = true;
    out.every_match = hand.every_match;
    for (const RosterHandLoadout& lo : hand.loadouts) {
        if (out.plans.size() >= size_t(max_character_loadouts)) break;
        if (!lo.kit.empty()) {
            const auto kit = std::find_if(side.kits.begin(), side.kits.end(),
                                          [&](const RosterKit& k) { return k.name == lo.kit; });
            if (kit != side.kits.end()) out.plans.push_back(plan_of(def, side, *kit));
            continue;
        }
        BotLoadoutPlan plan;
        plan.name = lo.name;
        plan.weapons = lo.weapons;
        plan.shield = !lo.shield.empty() ? lo.shield : side.shield[size_t(lo.role)];
        plan.armor = armor_pieces(def, !lo.armor.empty() ? lo.armor : side.armor[size_t(lo.role)]);
        out.plans.push_back(std::move(plan));
    }
    return out;
}

// How many of a side's bots wear each look: by its weight, at least one each.
std::vector<size_t> look_counts(std::span<const RosterLook> looks, size_t total) {
    if (looks.empty() || total == 0) return std::vector<size_t>(looks.size(), 0);
    if (total < looks.size()) {
        std::vector<size_t> counts(looks.size(), 0);
        for (size_t i = 0; i < total; ++i) counts[i] = 1;
        return counts;
    }
    double weights = 0;
    for (const RosterLook& look : looks) weights += look.weight;
    std::vector<size_t> counts(looks.size(), 1);
    size_t given = looks.size();
    std::vector<std::pair<double, size_t>> remainders;
    for (size_t i = 0; i < looks.size(); ++i) {
        const double share = weights > 0 ? double(total - looks.size()) * looks[i].weight / weights : 0.0;
        counts[i] += size_t(share);
        given += size_t(share);
        remainders.push_back({share - double(size_t(share)), i});
    }
    std::sort(remainders.begin(), remainders.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    for (size_t i = 0; given < total; ++i, ++given) ++counts[remainders[i % remainders.size()].second];
    return counts;
}

} // namespace

std::string_view bot_role_id(BotRole role) {
    return role_ids[size_t(role)];
}

const RosterArmorSet* RosterDef::armor_set(std::string_view id) const {
    for (const RosterArmorSet& a : armor) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const RosterWordList* RosterDef::list(std::string_view id) const {
    for (const RosterWordList& l : lists) {
        if (l.id == id) return &l;
    }
    return nullptr;
}

const RosterNameStyle* RosterDef::name_style(std::string_view id) const {
    for (const RosterNameStyle& n : names) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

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
    RosterHandBot* bot = nullptr;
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
        const auto need_side = [&] {
            if (side == nullptr) rd.fail("comes before any [side]: it belongs to the [side] above it");
        };
        if (same(name, "rules")) {
            RosterRules& r = def.rules;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "GearTier")) {
                    std::tie(r.gear_tier_min, r.gear_tier_max) = rd.range(k, v);
                } else if (same(k, "GearSpread")) {
                    r.gear_spread = rd.number(k, v);
                } else if (same(k, "Height")) {
                    std::tie(r.height_min, r.height_max) = rd.range(k, v);
                } else if (same(k, "Muscle")) {
                    std::tie(r.muscle_min, r.muscle_max) = rd.range(k, v);
                } else if (same(k, "OwnKitWeight")) {
                    r.own_kit_weight = rd.number(k, v);
                } else {
                    rd.fail("no key " + k);
                }
            }
        } else if (same(name, "armor")) {
            RosterArmorSet a;
            a.id = trim(sec.get("Id").value_or(""));
            a.pieces = words(sec.get("Pieces").value_or(""));
            def.armor.push_back(std::move(a));
        } else if (same(name, "list")) {
            RosterWordList l;
            l.id = trim(sec.get("Id").value_or(""));
            l.words = words(sec.get("Words").value_or(""));
            def.lists.push_back(std::move(l));
        } else if (same(name, "names")) {
            RosterNameStyle n;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Id")) {
                    n.id = trim(v);
                } else if (same(k, "Pattern")) {
                    RosterNameStyle::Pattern p;
                    std::string t = trim(v);
                    // A leading "15%": its share.
                    const size_t space = t.find(' ');
                    if (space != std::string::npos && space > 1 && t[space - 1] == '%') {
                        p.share = rd.number(k, std::string_view(t).substr(0, space - 1)) / 100.0;
                        t = trim(std::string_view(t).substr(space + 1));
                    }
                    p.text = std::move(t);
                    n.patterns.push_back(std::move(p));
                } else {
                    rd.fail("no key " + k);
                }
            }
            def.names.push_back(std::move(n));
        } else if (same(name, "side")) {
            RosterSide s;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Faction")) {
                    s.faction = normalize_faction(trim(v));
                } else if (same(k, "Bots")) {
                    s.bots = rd.integer(k, v);
                } else if (same(k, "Fallback")) {
                    s.fallback = trim(v);
                } else if (same(k, "Armor")) {
                    rd.role_value(k, v, s.armor);
                } else if (same(k, "Shield")) {
                    rd.role_value(k, v, s.shield);
                } else {
                    rd.fail("no key " + k);
                }
            }
            def.sides.push_back(std::move(s));
            side = &def.sides.back();
            bot = nullptr;
        } else if (same(name, "kit")) {
            need_side();
            RosterKit kit;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Name")) {
                    kit.name = trim(v);
                } else if (same(k, "Weapons")) {
                    kit.weapons = rd.weapons(v);
                } else if (same(k, "Role")) {
                    kit.role = rd.role(v);
                } else if (same(k, "Weight")) {
                    kit.weight = rd.integer(k, v);
                } else if (same(k, "Only")) {
                    kit.only = words(v);
                } else if (same(k, "Shield")) {
                    kit.shield = trim(v);
                } else {
                    rd.fail("no key " + k);
                }
            }
            side->kits.push_back(std::move(kit));
        } else if (same(name, "look")) {
            need_side();
            RosterLook look;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Suit")) {
                    look.suit = trim(v);
                } else if (same(k, "Weight")) {
                    look.weight = rd.integer(k, v);
                } else if (same(k, "Signature")) {
                    look.signature = trim(v);
                } else if (same(k, "Names")) {
                    look.names = trim(v);
                } else if (same(k, "Species")) {
                    look.species = rd.species(v);
                } else if (same(k, "Special")) {
                    look.special = rd.flag(k, v);
                } else {
                    rd.fail("no key " + k);
                }
            }
            side->looks.push_back(std::move(look));
        } else if (same(name, "bot")) {
            need_side();
            RosterHandBot hb;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Name")) {
                    hb.name = trim(v);
                } else if (same(k, "Look")) {
                    hb.look = trim(v);
                } else if (same(k, "Species")) {
                    hb.species = rd.species(v);
                } else if (same(k, "Gender")) {
                    hb.gender = rd.gender(v);
                } else if (same(k, "Height")) {
                    hb.height = rd.number(k, v);
                } else if (same(k, "Muscle")) {
                    hb.muscle = rd.number(k, v);
                } else if (same(k, "GearTier")) {
                    hb.gear_tier = rd.number(k, v);
                } else if (same(k, "Rotation")) {
                    const std::string t = trim(v);
                    if (same(t, "every_match")) {
                        hb.every_match = true;
                    } else if (same(t, "normal")) {
                        hb.every_match = false;
                    } else {
                        rd.fail("Rotation = " + t + ": normal or every_match");
                    }
                } else {
                    rd.fail("no key " + k);
                }
            }
            side->hand.push_back(std::move(hb));
            bot = &side->hand.back();
        } else if (same(name, "loadout")) {
            if (bot == nullptr) rd.fail("comes before any [bot]: it belongs to the [bot] above it");
            RosterHandLoadout lo;
            for (const auto& [k, v] : sec.values) {
                if (same(k, "Kit")) {
                    lo.kit = trim(v);
                } else if (same(k, "Name")) {
                    lo.name = trim(v);
                } else if (same(k, "Weapons")) {
                    lo.weapons = rd.weapons(v);
                } else if (same(k, "Role")) {
                    lo.role = rd.role(v);
                } else if (same(k, "Shield")) {
                    lo.shield = trim(v);
                } else if (same(k, "Armor")) {
                    lo.armor = trim(v);
                } else {
                    rd.fail("no key " + k);
                }
            }
            bot->loadouts.push_back(std::move(lo));
        } else {
            rd.fail("no section [" + name + "] in a roster");
        }
        // (A kit or look after a [bot] closes it: its [loadout]s are done.)
        if (!same(name, "bot") && !same(name, "loadout")) bot = nullptr;
    }
    return def;
}

std::vector<std::string> check_bot_roster(const RosterDef& def, const ItemCatalog* catalog) {
    std::vector<std::string> out;
    const auto say = [&](std::string s) { out.push_back(std::move(s)); };
    const RosterRules& r = def.rules;
    const auto unit_range = [&](const char* what, double lo, double hi) {
        if (!(lo >= 0 && hi <= 1 && lo <= hi)) say(std::format("rules: {} {} {} must run low to high within 0..1", what, lo, hi));
    };
    unit_range("GearTier", r.gear_tier_min, r.gear_tier_max);
    unit_range("Height", r.height_min, r.height_max);
    unit_range("Muscle", r.muscle_min, r.muscle_max);
    if (r.gear_spread < 0 || r.gear_spread > 1) say("rules: GearSpread must be within 0..1");
    if (r.own_kit_weight <= 0) say("rules: OwnKitWeight must be above 0");

    std::set<std::string> seen;
    for (const RosterArmorSet& a : def.armor) {
        if (a.id.empty()) say("an [armor] set has no Id");
        if (!seen.insert("armor:" + a.id).second) say("two [armor] sets are called " + a.id);
        if (a.pieces.empty()) say("armor " + a.id + " has no Pieces");
        if (catalog != nullptr) {
            const bool any = std::any_of(a.pieces.begin(), a.pieces.end(), [&](const std::string& p) {
                const ItemDef* d = catalog->find(p);
                return d != nullptr && d->kind == ItemKind::armor;
            });
            if (!a.pieces.empty() && !any) say("armor " + a.id + ": none of its pieces is armor in the catalog");
        }
    }
    for (const RosterWordList& l : def.lists) {
        if (l.id.empty()) say("a [list] has no Id");
        if (!seen.insert("list:" + l.id).second) say("two [list]s are called " + l.id);
        if (l.words.empty()) say("list " + l.id + " has no Words");
    }
    std::map<std::string, double, std::less<>> capacity;
    for (const RosterNameStyle& n : def.names) {
        if (n.id.empty()) say("a [names] style has no Id");
        if (!seen.insert("names:" + n.id).second) say("two [names] styles are called " + n.id);
        if (n.patterns.empty()) say("names " + n.id + " has no Pattern");
        double shares = 0;
        bool any_even = false;
        double cap = 0;
        for (const auto& p : n.patterns) {
            if (p.share >= 0) {
                shares += p.share;
            } else {
                any_even = true;
            }
            std::string problem;
            const auto pieces = name_pieces(p.text, &problem);
            if (!problem.empty()) say("names " + n.id + ": " + problem);
            for (const NamePiece& piece : pieces) {
                if (piece.kind == NamePiece::Kind::list && def.list(piece.text) == nullptr) {
                    say(std::format("names {}: \"{}\" draws from {{{}}}, and there's no [list] {}", n.id, p.text, piece.text,
                                    piece.text));
                }
            }
            cap += name_capacity(def, pieces);
        }
        if (shares > 1.0001 || (!any_even && n.patterns.size() > 1 && std::abs(shares - 1) > 0.0001)) {
            say(std::format("names {}: its patterns' shares come to {:.0f}%", n.id, shares * 100));
        }
        capacity[n.id] = cap;
    }

    std::set<std::string> hand_names;
    for (const RosterSide& s : def.sides) {
        const std::string who = s.faction.empty() ? std::string("a side") : s.faction;
        if (std::find(playable_factions.begin(), playable_factions.end(), s.faction) == playable_factions.end()) {
            say(who + ": Faction must be rebellion, empire, republic or separatists");
        }
        if (!seen.insert("side:" + s.faction).second) say("two [side]s for " + who);
        if (s.bots < 0) say(who + ": Bots can't be below 0");
        if (s.fallback.empty()) say(who + " has no Fallback model");
        for (size_t i = 0; i < bot_role_count; ++i) {
            const std::string_view role = role_ids[i];
            if (s.armor[i].empty()) {
                say(std::format("{}: no Armor for its {}s", who, role));
            } else if (def.armor_set(s.armor[i]) == nullptr) {
                say(std::format("{}: its {}s' Armor is {}, and there's no [armor] {}", who, role, s.armor[i], s.armor[i]));
            }
            if (s.shield[i].empty()) {
                say(std::format("{}: no Shield for its {}s", who, role));
            } else if (catalog != nullptr) {
                const ItemDef* d = catalog->find(s.shield[i]);
                if (d == nullptr || d->kind != ItemKind::deflector_shield) {
                    say(std::format("{}: its {}s' Shield {} isn't a deflector shield in the catalog", who, role, s.shield[i]));
                }
            }
        }
        if (s.kits.empty()) say(who + " has no kits");
        if (s.looks.empty() && s.bots > 0) say(who + " has no looks to generate its bots in");
        std::set<std::string> kit_names, suits;
        for (const RosterLook& look : s.looks) suits.insert(look.suit);
        const auto check_weapons = [&](const std::string& what, const std::array<std::string, 3>& w) {
            constexpr const char* slots[] = {"primary", "sidearm", "secondary"};
            for (size_t i = 0; i < 3; ++i) {
                if (w[i].empty()) {
                    say(std::format("{}: no {}", what, slots[i]));
                    continue;
                }
                if (catalog == nullptr) continue;
                const ItemDef* d = catalog->find(w[i]);
                if (d == nullptr) {
                    say(std::format("{}: its {} {} isn't in the catalog", what, slots[i], w[i]));
                } else if (d->kind != ItemKind::weapon) {
                    say(std::format("{}: its {} {} isn't a weapon", what, slots[i], w[i]));
                } else if (d->faction != "neutral" && d->faction != s.faction) {
                    say(std::format("{}: its {} {} is the {}'s", what, slots[i], w[i], d->faction));
                } else if (d->slot != slots[i]) {
                    say(std::format("{}: its {} {} is a {}", what, slots[i], w[i], d->slot));
                } else if (i == 0) {
                    // What a bot can't fire: a weapon to charge (held down, it
                    // never lets go) or a flamer (in reach only).
                    const WeaponDef wd = catalog->resolve_weapon(*d);
                    if (wd.max_pressed_time > 0) say(std::format("{}: its primary {} has to be charged, and bots can't", what, w[i]));
                    if (d->archetype == WeaponArchetype::flamer || d->archetype == WeaponArchetype::beam_cannon) {
                        say(std::format("{}: its primary {} reaches too short for a bot's", what, w[i]));
                    }
                } else if (i == 2 && d->archetype != WeaponArchetype::grenade && d->archetype != WeaponArchetype::placed) {
                    say(std::format("{}: its secondary {} isn't a grenade or a mine, all a bot throws", what, w[i]));
                }
            }
        };
        const auto check_shield = [&](const std::string& what, const std::string& id) {
            if (id.empty() || catalog == nullptr) return;
            const ItemDef* d = catalog->find(id);
            if (d == nullptr || d->kind != ItemKind::deflector_shield) say(what + ": its Shield " + id + " isn't a deflector shield");
        };
        const auto check_suit = [&](const std::string& what, const std::string& id) {
            if (id.empty()) {
                say(what + " has no look");
                return;
            }
            if (catalog == nullptr) return;
            const ItemDef* d = catalog->find(id);
            if (d == nullptr || d->kind != ItemKind::bodysuit || d->slot != full_body_slot) {
                say(what + ": " + id + " isn't a bodysuit in the catalog");
            } else if (d->faction != s.faction) {
                say(std::format("{}: {} is the {}'s bodysuit", what, id, d->faction));
            }
        };
        for (const RosterKit& kit : s.kits) {
            const std::string what = std::format("{} kit \"{}\"", who, kit.name);
            if (kit.name.empty()) say(who + ": a kit has no Name");
            if (!kit_names.insert(kit.name).second) say(who + ": two kits are called " + kit.name);
            if (kit.weight < 1) say(what + ": Weight must be 1 or more");
            check_weapons(what, kit.weapons);
            check_shield(what, kit.shield);
            for (const std::string& o : kit.only) {
                if (!suits.contains(o)) say(std::format("{}: Only names {}, which isn't one of its side's looks", what, o));
            }
        }
        std::map<std::string, size_t> style_bots;
        const auto counts = look_counts(s.looks, size_t(std::max(0, s.bots)));
        std::set<std::string> look_seen;
        for (size_t li = 0; li < s.looks.size(); ++li) {
            const RosterLook& look = s.looks[li];
            const std::string what = std::format("{} look {}", who, look.suit);
            if (!look_seen.insert(look.suit).second) say(who + ": two looks wear " + look.suit);
            check_suit(what, look.suit);
            if (look.weight < 1) say(what + ": Weight must be 1 or more");
            const auto kit = std::find_if(s.kits.begin(), s.kits.end(),
                                          [&](const RosterKit& k) { return k.name == look.signature; });
            if (kit == s.kits.end()) {
                say(std::format("{}: its Signature kit \"{}\" isn't one of its side's", what, look.signature));
            } else if (!kit_fits(*kit, look.suit)) {
                say(std::format("{}: its Signature kit \"{}\" is only for other looks", what, look.signature));
            }
            if (def.name_style(look.names) == nullptr) say(std::format("{}: no [names] style {}", what, look.names));
            if (const size_t fit = kits_for(s, look).size(); fit == 0) {
                say(what + ": no kit fits it");
            } else if (fit < size_t(max_character_loadouts)) {
                say(std::format("{}: only {} kit{} fit{} it, and a bot has {} loadouts, all different{}", what, fit,
                                fit == 1 ? "" : "s", fit == 1 ? "s" : "", max_character_loadouts,
                                look.special ? " (a special unit's all its own: Only naming it)" : ""));
            }
            style_bots[look.names] += counts[li];
        }
        for (const auto& [style, n] : style_bots) {
            const auto c = capacity.find(style);
            if (c != capacity.end() && c->second < double(n)) {
                say(std::format("{}: names {} can make {:.0f} names, and {} of its bots use it", who, style, c->second, n));
            }
        }
        for (const RosterHandBot& hb : s.hand) {
            const std::string what = std::format("{} bot \"{}\"", who, hb.name);
            if (hb.name.empty()) say(who + ": a hand-made bot has no Name");
            if (!hand_names.insert(hb.name).second) say("two hand-made bots are called " + hb.name);
            check_suit(what, hb.look);
            if (hb.height < 0 || hb.height > 1 || hb.muscle < 0 || hb.muscle > 1) say(what + ": Height and Muscle run 0..1");
            if (hb.gear_tier < 0 || hb.gear_tier > 1) say(what + ": GearTier runs 0..1");
            if (hb.loadouts.size() != size_t(max_character_loadouts)) {
                say(std::format("{} has {} loadout{}; a bot has {}", what, hb.loadouts.size(),
                                hb.loadouts.size() == 1 ? "" : "s", max_character_loadouts));
            }
            std::set<std::string> distinct;
            for (const RosterHandLoadout& lo : hb.loadouts) {
                const std::string key = !lo.kit.empty() ? "kit:" + lo.kit
                                                        : std::format("own:{} {} {} {} {} {}", lo.weapons[0], lo.weapons[1],
                                                                      lo.weapons[2], lo.shield, lo.armor, bot_role_id(lo.role));
                if (!distinct.insert(key).second) {
                    say(std::format("{}: two of its loadouts are the same ({}); each is different", what,
                                    !lo.kit.empty() ? lo.kit : lo.name));
                }
            }
            for (size_t i = 0; i < hb.loadouts.size(); ++i) {
                const RosterHandLoadout& lo = hb.loadouts[i];
                const std::string lw = std::format("{} loadout {}", what, i + 1);
                if (!lo.kit.empty()) {
                    if (!kit_names.contains(lo.kit)) say(std::format("{}: its Kit \"{}\" isn't one of its side's", lw, lo.kit));
                    continue;
                }
                if (lo.name.empty()) say(lw + " has no Name (or Kit)");
                check_weapons(lw, lo.weapons);
                check_shield(lw, lo.shield);
                if (!lo.armor.empty() && def.armor_set(lo.armor) == nullptr) say(lw + ": no [armor] " + lo.armor);
            }
        }
    }
    for (const std::string_view f : playable_factions) {
        if (def.side(f) == nullptr) say(std::format("no [side] for {}", f));
    }
    return out;
}

std::string_view stock_roster_text() {
    return {reinterpret_cast<const char*>(bot_roster_ini), bot_roster_ini_size};
}

const RosterDef& stock_roster_def() {
    static const RosterDef def = parse_bot_roster(stock_roster_text(), "game/items/bot_roster.ini (built in)");
    return def;
}

std::vector<BotProfileEntry> build_bot_roster(const RosterDef& def, uint32_t seed) {
    uint64_t rng = uint64_t(seed) * 0x9E3779B97F4A7C15ull + 1337;
    const NameMaker names(def);
    std::vector<BotProfileEntry> roster;
    size_t total = 0;
    for (const RosterSide& side : def.sides) total += size_t(std::max(0, side.bots)) + side.hand.size();
    roster.reserve(total);
    // Hand-made bots' names are theirs: no generated bot takes one.
    std::set<std::string> used;
    for (const RosterSide& side : def.sides) {
        for (const RosterHandBot& hb : side.hand) used.insert(hb.name);
    }
    for (const RosterSide& side : def.sides) {
        if (!side.kits.empty() && !side.looks.empty()) {
            // Its looks, shuffled: a run of the side's bots is a mix.
            const auto counts = look_counts(side.looks, size_t(std::max(0, side.bots)));
            std::vector<size_t> looks;
            for (size_t i = 0; i < counts.size(); ++i) looks.insert(looks.end(), counts[i], i);
            for (size_t i = looks.size(); i > 1; --i) std::swap(looks[i - 1], looks[rand_index(rng, i)]);
            for (const size_t look : looks) {
                const RosterLook& l = side.looks[look];
                roster.push_back(plan_bot(def, names.unique(l.names, rng, used), side, l, rng));
            }
        }
        for (const RosterHandBot& hb : side.hand) roster.push_back(hand_bot(def, side, hb));
    }
    return roster;
}

std::vector<BotProfileEntry> build_stock_bot_roster(uint32_t seed) {
    return build_bot_roster(stock_roster_def(), seed);
}

BotLoadouts build_bot_loadouts(const BotProfileEntry& bot, const ItemCatalog* catalog) {
    BotLoadouts out;
    out.loadouts.reserve(bot.plans.size());
    out.worn.reserve(bot.plans.size());
    uint64_t rng = bot.gear_seed;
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
        // Each piece a little either side of its grade.
        const auto add_item = [&](const std::string& id) -> std::pair<uint64_t, const ItemDef*> {
            const ItemDef* def = catalog->find(id);
            if (def == nullptr) return {0, nullptr};
            const double tier = std::clamp(bot.gear_tier + (rand_unit(rng) - 0.5) * bot.gear_spread, 0.25, 0.95);
            const ItemGrade grade = tier < 0.4   ? ItemGrade::flawed
                                    : tier < 0.6 ? ItemGrade::standard
                                    : tier < 0.8 ? ItemGrade::fine
                                                 : ItemGrade::exceptional;
            inv.push_back({next_id, 1, id, grade, "", painted_color_json(*def, bot.faction), 1});
            return {next_id++, def};
        };

        CharacterLoadout cl;
        cl.slot_index = int(s);
        cl.name = plan.name;
        cl.primary_id = add_item(plan.weapons[0]).first;
        cl.sidearm_id = add_item(plan.weapons[1]).first;
        cl.secondary_id = add_item(plan.weapons[2]).first;
        if (const uint64_t shield = add_item(plan.shield).first) {
            cl.gear_ids["deflector_shield"] = shield;
        }
        for (const std::string& piece : plan.armor) {
            const ItemDef* def = catalog->find(piece);
            if (def == nullptr || def->slot.empty() || cl.gear_ids.contains(def->slot)) continue;
            if (const uint64_t id = add_item(piece).first) cl.gear_ids[def->slot] = id;
        }
        // The same look on every loadout: its bodysuit, over everything.
        if (const uint64_t suit = add_item(bot.look).first) {
            cl.appearance_ids[std::string(full_body_slot)] = suit;
        }

        Loadout built = catalog->build_loadout(cl, inv, bot.species);
        // Bots never exhaust standard or heavy ammo during BF2 conquest matches.
        built.unified_standard_ammo = -1;
        built.unified_heavy_ammo = -1;
        std::string worn = resolve_worn_models(*catalog, cl, inv, bot.species, bot.gender);
        if (!worn.starts_with("override:")) {
            worn = bot.fallback;  // (never its armor or plain clothes: its side's soldier)
        }
        out.loadouts.push_back(std::move(built));
        out.worn.push_back(std::move(worn));
    }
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
